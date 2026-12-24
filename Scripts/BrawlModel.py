"""Offline model of the 淫人王 mode (循环斗牛, plan v2): one-on-one numbers from content.json and the mode's own data.

    python -B Scripts/BrawlModel.py              # the report (Markdown on stdout)
    python -B Scripts/BrawlModel.py --json       # the same numbers as JSON
    python -B Scripts/BrawlModel.py --contracts  # only the brawl contracts (what CheckOfflineContracts runs)

The classic mode is read, never written: SourceData/Demo/content.json is loaded as it is, and the mode's differences live
in SourceData/Brawl/brawl_mode.json (an overlay the model applies in memory). BalanceModel's output does not change.

What it models, each from the runtime's own rules (file and function named beside each):
  - the fixed level-8 even body, its health times BODY.HpScale (LDAttributeProjection, as BalanceModel);
  - a release's damage: crit x the damage factors (product of keyed groups) x the release package, before resistance
    (LDTactical::EvaluateDamage, DamageFactorProduct);
  - the release package: 梭哈, 蓄力, 亡命之徒 and 揍一下记一笔 ADD their gains, held at the growth cap
    (LDCombatSourceRules::ReleaseGrowth / ReleasePackageBp); a repeat (再来一遍) and a 连珠炮 follow-up take none of the
    梭哈 / 蓄力 / 揍一下记一笔 growth (LDCombatActions: bRecast clears bAllIn, bCharge and bTallyDue), only 亡命之徒;
  - 连招 (recent_cast_amp) multiplies only its host skill (ReleaseFactors, CardsOn the source);
  - 蓄势 (idle_charge) and 先手铺垫 (setup_mark) multiply only the first damage that takes them (HitFactors: the first
    damage resets the idle clock; a mark is consumed);
  - 让子弹飞 and 势大力沉 share one flight factor, held at SKILL.FlightDamageCap (HitFactors, FlightAmpBp);
  - a one-key burst: every hit one key press lands within KEY_WINDOW_SEC of its first damage (repeats, follow-ups, fan
    shots, a 记在账上 settlement, an element reaction), searched over every legal build of that key;
  - a one-on-one hit model (dodge geometry, reaction time, the defender's dash and parry), the four deliveries' realized
    damage per second, the time a ball takes, the card offers over a match, and the six roster opponents' duel odds.
Every number the plan marked as an assumption is either computed here or is an ASSUMPTIONS row of brawl_mode.json, so a
disputed value has one place to change. docs/brawl/STEP0_MODEL.md explains the rules and lists the results.
"""

import argparse
import itertools
import json
import math
import random
import sys
from functools import lru_cache
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from BalanceModel import STATS, Model, num  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
CONTENT = "SourceData/Demo/content.json"
BRAWL = "SourceData/Brawl/brawl_mode.json"
RULESET = "SourceData/Demo/Rulesets/brawl.json"
SLOTS = ("q", "w", "e")
FACES = ("directional", "ground", "targeted", "self")


def load(root=ROOT):
    content = json.loads((root / CONTENT).read_text(encoding="utf-8-sig"))
    content["parameters"]["progression_max"] = content["progression"]["max_level"]
    brawl = json.loads((root / BRAWL).read_text(encoding="utf-8-sig"))
    # What the game deals: each family's three deliveries and core card, and the cards out of the pool. One copy, in the
    # ruleset; the roster and the reference player play their family's kit.
    game = json.loads((root / RULESET).read_text(encoding="utf-8-sig"))
    brawl["banned_cards"] = game["build"]["banned_cards"]
    brawl["kits"] = {row["id"]: {"core": row["core"], "faces": tuple(s.split("_")[2] for s in row["skills"])}
                     for row in game["families"]}
    for row in brawl["roster"] + [brawl["reference_player"]]:
        row["faces"] = brawl["kits"][row["family"]]["faces"]
    return content, brawl


EVOLVED = "@ii"


def base_card(card):
    return card[: -len(EVOLVED)] if card.endswith(EVOLVED) else card


