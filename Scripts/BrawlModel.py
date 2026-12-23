"""Offline model of the brawl mode (淫人王改造方案, step 0): the plan's assumed numbers, computed from content.json.

    python -B Scripts/BrawlModel.py            # the report (Markdown on stdout)
    python -B Scripts/BrawlModel.py --json     # the same numbers as JSON

It extends BalanceModel (the runtime's stat, blank-skill, damage and momentum formulas) with what the brawl plan assumed:
  - the output multiplier a build of N cards gives at each round's level (Monte Carlo over the round offers);
  - the one-on-one time to kill with cards, the kills a 70 s round of six produces, the share of time spent dead;
  - the stacked single hit of the plan's burst table, and the three one-shot contracts (BURST_CONTRACTS);
  - a six-player lives elimination for the deciding round (who wins with 3/3/2/2/2/2 lives);
  - the score a round produces.
Every card is valued by its effect rows (CARD_VALUE below). The effect of a card whose value depends on play (a
multiplier's uptime, a sweet spot's hit share) is an explicit ASSUMED_* constant, so a disputed number has one place to
change. Cards whose rows only control, move or protect add no output here: the multiplier is an output multiplier only.
"""

import argparse
import json
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from BalanceModel import HIT, BASIC_UPTIME, STATS, Model, num  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]

# ---- the brawl plan's rules (step 1; BRAWL.* in content.json once they land) ----
ROUNDS = 7
ROUND_LEVELS = (4, 6, 8, 10, 12, 14, 16)
OFFERS_PER_ROUND = 2
# Open skills per round: Q in round 1, W in round 2, E from round 3.
ROUND_SLOTS = ("q", "qw", "qwe", "qwe", "qwe", "qwe", "qwe")
ROUND_SEC = 70.0
PLAYERS = 6
RESPAWN_SEC = 3.0
KILL_POINTS, ASSIST_POINTS, CROWN_KILL_POINTS = 2, 1, 4
FINAL_LIVES = (3, 3, 2, 2, 2, 2)
# Step 3 rules, modelled beside step 1: skill caps (Q 3, W 3, E 4, body 3), one multiplier card a skill, duplicates at 100%.
STEP3_CAPS = {"q": 3, "w": 3, "e": 4, "body": 3}

# ---- assumptions (play-dependent; telemetry replaces them) ----
# Share of a round's time a body spends in a fight (dealing damage at its sustained rate).
ASSUMED_ENGAGEMENT = 0.70
ENGAGEMENT_SENSITIVITY = (0.5, 0.7, 0.9)
# Share of a sweet-spot (手感火热) skill's hits that land in the sweet spot and crit.
ASSUMED_SWEET_SPOT_SHARE = 0.35
# Average other skills cast inside the 连招 window before a cast.
ASSUMED_RECENT_CASTS = 1.2
# Average extra bodies one area/line hit catches in a six-player brawl (一群人一起挨, chain bounce).
ASSUMED_EXTRA_TARGETS = 0.5
# Average flight of a directional hit in cm (让子弹飞).
ASSUMED_FLIGHT_CM = 600.0
# 梭哈: average multiple of a cast that spends the whole bar, net of the momentum it starves the rotation of.
ASSUMED_ALL_IN_SUSTAINED = 1.5
# 亡命之徒: average missing HP share of the caster while fighting.
ASSUMED_MISSING_HP = 0.4
# 蓄力: the longer windup lowers the hit share; the net factor of its x(1 + ratio) damage.
ASSUMED_CHARGE_HIT_KEEP = 0.8
# 先手铺垫 / 揍一下记一笔: share of hits on a target marked by another skill or a basic punch.
ASSUMED_MARKED_SHARE = 0.5
# 蓄势: average stacks when a hit lands (the brawl rarely leaves a body idle).
ASSUMED_IDLE_STACKS = 1.5
# Growth cards (熟能生巧, 越用越顺手, 杀出名堂): average share of their full bonus over a match.
ASSUMED_GROWTH_SHARE = 0.5
# A ranged basic (隔空抽你) keeps basics up this share of the fight instead of BASIC_UPTIME.
ASSUMED_RANGED_BASIC_UPTIME = 0.85
# Six-player lives simulation: weight on the crowned leader as the next victim (the AI's crown focus, plan: x1.5).
CROWN_FOCUS = 1.5