class BrawlModel(Model):
    """BalanceModel's runtime formulas plus the brawl overlay, builds, one-key bursts, the hit model and the match."""

    def __init__(self, content, brawl):
        # The brawl's parameter overlay (the claude/brawl ruleset format: classic keys, same unit, a new value).
        content = {**content, "parameters": dict(content["parameters"])}
        for key, row in brawl.get("parameters", {}).items():
            old = content["parameters"][key]
            if isinstance(old, dict) and old.get("unit") != row.get("unit"):
                raise ValueError(f"brawl parameter {key}: unit {row.get('unit')} is not {old.get('unit')}")
            content["parameters"][key] = row
        super().__init__(content)
        self.b = brawl
        self.cards = {c["id"]: c for c in content["cards"]}
        self.names = {row["id"]: row.get("name_text", row["id"]) for row in content["display"]}
        self.A = brawl["assumptions"]
        self.rules = brawl["rules"]
        self.combat = brawl["combat"]
        self.build_rules = brawl["build"]
        self.level = brawl["body"]["level"]
        self.amp_class = {card: cls for cls, cards in self.build_rules["amp_classes"].items() for card in cards}
        self.signature_ids = {row["id"] for row in brawl["signature"]}
        self.signature_from_cards = {row["from"] for row in brawl["signature"] if row.get("from")}
        self.evolution = {row["card"]: row for row in brawl["evolutions"]}
        # Each evolved pair is a card of its own (CARD@ii) with the evolution's effects; a pair in a list resolves to it.
        for row in brawl["evolutions"]:
            if row.get("effects"):
                self.cards[row["card"] + EVOLVED] = {**self.cards[row["card"]], "id": row["card"] + EVOLVED,
                                                     "effects": row["effects"]}
                self.names[row["card"] + EVOLVED] = row.get("name", self.name(row["card"]) + " II")
        self.family_of = {card: fam for fam, cards in brawl["families"].items() for card in cards}

    def resolve(self, cards):
        """A skill's card list with each evolution card's pair replaced by its evolved card (one slot)."""
        out = []
        for card in cards:
            if card in self.evolution and card + EVOLVED in self.cards and cards.count(card) >= 2:
                if card + EVOLVED not in out:
                    out.append(card + EVOLVED)
            else:
                out.append(card)
        return out

    # ---------------------------------------------------------------- body
    def name(self, card):
        return self.names.get(card, card)

    def spread(self):
        return dict(self.b["body"]["spread"])

    def body(self, cards=()):
        """The level-8 body: the fixed even spread plus each held card's own point (APP_SPEC 4.4)."""
        key = tuple(sorted(self.cards[c]["stat"] for c in cards if c in self.cards)) if self.b["body"].get("card_points", True) else ()
        cache = self.__dict__.setdefault("_body_cache", {})
        if key not in cache:
            cache[key] = self._body(cards)
        return dict(cache[key])

    def _body(self, cards):
        points = self.spread()
        if self.b["body"].get("card_points", True):
            for card in cards:
                if card in self.cards:
                    stat = self.cards[card]["stat"].replace("stat_", "")
                    points[stat] = points.get(stat, 0) + 1
        s = self.stats(self.level, points)
        s["max_hp"] *= self.b["body"]["hp_scale"]
        s["bonus_hp"] *= self.b["body"]["hp_scale"]
        return s

    def target_ehp(self):
        """Raw damage that takes the contract target (the fixed even body, no cards) from full to zero."""
        return self.ehp(self.body())

    def growth(self):
        return 1 + self.p["SKILL.GrowthPerLevel"] * (self.level - 1)

    # ---------------------------------------------------------------- one release's package parts
    def row_scale(self, slot, face):
        return self.combat["ability_damage_scale"].get(f"craft_{slot}_{face}", 1.0)

    def cadence(self, slot, face):
        """The brawl's per-row cooldown and momentum-cost scale (a row the parity needs to raise keeps its damage and
        comes back sooner instead, so it never raises a one-key burst)."""
        return self.combat["ability_cadence_scale"].get(f"craft_{slot}_{face}", 1.0)

    def blank_row(self, slot, face, s):
        """A blank skill's hit (BalanceModel.blank) times the brawl's per-row damage scale (delivery parity)."""
        return self.blank(f"craft_{slot}_{face}", s) * self.row_scale(slot, face)

    def card_row(self, card, s, rows_only=False):
        """A card's flat damage added to its host's package (damage rows grow by G(L); CARDS.SkillScale* per distinct
        build card on a damaging skill, LDCombatSourceRules::CardScaleTermP2)."""
        g = self.growth()
        scale = self.brawl_card_damage_scale()
        out = 0.0
        for e in self.cards[card]["effects"]:
            if e["op"] == "damage":
                out += (num(e.get("base", 0)) * g + num(e.get("ad_ratio", 0)) * s["ad"] + num(e.get("ap_ratio", 0)) * s["ap"]
                        + num(e.get("max_hp_ratio", 0)) * s["bonus_hp"] + num(e.get("resist_ratio", 0)) * s["resist"]) * scale
        if not rows_only:
            out += self.card_stat_term(card, s)
        return out

    def card_stat_term(self, card, s):
        if self.cards[card]["form"] != "build":
            return 0.0
        return self.card_scale_terms(s)[self.cards[card]["stat"].replace("stat_", "")]

    def brawl_card_damage_scale(self):
        return self.rules.get("card_damage_scale", 1.0)

    def craft_momentum(self, card):
        return sum(num(e.get("momentum", 0)) for e in self.cards[card]["effects"] if e["op"] == "craft_cost") * self.card_cost_scale(card)

    def craft_windup(self, card):
        return sum(num(e.get("windup", 0)) for e in self.cards[card]["effects"] if e["op"] == "craft_cost")

    def craft_cooldown(self, card):
        return sum(num(e.get("cooldown", 0)) for e in self.cards[card]["effects"] if e["op"] == "craft_cost") * self.card_cost_scale(card)

    def card_cost_scale(self, card):
        """BUILD.CardCostScale, or BUILD.AmpCardCostScale for an amplifier: it already pays with the skill's one amplifier
        place."""
        rules = self.build_rules
        amps = {c for cards in rules.get("amp_classes", {}).values() for c in cards} | set(rules.get("body_amps", ()))
        return rules.get("amp_card_cost_scale" if base_card(card) in amps else "card_cost_scale", 1.0)

    def sustain_scale(self):
        """BUILD.SustainScale: every shield and heal."""
        return self.build_rules.get("sustain_scale", 1.0)

    def eff(self, card, op):
        cache = self.__dict__.setdefault("_eff_cache", {})
        key = (card, op)
        if key not in cache:
            cache[key] = next((e for e in self.cards[card]["effects"] if e["op"] == op), None)
        return cache[key]

    def cost(self, slot, face, cards):
        return (num(self.abilities[f"craft_{slot}_{face}"]["momentum_cost"]) * self.cadence(slot, face)
                + sum(self.craft_momentum(c) for c in cards))

    # ---------------------------------------------------------------- legality (LDSkillCraft::Missing, the brawl caps)
    def provides(self, face, cards):
        """Terms a face plus its cards provide (the subset of LDSkillCraft::Provided the damage cards ask for)."""
        terms = {"damage"}
        if face == "directional":
            terms |= {"flies"}
        for card in cards:
            for e in self.cards[card]["effects"]:
                op = e["op"]
                if op in ("knockback", "pull"):
                    terms |= {"flies", "displace"}
                if op in ("burn", "chill", "wet", "electrify", "rot", "ground_mark", "skill_element"):
                    terms |= {"element"}
                if op in ("zone",):
                    terms |= {"zone", "creation"}
                if op in ("bag", "contact_trap", "tape", "link_line"):
                    terms |= {"creation"}
        return terms

    def legal_on(self, face, cards):
        if face == "targeted" and any(c in self.build_rules["not_on_targeted"] for c in cards):
            return False
        if face == "self" and any(c in self.build_rules["not_on_self"] for c in cards):
            return False
        have = self.provides(face, cards)
        for card in cards:
            if not set(self.cards[card].get("requires", [])) <= have:
                return False
        amps = [c for c in cards if c in self.amp_class]
        return len(amps) <= self.build_rules["amp_per_skill"]

    # ---------------------------------------------------------------- the one-key burst
    def key_burst(self, slot, face, cards, body=(), support=None, rules=None, breakdown=False):
        """Raw damage (before resistance) one press of slot lands on one target within KEY_WINDOW_SEC of its first damage.

        cards: the skill's cards, a card listed twice is its evolved pair (one slot, the second copy at the brawl copy
        share). support: the state the rest of the build can set up before the press, worst case by default: the 先手铺垫
        ratio waiting on the target from other skills (setup_ratio), other skills cast within 连招's window
        (recent_casts), the caster's missing health tenths (low_hp_tenths), whether 揍一下记一笔 is due, whether the
        target carries a complementary element (element_ready) and whether 蓄势 is full (idle_full)."""
        rules = rules or self.rules
        support = self.worst_support(slot) if support is None else support
        cards = self.resolve(list(cards))
        s = self.body(list(cards) + list(body))
        if rules.get("amps_per_release", 0) == 1:
            # One amplifier a release (brawl rule): the skill's own amplifier first, else the body's, else a mark.
            if any(c in self.amp_class for c in cards):
                body = tuple(c for c in body if c not in self.build_rules["body_amps"])
                support = {**support, "setup_ratio": 0.0}
            elif any(c in self.build_rules["body_amps"] for c in body) and (
                    support.get("tally_due", True) or support.get("idle_full", True)):
                support = {**support, "setup_ratio": 0.0}
        p = self.p
        crit_mult = p["STAT.CritMultiplier"]
        distinct = list(dict.fromkeys(cards))
        copies = {c: cards.count(c) for c in distinct}
        share2 = self.p["CARDS.DuplicateCopyShare"]

        def strength(card, value, op):
            """A summed field of card: the second copy adds at the copy share, except the ops whose second copy only pays
            (COMBAT_AND_GROWTH: charge, zone_attach, dual_damage), the yes/no ones (sweet_spot, projectile_fan), and an
            action card's evolved pair, whose second copy is its qualitative change (brawl_mode.json evolutions)."""
            if copies[card] < 2 or op in self.NO_SECOND_COPY or card in self.evolution:
                return value
            return value * (1 + share2)

        base = self.blank_row(slot, face, s)
        for card in distinct:
            # The damage rows grow with the copy; CARDS.SkillScale* counts a card once (CardScaleTermP2).
            base += strength(card, self.card_row(card, s, rows_only=True), "damage") + self.card_stat_term(card, s)
        # --- the release package: gains add, held at the growth cap (ReleaseGrowth / ReleasePackageBp)
        cap = rules["release_growth_cap"]
        low = 0.0
        tally_due = any(self.eff(c, "tally_double") for c in body) and support.get("tally_due", True)
        gains = 0.0
        for card in distinct:
            for e in self.cards[card]["effects"]:
                op = e["op"]
                if op == "low_hp_amp":
                    low += strength(card, support.get("low_hp_tenths", 0) * num(e["ratio"]), op)
                elif op == "all_in":
                    gains += max(0.0, min(num(e["max_ratio"]), self.p["MOMENTUM.Max"] / self.cost(slot, face, cards)) - 1)
                elif op == "charge":
                    gains += num(e["ratio"])
        # 揍一下记一笔 doubles the amp (FLDReleaseGrowth::AmpBp); the brawl overlay may set its multiple (rules.tally_multiple).
        gains += (1 + low) * (rules.get("tally_multiple", 2.0) if tally_due else 1) - 1
        package = min(1 + gains, cap)
        repeat_package = min(1 + low, cap)
        # --- the release factors (keyed groups multiply)
        factors = {}
        flight = 0.0
        for card in distinct:
            for e in self.cards[card]["effects"]:
                op = e["op"]
                if op == "recent_cast_amp":
                    factors["combo"] = factors.get("combo", 0) + strength(card, num(e["ratio"]), op) * support.get("recent_casts", 0)
                elif op == "skill_growth":
                    factors["growth"] = factors.get("growth", 0) + strength(card, num(e["ratio"]), op) * self.A["skill_growth_layers"]
                elif op == "projectile_flight_amp" and face == "directional":
                    reach = num(self.abilities[f"craft_{slot}_{face}"]["target"]["range"]) * (1 + self.range_bonus(cards))
                    flown = reach * self.A["worst_flight_share"]
                    flight += min(math.floor(flown / num(e["distance"]) + 1e-9) * strength(card, num(e["ratio"]), op),
                                  strength(card, num(e["max_ratio"]), op))
        if face == "directional":
            flight += self.kinetic(cards, s)
        if flight > 0:
            factors["flight"] = min(flight, p["SKILL.FlightDamageCap"])
        release_factor = 1.0
        for value in factors.values():
            release_factor *= 1 + value
        # First-damage factors: 蓄势 on the body, the 先手铺垫 marks from other skills.
        first = 1.0
        idle = next((self.eff(c, "idle_charge") for c in body if self.eff(c, "idle_charge")), None)
        if idle and support.get("idle_full", True):
            first *= 1 + idle["max_stacks"] * num(idle["ratio"])
        first *= 1 + support.get("setup_ratio", 0.0)
        # 按住了就放大 on the body: the target the build has just controlled takes more for its duration (a factor on
        # the whole press when another key's control landed first, support controlled).
        pin = next((self.eff(c, "control_amp") for c in body if self.eff(c, "control_amp")), None)
        if pin and support.get("controlled", False):
            release_factor *= 1 + num(pin["ratio"])
        # --- the crit: 手感火热 makes each release's first target crit; otherwise the strength chance, by expectation
        sweet = any(self.eff(c, "sweet_spot") for c in distinct)
        crit = 1 + (crit_mult - 1) * rules.get("sweet_spot_crit_share", 1.0) if sweet else 1 + s["crit"] * (crit_mult - 1)
        # --- shots: fan copies that strike the one target, follow-ups, the repeat passes
        fan = self.eff_in(distinct, "projectile_fan")
        fan_hits = self.fan_hits(face, fan) if fan else 1
        follow, follow_share = 0, 0.0
        rapid_card = next((c for c in distinct if self.eff(c, "rapid_fire")), None)
        if rapid_card:
            rapid = self.eff(rapid_card, "rapid_fire")
            count = rapid["max_count"] if s["attack_speed"] >= num(rapid["threshold"]) else rapid["count"]
            follow = count - 1
            follow_share = min(1.0, strength(rapid_card, num(rapid["ratio"]), "rapid_fire"))
        encore_card = next((c for c in distinct if self.eff(c, "auto_recast")), None)
        repeats, repeat_share = 0, 0.0
        if encore_card:
            encore = self.eff(encore_card, "auto_recast")
            passes = copies[encore_card]
            repeats = sum(1 for k in range(1, passes + 1) if k * num(encore["delay"]) + 0.3 <= self.KEY_WINDOW() + 1e-9)
            repeat_share = num(encore["damage_ratio"])
        same = rules["followup_same_target_share"]
        hit = base * crit * release_factor
        pressed_first = hit * package * first
        pressed_rest = hit * package * (fan_hits - 1) * same
        followups = hit * repeat_package * follow * follow_share * fan_hits * same
        repeat = hit * repeat_package * repeats * repeat_share * (1 + follow * follow_share) * fan_hits * same
        total = pressed_first + pressed_rest + followups + repeat
        # 回旋镖 II: the return pass strikes the body it already hit, at its ratio of the pressed hit.
        rehit = self.eff_in(distinct, "return_rehit")
        if rehit:
            total += hit * package * num(rehit["ratio"])
        # 记在账上: the release's first hit on the body records ratio of its damage, settled by the next basic (a derived
        # copy of that hit, LDCombatRouteDirector::WithholdTab).
        tab_card = next((c for c in distinct if self.eff(c, "tab")), None)
        tab_part = pressed_first * strength(tab_card, num(self.eff(tab_card, "tab")["ratio"]), "tab") if tab_card else 0.0
        # Element reaction: R = COMBAT.ElementSkillRatio x the damage row x the reaction ratio (the strongest pair), a
        # separate hit the package and factors do not grow (FLDElementApplier::SkillRowP2). Once a key: the reaction spends
        # the target's element.
        reaction = 0.0
        if self.carries_element(distinct) and support.get("element_ready", True):
            reaction = p["COMBAT.ElementSkillRatio"] * base * self.A["worst_reaction_ratio"]
            louder = next((c for c in distinct if self.eff(c, "reaction_factor")), None)
            if louder:
                reaction *= 1 + strength(louder, num(self.eff(louder, "reaction_factor")["ratio"]), "reaction_factor")
        riders = self.rider_damage(distinct, s, package, crit)
        total += tab_part + reaction + riders
        if breakdown:
            return {"total": total, "base": base, "package": package, "repeat_package": repeat_package,
                    "release_factor": release_factor, "first": first, "crit": crit, "fan_hits": fan_hits,
                    "follow": follow, "follow_share": follow_share, "repeats": repeats, "tab": tab_part, "reaction": reaction,
                    "riders": riders, "factors": factors, "cost": self.cost(slot, face, cards)}
        return total

    def key_burst_cached(self, slot, face, cards, body, support, rules):
        """key_burst memoized for the searches (the second key of the two-key contract repeats the first's builds)."""
        cache = self.__dict__.setdefault("_burst_cache", {})
        key = (slot, face, tuple(cards), tuple(body), tuple(sorted(support.items())), tuple(sorted(rules.items())),
               self.p["CARDS.DuplicateCopyShare"], tuple(sorted(self.build_rules["slot_caps"].items())))
        if key not in cache:
            cache[key] = self.key_burst(slot, face, cards, body, support, rules)
        return cache[key]

    NO_SECOND_COPY = {"charge", "sweet_spot", "projectile_fan", "all_in"}
    COST_SENSITIVE = {"build_all_in"}

    def KEY_WINDOW(self):
        return self.rules["key_window_sec"]

    def eff_in(self, cards, op):
        for card in cards:
            e = self.eff(card, op)
            if e:
                return e
        return None

    def setup_ratio(self):
        return num(self.eff("card_setup_line", "setup_mark")["ratio"])

    def range_bonus(self, cards):
        return sum(num(e.get("range", 0)) for c in cards for e in self.cards[c]["effects"] if e["op"] == "reshape")

    def kinetic(self, cards, s):
        """势大力沉: each whole SKILL.KineticSpeedStepRatio step of flight speed above the slot's blank speed adds
        SKILL.KineticDamagePerStep (LDSkillCraft::Kinetic); 站远点照样抽你's speed_ratio and 助跑's move speed raise it."""
        p = self.p
        blank = self.combat["directional_speed"]
        speed = blank
        for card in cards:
            for e in self.cards[card]["effects"]:
                if e["op"] == "delivery_amp":
                    speed += blank * num(e.get("speed_ratio", 0))
                if e["op"] == "stat_scale" and e.get("term") == "flight_speed" and e.get("stat") == "MoveSpeed":
                    speed += self.combat["move_speed"] * num(e["ratio"])
        steps = math.floor((speed / blank - 1) / p["SKILL.KineticSpeedStepRatio"] + 1e-9)
        return max(0, steps) * p["SKILL.KineticDamagePerStep"]

    def fan_hits(self, face, fan):
        """How many of 天女散花's shots strike one body at the closest legal range: directional side shots hit when
        d x sin(half angle) < body + flight radius; thrown landings when the side spot's offset < blast + body radius."""
        r_body = self.p["UNIT.CollisionRadiusCm"]
        half = math.radians(num(fan["angle"]) / 2)
        if face == "directional":
            d = self.A["fan_closest_cm"]
            radius = num(self.abilities["craft_e_directional"]["target"]["projectile_radius"])
            return fan["count"] if d * math.sin(half) < r_body + radius else 1
        if face == "ground":
            # LDGroundFan: the spread opens from 18 degrees point blank to the whole angle at full range.
            d = self.A["fan_ground_cm"]
            reach = num(self.abilities["craft_e_ground"]["target"]["range"])
            spread = math.radians(18) / 2 + (half - math.radians(18) / 2) * min(1.0, d / reach)
            blast = num(next(e for e in self.abilities["craft_e_ground"]["effects"] if e["op"] == "ground_impact")["radius"])
            return fan["count"] if d * math.sin(spread) < blast + r_body else 1
        return 1

    def carries_element(self, cards):
        return any(self.eff(c, op) for c in cards for op in ("burn", "chill", "wet", "electrify", "rot"))

    def rider_damage(self, cards, s, package, crit):
        out = 0.0
        g = self.growth()
        for card in cards:
            for e in self.cards[card]["effects"]:
                op = e["op"]
                if op == "head_on":
                    resist_row = sum(num(x.get("resist_ratio", 0)) * s["resist"] for x in self.cards[card]["effects"] if x["op"] == "damage")
                    out += resist_row * (num(e["ratio"]) - 1) * package * crit
                elif op == "hp_paid_damage":
                    paid = sum(num(x.get("hp", 0)) for x in self.cards[card]["effects"] if x["op"] == "craft_cost") * s["max_hp"]
                    out += paid * num(e["ratio"])
                elif op == "push_crash":
                    out += num(e.get("base", 0)) * g + num(e.get("ad_ratio", 0)) * s["ad"]
                elif op == "impact_magic":
                    out += num(e["ap_ratio"]) * s["ap"]
                elif op == "zone_damage":
                    zone = next(x for x in self.cards[card]["effects"] if x["op"] == "zone")
                    ticks = min(zone["count"], int(self.KEY_WINDOW() / num(zone["interval"])) + 1)
                    out += ticks * (num(e.get("base", 0)) * g + num(e.get("ap_ratio", 0)) * s["ap"] + num(e.get("ad_ratio", 0)) * s["ad"])
        return out

    # ---------------------------------------------------------------- the burst search
    def damage_cards(self):
        """The cards that can change one key's damage (the search space); signature-only cards are added by the caller."""
        pool = []
        for card_id, card in self.cards.items():
            if card["form"] != "build" or card_id in self.signature_from_cards or card_id.endswith(EVOLVED):
                continue
            ops = {e["op"] for e in card["effects"]}
            if card_id + EVOLVED in self.cards:
                ops |= {e["op"] for e in self.cards[card_id + EVOLVED]["effects"]}
            if ops & self.DAMAGE_OPS or card_id in self.amp_class:
                pool.append(card_id)
        return sorted(pool)

    DAMAGE_OPS = {"damage", "return_rehit", "reaction_factor", "all_in", "charge", "low_hp_amp", "sweet_spot", "recent_cast_amp", "skill_growth",
                  "projectile_flight_amp", "delivery_amp", "projectile_fan", "rapid_fire", "auto_recast", "tab", "burn",
                  "chill", "wet", "electrify", "rot", "head_on", "hp_paid_damage", "push_crash", "impact_magic",
                  "zone_damage", "stat_scale"}

    def worst_key(self, slot, face, extra_cards=(), rules=None, support=None, top=1, bodies=None, exclude=()):
        """The legal builds of slot/face with the largest one-key burst. Flat cards add linearly, so they are pruned to the
        strongest few by their own row; each chosen card may be an evolved pair; every amplifier (single or pair) is tried,
        and the body carries its best amplifier."""
        rules = rules or self.rules
        cap = self.build_rules["slot_caps"][slot]
        s = self.body()
        pool = [c for c in self.damage_cards() if self.legal_on(face, [c])] + [c for c in extra_cards if self.legal_on(face, [c])]
        # A second copy merges into the first (the evolved pair), so one card sits in one slot of the whole build.
        exclude = {base_card(c) for c in exclude}
        pool = [c for c in pool if c not in exclude]
        amps = [c for c in pool if c in self.amp_class]
        flats = sorted((c for c in pool if c not in self.amp_class), key=lambda c: -self.card_row(c, s))
        # The flats kept: the strongest rows, plus every card whose rider or reaction is not a row (element, riders).
        strong = flats[: self.A["burst_search_flats"]]
        special = [c for c in flats if c not in strong and (self.carries_element([c]) or
                   any(self.eff(c, op) for op in ("head_on", "push_crash", "impact_magic", "zone_damage", "hp_paid_damage",
                                                    "reaction_factor")))]
        special = sorted(special, key=lambda c: -self.card_row(c, s))[:3]
        flats = strong + special
        bodies = bodies if bodies is not None else [()] + [(c,) for c in self.build_rules["body_amps"]]
        support = self.worst_support(slot, rules) if support is None else support
        best = []
        amp_options = [()] + [(a,) for a in amps] + [(a, a) for a in amps if a not in self.signature_cards()]
        share2 = self.p["CARDS.DuplicateCopyShare"]
        for amp in amp_options:
            room = cap - (1 if amp else 0)
            # Only 梭哈 trades a card's row against its momentum cost; for every other amplifier the flats are a plain
            # sum, so the fullest sets (each card an evolved pair when a second copy adds) are the only candidates.
            full = bool(amp) and amp[0] in self.COST_SENSITIVE
            sizes = range(0, room + 1) if full else [min(room, len(flats))]
            for n in sizes:
                for rest in itertools.combinations(flats, n):
                    doubling = itertools.product((1, 2), repeat=n) if full else [tuple(2 if share2 > 0 else 1 for _ in rest)]
                    for doubles in doubling:
                        cards = [c for c, k in zip(rest, doubles) for _ in range(k)] + list(amp)
                        if not self.legal_on(face, cards):
                            continue
                        for body in bodies:
                            value = self.key_burst_cached(slot, face, cards, body, support, rules)
                            best.append((value, tuple(cards), body))
        best.sort(key=lambda row: -row[0])
        return best[:top]

    CONTROL_OPS = ("stun", "tape", "pull", "knockback", "tether", "slow")

    def controls(self, cards):
        """Whether a press of cards controls its target (按住了就放大's trigger: hard control, displacement, a slow)."""
        return any(self.eff(c, op) for c in self.resolve(list(cards)) for op in self.CONTROL_OPS)

    def signature_cards(self):
        return set(self.signature_from_cards)

    def skill_signature_cards(self):
        """The signature cards a skill holds (梭哈, 血契): the burst search adds them to every key."""
        return [row["from"] for row in self.b["signature"] if row.get("place") == "skill" and row.get("from")]

    def burst_contract(self, rules=None):
        """One key within KEY_WINDOW_SEC at most CONTRACT one_key share of the target; the worst build of each key."""
        rules = rules or self.rules
        kill = self.target_ehp()
        limit = self.b["contracts"]["one_key_share"]
        sig = self.skill_signature_cards()
        rows = []
        for slot in SLOTS:
            for face in FACES:
                value, cards, body = self.worst_key(slot, face, sig, rules)[0]
                rows.append({"slot": slot, "face": face, "damage": value, "share": value / kill, "cards": cards, "body": body,
                             "ok": value / kill <= limit + 1e-9})
        return rows

    def worst_support(self, slot, rules=None):
        """The state a press can meet without another key having hit the target first, worst case: 蓄势 full (a ball
        opens idle), 揍一下记一笔 due (basics earlier in the ball), both other skills cast inside 连招's window (a cast, not a
        hit), the caster at its lowest health. A 先手铺垫 mark or an element on the target needs another key's hit, so the
        one-key contract leaves them out and the two-key contract counts them."""
        return {"setup_ratio": 0.0, "recent_casts": len(SLOTS) - 1, "tally_due": True, "idle_full": True,
                "element_ready": False, "low_hp_tenths": self.A["worst_low_hp_tenths"]}

    def two_key_contract(self, rules=None):
        """Two presses that land within TWO_KEY_WINDOW from full: every pair of slots, each slot's worst builds (a card the
        first key holds is not in the second, since one card has one place in a build); the first
        meets the one-key state, the second meets what the first left: its own 先手铺垫 mark (the target holds at most
        rules.setup_marks_max), its element (a reaction when the second carries another), but not 蓄势 or the tally the
        first spent."""
        rules = rules or self.rules
        kill = self.target_ehp()
        sig = self.skill_signature_cards()
        tops = {}
        for slot in SLOTS:
            rows = []
            for face in FACES:
                ranked = self.worst_key(slot, face, sig, rules, top=400)
                rows += [(v, c, b, face) for v, c, b in ranked[: self.A["two_key_candidates"]]]
                # The best setups of this slot: its strongest key carrying 先手铺垫 or an element, kept as first presses.
                for v, c, b in ranked:
                    if "card_setup_line" in c or self.carries_element(c):
                        rows.append((v, c, b, face))
                        break
            tops[slot] = sorted(rows, key=lambda r: -r[0])
        rows = []
        for a, b in itertools.permutations(SLOTS, 2):
            best = None
            for va, ca, body, fa in tops[a]:
                marks = min(ca.count("card_setup_line"), 2) if "card_setup_line" in ca else 0
                ratio = self.setup_ratio() * (1 + (self.p["CARDS.DuplicateCopyShare"] if marks == 2 else 0)) if marks else 0.0
                after = {"setup_ratio": ratio if rules["setup_marks_max"] >= 1 else 0.0, "recent_casts": len(SLOTS) - 1,
                         "tally_due": False, "idle_full": False, "element_ready": self.carries_element(ca),
                         "controlled": self.controls(ca),
                         "low_hp_tenths": self.A["worst_low_hp_tenths"]}
                for vb_face in FACES:
                    vb, cb, _ = self.worst_key(b, vb_face, sig, rules, after, bodies=[body], exclude=set(ca) | set(body))[0]
                    total = va + vb
                    if best is None or total > best["damage"]:
                        best = {"first": a, "second": b, "damage": total, "share": total / kill, "first_cards": ca,
                                "second_cards": cb, "first_face": fa, "second_face": vb_face, "body": body}
            best["ok"] = best["share"] <= self.b["contracts"]["two_key_share"] + 1e-9
            rows.append(best)
        return rows

    # ---------------------------------------------------------------- the one-on-one hit model
    def reaction_cdf(self, t, mean, sd):
        if sd <= 0:
            return 1.0 if t >= mean else 0.0
        return 0.5 * (1 + math.erf((t - mean) / (sd * math.sqrt(2))))

    def dodge_window(self, slot, face, d):
        """Seconds from the cast's first tell to its hit at distance d, and the distance the defender must cover."""
        c = self.combat
        ability = self.abilities[f"craft_{slot}_{face}"]
        windup = c["windup"][face][slot]
        r_body = self.p["UNIT.CollisionRadiusCm"]
        if face == "directional":
            need = r_body + num(ability["target"]["projectile_radius"])
            return windup + d / c["directional_speed"], need
        if face == "ground":
            radius = num(next(e for e in ability["effects"] if e["op"] == "ground_impact")["radius"])
            return windup + c["ground_delay"], radius
        if face == "targeted":
            return windup, None
        return windup, None

    def geometric_hit(self, slot, face, reaction_mean, reaction_sd, samples=None, ideal=None):
        """Share of casts that land when the defender reacts at N(mean, sd) and walks the shortest way out.

        directional: aimed at the defender, escaped when v x (time to impact - reaction) >= body + flight radius;
        ground: the defender stands uniformly inside the blast (the thrower's aim error), escaped when it walks out;
        targeted: escaped only from the outer edge of the range walking away (range + margin - v x windup);
        self: lands on whoever stands inside when it goes off (its cost is the time spent closing in, IN_RANGE).
        The distance is uniform from closest_cast_cm to the range; against a roster opponent it is the distance that
        opponent keeps (ideal, give or take ideal_spread_cm), and a shorter skill is thrown from its own range."""
        c = self.combat
        v = c["move_speed"]
        samples = samples or self.A["hit_samples"]
        ability = self.abilities[f"craft_{slot}_{face}"]
        if face == "self":
            return 1.0
        reach = num(ability["target"]["range"])
        lo = self.A["closest_cast_cm"]
        if ideal is not None:
            spread = self.A["ideal_spread_cm"]
            lo, reach_to = max(lo, min(reach, ideal) - spread), max(lo, min(reach, ideal + spread))
        else:
            reach_to = reach
        hits = 0.0
        for i in range(samples):
            d = lo + (reach_to - lo) * (i + 0.5) / samples
            window, need = self.dodge_window(slot, face, d)
            if face == "directional":
                # P(reaction <= window - need / v)
                hits += 1 - self.reaction_cdf(window - need / v, reaction_mean, reaction_sd)
            elif face == "ground":
                # uniform offset u in the disc: escape needs (radius - u) <= v x (window - reaction)
                acc = 0.0
                for j in range(24):
                    u = need * math.sqrt((j + 0.5) / 24)
                    acc += 1 - self.reaction_cdf(window - (need - u) / v, reaction_mean, reaction_sd)
                hits += acc / 24
            else:
                margin = c["lock_margin_cm"]
                hits += 0.0 if d > reach + margin - v * window else 1.0
        return hits / samples

    def answered_share(self, casts_per_sec, slot_hit, reaction_mean, reaction_sd, defender=None):
        """Share of the casts that get past geometry which the defender's dash and parry still answer.

        The defender has 1/dash_cd + 1/parry_cd answers a second; an answer works when it reacts in time (by the hit's
        own window) at its success rate; it spends them on the casts it cannot walk away from."""
        c = self.combat
        d = defender or {}
        dash_cd = c["dash_cooldown"] * d.get("dash_cd", 1.0) + d.get("dash_cd_add", 0.0)
        answers = (self.A["dash_defensive_share"] * d.get("dash_charges", 1.0) / dash_cd * self.A["dash_answer_success"]
                   * d.get("dash_success", 1.0) + 1 / c["parry_cooldown"] * self.A["parry_answer_success"])
        reach = casts_per_sec * slot_hit
        if reach <= 0:
            return 0.0
        return min(self.A["answer_share_max"], answers * self.A["answer_reaction_keep"] / reach)

    def hit_table(self, reaction_mean=None, reaction_sd=None, ideal=None):
        """Geometric hit share per slot and face; a share of casts (ASSUMPTIONS punish_share) is thrown into a commitment
        (the defender's windup, whiff recovery or hard control) and lands whatever the geometry."""
        reaction_mean = self.A["reaction_mean_sec"] if reaction_mean is None else reaction_mean
        reaction_sd = self.A["reaction_sd_sec"] if reaction_sd is None else reaction_sd
        key = (reaction_mean, reaction_sd, ideal, self.combat["directional_speed"], self.combat["ground_delay"])
        cache = self.__dict__.setdefault("_hit_cache", {})
        if key not in cache:
            out = {}
            for slot in SLOTS:
                for face in FACES:
                    g = self.geometric_hit(slot, face, reaction_mean, reaction_sd, ideal=ideal)
                    punish = self.A["punish_share"][face]
                    out[(slot, face)] = g + (1 - g) * punish
            cache[key] = out
        return dict(cache[key])

    def engine_hit(self, reaction=None, ideal=None):
        """The hit share of every slot and face as the engine counts it (brawl_mode.json engine_hit: roster tournaments,
        LD_DUEL_CAST outcomes). It holds what the geometry leaves out: a targeted cast is dashed or parried about half the
        time, a self cast misses who has stepped out. Answers are already in it; the self row is the whole share, so it is
        divided by self_in_range, which its readers multiply back.
        reaction: the target's; the shares were counted on targets of the roster's mean reaction (engine_hit.reaction), and
        the geometry says how much more or less lands on a slower or a quicker one."""
        rows = self.b["engine_hit"]["share"]
        out = {(slot, face): num(rows[face][slot]) / (self.A["self_in_range"] if face == "self" else 1.0)
               for slot in SLOTS for face in FACES}
        if reaction:
            seen = self.hit_table(*reaction, ideal)
            base = self.hit_table(num(self.b["engine_hit"]["reaction_mean_sec"]), num(self.b["engine_hit"]["reaction_sd_sec"]), ideal)
            out = {key: min(1.0, share * seen[key] / base[key]) if key[1] != "self" else share for key, share in out.items()}
        return out

    def engine_basic_uptime(self, ideal=None):
        """The share of the swing rate that lands as the engine counts it (engine_hit.basic_uptime), at the distance the pair
        fights at, held flat past its two ends."""
        row = self.b["engine_hit"]["basic_uptime"]
        near, far = num(row["near_cm"]), num(row["far_cm"])
        at = min(1.0, max(0.0, ((near if ideal is None else ideal) - near) / (far - near)))
        return num(row["near"]) + at * (num(row["far"]) - num(row["near"]))

    # ---------------------------------------------------------------- sustained output
    def rotation(self, faces=("directional", "directional", "directional"), layout=None, hit=None, reaction=None, utility=True,
                 mods=None, defender=None, ideal=None, measured=False):
        """Sustained damage per second (before resistance) of a Q/W/E rotation plus basics, momentum-bounded, with the
        hit model's shares, the defender's answers and the self face's in-range uptime.

        mods (a signature card's levers, all default to none): dmg/extra/cd/cd_add/cost per slot, income and
        income_cut, basic, dps_add, ehp/ehp_add, drain (own health spent a second), installment (a cast the bar cannot
        pay waits sec_per_momentum a missing point instead). defender: the target's own dash levers (answered_share).
        measured: the engine's hit shares (engine_hit, answers included) in place of the geometry and answered_share."""
        mods = mods or {}
        layout = layout or {"q": [], "w": [], "e": [], "body": []}
        channels = []
        held = [c for v in layout.values() for c in v]
        s = self.body(held)
        reaction = reaction or (self.A["reaction_mean_sec"], self.A["reaction_sd_sec"])
        hit = hit or (self.engine_hit(reaction, ideal) if measured else self.hit_table(*reaction, ideal))
        uptime = self.engine_basic_uptime(ideal) if measured else self.A["basic_uptime"]
        casts = []
        for slot, face in zip(SLOTS, faces):
            ability = f"craft_{slot}_{face}"
            cards = self.resolve(layout.get(slot, []))
            value = self.sustained_cast(slot, face, cards, layout.get("body", []), s)
            ch = dict.fromkeys(self.CHANNELS, 0.0)
            if utility and cards:
                ch = self.utility_channels(cards, slot, face, s, build=layout)
                # Damage riders and the casts tempo buys back are damage; the other channels stay apart.
                value += ch["damage"] + ch["tempo"] * self.reference_output()["cast"]
            value = value * mods.get("dmg", {}).get(slot, 1.0) + mods.get("extra", {}).get(slot, 0.0)
            channels.append(ch)
            k = self.cadence(slot, face)
            cooldown = (num(self.abilities[ability]["cooldown"]) * k + sum(self.craft_cooldown(c) for c in cards)) * 100.0 / (100.0 + s["haste"])
            cooldown = cooldown * mods.get("cd", {}).get(slot, 1.0) + mods.get("cd_add", {}).get(slot, 0.0)
            cost = self.cost(slot, face, cards) * mods.get("cost", {}).get(slot, 1.0)
            share = hit[(slot, face)] * (self.A["self_in_range"] if face == "self" else 1.0)
            casts.append([1.0 / cooldown, cost, value, share, cooldown])
        cut = mods.get("income_cut")

        def income_of(casts, throttle=1.0):
            # income_cut: no income for sec after each cast of slot (梭哈's backlash), at that slot's cast rate.
            landed = sum(c[0] * c[3] for c in casts) * throttle
            gross = self.momentum_income(s, landed, uptime) * mods.get("income", 1.0)
            if cut:
                gross *= max(0.0, 1 - cut["sec"] * casts[SLOTS.index(cut["slot"])][0] * throttle)
            return gross, landed
        income, landed = income_of(casts)
        spend = sum(c[0] * c[1] for c in casts)
        if mods.get("installment") and spend > income:
            # 分期: every cast goes out; the missing points come back as cooldown (sec_per_momentum a point).
            # Steady state: each cast pays the share 1 - f of its cost the bar holds and waits f x cost x per for the
            # rest; f is where what the casts pay meets the income.
            per = mods["installment"]
            lo, hi = 0.0, 1.0
            for _ in range(40):
                f = (lo + hi) / 2
                for c in casts:
                    c[0] = 1.0 / (c[4] + c[1] * f * per)
                income, landed = income_of(casts)
                paid = sum(c[0] * c[1] * (1 - f) for c in casts)
                lo, hi = (f, hi) if paid > income else (lo, f)
            throttle = 1.0
        else:
            throttle = min(1.0, income / spend) if spend > 0 else 1.0
            for _ in range(30 if cut else 0):
                income, landed = income_of(casts, throttle)
                throttle = 0.5 * throttle + 0.5 * (min(1.0, income / spend) if spend > 0 else 1.0)
            landed = sum(c[0] * c[3] for c in casts)
        casts = [c[:4] for c in casts]
        rate_total = sum(rate for rate, _, _, _ in casts) * throttle
        answered = 0.0 if measured else self.answered_share(rate_total, landed / max(1e-9, sum(r for r, _, _, _ in casts)), *reaction, defender)
        free = mods.get("unanswered")
        if free:
            # A cast saved for the defender's spent answers (梭哈 after the dash and the parry): it lands unanswered, and
            # the same answers fall on the other casts.
            reach = [rate * share for rate, _, _, share in casts]
            other = sum(r for sl, r in zip(SLOTS, reach) if sl != free)
            moved = min(self.A["answer_share_max"], answered * sum(reach) / max(1e-9, other))
            skill = sum(rate * value * share * (1.0 if sl == free else 1 - moved)
                        for sl, (rate, _, value, share) in zip(SLOTS, casts)) * throttle
        else:
            skill = sum(rate * value * share for rate, _, value, share in casts) * throttle * (1 - answered)
        basic = self.basic_dps(s) * uptime * self.basic_factor(layout.get("body", []), s) * mods.get("basic", 1.0)
        skill += mods.get("dps_add", 0.0)
        # The other channels a second: each slot's landed casts times its per-cast channels, plus the body's.
        keep = throttle * (1 - answered)
        per_sec = dict.fromkeys(self.CHANNELS, 0.0)
        for (rate, _, _, share), ch in zip(casts, channels):
            for key in self.CHANNELS:
                per_sec[key] += rate * share * keep * ch[key]
        body_ch = self.body_channels(layout, s, None, None, None) if utility else {}
        mult = body_ch.pop("damage_mult", 1.0)
        for key, value in body_ch.items():
            per_sec[key] += value
        skill += per_sec.pop("damage") + per_sec.pop("tempo") * self.reference_output()["cast"]
        skill *= mult
        basic *= mult
        geometric = landed / max(1e-9, sum(r for r, _, _, _ in casts))
        return {"skill": skill, "basic": basic, "total": skill + basic, "throttle": throttle, "answered": answered,
                "ringout": per_sec["ringout"], "control": per_sec["control"], "defense": per_sec["defense"],
                "answers": per_sec["answer"], "landed": landed * throttle,
                "geometric_hit": geometric, "hit_rate": geometric * (1 - answered),
                "ehp": self.ehp(s) * mods.get("ehp", 1.0) + mods.get("ehp_add", 0.0), "drain": mods.get("drain", 0.0),
                "rates": {sl: c[0] * throttle for sl, c in zip(SLOTS, casts)}, "income": income, "stats": s}

    def sustained_cast(self, slot, face, cards, body, s):
        """One cast's average damage on a hit: key_burst with the play-dependent state at its average (ASSUMPTIONS)."""
        support = {"setup_ratio": self.A["avg_setup_ratio"], "recent_casts": self.A["avg_recent_casts"],
                   "tally_due": False, "idle_full": False, "element_ready": False,
                   "low_hp_tenths": self.A["avg_low_hp_tenths"]}
        value = self.key_burst(slot, face, cards, (), support)
        # Averages the worst-case burst does not use: 梭哈 spends the bar the rotation needs (counted by its cost in
        # rotation), 手感火热's sweet spot lands on a share of hits, 蓄势 and the tally fire now and then.
        if self.eff_in(cards, "sweet_spot"):
            value *= (1 + self.A["sweet_spot_share"] * (self.p["STAT.CritMultiplier"] - 1)) / self.p["STAT.CritMultiplier"]
        if any(self.eff(c, "tally_double") for c in body):
            value *= 1 + self.A["tally_uptime"]
        if any(self.eff(c, "idle_charge") for c in body):
            value *= 1 + self.A["idle_uptime"] * 0.4
        return value

    NEUTRAL = {"setup_ratio": 0.0, "recent_casts": 0, "tally_due": False, "idle_full": False, "element_ready": False,
               "low_hp_tenths": 0}

    def card_value(self, card, slot, face):
        """One landed cast's raw-damage worth of card on slot/face: the damage it adds to a blank press (neutral state)
        plus its ledger value (utility_raw)."""
        s = self.body()
        blank = self.key_burst(slot, face, [], (), self.NEUTRAL)
        return self.key_burst(slot, face, [card], (), self.NEUTRAL) - blank + self.utility_raw([card], slot, face, s)

    # The additive fields a second copy at 100% doubles (the plan's 同名第二张按 100% 生效): rows, distances, control
    # lengths, counts. The other fields (yes/no switches, ratios of a state) do not add.
    ADDITIVE = {"damage": ("base", "ad_ratio", "ap_ratio", "max_hp_ratio", "resist_ratio"), "knockback": ("distance",),
                "pull": ("distance",), "stun": ("duration",), "slow": ("duration",), "tether": ("duration",),
                "shield": ("base", "ap_ratio", "resist_ratio", "max_hp_ratio", "duration"), "heal": ("base", "max_hp_ratio"),
                "bag": ("count",), "contact_trap": ("count",), "momentum_steal": ("momentum",), "tape": ("stun", "slow_duration")}

    def doubled_effects(self, card):
        out = []
        for e in self.cards[card]["effects"]:
            e = dict(e)
            for field in self.ADDITIVE.get(e["op"], ()):
                value = e.get(field, 1 if field == "count" else None)
                if value is None:
                    continue
                e[field] = value * 2 if isinstance(value, (int, float)) else {**value, "value": num(value) * 2}
            out.append(e)
        return out

    def evolution_value(self, card):
        """One copy's value, the evolved card's, the change, and the budget, averaged over the slots on the card's first
        legal face. The budget is what a second copy at 100% adds (its additive fields doubled, saturation included);
        a card whose value no field adds to (a stance, a return, a leap) is budgeted at one copy."""
        face = next(f for f in FACES if self.legal_on(f, [card]))
        twin = card + "@x2"
        self.cards[twin] = {**self.cards[card], "id": twin, "effects": self.doubled_effects(card)}
        try:
            one = sum(self.card_value(card, slot, face) for slot in SLOTS) / len(SLOTS)
            two = sum(self.card_value(card + EVOLVED, slot, face) for slot in SLOTS) / len(SLOTS)
            doubled = sum(self.card_value(twin, slot, face) for slot in SLOTS) / len(SLOTS)
        finally:
            del self.cards[twin]
        budget = doubled - one if doubled - one > 0.05 * one else one
        return {"one_copy": one, "evolved": two, "change": two - one, "budget": budget, "face": face}

    # ---------------------------------------------------------------- what a landed cast is worth beyond its damage
    def ring_out_share(self, push_cm):
        """P(a push of push_cm puts the target out): the target stands uniformly in the ring, the attacker pushes it the
        short way out at ASSUMPTIONS push_aim_share, and a gap (ARENA gap_share of the rim) has to be behind it."""
        R = self.b["arena"]["radius_cm"]
        x = min(max(push_cm, 0.0), R)
        area = 1 - (1 - x / R) ** 2
        return area * self.b["arena"]["gap_share"] * self.A["push_aim_share"]

    def wall_share(self, push_cm):
        """P(a push of push_cm meets the rail or a pillar before it stops: the rail's share of the rim times the area
        within reach of the rim, plus the pillars' share)."""
        R = self.b["arena"]["radius_cm"]
        x = min(max(push_cm, 0.0), R)
        area = 1 - (1 - x / R) ** 2
        return min(1.0, area * (1 - self.b["arena"]["gap_share"]) * self.A["push_aim_share"] + self.A["pillar_pin_share"])

    def push_scale(self):
        """The brawl push formula at the average missing health of a ball: base x (lo + span x missing)."""
        f = self.combat["push_by_missing"]
        return f["lo"] + f["span"] * self.A["avg_missing_hp"]

    CHANNELS = ("damage", "ringout", "control", "defense", "answer", "tempo")

    def utility_raw(self, cards, slot, face, s, ref=None):
        """Raw-damage equivalent of what one landed cast of these cards does besides its row (the budgets' single
        currency): the channels of utility_channels priced by the ledger (control seconds at the blank mirror's output,
        answers and tempo at its average landed cast)."""
        ref = ref or self.reference_output()
        ch = self.utility_channels(cards, slot, face, s, ref)
        return (ch["damage"] + ch["ringout"] + ch["control"] * ref["total"] + ch["defense"]
                + (ch["answer"] + ch["tempo"]) * ref["cast"])

    def utility_channels(self, cards, slot, face, s, ref=None, build=None):
        """What one landed cast of these cards does besides its damage row, kept apart by kind (ASSUMPTIONS value_*):
        damage (raw, before resistance: damage over time, traps, wall pins, a return pass), ringout (the target's raw
        health a push is worth by its ring-out share), control (seconds of the target's output it freezes: a stun its
        length, a slow its ratio at value_slow), defense (raw damage it keeps off the caster: shields, heals), answer
        (the target's casts it negates: counters, reflects, a reposition's share), tempo (own casts it buys back:
        refunds, haste, momentum). build: the whole layout, for the cards that act on another card of it."""
        ref = ref or self.reference_output()
        A = self.A
        p = self.p
        ehp = self.target_ehp()
        mit = self.mitigation(s["resist"])
        ch = dict.fromkeys(self.CHANNELS, 0.0)
        g = self.growth()
        row = self.blank_row(slot, face, s)
        push_total = 0.0
        held = [c for v in (build or {}).values() for c in v]
        has = lambda *ops: any(self.eff(c, op) for c in held + list(cards) for op in ops)
        cost = self.cost(slot, face, cards)
        for card in dict.fromkeys(cards):
            for e in self.cards[card]["effects"]:
                op = e["op"]
                if op == "stun":
                    ch["control"] += num(e["duration"]) * A["value_stun"]
                elif op in ("slow", "zone_slow"):
                    dur = num(e["duration"]) if op == "slow" else num(next(x for x in self.cards[card]["effects"] if x["op"] == "zone")["duration"])
                    ch["control"] += num(e["ratio"]) * dur * A["value_slow"] * ref["skill"] / ref["total"]
                elif op in ("knockback", "pull"):
                    push_total += num(e["distance"]) * (self.push_scale() if op == "knockback" else 1.0)
                elif op == "shield":
                    amount = (num(e.get("base", 0)) * g + num(e.get("ap_ratio", 0)) * s["ap"] + num(e.get("resist_ratio", 0)) * s["resist"]
                              + num(e.get("max_hp_ratio", 0)) * s["max_hp"])
                    ch["defense"] += amount * self.sustain_scale() * A["value_shield_kept"]
                elif op == "heal":
                    amount = num(e.get("base", 0)) * g + num(e.get("max_hp_ratio", 0)) * s["max_hp"]
                    ch["defense"] += amount * self.sustain_scale() / mit * A["value_heal_kept"]
                elif op == "skill_lifesteal":
                    ch["defense"] += num(e["ratio"]) * row * self.sustain_scale() / mit * A["value_heal_kept"]
                elif op == "hit_refund":
                    ch["tempo"] += num(e["ratio"])
                elif op == "hit_haste_other":
                    ch["tempo"] += num(e["cooldown"]) / 6.0
                elif op == "momentum_steal":
                    ch["tempo"] += num(e["momentum"]) * ref["per_momentum"] / ref["cast"]
                elif op == "contact_trap":
                    ch["damage"] += e.get("count", 1) * num(e["damage_ratio"]) * row * A["value_trap_trigger"]
                elif op == "projectile_return":
                    # A second pass at what the first missed: the miss share times the hit share of the return.
                    h = self.hit_table()[(slot, "directional")]
                    ch["damage"] += (1 - h) * h * row
                elif op == "reflect_projectiles":
                    ch["answer"] += A["value_counter"]
                elif op == "bag_reflect":
                    ch["answer"] += A["value_counter"] * A["projectile_cast_share"]
                elif op == "pull_tick":
                    zone = next(x for x in self.cards[card]["effects"] if x["op"] == "zone")
                    push_total += num(e["distance"]) * zone["count"]
                elif op == "tape":
                    ch["control"] += (num(e["stun"]) * A["value_stun"]
                                      + num(e["slow"]) * num(e["slow_duration"]) * A["value_slow"] * ref["skill"] / ref["total"]) * A["value_tape_cross"]
                elif op in ("reflect_stance", "flop"):
                    ch["answer"] += A["value_counter"]
                elif op in ("dash", "leap", "swap", "dash_back"):
                    ch["answer"] += A["value_reposition"]
                elif op == "tether":
                    ch["control"] += num(e["duration"]) * A["value_slow"] * 0.3 * ref["skill"] / ref["total"]
                elif op in ("bag", "escort_bag"):
                    ch["answer"] += e.get("count", 1) * A["value_cover"]
                elif op in ("cleanse", "control_guard", "displace_resist", "dispel_slow"):
                    ch["answer"] += A["value_guard"]
                elif op in ("burn", "rot"):
                    # Damage over time: the per-second row over its length (COMBAT.Burn* / Rot*, the skill-row floor).
                    if op == "burn":
                        ch["damage"] += e.get("stacks", 1) * max(p["COMBAT.BurnPerSec"], p["COMBAT.BurnSkillRatioPerSec"] * row) * p["COMBAT.BurnSec"]
                    else:
                        ch["damage"] += max(p["COMBAT.RotPerSec"], p["COMBAT.RotSkillRatioPerSec"] * row) * p["COMBAT.RotSec"]
                elif op in ("chill", "wet", "electrify"):
                    ch["damage"] += ref["skill"] * A["value_element_status"]
                # ---- the effects that act on the rest of the build or on one target (the 1v1 values)
                elif op == "shield_spend":
                    # 憋着的气: the shield the build holds turns into damage on the hit (what its shields put up a cast).
                    ch["damage"] += num(e["ratio"]) * self.build_shield(build, s) * A["shield_held_share"]
                elif op == "shield_damage":
                    ch["damage"] += num(e["ratio"]) * self.build_shield(build, s) * A["shield_held_share"]
                elif op == "overheal_shield":
                    ch["defense"] += min(num(e["damage_ratio"]) * row, num(e["shield_cap"]) * s["max_hp"]) * self.sustain_scale() * A["value_shield_kept"]
                elif op == "shield_store":
                    # The cast's effect goes into a shield that bursts when broken: half of it kept as a shield, the
                    # burst landing when the opponent breaks it (guard_break_share).
                    ch["defense"] += num(e["ratio"]) * row * self.sustain_scale() * A["value_shield_kept"]
                    ch["damage"] += num(e["ratio"]) * row * A["guard_break_share"]
                elif op == "guard_rebound":
                    push_total += num(e["distance"]) * A["guard_break_share"]
                    ch["tempo"] += num(e["refund"]) * A["guard_break_share"]
                elif op == "self_buff":
                    # 上头 / 扎马步: the top stat's buff for its duration (an even body's top stat is physique: taken
                    # damage cut), 扎马步's flat cut. Defense: the share of the opponent's output it removes over the
                    # buff's span, in raw damage.
                    cut = num(e.get("cut", 0)) or num(e.get("by_stat", {}).get("stat_physique", {}).get("receive", 0))
                    ch["defense"] += cut * num(e["duration"]) * ref["total"]
                elif op == "quick_wit":
                    ch["tempo"] += num(e["ratio"]) * cost / max(1e-9, ref["cast"] / ref["per_momentum"])
                elif op == "hp_lead":
                    push_total += num(e["distance"]) * A["hp_lead_share"]
                    ch["control"] += num(e["slow"]) * num(e["slow_duration"]) * A["value_slow"] * A["hp_lead_share"] * ref["skill"] / ref["total"]
                elif op == "slide_on":
                    if push_total > 0:
                        push_total += num(e["distance"])
                elif op == "home_turf":
                    if has("zone", "bag", "contact_trap"):
                        ch["control"] *= 1 + num(e["ratio"]) * A["home_turf_uptime"]
                        push_total *= 1 + num(e["ratio"]) * A["home_turf_uptime"]
                elif op == "projectile_carry":
                    push_total += A["carry_push_cm"]
                elif op == "push_rebound":
                    ch["control"] += self.wall_share(push_total or 150) * p["SKILL.AceWallStunSec"] * num(e["ratio"])
                elif op == "double_stall":
                    if has("zone", "zone_damage", "contact_trap", "bag"):
                        ch["damage"] += A["double_stall_share"] * row
                elif op == "element_keep":
                    if self.carries_element(cards):
                        ch["damage"] += A["element_keep_reactions"] * p["COMBAT.ElementSkillRatio"] * row * self.A["worst_reaction_ratio"] / 2
                elif op == "reaction_momentum":
                    if has("burn", "chill", "wet", "electrify", "rot"):
                        ch["tempo"] += num(e["momentum"]) * A["reaction_rate_per_cast"] * ref["per_momentum"] / ref["cast"]
                elif op == "reaction_element":
                    if self.carries_element(cards):
                        ch["damage"] += A["reaction_rate_per_cast"] * p["COMBAT.ElementSkillRatio"] * row
                elif op == "element_handoff":
                    if self.carries_element(cards):
                        ch["damage"] += ref["skill"] * A["value_element_status"]
                elif op == "zone_attach":
                    if has("zone", "zone_damage", "contact_trap", "bag"):
                        ch["damage"] += A["attach_hit_gain"] * row
                elif op == "creation_burst":
                    if has("zone", "zone_damage", "contact_trap", "bag"):
                        ch["damage"] += num(e["ratio"]) * row * A["value_trap_trigger"]
                elif op == "juggle":
                    if push_total > 0:
                        ch["control"] += num(e["extend"]) * A["value_stun"]
                        ch["damage"] += num(e["landing_ratio"]) * row
                elif op == "bulk_shove":
                    if face == "self" or has("dash", "leap"):
                        push_total += num(e["distance"])
                elif op == "lock_break":
                    ch["answer"] += A["value_reposition"]
                elif op == "blink_back":
                    ch["answer"] += A["value_reposition"] * 0.5
                elif op == "demolish":
                    if has("bag", "contact_trap"):
                        ch["damage"] += row * A["value_trap_trigger"]
                # One target in a one-on-one: these reach a second body only (zero here, by design of the mode).
                elif op in ("projectile_pierce", "chain_bounce", "crowd_surge", "push_transfer", "share_yield"):
                    pass
        if push_total > 0:
            ch["ringout"] += self.ring_out_share(push_total) * ehp * A["avg_remaining_hp"]
            ch["damage"] += self.wall_share(push_total) * (p["COMBAT.PinImpact"] * g + p["COMBAT.PinImpactADRatio"] * s["ad"])
            ch["control"] += self.wall_share(push_total) * p["SKILL.AceWallStunSec"] * A["value_stun"]
        return ch

    def build_shield(self, build, s):
        """The shield a build's own cards put up a cast, on average (憋着的气 and 盾厚拳硬 read it)."""
        if not build:
            return 0.0
        total = 0.0
        for place in SLOTS:
            total += self.per_cast(build.get(place, []), place, "directional", s, ("shield",))
        return total / len(SLOTS)

    def body_channels(self, layout, s, rates, landed, hit_rate):
        """Per second: what the body cards add around the basics and the dash (the third punch's effects, dash
        contacts, auras), in the channels of utility_channels; damage here is raw damage a second."""
        A, p = self.A, self.p
        ref = self.reference_output()
        out = dict.fromkeys(self.CHANNELS, 0.0)
        body = layout.get("body", [])
        held = [c for v in layout.values() for c in v]
        steps = p["COMBO.StepRatios"]
        basics = s["attack_speed"] * A["basic_uptime"]
        third = basics / len(steps)
        dash_hits = A["dash_defensive_share"] * 0 + (1 - A["dash_defensive_share"]) / self.combat["dash_cooldown"] * A["dash_contact_share"]
        for card in dict.fromkeys(self.resolve(body)):
            for e in self.cards[card]["effects"]:
                op = e["op"]
                if op == "combo_momentum":
                    out["tempo"] += third * num(e["momentum"]) * ref["per_momentum"] / ref["cast"]
                elif op == "combo_knockback":
                    out["ringout"] += third * self.ring_out_share(num(e["distance"]) * self.push_scale()) * self.target_ehp() * A["avg_remaining_hp"]
                    out["control"] += third * self.wall_share(num(e["distance"])) * p["SKILL.AceWallStunSec"] * A["value_stun"]
                elif op == "dash_contact_reset":
                    out["answer"] += dash_hits * A["value_reposition"] * 2
                elif op == "dash_phase":
                    out["damage"] += dash_hits * s["ad"] * steps[0]
                elif op == "dash_ram":
                    out["damage"] += dash_hits * (num(e["base"]) * self.growth() + num(e["ad_ratio"]) * s["ad"])
                    out["ringout"] += dash_hits * self.ring_out_share(num(e["distance"]) * self.push_scale()) * self.target_ehp() * A["avg_remaining_hp"]
                elif op == "dash_ice":
                    if self.carries_element(held):
                        out["damage"] += dash_hits / max(1e-9, A["dash_contact_share"]) * ref["skill"] * A["value_element_status"]
                elif op == "last_stand":
                    # Once a ball, the last share of health holds for duration: that much of the opponent's output.
                    out["defense"] += num(e["duration"]) * ref["total"] / A["ball_sec_ref"]
                elif op == "armor_to_hp":
                    out["defense"] += num(e["max_hp"]) * s["resist"] / A["ball_sec_ref"]
                elif op == "lifesteal":
                    out["defense"] += third * num(e["max_hp_ratio"]) * s["max_hp"] * self.sustain_scale() * A["value_heal_kept"]
                elif op == "element_aura":
                    if self.carries_element(held):
                        out["damage"] += A["melee_hits_taken"] * ref["skill"] * A["value_element_status"] / 3
                elif op == "heavy_mallet":
                    over = max(0.0, s["attack_speed"] - num(e["threshold"]))
                    out["damage"] += third * min(num(e["max_ratio"]), over * 100 * num(e["convert_ratio"])) * s["ad"] * steps[-1]
                elif op == "skate_blade":
                    if any(self.eff(c, "chill") for c in held):
                        out["damage"] += basics * s["ad"] * sum(steps) / len(steps) * num(e["stats"]["AttackSpeedBonusRatio"]) * A["ice_uptime"]
                elif op == "tonnage_crush":
                    out["damage"] += third * num(e["max_hp_ratio"]) * s["max_hp"]
                elif op == "fuel_the_fire":
                    if any(self.eff(c, "burn") for c in held):
                        out["damage"] += basics * num(e["settle_duration"]) * p["COMBAT.BurnPerSec"] * A["burn_uptime"] * 2
                elif op == "breach":
                    stacks = min(p["COMBAT.BreachMaxStacks"], basics * p["COMBAT.BreachSec"] * num(e["basic_stacks"]))
                    cut = stacks * p["COMBAT.BreachPerStack"]
                    # Less resist on the target: its raw health to kill falls by that share (taken at the ball level).
                    out["damage_mult"] = out.get("damage_mult", 1.0) * (100 + s["resist"]) / (100 + max(0.0, s["resist"] - cut))
                elif op == "thorns":
                    ratio = num(e["ratio"]) + num(next((x for x in self.cards[card]["effects"] if x["op"] == "iron_hedgehog"), {"resist_ratio": 0}).get("resist_ratio", 0)) * s["resist"]
                    out["damage"] += ratio * ref["skill"] * A["direct_hit_share"]
                elif op == "chase_steal":
                    stacks = min(e["max_stacks"], basics * num(e["duration"]))
                    cut = stacks * num(e["resist_ratio"]) * s["resist"]
                    out["damage_mult"] = out.get("damage_mult", 1.0) * (100 + s["resist"]) / (100 + max(0.0, s["resist"] - cut))
                    out["control"] += stacks * num(e["ratio"]) * A["value_slow"] * A["chase_uptime"]
                elif op == "overcap_extra_hit":
                    over = max(0.0, s["attack_speed"] - num(e["threshold"]))
                    out["damage"] += basics * over / num(e["step"]) * num(e["ratio"]) * s["ad"]
                elif op == "eagle_stance":
                    out["answer"] += 0.0
                # combo_sweep (the third punch's fan) and hulking_presence's area reach a second body only.
        return out

    def reference_output(self):
        """The blank mirror's numbers the value ledger prices against (computed once)."""
        cache = self.__dict__.setdefault("_ref", {})
        if "r" not in cache:
            cache["r"] = {"total": 0.0, "skill": 0.0, "cast": 0.0, "per_momentum": 0.0}
            r = self.rotation(utility=False)
            s = self.body()
            casts = [self.blank_row(sl, "directional", s) for sl in SLOTS]
            costs = [num(self.abilities[f"craft_{sl}_directional"]["momentum_cost"]) for sl in SLOTS]
            cache["r"] = {"total": r["total"] * r["hit_rate"] / max(1e-9, r["hit_rate"]), "skill": r["skill"],
                          "cast": sum(casts) / 3 * r["hit_rate"], "per_momentum": sum(casts) / sum(costs) * r["hit_rate"]}
        return cache["r"]

    def basic_factor(self, body, s):
        f = 1.0
        for card in body:
            for e in self.cards[card]["effects"]:
                if e["op"] == "basic_projectile":
                    f *= self.A["ranged_basic_uptime"] / self.A["basic_uptime"]
                elif e["op"] == "focus_attack_speed":
                    f *= 1 + num(e["ratio"]) * e["max_stacks"] * 0.5
                elif e["op"] in ("hit_growth", "kill_growth"):
                    f *= 1.05
                elif e["op"] == "bleed":
                    f *= 1.12
                elif e["op"] == "hp_damage":
                    f *= 1.10
        return f

    def ball_seconds(self, a, b):
        """Expected seconds for body a to take body b from full (a's realized output against b's raw damage to kill)."""
        return b["ehp"] / a["total"]

    # ---------------------------------------------------------------- delivery parity
    def parity(self, scales=None):
        """Realized one-on-one damage per second of each face on each slot (blank, even body): damage x the engine's hit
        share (engine_hit) / cooldown. CONTRACT delivery_parity: the four faces of a slot within its spread."""
        saved = (dict(self.combat["ability_damage_scale"]), dict(self.combat["ability_cadence_scale"]))
        if scales is not None:
            self.combat["ability_damage_scale"] = {k: v for k, v in scales.items() if v <= 1}
            self.combat["ability_cadence_scale"] = {k: round(1 / v, 2) for k, v in scales.items() if v > 1}
        hit = self.engine_hit()
        s = self.body()
        rows = {}
        for slot in SLOTS:
            for face in FACES:
                ability = f"craft_{slot}_{face}"
                cd = num(self.abilities[ability]["cooldown"]) * self.cadence(slot, face) * 100.0 / (100.0 + s["haste"])
                share = hit[(slot, face)] * (self.A["self_in_range"] if face == "self" else 1.0)
                damage = self.blank_row(slot, face, s)
                rows[(slot, face)] = {"damage": damage, "hit": share, "cooldown": cd, "dps": damage * share / cd,
                                      "scale": self.row_scale(slot, face), "cadence": self.cadence(slot, face)}
        self.combat["ability_damage_scale"], self.combat["ability_cadence_scale"] = saved
        return rows

    def solve_row_scales(self):
        """The per-row factors that put every face of a slot on that slot's mean realized dps (the slot keeps its total),
        rounded to 0.05: below 1 a damage scale, above 1 its inverse on cooldown and cost (see cadence)."""
        base = self.parity({})
        out = {}
        for slot in SLOTS:
            mean = sum(base[(slot, f)]["dps"] for f in FACES) / len(FACES)
            for face in FACES:
                out[f"craft_{slot}_{face}"] = round(mean / base[(slot, face)]["dps"] / 0.05) * 0.05
        return out

    # ---------------------------------------------------------------- the card offers over a match
    def ordinary_pool(self):
        return [c for c in self.cards if c not in self.signature_from_cards and c not in self.b["banned_cards"] and not c.endswith(EVOLVED)]

    def placeable(self, layout, card, faces):
        """Where card may go: its form's place, a free slot under its cap or its own copy (an evolution), one amplifier."""
        out = []
        places = ["body"] if self.cards[card]["form"] == "body" else list(SLOTS)
        # A second copy merges into the first, so a held card has only its own place.
        holding = [place for place in places if card in layout[place]]
        if holding:
            places = holding
        for place in places:
            held = layout[place]
            if card in held:
                if held.count(card) < 2:
                    out.append(place)
                continue
            if len(set(held)) >= self.build_rules["slot_caps"][place]:
                continue
            if card in self.amp_class and any(c in self.amp_class for c in held):
                continue
            if place != "body" and not self.legal_on(faces[SLOTS.index(place)], held + [card]):
                continue
            out.append(place)
        return out

    def deal(self, rng, pool, family, held_ids, size, family_share):
        """One offer: the first card from the player's family at family_share (the plan's 打法族 rule), the rest uniform;
        evolved cards are out of the deal."""
        out = []
        avail = [c for c in pool if held_ids.get(c, 0) < 2]
        fam = [c for c in avail if self.family_of.get(c) == family]
        if family and fam and rng.random() < family_share:
            out.append(rng.choice(fam))
        while len(out) < size:
            card = rng.choice(avail)
            if card not in out:
                out.append(card)
        return out

    def match_builds(self, policy, trials, seed, family_share=None, caps=None, force_family=None, kits=True):
        """Simulate the pick windows of a match (brawl_mode.json picks) for one player: random, greedy or family policy.
        kits: as the game deals (the first pick gives a family's deliveries and core card, the banned cards never come);
        False is the bench the signature cards are priced on (three directional skills, the whole pool), so their unit does
        not move with the deal until they are in the game."""
        family_share = self.build_rules["family_first_share"] if family_share is None else family_share
        saved = dict(self.build_rules["slot_caps"])
        if caps:
            self.build_rules["slot_caps"] = dict(caps)
        rng = random.Random(seed)
        pool = self.ordinary_pool() + ([] if kits else [c for c in self.b["banned_cards"]])
        if not kits:
            pool = [c for c in self.cards if c in set(pool)]
        families = list(self.b["families"])
        rounds = self.b["picks"]["per_round"]
        out = []
        for _ in range(trials):
            layout = {"q": [], "w": [], "e": [], "body": []}
            held = {}
            family = None
            # The first pick is a family: its core card, and its three deliveries for the rest of the match.
            faces = ("directional", "directional", "directional")
            stats = {"evolved": 0, "full_events": 0, "dropped": 0, "seen": set(), "by_round": []}
            for r, n_picks in enumerate(rounds):
                for k in range(n_picks):
                    if r == 0 and k == 0:
                        firsts = rng.sample(families, 3)
                        if force_family:
                            firsts = [force_family] + [f for f in firsts if f != force_family][:2]
                        shown = [self.b["kits"][f]["core"] if kits else rng.choice(self.b["families"][f]) for f in firsts]
                    else:
                        shown = self.deal(rng, pool, family, held, 3, family_share)
                    stats["seen"].update(shown)
                    options = [(card, self.placeable(layout, card, faces)) for card in shown]
                    fits = [(card, places) for card, places in options if places]
                    if not fits:
                        stats["full_events"] += 1
                    if policy == "random":
                        card = rng.choice(shown)
                    elif policy == "family":
                        # A player who follows one family: the strongest of the offer's own-family cards and second
                        # copies, else the strongest card.
                        mine = [c for c in shown if self.family_of.get(c) == family or held.get(c, 0) == 1]
                        card = max(mine or shown, key=lambda c: self.pick_value(layout, c, faces))
                    else:
                        card = max(shown, key=lambda c: self.pick_value(layout, c, faces))
                    if r == 0 and k == 0:
                        if force_family:
                            card = shown[0]
                        family = self.family_of.get(card)
                        faces = self.b["kits"][family]["faces"] if kits else faces
                    places = self.placeable(layout, card, faces)
                    if places:
                        place = min(places, key=lambda pl: (card not in layout[pl], len(layout[pl])))
                    else:
                        # A full place: the new card pushes out the oldest card there, both copies of an evolved pair
                        # (the plan: 顶掉的牌消失); the first place where that makes the card legal, else it is passed.
                        place = None
                        order = ["body"] if self.cards[card]["form"] == "body" else sorted(SLOTS, key=lambda pl: len(layout[pl]))
                        for pl in order:
                            if not layout[pl]:
                                continue
                            gone = layout[pl][0]
                            trial = {k: [c for c in v if not (k == pl and c == gone)] for k, v in layout.items()}
                            if pl in self.placeable(trial, card, faces):
                                place = pl
                                break
                        if place is None:
                            continue
                        gone = layout[place][0]
                        held[gone] = 0
                        layout[place] = [c for c in layout[place] if c != gone]
                        stats["dropped"] += 1
                    if card in layout[place]:
                        stats["evolved"] += 1
                    layout[place].append(card)
                    held[card] = held.get(card, 0) + 1
                stats["by_round"].append({k: list(v) for k, v in layout.items()})
            out.append({"layout": layout, "stats": stats, "family": family, "faces": faces})
        self.build_rules["slot_caps"] = saved
        return out

    def pick_value(self, layout, card, faces):
        places = self.placeable(layout, card, faces)
        if not places:
            return -1.0
        trial = {k: list(v) for k, v in layout.items()}
        trial[min(places, key=lambda pl: len(trial[pl]))].append(card)
        r = self.rotation(faces, trial)
        ta, tb = self.duel_times(r, self.blank_rotation())
        return tb / ta

    def blank_rotation(self):
        cache = self.__dict__.setdefault("_blank_rot", {})
        if "r" not in cache:
            cache["r"] = self.rotation()
        return cache["r"]

    def round_table(self, policy, trials, seed):
        """Each round's builds against a blank body and against themselves: damage output (skills and basics) over the
        blank's, the seconds to take a blank, the mirror ball, duel power against a blank (its time to take the build over
        the build's time to take it), and the non-damage channels a second (ring-out worth, control share, defense)."""
        builds = self.match_builds(policy, trials, seed)
        blank = self.rotation()
        rows = []
        for r in range(len(self.b["picks"]["per_round"])):
            cols = {k: [] for k in ("mult", "ehp", "vs_blank", "mirror", "power", "ringout", "control", "defense", "answers")}
            for run in builds:
                layout = run["stats"]["by_round"][r]
                rot = self.rotation(layout=layout)
                ta, tb = self.duel_times(rot, blank)
                cols["mult"].append(rot["total"] / blank["total"])
                cols["ehp"].append(rot["ehp"] / blank["ehp"])
                cols["vs_blank"].append(ta)
                cols["mirror"].append(self.duel_times(rot, rot)[0])
                cols["power"].append(tb / ta)
                for key in ("ringout", "control", "defense", "answers"):
                    cols[key].append(rot[key])
            n = len(builds)
            mult = sorted(cols["mult"])
            power = sorted(cols["power"])
            mean = lambda k: sum(cols[k]) / n
            rows.append({"round": r + 1, "cards": sum(self.b["picks"]["per_round"][: r + 1]),
                         "output_mean": mean("mult"), "output_p10": mult[n // 10], "output_p90": mult[9 * n // 10],
                         "ehp_mean": mean("ehp"), "vs_blank_sec": mean("vs_blank"), "ball_sec": mean("mirror"),
                         "power_mean": mean("power"), "power_p10": power[n // 10], "power_p90": power[9 * n // 10],
                         "ringout": mean("ringout"), "control": mean("control"), "defense": mean("defense"),
                         "answers": mean("answers")})
        return rows, builds

    def head_to_head(self, builds_a, builds_b, round_index=-1):
        """P(a takes a ball, a set) between two policies' builds at the same round, averaged over pairs."""
        balls = []
        for x, y in zip(builds_a, builds_b):
            ra = self.rotation(layout=x["stats"]["by_round"][round_index])
            rb = self.rotation(layout=y["stats"]["by_round"][round_index])
            balls.append(self.ball_win(ra, rb))
        ball = sum(balls) / len(balls)
        return {"ball": ball, "set": sum(self.first_to(b, self.b["match"]["set_wins"]) for b in balls) / len(balls)}

    # ---------------------------------------------------------------- signature cards
    def duel(self, layout, mods=None, guard=None, opp_layout=None):
        """Duel power of layout (with a signature's levers) against opp_layout (default: the same build without them): the
        opponent's time to kill it over its time to kill the opponent. guard: its own dash levers, which act on the
        opponent's casts."""
        a = self.rotation(layout=layout, mods=mods)
        b = self.rotation(layout=opp_layout or layout, defender=guard)
        ta, tb = self.duel_times(a, b, (mods or {}).get("rally", 0.0))
        return tb / ta

    def kill_rate(self, x, y):
        """x's raw health removed from y a second: its damage and ring-out worth, less what y's answers negate of x's
        skills and what y's control freezes of all of it (ASSUMPTIONS answer_cap, control_cap)."""
        negated = min(self.A["answer_cap"], y.get("answers", 0.0) / max(1e-9, x.get("landed", 1.0)))
        frozen = min(self.A["control_cap"], y.get("control", 0.0))
        return (x["skill"] * (1 - negated) + x["basic"] + x.get("ringout", 0.0)) * (1 - frozen)

    def duel_times(self, a, b, rally=0.0):
        """Seconds a needs to take b and b needs to take a: the kill rates above, the defender's defense (shield and
        heal kept a second) taken off what reaches it, its own health spending (drain) added, a rally share returned."""
        ka, kb = self.kill_rate(a, b), self.kill_rate(b, a)
        into_b = max(0.1 * ka, ka - b.get("defense", 0.0) + b.get("drain", 0.0))
        into_a = max(0.1 * kb, kb * (1 - rally * a["hit_rate"]) - a.get("defense", 0.0) + a.get("drain", 0.0))
        return b["ehp"] / into_b, a["ehp"] / into_a

    def per_cast(self, cards, slot, face, s, ops):
        """Shield or heal raw a landed cast of cards gives its caster (the value ledger's formulas, before kept shares)."""
        g = self.growth()
        out = 0.0
        for card in dict.fromkeys(cards):
            for e in self.cards[card]["effects"]:
                if e["op"] in ops and e["op"] in ("shield", "heal"):
                    out += (num(e.get("base", 0)) * g + num(e.get("ap_ratio", 0)) * s["ap"] + num(e.get("resist_ratio", 0)) * s["resist"]
                            + num(e.get("max_hp_ratio", 0)) * s["max_hp"])
                elif e["op"] in ops and e["op"] == "skill_lifesteal":
                    out += num(e["ratio"]) * self.blank_row(slot, face, s)
        return out * self.sustain_scale()

    def hp_spent(self, layout, rot):
        """Own health a second the build pays in health costs (血本's craft cost)."""
        s = rot["stats"]
        out = 0.0
        for slot in SLOTS:
            ratio = sum(num(e.get("hp", 0)) for c in layout[slot] for e in self.cards[c]["effects"] if e["op"] == "craft_cost")
            out += rot["rates"][slot] * ratio * s["max_hp"]
        return out

    def signature_levers(self, row, layout):
        """(gain mods, gain guard, backlash mods, backlash guard, fits) of a signature card on layout (directional faces).
        Each lever follows the card's runtime rule or its row's numbers; brawl_mode.json signature rows say which."""
        k, q = row["kind"], row.get("params", {})
        s = self.body([c for v in layout.values() for c in v])
        base = self.rotation(layout=layout)
        p = self.p
        slot = row.get("_slot")
        if k == "all_in":
            # The brawl 梭哈: the release takes the growth cap at once for whatever the bar holds (at least the skill's
            # cost; a starved bar holds about that); its skill comes back cooldown_up slower. (The plan's "no income
            # for 4 s" costs ten ordinary cards in this model: an income cut is paid by every other skill.)
            # Released into the window after the defender's dash and parry, it lands unanswered (the card says so: 梭哈
            # can't be parried or dashed through), and the same answers fall on the other casts.
            g = {"dmg": {slot: self.rules["release_growth_cap"]}, "unanswered": slot}
            return g, {}, {"cd": {slot: 1 + num(q["cooldown_up"])}}, {}, True
        if k == "hp_cost":
            # Every skill pays in health (the brawl 血契 sits on the body).
            drain = sum(base["rates"][sl] * self.cost(sl, "directional", layout[sl]) for sl in SLOTS) * num(q["hp_per_momentum"]) * s["max_hp"]
            heal = sum(base["rates"][sl] * self.per_cast(layout[sl], sl, "directional", s, ("heal", "skill_lifesteal"))
                       * self.hit_table()[(sl, "directional")] for sl in SLOTS)
            return ({"cost": {sl: 0.0 for sl in SLOTS}, "drain": drain}, {}, {"drain": heal * num(q["heal_cut"])}, {},
                    base["throttle"] < self.A["starved_throttle"])
        if k == "combo_cast":
            third = s["attack_speed"] * self.A["basic_uptime"] / len(p["COMBO.StepRatios"])
            rate = min(1 / p["CARDS.FistSkillCooldownSec"], third)
            value = (self.sustained_cast(slot, "directional", self.resolve(layout[slot]), layout["body"], s)
                     + self.utility_raw(self.resolve(layout[slot]), slot, "directional", s))
            add = rate * p["CARDS.FistSkillShare"] * value * self.hit_table()[(slot, "directional")] * (1 - base["answered"])
            return {"dps_add": add}, {}, {"cd": {slot: 1 + num(q["cooldown_up"])}}, {}, True
        if k == "long_arm":
            steps = p["COMBO.StepRatios"]
            flat = (len(steps) * steps[0]) / sum(steps)
            return ({"basic": self.A["ranged_basic_uptime"] / self.A["basic_uptime"]}, {},
                    {"basic": num(q["basic_ratio"])}, {}, True)
        if k == "double_dash":
            return {}, {"dash_charges": 2.0}, {}, {"dash_success": num(q["success_keep"])}, True
        if k == "move_turf":
            placed = sum(base["rates"][sl] * self.utility_raw([c for c in self.resolve(layout[sl]) if any(
                self.eff(c, op) for op in ("bag", "contact_trap", "zone", "escort_bag"))], sl, "directional", s)
                for sl in SLOTS) * (1 - base["answered"])
            # The moved piece also goes off once where it lands (the brawl card's second line).
            return ({"dps_add": placed * (self.A["relocate_gain"] + 1.0)}, {}, {}, {"dash_cd_add": num(q["dash_cd_add"])},
                    placed > 0)
        if k == "spellblade_echo":
            echo = self.eff("card_spellblade_echo", "spellblade_echo")
            casts = sum(base["rates"].values())
            per = echo["charges"] * (num(echo["ap_ratio"]) * s["ap"] + base["skill"] / max(1e-9, casts) * self.A["value_element_status"])
            return ({"dps_add": casts * per * self.A["basic_uptime"]}, {},
                    {"cost": {sl: 1 + num(q["cost_up"]) for sl in SLOTS}}, {}, True)
        if k == "installment":
            return ({"installment": num(q.get("sec_per_momentum", p["MILESTONE.InstallmentSecPerMomentum"]))}, {}, {}, {},
                    base["throttle"] < self.A["starved_throttle"])
        if k == "layered":
            rate = sum(base["rates"][sl] * self.per_cast(self.resolve(layout[sl]), sl, "directional", s, ("shield",)) for sl in SLOTS)
            if q.get("shield_full"):
                # Its shields are given whole: the ring's cut on heals and shields (sustain_scale) does not touch them.
                rate /= self.sustain_scale()
            kept = min(num(q["store_max_hp"]) * s["max_hp"], rate * base["ehp"] / max(1e-9, base["total"]))
            # Shields that never lapse: the ledger's kept share becomes all of it, and what a ball builds carries over.
            gain = kept + rate * base["ehp"] / max(1e-9, base["total"]) * (1 - self.A["value_shield_kept"])
            return {"ehp_add": gain}, {}, {"ehp_add": -gain * num(q["shield_cut"])}, {}, rate > 0
        if k == "stolen_beat":
            # The second punch settles as the third: its weight and its stagger. The extra stagger counts in the hard
            # control budget (ASSUMPTIONS cc_budget_share, the audit's fix for this card).
            # Every punch settles as the third: its weight and its stagger (the stagger counts in the hard control
            # budget, ASSUMPTIONS cc_budget_share); backlash: every punch punch_cut lighter.
            steps = p["COMBO.StepRatios"]
            hits = s["attack_speed"] * self.A["basic_uptime"]
            stun = min(hits * (len(steps) - 1) / len(steps) * num(q["stagger_sec"]), self.A["cc_budget_share"])
            return ({"basic": len(steps) * steps[-1] / sum(steps), "dps_add": stun * base["total"] * self.A["value_stun"]}, {},
                    {"basic": 1 - num(q["punch_cut"])}, {}, True)
        if k == "recoup":
            # Health paid and rally of the damage taken turn grey; landing casts wins it back (at the build's hit rate).
            spent = self.hp_spent(layout, base)
            return ({"drain": -spent * base["hit_rate"], "rally": num(q["rally"])}, {}, {"ehp": 1 - num(q["max_hp_cut"])}, {},
                    True)
        if k == "mileage":
            moving = self.A["moving_share"]
            up, cut = num(q["attack_speed"]), num(q["dash_cd_cut"])
            # Gain: the haste and the dash refund at all times; backlash: both gone while standing (1 - moving_share).
            return ({"basic": 1 + up}, {"dash_cd": 1 - cut},
                    {"basic": (1 + up * moving) / (1 + up)}, {"dash_cd": (1 - cut * moving) / (1 - cut)}, True)
        raise KeyError(k)

    def signature_value(self, row, layouts):
        """Mean duel-power gain and backlash of a signature card over layouts it fits (the skill ones on their best
        slot), the gain net of backlash in units of one ordinary card (ordinary_unit)."""
        gains, nets, fits = [], [], 0
        for layout in layouts:
            options = [None]
            if row.get("place") == "skill":
                # An amplifier signature (梭哈) is that skill's one amplifier: only a slot without one takes it.
                options = [sl for sl in SLOTS if row["kind"] != "all_in" or not any(c in self.amp_class for c in layout[sl])] or list(SLOTS)
            best = None
            for slot in options:
                r = {**row, "_slot": slot}
                gm, gg, bm, bg, fit = self.signature_levers(r, layout)
                if not fit:
                    continue
                g = self.duel(layout, gm, gg) - 1
                both = self.merge_mods(gm, bm)
                n = self.duel(layout, both, self.merge_guard(gg, bg)) - 1
                if best is None or n > best[1]:
                    best = (g, n)
            if best:
                fits += 1
                gains.append(best[0])
                nets.append(best[1])
        if not nets:
            return {"fit_share": 0.0, "gain": 0.0, "net": 0.0}
        return {"fit_share": fits / len(layouts), "gain": sum(gains) / len(gains), "net": sum(nets) / len(nets)}

    @staticmethod
    def merge_guard(a, b):
        out = dict(a)
        for key, value in b.items():
            out[key] = out.get(key, 0.0) + value if key == "dash_cd_add" else out.get(key, 1.0) * value
        return out

    @staticmethod
    def merge_mods(a, b):
        out = dict(a)
        for key, value in b.items():
            if isinstance(value, dict) and key in out and isinstance(out[key], dict) and key != "income_cut":
                merged = dict(out[key])
                for sl, v in value.items():
                    merged[sl] = merged.get(sl, 1.0) * v
                out[key] = merged
            elif key in ("basic", "ehp", "income") and key in out:
                out[key] = out[key] * value
            elif key in ("drain", "dps_add", "ehp_add") and key in out:
                out[key] = out[key] + value
            else:
                out[key] = value
        return out

    def ordinary_unit(self, layouts):
        """One ordinary card's duel power at the signature rounds: each held card's removal, a build against itself
        minus that card, averaged over the cards and the builds."""
        out = []
        for layout in layouts:
            for place in layout:
                for card in dict.fromkeys(layout[place]):
                    minus = {k: list(v) for k, v in layout.items()}
                    minus[place].remove(card)
                    out.append(1 / self.duel(minus, opp_layout=layout) - 1)
        return sum(out) / len(out)

    def signature_layouts(self, trials=None):
        trials = trials or self.A["signature_trials"]
        # The builds a player who follows one family has at the signature rounds (the plan's intended player; a card
        # is worth less in a random build and more in the strongest one, see round_table).
        builds = self.match_builds("family", trials, 17, kits=False)
        return [run["stats"]["by_round"][r - 1] for run in builds for r in self.b["picks"]["signature_rounds"]]

    # ---------------------------------------------------------------- duel odds (roster)
    def ball_win(self, a, b, a_hit_scale=1.0, b_hit_scale=1.0, cv=None):
        """P(a takes the ball): each side's time to kill is normal around its mean with the coefficient of variation cv
        (the spread a hit model leaves: which casts land); a ball is won by the faster kill."""
        cv = self.A["ball_time_cv"] if cv is None else cv
        ta, tb = self.duel_times(a, b)
        ta, tb = ta / a_hit_scale, tb / b_hit_scale
        sd = math.hypot(ta * cv, tb * cv)
        return 0.5 * (1 + math.erf((tb - ta) / (sd * math.sqrt(2))))

    @staticmethod
    def first_to(p, wins):
        @lru_cache(None)
        def f(x, y):
            if x == 0:
                return 1.0
            if y == 0:
                return 0.0
            return p * f(x - 1, y) + (1 - p) * f(x, y - 1)
        return f(wins, wins)

    def roster_build(self, family, seed, trials=60):
        """An opponent's build: the median-output final layout of family-policy matches that start in its family."""
        builds = self.match_builds("family", trials, seed, force_family=family)
        rows = sorted(((self.rotation(run["faces"], run["layout"])["total"], i) for i, run in enumerate(builds)))
        return {k: list(v) for k, v in builds[rows[len(rows) // 2][1]]["layout"].items()}

    def flaw_cost(self, row, rot):
        """The share of an opponent's realized output its flaw hands a player who plays around it, by the flaw's kind
        (brawl_mode.json roster[].flaw.kind), times ASSUMPTIONS flaw_exploit_share (how often the player does)."""
        f = row["flaw"]
        k = f["kind"]
        if k == "dry_spell":
            # Spends to empty, then flaw sec with nothing: the dry share of a bar's cycle.
            # The bar empties every MOMENTUM.Max / (unthrottled spend - income) seconds; then flaw sec of nothing.
            spend = sum(rot["rates"][sl] / max(1e-9, rot["throttle"]) * self.cost(sl, face, self.resolve(row["build"][sl]))
                        for sl, face in zip(SLOTS, row["faces"]))
            if spend <= rot["income"]:
                share = 0.0
            else:
                cycle = self.p["MOMENTUM.Max"] / (spend - rot["income"])
                share = num(f["sec"]) / (cycle + num(f["sec"])) * rot["skill"] / rot["total"]
        elif k in ("edge_chase", "predictable_route", "early_dash", "fixed_parry", "stays_home"):
            share = num(f["share"])
        else:
            raise KeyError(k)
        return share * self.A["flaw_exploit_share"]

    def opponent_rotation(self, row, reaction_of_target, target=None, distance=None):
        """An opponent's output against a target that reacts at reaction_of_target: its faces and build, its own aim kept
        at (1 - miss_rate), less what its flaw hands a target that plays around it (target None: another opponent, who
        exploits it at half the rate). Hits as the engine counts them (engine_hit)."""
        layout = {k: list(v) for k, v in row["build"].items()}
        rot = dict(self.rotation(tuple(row["faces"]), layout, reaction=reaction_of_target, ideal=distance or row["ideal_cm"],
                                 measured=True))
        lost = self.flaw_cost(row, rot) * (1.0 if target == "player" else 0.5)
        rot["skill"] *= (1 - row["flaw"]["miss_rate"]) * (1 - lost)
        rot["basic"] *= 1 - lost
        rot["ringout"] *= 1 - lost
        rot["total"] = rot["skill"] + rot["basic"]
        return rot

    def roster_samples(self, row):
        """ASSUMPTIONS roster_samples final builds of matches that start in row's family (its seed): one build says how that
        build does, not how the opponent does (the spread between two builds of one family is about 15 points of a ball)."""
        cache = self.__dict__.setdefault("_roster_builds", {})
        key = (row["family"], row["seed"])
        if key not in cache:
            runs = self.match_builds("family", self.A["roster_samples"], row["seed"], force_family=row["family"])
            cache[key] = [{k: list(v) for k, v in run["layout"].items()} for run in runs]
        return cache[key]

    def roster_table(self):
        """Each roster opponent's ball and set odds against the reference player and against each other, the mean over
        paired sample builds of both sides."""
        roster = self.b["roster"]
        player = self.b["reference_player"]
        p_react = (player["reaction_mean_sec"], player["reaction_sd_sec"])
        rows = []
        for row in roster:
            o_react = (row["flaw"]["reaction_mean_sec"], row["flaw"]["reaction_sd_sec"])
            # The ball is played at the distance the opponent keeps, for both sides.
            pairs = [(self.rotation(player["faces"], mine, reaction=o_react, ideal=row["ideal_cm"], measured=True),
                      self.opponent_rotation({**row, "build": theirs}, p_react, "player"))
                     for mine, theirs in zip(self.roster_samples(player), self.roster_samples(row))]
            p_ball = sum(self.ball_win(me, them) for me, them in pairs) / len(pairs)
            rows.append({"id": row["id"], "name": row["name"], "family": row["family"], "player_ball": p_ball,
                         "player_set": self.first_to(p_ball, self.b["match"]["set_wins"]),
                         "their_dps": sum(them["total"] for _, them in pairs) / len(pairs),
                         "my_dps": sum(me["total"] for me, _ in pairs) / len(pairs)})
        cross = {}
        for a in roster:
            for b in roster:
                if a["id"] >= b["id"]:
                    continue
                # Two opponents meet halfway between the distances they keep.
                at = (a["ideal_cm"] + b["ideal_cm"]) / 2
                ball = [self.ball_win(
                    self.opponent_rotation({**a, "build": x}, (b["flaw"]["reaction_mean_sec"], b["flaw"]["reaction_sd_sec"]), distance=at),
                    self.opponent_rotation({**b, "build": y}, (a["flaw"]["reaction_mean_sec"], a["flaw"]["reaction_sd_sec"]), distance=at))
                    for x, y in zip(self.roster_samples(a), self.roster_samples(b))]
                cross[(a["id"], b["id"])] = sum(self.first_to(p, self.b["match"]["set_wins"]) for p in ball) / len(ball)
        totals = {row["id"]: [] for row in roster}
        for (a, b), p in cross.items():
            totals[a].append(p)
            totals[b].append(1 - p)
        return rows, cross, {k: sum(v) / len(v) for k, v in totals.items() if v}


# ---------------------------------------------------------------- contracts (CheckOfflineContracts.check_brawl)
def check(model):
    """The brawl contracts: errors as text (empty when every one holds)."""
    errors = []
    c = model.b["contracts"]
    for row in model.burst_contract():
        if not row["ok"]:
            errors.append(f"brawl one-key burst: {row['slot'].upper()} {row['face']} reaches {row['share'] * 100:.0f}% of the "
                          f"target (limit {c['one_key_share'] * 100:.0f}%) with {'+'.join(row['cards']) or 'no cards'}"
                          f"{' and body ' + '+'.join(row['body']) if row['body'] else ''}")
    for row in model.two_key_contract():
        if not row["ok"]:
            errors.append(f"brawl two-key burst: {row['first'].upper()} then {row['second'].upper()} reaches "
                          f"{row['share'] * 100:.0f}% (limit {c['two_key_share'] * 100:.0f}%)")
    par = model.parity()
    for slot in SLOTS:
        values = [par[(slot, face)]["dps"] for face in FACES]
        spread = max(values) / min(values) - 1
        if spread > c["delivery_parity"] + 1e-9:
            errors.append(f"brawl delivery parity: {slot.upper()} faces spread {spread * 100:.0f}% (limit {c['delivery_parity'] * 100:.0f}%)")
    caps = model.build_rules["slot_caps"]
    if sum(caps.values()) < c["min_total_slots"] or max(caps.values()) > c["max_slot_cap"]:
        errors.append(f"brawl slot caps {caps} outside the contract (total >= {c['min_total_slots']}, each <= {c['max_slot_cap']})")
    evolved = set(model.evolution)
    if len(evolved) != c["evolutions"] or not evolved <= set(model.cards):
        errors.append(f"brawl evolutions: {len(evolved)} rows, {c['evolutions']} expected, every one an existing card")
    if len(model.b["signature"]) != c["signature_cards"]:
        errors.append(f"brawl signature cards: {len(model.b['signature'])}, {c['signature_cards']} expected")
    for row in evolution_budget(model):
        if not row["ok"]:
            errors.append(f"brawl evolution {row['name']}: change {row.get('ratio') or 0:.2f} of its budget "
                          f"(contract {c['evolution_ratio_min']}..{c['evolution_ratio_max']})")
    for row in signature_budget(model):
        if not row["ok"]:
            errors.append(f"brawl signature {row['name']}: net {row['net_cards']:.2f} ordinary cards "
                          f"(contract {c['signature_net_min']}..{c['signature_net_max']})")
    if model.b["roster"]:
        rows, _, totals = model.roster_table()
        for row in rows:
            if not c["player_ball_min"] - 1e-9 <= row["player_ball"] <= c["player_ball_max"] + 1e-9:
                errors.append(f"brawl roster {row['name']}: the reference player takes {row['player_ball'] * 100:.0f}% of balls "
                              f"(contract {c['player_ball_min'] * 100:.0f}..{c['player_ball_max'] * 100:.0f}%)")
        for key, value in totals.items():
            if not c["opponent_total_min"] - 1e-9 <= value <= c["opponent_total_max"] + 1e-9:
                errors.append(f"brawl roster {key}: {value * 100:.0f}% of its sets against the others "
                              f"(contract {c['opponent_total_min'] * 100:.0f}..{c['opponent_total_max'] * 100:.0f}%)")
        for row in model.b["roster"] + [model.b["reference_player"]]:
            layout = {k: [] for k in ("q", "w", "e", "body")}
            for place in ("q", "w", "e", "body"):
                for card in row["build"][place]:
                    if place not in model.placeable(layout, card, tuple(row.get("faces", FACES[:1] * 3))):
                        errors.append(f"brawl roster {row.get('name', 'reference player')}: {card} does not fit {place}")
                    layout[place].append(card)
    ordinary = set(model.ordinary_pool())
    familied = set(model.family_of) - set(model.b["banned_cards"])
    if ordinary != familied:
        errors.append(f"brawl families: {len(ordinary - familied)} ordinary cards without a family, "
                      f"{len(familied - ordinary)} family entries outside the ordinary pool")
    return errors


# ---------------------------------------------------------------- report
def report(model, as_json=False, trials=400):
    data = {"target_ehp": model.target_ehp(), "body": model.body()}
    data["row_scales_solved"] = model.solve_row_scales()
    data["hit"] = {f"{s}_{f}": v for (s, f), v in model.hit_table().items()}
    data["parity"] = {f"{s}_{f}": v for (s, f), v in model.parity().items()}
    data["burst"] = model.burst_contract()
    data["burst_runtime_rules"] = model.burst_contract({**model.rules, "release_growth_cap": 3.0, "followup_same_target_share": 1.0})
    data["two_key"] = model.two_key_contract()
    blank = model.rotation()
    data["blank_rotation"] = {k: v for k, v in blank.items() if k != "stats"}
    data["blank_ball_sec"] = blank["ehp"] / blank["total"]
    rounds_random, builds_random = model.round_table("random", trials, 3)
    rounds_greedy, builds_greedy = model.round_table("greedy", max(60, trials // 6), 5)
    rounds_family, builds_family = model.round_table("family", trials, 7)
    data["rounds"] = {"random": rounds_random, "greedy": rounds_greedy, "family": rounds_family}
    n = min(len(builds_random), len(builds_family), len(builds_greedy))
    data["head_to_head"] = {"family_vs_random": model.head_to_head(builds_family[:n], builds_random[:n]),
                            "greedy_vs_random": model.head_to_head(builds_greedy[:n], builds_random[:n]),
                            "greedy_vs_family": model.head_to_head(builds_greedy[:n], builds_family[:n])}
    data["offers"] = offer_stats(model, builds_random, builds_family)
    data["caps"] = cap_pressure(model)
    rows, cross, totals = model.roster_table() if model.b["roster"] else ([], {}, {})
    data["roster"] = {"player": rows, "cross_set": {f"{a}|{b}": v for (a, b), v in cross.items()}, "total": totals}
    data["evolutions"] = evolution_budget(model)
    data["signature"] = signature_budget(model)
    data["errors"] = check(model)
    if as_json:
        print(json.dumps(data, ensure_ascii=False, indent=1, default=lambda o: sorted(o) if isinstance(o, set) else str(o)))
        return data
    print(markdown(model, data))
    return data


def offer_stats(model, builds_random, builds_family):
    out = {}
    for label, builds in (("random", builds_random), ("family", builds_family)):
        n = len(builds)
        cards = model.ordinary_pool()
        seen = {c: 0 for c in cards}
        evolved = {c: 0 for c in cards}
        for run in builds:
            for c in run["stats"]["seen"]:
                if c in seen:
                    seen[c] += 1
            final = run["layout"]
            for place in final.values():
                for c in set(place):
                    if place.count(c) >= 2 and c in evolved:
                        evolved[c] += 1
        fam_cards = [c for run in builds for c in [None]]
        out[label] = {
            "see_named_card": sum(seen.values()) / len(seen) / n,
            "evolve_named_card": sum(evolved.values()) / len(evolved) / n,
            "evolutions_per_match": sum(run["stats"]["evolved"] for run in builds) / n,
            "full_offers_per_match": sum(run["stats"]["full_events"] for run in builds) / n,
            "dropped_per_match": sum(run["stats"]["dropped"] for run in builds) / n,
        }
        # For the family policy, a named card of the player's own family.
        if label == "family":
            own_seen = own_ev = own_n = 0
            for run in builds:
                fam = run["family"]
                if not fam:
                    continue
                for c in model.b["families"][fam]:
                    own_n += 1
                    own_seen += c in run["stats"]["seen"]
                    own_ev += any(place.count(c) >= 2 for place in run["layout"].values())
            out[label]["see_own_family_card"] = own_seen / max(1, own_n)
            out[label]["evolve_own_family_card"] = own_ev / max(1, own_n)
    return out


def cap_pressure(model, trials=300):
    """For candidate slot caps: how often a family-minded player meets a full slot (an offer nothing fits, or a card that
    pushes one out), and the largest one-skill stack."""
    out = []
    for caps in model.b["build"]["cap_candidates"]:
        caps = dict(zip(("q", "w", "e", "body"), caps))
        builds = model.match_builds("family", trials, 13, caps=caps)
        drop = sum(1 for run in builds if run["stats"]["dropped"] > 0) / trials
        full = sum(run["stats"]["full_events"] for run in builds) / trials
        stack = max(len(v) for run in builds for k, v in run["layout"].items())
        out.append({"caps": caps, "total": sum(caps.values()), "players_dropping": drop, "full_offers": full, "largest_stack": stack})
    return out


def evolution_budget(model):
    """Each evolution's qualitative change priced by the value ledger against one copy's value. The plan's rule (the
    second copy at 100%) sets the budget: the change is worth one more copy, CONTRACT evolution_ratio_min..max."""
    out = []
    c = model.b["contracts"]
    for row in model.b["evolutions"]:
        if not row.get("effects"):
            out.append({"card": row["card"], "name": model.name(row["card"]), "ok": False})
            continue
        v = model.evolution_value(row["card"])
        ratio = v["change"] / v["budget"] if v["budget"] else None
        out.append({"card": row["card"], "name": model.name(row["card"]), "evolved": row.get("name"), "text": row.get("change"),
                    "one_copy": v["one_copy"], "evolved_value": v["evolved"], "change_value": v["change"], "budget": v["budget"],
                    "ratio": ratio,
                    "ok": ratio is not None and c["evolution_ratio_min"] - 1e-9 <= ratio <= c["evolution_ratio_max"] + 1e-9})
    return out


def signature_budget(model, layouts=None):
    """Each signature card's duel-power gain, net of its backlash, in ordinary cards (the plan's budget: two)."""
    layouts = layouts or model.signature_layouts()
    unit = model.ordinary_unit(layouts)
    c = model.b["contracts"]
    out = []
    for row in model.b["signature"]:
        v = model.signature_value(row, layouts)
        net = v["net"] / unit
        out.append({"id": row["id"], "name": row["name"], "fit_share": v["fit_share"], "gain_cards": v["gain"] / unit,
                    "backlash_cards": (v["gain"] - v["net"]) / unit, "net_cards": net, "unit": unit,
                    "ok": c["signature_net_min"] - 1e-9 <= net <= c["signature_net_max"] + 1e-9})
    return out


def pct(x):
    return f"{x * 100:.0f}%"


def markdown(model, d):
    out = ["# 淫人王 offline model (plan v2)\n"]
    s = d["body"]
    out.append(f"Body: level {model.level}, spread {model.spread()}, max HP {s['max_hp']:.0f}, resist {s['resist']:.0f}, "
               f"raw damage to kill {d['target_ehp']:.0f}. Blank rotation: skills {d['blank_rotation']['skill']:.0f}/s, "
               f"basics {d['blank_rotation']['basic']:.0f}/s, momentum throttle {d['blank_rotation']['throttle']:.2f}, "
               f"answered {pct(d['blank_rotation']['answered'])}; a blank ball lasts {d['blank_ball_sec']:.1f} s.\n")
    out.append("## Hit model (share of casts that get past geometry)\n")
    out.append("| face | Q | W | E |\n|---|---:|---:|---:|")
    for face in FACES:
        out.append(f"| {face} | " + " | ".join(pct(d['hit'][f'{s_}_{face}']) for s_ in SLOTS) + " |")
    out.append("\n## Delivery parity (blank realized dps, stored face scales)\n")
    out.append("| face | Q damage, cadence / dps | W | E |\n|---|---:|---:|---:|")
    for face in FACES:
        out.append(f"| {face} | " + " | ".join(f"x{d['parity'][f'{s_}_{face}']['scale']:.2f} cd x{d['parity'][f'{s_}_{face}']['cadence']:.2f} / {d['parity'][f'{s_}_{face}']['dps']:.1f}"
                                            for s_ in SLOTS) + " |")
    for key, title in (("burst_runtime_rules", "runtime rules (growth cap x3, follow-ups at 100%)"), ("burst", "brawl rules")):
        out.append(f"\n## One-key burst, {title}: worst legal build of each key, share of the target\n")
        out.append("| key | share | damage | cards | body |\n|---|---:|---:|---|---|")
        for r in d[key]:
            out.append(f"| {r['slot'].upper()} {r['face']} | {pct(r['share'])} | {r['damage']:.0f} | "
                       f"{' + '.join(model.name(c) for c in r['cards']) or '-'} | {' + '.join(model.name(c) for c in r['body']) or '-'} |")
    out.append("\n## Two keys within the window\n")
    for r in d["two_key"]:
        out.append(f"- {r['first'].upper()} {r['first_face']} then {r['second'].upper()} {r['second_face']}: {pct(r['share'])} "
                   f"({' + '.join(model.name(c) for c in r['first_cards'])} | {' + '.join(model.name(c) for c in r['second_cards'])})")
    for policy, rows in d["rounds"].items():
        out.append(f"\n## Rounds ({policy} picks)\n")
        out.append("| round | cards | damage output x (p10..p90) | ehp x | to take a blank | mirror ball | duel power vs blank (p10..p90) "
                   "| ring-out /s | control share | defense /s |\n|---:|---:|---|---:|---:|---:|---|---:|---:|---:|")
        for r in rows:
            out.append(f"| {r['round']} | {r['cards']} | {r['output_mean']:.2f} ({r['output_p10']:.2f}..{r['output_p90']:.2f}) | "
                       f"{r['ehp_mean']:.2f} | {r['vs_blank_sec']:.1f} s | {r['ball_sec']:.1f} s | {r['power_mean']:.2f} "
                       f"({r['power_p10']:.2f}..{r['power_p90']:.2f}) | {r['ringout']:.1f} | {pct(r['control'])} | {r['defense']:.1f} |")
    out.append("\n## Head to head at round 6\n")
    for key, v in d["head_to_head"].items():
        out.append(f"- {key}: ball {pct(v['ball'])}, set {pct(v['set'])}")
    out.append("\n## Offers\n")
    for label, o in d["offers"].items():
        out.append(f"- {label}: " + ", ".join(f"{k} {v:.2f}" for k, v in o.items()))
    out.append("\n## Slot cap candidates (family policy)\n")
    out.append("| caps Q/W/E/body | total | players who drop a card | offers nothing fits | largest stack |\n|---|---:|---:|---:|---:|")
    for r in d["caps"]:
        c = r["caps"]
        out.append(f"| {c['q']}/{c['w']}/{c['e']}/{c['body']} | {r['total']} | {pct(r['players_dropping'])} | {r['full_offers']:.2f} | {r['largest_stack']} |")
    out.append("\n## Roster\n")
    out.append("| opponent | family | player ball | player set |\n|---|---|---:|---:|")
    for r in d["roster"]["player"]:
        out.append(f"| {r['name']} | {r['family']} | {pct(r['player_ball'])} | {pct(r['player_set'])} |")
    out.append("\nOpponent total set odds against the other five: " +
               ", ".join(f"{k} {pct(v)}" for k, v in d["roster"]["total"].items()))
    out.append("\n## Evolutions (raw damage worth of one landed cast; budget = what a second copy at 100% adds)\n")
    out.append("| card | evolved | change | one copy | budget | change | ratio |\n|---|---|---|---:|---:|---:|---:|")
    for r in d["evolutions"]:
        out.append(f"| {r['name']} | {r['evolved']} | {r['text']} | {r['one_copy']:.0f} | {r['budget']:.0f} | "
                   f"{r['change_value']:.0f} | {r['ratio']:.2f} |")
    unit = d["signature"][0]["unit"] if d["signature"] else 0
    out.append(f"\n## Signature cards (duel power in ordinary cards; one ordinary card = {pct(unit)} duel power)\n")
    out.append("| card | fits | gain | backlash | net |\n|---|---:|---:|---:|---:|")
    for r in d["signature"]:
        out.append(f"| {r['name']} | {pct(r['fit_share'])} | {r['gain_cards']:.2f} | {r['backlash_cards']:.2f} | "
                   f"{r['net_cards']:.2f}{'' if r['ok'] else ' OUT'} |")
    out.append("\n## Contracts\n")
    out.append("\n".join(f"- FAIL {e}" for e in d["errors"]) or "- all brawl contracts hold")
    return "\n".join(out)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--json", action="store_true")
    parser.add_argument("--contracts", action="store_true")
    parser.add_argument("--trials", type=int, default=400)
    args = parser.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    model = BrawlModel(*load(args.root))
    if args.contracts:
        errors = check(model)
        for e in errors:
            print("FAIL " + e)
        print("brawl contracts " + ("failed" if errors else "passed"))
        return 1 if errors else 0
    report(model, args.json, args.trials)
    return 0


if __name__ == "__main__":
    sys.exit(main())