# Multiplier cards that multiply a hit of another skill than their host: 先手铺垫 (a mark another skill cashes), and the
# body's 蓄势 and 揍一下记一笔.
CROSS_MULTIPLIERS = {"card_setup_line", "card_charge_up", "build_tally"}

BURST_CONTRACTS = {
    "two_cards_one_skill_l8": 0.60,
    "two_cards_any_l8": 0.75,
    "over_kill_min_cards": 4,
}


class BrawlModel(Model):
    """BalanceModel plus card builds, rounds and the deciding round."""

    def __init__(self, content):
        super().__init__(content)
        self.cards = {c["id"]: c for c in content["cards"]}
        self.names = {row["id"]: row.get("name_text", row["id"]) for row in content["display"]}
        self.multiplier_ops = {"all_in", "sweet_spot", "recent_cast_amp", "crowd_surge", "projectile_flight_amp", "tab",
                               "low_hp_amp", "charge", "setup_mark", "idle_charge", "tally_double"}

    def growth(self, level):
        return 1 + self.p["SKILL.GrowthPerLevel"] * (level - 1)

    def card_stat(self, card_id):
        return self.cards[card_id]["stat"].replace("stat_", "")

    # ---- auto allocation (the plan: points follow the held cards' stats; even without cards) ----
    def auto_points(self, level, card_ids):
        budget = int(self.p["GROWTH.OpeningPoints"] + self.p["GROWTH.PointsPerLevel"] * (level - 1))
        counts = {stat: 0 for stat in STATS}
        for card in card_ids:
            counts[self.card_stat(card)] += 1
        total = sum(counts.values())
        if total == 0:
            points = {stat: budget // 5 for stat in STATS}
            for stat in STATS[: budget - 5 * (budget // 5)]:
                points[stat] += 1
        else:
            exact = {stat: budget * counts[stat] / total for stat in STATS}
            points = {stat: int(exact[stat]) for stat in STATS}
            rest = budget - sum(points.values())
            for stat in sorted(STATS, key=lambda s: exact[s] - points[s], reverse=True)[:rest]:
                points[stat] += 1
        # Each held card brings its own point (APP_SPEC 4.4).
        for card in card_ids:
            points[self.card_stat(card)] += 1
        return points

    # ---- one card's value on a skill cast and on basics ----
    def card_value(self, card_id, s, face):
        """(added raw per cast, cast factor, basic factor, basic added per hit) of one card copy."""
        card = self.cards[card_id]
        g = self.growth(s["level"])
        added, factor, basic_factor, basic_added = 0.0, 1.0, 1.0, 0.0
        has_damage = False
        for e in card["effects"]:
            op = e["op"]
            if op == "damage":
                has_damage = True
                added += (num(e.get("base", 0)) * g + num(e.get("ad_ratio", 0)) * s["ad"] + num(e.get("ap_ratio", 0)) * s["ap"]
                          + num(e.get("max_hp_ratio", 0)) * s["bonus_hp"] + num(e.get("resist_ratio", 0)) * s["resist"])
            elif op == "zone_damage":
                ticks = next((x.get("count", 4) for x in card["effects"] if x["op"] == "zone"), 4)
                added += ticks * 0.5 * (num(e.get("base", 0)) * g + num(e.get("ap_ratio", 0)) * s["ap"] + num(e.get("ad_ratio", 0)) * s["ad"])
            elif op == "auto_recast":
                factor *= 1 + num(e["damage_ratio"])
            elif op == "rapid_fire":
                factor *= 1 + num(e["ratio"]) * (e["count"] - 1)
            elif op == "projectile_fan" and face == "directional":
                factor *= 1 + 0.15 * e["extra"]
            elif op == "chain_bounce":
                factor *= 1 + num(e["ratio"]) * min(e["count"], ASSUMED_EXTRA_TARGETS * e["count"])
            elif op == "crowd_surge":
                factor *= 1 + min(num(e["max_ratio"]), num(e["ratio"]) * ASSUMED_EXTRA_TARGETS)
            elif op == "projectile_flight_amp" and face == "directional":
                factor *= 1 + min(num(e["max_ratio"]), num(e["ratio"]) * ASSUMED_FLIGHT_CM / num(e["distance"]))
            elif op == "sweet_spot":
                factor *= 1 + ASSUMED_SWEET_SPOT_SHARE * (self.p["STAT.CritMultiplier"] - 1)
            elif op == "recent_cast_amp":
                factor *= 1 + num(e["ratio"]) * ASSUMED_RECENT_CASTS
            elif op == "setup_mark":
                factor *= 1 + num(e["ratio"]) * ASSUMED_MARKED_SHARE
            elif op == "tab":
                factor *= 1 + num(e["ratio"]) * ASSUMED_MARKED_SHARE
            elif op == "low_hp_amp":
                factor *= 1 + num(e["ratio"]) * ASSUMED_MISSING_HP * 10
            elif op == "charge":
                factor *= (1 + num(e["ratio"])) * ASSUMED_CHARGE_HIT_KEEP
            elif op == "all_in":
                factor *= ASSUMED_ALL_IN_SUSTAINED
            elif op == "skill_growth":
                factor *= 1 + num(e["ratio"]) * 20 * ASSUMED_GROWTH_SHARE
            elif op == "idle_charge":
                basic_factor *= 1 + num(e["ratio"]) * ASSUMED_IDLE_STACKS
                factor *= 1 + num(e["ratio"]) * ASSUMED_IDLE_STACKS
            elif op == "tally_double":
                factor *= 1.2
            elif op == "basic_projectile":
                basic_factor *= ASSUMED_RANGED_BASIC_UPTIME / BASIC_UPTIME
            elif op == "bleed":
                basic_added += e["ticks"] * (num(e["base"]) * g + num(e["ad_ratio"]) * s["ad"]) / 3
            elif op == "hp_damage":
                basic_added += min(num(e["limit"]) * g, num(e["max_hp_ratio"]) * s["max_hp"])
            elif op == "focus_attack_speed":
                basic_factor *= 1 + num(e["ratio"]) * e["max_stacks"] * ASSUMED_GROWTH_SHARE
            elif op in ("hit_growth", "kill_growth"):
                basic_factor *= 1.05
            elif op == "spellblade_echo":
                basic_added += 0
                added += e["charges"] * num(e["ap_ratio"]) * s["ap"]
            elif op == "combo_cast":
                # 拳里带招: one free cast of this column's skill per CARDS.FistSkillCooldownSec at CARDS.FistSkillShare.
                factor *= 1 + self.p["CARDS.FistSkillShare"] * 4.0 / self.p["CARDS.FistSkillCooldownSec"] / 2
        if card["form"] == "build" and has_damage:
            added += {
                "strength": self.p["CARDS.SkillScaleStrengthAD"] * s["ad"],
                "brains": self.p["CARDS.SkillScaleBrainsAP"] * s["ap"],
                "physique": self.p["CARDS.SkillScalePhysiqueMaxHP"] * s["max_hp"],
                "thick_skin": self.p["CARDS.SkillScaleThickSkinResist"] * s["resist"],
                "agility": self.p["CARDS.SkillScaleAgilityAttackSpeed"] * s["as_bonus"],
            }[self.card_stat(card_id)]
        return added, factor, basic_factor, basic_added

    def is_multiplier(self, card_id):
        return any(e["op"] in self.multiplier_ops for e in self.cards[card_id]["effects"])

    # ---- a build's sustained output ----
    def build_rotation(self, level, layout, rules="step1"):
        """layout: {"q": [ids], "w": [ids], "e": [ids], "body": [ids]}; output (pre-resistance dps) and its parts."""
        held = [card for cards in layout.values() for card in cards]
        s = self.stats(level, self.auto_points(level, held))
        share = 1.0 if rules == "step3" else self.p["CARDS.DuplicateCopyShare"]
        faces = {"q": "targeted", "w": "ground", "e": "directional"}
        casts, spend_extra = [], 0.0
        for slot in "qwe":
            ability = f"craft_{slot}_{faces[slot]}"
            if slot not in layout:
                continue
            blank = self.blank(ability, s)
            added, factor, seen = 0.0, 1.0, {}
            extra_cost = 0.0
            for card in layout[slot]:
                copy = seen.get(card, 0)
                seen[card] = copy + 1
                weight = 1.0 if copy == 0 else share
                a, f, _, _ = self.card_value(card, s, faces[slot])
                added += a * weight
                factor *= 1 + (f - 1) * weight
                for e in self.cards[card]["effects"]:
                    if e["op"] == "craft_cost" and "momentum" in e:
                        extra_cost += num(e["momentum"]) * weight
            rate = 1.0 / self.cooldown(ability, s)
            cost = num(self.abilities[ability]["momentum_cost"]) + extra_cost
            casts.append((rate, cost, (blank + added) * factor, HIT[faces[slot]]))
            spend_extra += rate * extra_cost
        basic_factor, basic_added = 1.0, 0.0
        for card in layout.get("body", []):
            _, f, bf, ba = self.card_value(card, s, "body")
            basic_factor *= bf
            basic_added += ba
        spend = sum(rate * cost for rate, cost, _, _ in casts)
        hits = sum(rate * share_ for rate, _, _, share_ in casts)
        income = self.momentum_income(s, hits, BASIC_UPTIME)
        throttle = min(1.0, income / spend) if spend > 0 else 1.0
        skill = sum(rate * damage * share_ for rate, _, damage, share_ in casts) * throttle
        steps = self.p["COMBO.StepRatios"]
        basic = (self.basic_dps(s) + basic_added * s["attack_speed"] * len(steps) / len(steps)) * BASIC_UPTIME * basic_factor
        return {"skill": skill, "basic": basic, "total": skill + basic, "ehp": self.ehp(s), "throttle": throttle, "stats": s}

    def blank_rotation(self, level, slots):
        return self.build_rotation(level, {slot: [] for slot in slots} | {"body": []})

    # ---- random builds over the round offers ----
    def legal_cards(self):
        return [card_id for card_id, card in self.cards.items()]

    def place(self, layout, card_id, slots, rules):
        if self.cards[card_id]["form"] == "body":
            order = ["body"]
        else:
            order = sorted(slots, key=lambda slot: len(layout[slot]))
        for slot in order:
            if rules == "step3":
                if len(set(layout[slot])) >= STEP3_CAPS[slot] and card_id not in layout[slot]:
                    continue
                if self.is_multiplier(card_id) and any(self.is_multiplier(c) for c in layout[slot] if c != card_id):
                    continue
            layout[slot].append(card_id)
            return True
        return False

    def sample_builds(self, round_index, policy, rules="step1", trials=600, seed=11):
        rng = random.Random(seed + round_index * 97 + (7 if policy == "greedy" else 0))
        pool = self.legal_cards()
        level = ROUND_LEVELS[round_index]
        out = []
        for _ in range(trials):
            layout = {"q": [], "w": [], "e": [], "body": []}
            for r in range(round_index + 1):
                slots = ROUND_SLOTS[r]
                for _ in range(OFFERS_PER_ROUND):
                    shown = rng.sample(pool, 3)
                    if policy == "greedy":
                        def gain(card):
                            trial = {k: list(v) for k, v in layout.items()}
                            if not self.place(trial, card, slots, rules):
                                return -1
                            return self.build_rotation(ROUND_LEVELS[r], {k: v for k, v in trial.items() if k in slots or k == "body"}, rules)["total"]
                        pick = max(shown, key=gain)
                    else:
                        pick = rng.choice(shown)
                    self.place(layout, pick, slots, rules)
            final = {k: v for k, v in layout.items() if k in ROUND_SLOTS[round_index] or k == "body"}
            built = self.build_rotation(level, final, rules)
            blank = self.blank_rotation(level, ROUND_SLOTS[round_index])
            out.append({"multiplier": built["total"] / blank["total"], "ehp_ratio": built["ehp"] / blank["ehp"],
                        "cards": sum(len(v) for v in final.values()), "dps": built["total"], "ehp": built["ehp"]})
        out.sort(key=lambda row: row["multiplier"])
        n = len(out)
        mean = lambda key: sum(row[key] for row in out) / n
        return {"level": level, "cards": round(mean("cards"), 1), "multiplier_mean": mean("multiplier"),
                "multiplier_p10": out[n // 10]["multiplier"], "multiplier_p90": out[9 * n // 10]["multiplier"],
                "ehp_ratio": mean("ehp_ratio"), "dps": mean("dps"), "ehp": mean("ehp")}

    # ---- rounds ----
    def round_table(self, policy="random", rules="step1"):
        rows = []
        for r in range(ROUNDS):
            level = ROUND_LEVELS[r]
            blank = self.blank_rotation(level, ROUND_SLOTS[r])
            build = self.sample_builds(r, policy, rules)
            ttk_blank = blank["ehp"] / blank["total"]
            # A build's own EHP gain (auto points following the cards) lengthens the kill too.
            ttk_cards = build["ehp"] / build["dps"]
            per_round = {}
            for engagement in ENGAGEMENT_SENSITIVITY:
                kps = PLAYERS * build["dps"] * engagement / build["ehp"]
                per_round[engagement] = kps * ROUND_SEC
            kills = per_round[ASSUMED_ENGAGEMENT]
            death_every = ROUND_SEC * PLAYERS / kills
            rows.append({"round": r + 1, "level": level, "raw_to_kill_blank": blank["ehp"], "dps_blank": blank["total"],
                         "ttk_blank": ttk_blank, "cards": build["cards"], "multiplier": build["multiplier_mean"],
                         "multiplier_p10": build["multiplier_p10"], "multiplier_p90": build["multiplier_p90"],
                         "ehp_ratio": build["ehp_ratio"], "ttk_cards": ttk_cards, "kills": per_round,
                         "death_every_sec": death_every, "dead_share": RESPAWN_SEC / (death_every + RESPAWN_SEC),
                         "score": kills * KILL_POINTS + kills * ASSIST_POINTS + (CROWN_KILL_POINTS - KILL_POINTS) * kills / PLAYERS})
        return rows

    # ---- the burst table (plan: 一发能打多疼) ----
    def burst_table(self, level):
        budget = int(self.p["GROWTH.OpeningPoints"] + self.p["GROWTH.PointsPerLevel"] * (level - 1))
        s = self.stats(level, {"brains": budget})
        even = self.stats(level, self.spreads(level)[1]["even"])
        kill = self.ehp(even)
        blank = self.blank("craft_e_directional", s)
        cards = self.cards

        def eff(card, op):
            return next(e for e in cards[card]["effects"] if e["op"] == op)

        all_in = num(eff("build_all_in", "all_in")["max_ratio"])
        crit = self.p["STAT.CritMultiplier"]
        setup = 1 + num(eff("card_setup_line", "setup_mark")["ratio"])
        idle = eff("card_charge_up", "idle_charge")
        idle_full = 1 + idle["max_stacks"] * num(idle["ratio"])
        chain = 1 + num(eff("card_combo_chain", "recent_cast_amp")["ratio"])
        rows = [
            ("blank E", 1.0, 0, 1, "allowed"),
            ("E + 梭哈", all_in, 1, 1, "allowed"),
            ("E + 梭哈 + 手感火热 (sweet-spot crit)", all_in * crit, 2, 1, "step 3: refused, two multiplier cards on one skill"),
            ("梭哈 E, 先手铺垫 on Q hit first", all_in * setup, 2, 2, "allowed"),
            ("+ 蓄势 on the body (full stacks)", all_in * setup * idle_full, 3, 3, "allowed"),
            ("+ 连招 on W (one other cast)", all_in * setup * idle_full * chain, 4, 4, "allowed"),
        ]
        out = []
        for label, factor, n_cards, n_skills, rule in rows:
            hit = blank * factor
            out.append({"stack": label, "hit": hit, "share": hit / kill, "cards": n_cards, "skills": n_skills, "rule": rule})
        return {"level": level, "blank": blank, "kill": kill, "rows": out}

    def burst_contract_violations(self, rules="step1"):
        """The three one-shot contracts at L8, judged on the pairs of multiplier cards the rules let stand together."""
        level = 8
        budget = int(self.p["GROWTH.OpeningPoints"] + self.p["GROWTH.PointsPerLevel"] * (level - 1))
        s = self.stats(level, {"brains": budget})
        kill = self.ehp(self.stats(level, self.spreads(level)[1]["even"]))
        blank = self.blank("craft_e_directional", s)
        # The peak (not sustained) factor of each multiplier card on one hit.
        peak = {}
        for card_id, card in self.cards.items():
            for e in card["effects"]:
                op = e["op"]
                if op == "all_in":
                    peak[card_id] = num(e["max_ratio"])
                elif op == "sweet_spot":
                    peak[card_id] = self.p["STAT.CritMultiplier"]
                elif op in ("setup_mark", "tab"):
                    peak[card_id] = 1 + num(e["ratio"])
                elif op == "idle_charge":
                    peak[card_id] = 1 + e["max_stacks"] * num(e["ratio"])
                elif op == "recent_cast_amp":
                    peak[card_id] = 1 + 2 * num(e["ratio"])
                elif op == "charge":
                    peak[card_id] = 1 + num(e["ratio"])
                elif op == "crowd_surge":
                    peak[card_id] = 1 + num(e["max_ratio"])
                elif op == "projectile_flight_amp":
                    peak[card_id] = 1 + num(e["max_ratio"])
                elif op == "low_hp_amp":
                    peak[card_id] = 1 + num(e["ratio"]) * 9
                elif op == "tally_double":
                    peak[card_id] = 2.0
        ids = sorted(peak)
        violations = []
        for i, a in enumerate(ids):
            for b in ids[i + 1:]:
                share = blank * peak[a] * peak[b] / kill
                # Two host multipliers multiply one hit only when they share its skill, which step 3 refuses; a cross
                # multiplier (a mark another skill cashes, a body stack) multiplies any skill's hit.
                both_host = a not in CROSS_MULTIPLIERS and b not in CROSS_MULTIPLIERS
                if both_host:
                    if rules == "step1" and share > BURST_CONTRACTS["two_cards_one_skill_l8"]:
                        violations.append(("two_cards_one_skill_l8", a, b, share))
                elif share > BURST_CONTRACTS["two_cards_any_l8"]:
                    violations.append(("two_cards_any_l8", a, b, share))
        violations.sort(key=lambda row: -row[3])
        return violations

    # ---- the deciding round (plan: 命数给多少) ----
    def lives_simulation(self, lives=FINAL_LIVES, trials=40000, seed=5, crown_focus=CROWN_FOCUS, two_player_only=False):
        rng = random.Random(seed)
        wins = [0] * len(lives)
        for _ in range(trials):
            left = list(lives)
            while sum(1 for x in left if x > 0) > 1:
                alive = [i for i, x in enumerate(left) if x > 0]
                # Seat 0 wears the crown (the leader of the first six rounds); it is focused.
                weights = [crown_focus if i == 0 else 1.0 for i in alive]
                victim = rng.choices(alive, weights)[0]
                left[victim] -= 1
            wins[next(i for i, x in enumerate(left) if x > 0)] += 1
        return [w / trials for w in wins]

    def two_player_lives(self, a, b):
        """P(the side with a lives wins) when each death falls on either side with equal odds."""
        from functools import lru_cache

        @lru_cache(None)
        def win(x, y):
            if y == 0:
                return 1.0
            if x == 0:
                return 0.0
            return 0.5 * win(x, y - 1) + 0.5 * win(x - 1, y)
        return win(a, b)


def report(model, as_json=False):
    data = {
        "rounds_random": model.round_table("random"),
        "rounds_greedy": model.round_table("greedy"),
        "rounds_step3_greedy": model.round_table("greedy", "step3"),
        "burst_l8": model.burst_table(8),
        "burst_l16": model.burst_table(16),
        "burst_violations_step1": model.burst_contract_violations("step1"),
        "burst_violations_step3": model.burst_contract_violations("step3"),
        "lives": {
            "3/3/2/2/2/2": model.lives_simulation(),
            "3/3/2/2/2/2 no crown focus": model.lives_simulation(crown_focus=1.0),
            "2 all": model.lives_simulation((2,) * 6),
            "4/3/2/2/2/2": model.lives_simulation((4, 3, 2, 2, 2, 2)),
            "two-player 3 v 2": model.two_player_lives(3, 2),
            "two-player 4 v 2": model.two_player_lives(4, 2),
        },
    }
    if as_json:
        print(json.dumps(data, ensure_ascii=False, indent=1, default=str))
        return data
    out = ["# Brawl model (淫人王改造方案 step 0)\n"]
    for key, title in (("rounds_random", "random picks, step 1 rules"), ("rounds_greedy", "output-greedy picks, step 1 rules"),
                       ("rounds_step3_greedy", "output-greedy picks, step 3 caps")):
        out.append(f"## Rounds ({title})\n")
        out.append("| round | level | cards | output x (p10..p90) | ehp x | raw to kill (blank) | 1v1 ttk blank | 1v1 ttk cards | kills/round @50/70/90% | death every | dead share | score/round |")
        out.append("|---:|---:|---:|---|---:|---:|---:|---:|---|---:|---:|---:|")
        for r in data[key]:
            k = r["kills"]
            out.append(f"| {r['round']} | {r['level']} | {r['cards']} | {r['multiplier']:.2f} ({r['multiplier_p10']:.2f}..{r['multiplier_p90']:.2f}) | "
                       f"{r['ehp_ratio']:.2f} | {r['raw_to_kill_blank']:.0f} | {r['ttk_blank']:.1f} s | {r['ttk_cards']:.1f} s | "
                       f"{k[0.5]:.0f} / {k[0.7]:.0f} / {k[0.9]:.0f} | {r['death_every_sec']:.0f} s | {r['dead_share'] * 100:.1f}% | {r['score']:.0f} |")
        out.append("")
    for key in ("burst_l8", "burst_l16"):
        b = data[key]
        out.append(f"## Stacked single hit at L{b['level']} (all-brains directional E {b['blank']:.0f}; even spread takes {b['kill']:.0f})\n")
        out.append("| stack | hit | share of a kill | cards | skills | rule |\n|---|---:|---:|---:|---:|---|")
        for r in b["rows"]:
            out.append(f"| {r['stack']} | {r['hit']:.0f} | {r['share'] * 100:.0f}% | {r['cards']} | {r['skills']} | {r['rule']} |")
        out.append("")
    for key in ("burst_violations_step1", "burst_violations_step3"):
        v = data[key]
        out.append(f"## Burst contract ({key.rsplit('_', 1)[1]} rules): {len(v)} pairs over the line\n")
        for kind, a, b, share in v[:8]:
            out.append(f"- {kind}: {model.names.get(a, a)} + {model.names.get(b, b)} = {share * 100:.0f}%")
        out.append("")
    out.append("## Deciding round lives (P(win) by seat; seat 0 is the crowned leader)\n")
    for label, value in data["lives"].items():
        if isinstance(value, list):
            out.append(f"- {label}: " + ", ".join(f"{x * 100:.1f}%" for x in value))
        else:
            out.append(f"- {label}: {value * 100:.1f}%")
    print("\n".join(out))
    return data


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--json", action="store_true")
    args = parser.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    content = json.loads((args.root / "SourceData/Demo/content.json").read_text(encoding="utf-8-sig"))
    content["parameters"]["progression_max"] = content["progression"]["max_level"]
    report(BrawlModel(content), args.json)
    return 0


if __name__ == "__main__":
    sys.exit(main())
