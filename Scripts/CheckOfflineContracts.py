"""Offline contract gate: seconds-fast static checks run before any engine start.

Economy and rotation ledger, the three acts' and the final's anchors and parameters, unit and heavy-move contracts in
the source, no runtime PrimaryAssetLabel load, two-line card faces, and a guard against silently deleted regression
tests. No engine, no network; under two seconds.
"""

import argparse
import json
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CONTENT = "SourceData/Demo/content.json"
WORLD = "Content/Lockdown/Data/Demo/world.json"
GRAMMAR_SOURCES = {
    "area": "Source/Lockdown/Private/Combat/LDSkillCraft.cpp",
    "heavy": "Source/Lockdown/Private/Character/LDCastLook.cpp",
}
TEST_ROOTS = ("Source/LockdownTests", "Scripts")
# P1-E: runtime code never loads a PrimaryAssetLabel object. In a game process each reload re-registers the label's rules
# (UPrimaryDataAsset::PostLoad -> UPrimaryAssetLabel::UpdateAssetBundleData -> UAssetManager::SetPrimaryAssetRules) and
# logs "Duplicate Rule overrides found for asset PrimaryAssetLabel:...", which fails the telemetry gate. Labels are read
# from the asset registry instead (ULDImpactFxSubsystem::RuntimeLabelLayers). Probes are capture tools, not the game.
RUNTIME_SOURCE = "Source/Lockdown"
RUNTIME_LABEL_EXEMPT = ("Source/Lockdown/Private/Probes/",)
LABEL_LOAD = re.compile(r"\bUPrimaryAssetLabel\s*[*&>]|Engine/PrimaryAssetLabel\.h")

# Upper bound of one full clear of every segment's active camps, from the world.json roster (see camp_pool_xp). A
# regression ceiling about 15% over the approved Phase 4 A8 economy-trim ledger (29,191 XP; Upper 140, Elite 395, Ancient
# 700): raising it needs an explicit, reviewed reason.
CAMP_POOL_CEILING_XP = 33600

# Regression tests removed on purpose: name -> reason. A deletion not listed here fails the gate.
ALLOWED_REMOVED_TESTS = {
    "Lockdown.Rules.SkillCraft.BarrageExclusion": "product decision 2026-12 lifts the 连珠炮 exclusions; "
                                                  "Lockdown.Rules.SkillCraft.BarrageCombos asserts the combinations install and cap",
    "test_a_delivery_change_past_the_bar_reclaims_the_newest_moved_build_card":
        "product decision 2026-12: a cost past the bar folds into cooldown; "
        "test_a_delivery_change_past_the_bar_keeps_every_moved_card asserts the cards stay",
    "test_rapid_fire_never_shares_a_skill_with_a_repeat_or_a_fan":
        "product decision 2026-12 lifts the 连珠炮 exclusions; test_rapid_fire_shares_a_skill_with_a_repeat_or_a_fan replaces it",
}

# P3-D card faces: two lines on the frozen pick/storage frames (166.7 px at 16 px: ten characters a line at 100% text), never
# cut with an ellipsis. The counting rule: the face as the UI renders it (placeholders replaced by their level-1 numbers),
# every character one, punctuation included (FString::Len). The 14 px foot line holds about nine characters at 125% text.
CARD_FACE_MAX_CHARS = 20
CARD_FOOT_MAX_CHARS = 9
CARD_ELLIPSES = ("…", "...")
# The five element build cards moved this tail off the face: a short foot line, the full sentence in the hover detail.
ELEMENT_BODY_TAIL = "装在本体上时，改为普攻第二拳起挂上这个元素。"
ELEMENT_CARDS = ("build_blaze", "build_frost", "build_soak", "build_spark", "build_rot")
CARD_PLACEHOLDER = re.compile(r"\[([a-z_]+)\.([A-Za-z_]+)\]")
# A placeholder whose number cannot be read offline counts as this many characters (four narrow figures, "17.5").
UNRESOLVED_PLACEHOLDER_CHARS = 4

AUTOMATION_TEST = re.compile(r'IMPLEMENT_\w*AUTOMATION_TEST\(\s*\w+\s*,\s*"([^"]+)"')
TRIAL = re.compile(r'\bTrial\(\s*TEXT\("([^"]+)"\)')
PYTHON_TEST = re.compile(r'^\s*def (test_\w+)\(')


def load_json(root, name):
    return json.loads((root / name).read_text(encoding="utf-8-sig"))


def param(parameters, key):
    value = parameters.get(key)
    if isinstance(value, dict):
        value = value.get("value")
    if not isinstance(value, (int, float)):
        raise KeyError(f"content parameter {key} is missing or not a number")
    return value


def camp_pool_xp(content, world):
    """One full clear of the top ActivePerSegment camps in each timed segment, at the segment's last growth stage.

    A high tier not open yet stands in at the richest Mid camp (CAMP.*OpenSegment, segments counted from 1)."""
    p = content["parameters"]
    monsters = {m["id"]: m for m in content["camps"]["monsters"]}
    anchors = {a["id"] for a in world["anchors"] if a.get("kind") == "Camp"}
    opens = {"Upper": param(p, "CAMP.UpperOpenSegment"), "Elite": param(p, "CAMP.EliteOpenSegment"),
             "Ancient": param(p, "CAMP.AncientOpenSegment")}

    def camp_xp(monster):
        return param(monster, "reward_xp") * monster["count_per_camp"]

    mids = [camp_xp(m) for m in monsters.values() if m["tier"] == "Mid"]
    stand_in = max(mids) if mids else 0
    per_segment = param(p, "CAMP.GrowthStagesPerSegment")
    ratio = param(p, "CAMP.GrowthRewardXPRatioPerStage")
    active = int(param(p, "CAMP.ActivePerSegment"))
    total = 0.
    for segment in (1, 2, 3):
        stage = min(segment * per_segment - 1, param(p, "CAMP.GrowthMaxStage"))
        values = []
        for placement in content["camps"]["placements"]:
            if placement["anchor_id"] not in anchors:
                continue
            monster = monsters[placement["monster_id"]]
            locked = monster["tier"] in opens and segment < opens[monster["tier"]]
            values.append(stand_in if locked else camp_xp(monster))
        total += sum(sorted(values, reverse=True)[:active]) * (1. + ratio * stage)
    return int(round(total))


def check_economy(content, world):
    errors = []
    p = content["parameters"]

    def expect(ok, text):
        if not ok:
            errors.append(text)

    expect(param(p, "CAMP.ActivePerSegment") == 32, "CAMP.ActivePerSegment must be 32 (hungry rotation)")
    expect(param(p, "CAMP.ActiveQuadrantLower") >= 2, "CAMP.ActiveQuadrantLower must be at least 2 (no starving quadrant)")
    expect(param(p, "CAMP.EliteOpenSegment") >= 3,
           "CAMP.EliteOpenSegment must be at least 3 (Upper and Elite never open together in F2)")
    thresholds = content["progression"]["xp_thresholds"]
    expect(len(thresholds) >= 16 and thresholds[15] >= 8500, "the L16 cumulative XP threshold must be at least 8500")
    expect(param(p, "AI.XPBonus") <= 0.28, "AI.XPBonus must not exceed 0.28")
    pool = camp_pool_xp(content, world)
    expect(pool <= CAMP_POOL_CEILING_XP,
           f"the three segments' active camp XP pool is {pool}, over the ceiling {CAMP_POOL_CEILING_XP}")
    return errors


# 2026-12-20 all-human numbers review: same-level bounds the cards and slots must keep (see docs/demo/CONTENT_AND_BALANCE.md).
SLOT_PARITY_MAX = 1.3            # Q/W/E blank damage per second and per momentum, best over worst, on each face
CARD_GROWTH_SHARE_MIN = 0.5      # SKILL.GrowthPerLevel at least half of SKILL.BlankDamageGrowthPerLevel
CHASE_MOVE_MAX = 0.6             # chase_steal ratio x max_stacks (the slow is also held at 35% in code)
CHASE_RESIST_MAX = 0.25          # chase_steal resist_ratio x max_stacks
LIFESTEAL_MAX_HP_MAX = 0.03      # lifesteal max_hp_ratio per third punch
MAX_HP_DAMAGE_MAX = 0.06         # any damage / tonnage_crush max_hp_ratio
RAPID_FIRE_EXTRA_MAX = 0.8       # rapid_fire ratio x (max_count - 1)
KILL_MOMENTUM_MAX = 50           # SHOWDOWN.KillMomentum


def _amount(value):
    return value.get("value") if isinstance(value, dict) else value


STAT_STACK_POWER = (0.85, 1.2)


def check_stat_value(content):
    """No single stat may dominate or be dead: all in on one stat stays within STAT_STACK_POWER of an even spread's
    dps x raw-damage-to-kill at L8 and L16 (Scripts/BalanceModel.py, blank kit, no cards)."""
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from BalanceModel import Model
    model, errors = Model(content), []
    low, high = STAT_STACK_POWER
    for level in (8, 16):
        for stat, power in model.stack_power(level).items():
            if not low <= power <= high:
                errors.append(f"balance: all in on {stat} at L{level} is x{power:.2f} of an even spread (allowed {low}..{high})")
    return errors


def check_balance(content):
    errors = []
    p = content["parameters"]

    def expect(ok, text):
        if not ok:
            errors.append(text)

    slots = {}
    for ability in content.get("abilities", []):
        match = re.fullmatch(r"craft_([qwe])_(\w+)", ability["id"])
        damage = next((e for e in ability.get("effects", []) if e["op"] == "damage"), None)
        if not match or not damage:
            continue
        base = _amount(damage["base"]) + 100 * _amount(damage["ap_ratio"])
        slots.setdefault(match.group(2), []).append(
            (base / _amount(ability["cooldown"]), base / _amount(ability["momentum_cost"])))
    for face, rows in slots.items():
        for index, what in ((0, "damage per second"), (1, "damage per momentum")):
            values = [row[index] for row in rows]
            expect(min(values) > 0 and max(values) / min(values) <= SLOT_PARITY_MAX,
                   f"the {face} face's Q/W/E {what} spreads past x{SLOT_PARITY_MAX}")
    if "SKILL.GrowthPerLevel" in p and "SKILL.BlankDamageGrowthPerLevel" in p:
        expect(param(p, "SKILL.GrowthPerLevel") >= CARD_GROWTH_SHARE_MIN * param(p, "SKILL.BlankDamageGrowthPerLevel"),
               "SKILL.GrowthPerLevel must be at least half of SKILL.BlankDamageGrowthPerLevel (card numbers fall behind)")
    if "SHOWDOWN.KillMomentum" in p:
        expect(param(p, "SHOWDOWN.KillMomentum") <= KILL_MOMENTUM_MAX, "SHOWDOWN.KillMomentum must not refill the bar")
    rows = [(card["id"], effect) for card in content.get("cards", []) + content.get("recipes", [])
            for effect in card.get("effects", [])]
    for owner, effect in rows:
        op = effect["op"]
        if op == "chase_steal":
            stacks = effect["max_stacks"]
            expect(_amount(effect["ratio"]) * stacks <= CHASE_MOVE_MAX + 1e-9, f"{owner}: chase_steal move share past {CHASE_MOVE_MAX}")
            expect(_amount(effect["resist_ratio"]) * stacks <= CHASE_RESIST_MAX + 1e-9,
                   f"{owner}: chase_steal resist share past {CHASE_RESIST_MAX}")
        if op == "lifesteal" and "max_hp_ratio" in effect:
            expect(_amount(effect["max_hp_ratio"]) <= LIFESTEAL_MAX_HP_MAX, f"{owner}: lifesteal heals past {LIFESTEAL_MAX_HP_MAX}")
        if op in ("damage", "tonnage_crush") and "max_hp_ratio" in effect:
            expect(_amount(effect["max_hp_ratio"]) <= MAX_HP_DAMAGE_MAX, f"{owner}: {op} max_hp_ratio past {MAX_HP_DAMAGE_MAX}")
        if op == "rapid_fire":
            expect(_amount(effect["ratio"]) * (effect["max_count"] - 1) <= RAPID_FIRE_EXTRA_MAX + 1e-9,
                   f"{owner}: rapid_fire follow-ups past +{RAPID_FIRE_EXTRA_MAX}")
    return errors


def check_objectives(content, world):
    errors = []
    p = content["parameters"]
    ids = {a["id"] for a in world["anchors"]}
    if "capture" not in ids:
        errors.append("world.json has no capture anchor")
    if not any(i.startswith("final_delivery_") for i in ids):
        errors.append("world.json has no final_delivery_* anchor")
    if sum(1 for i in ids if i.startswith("locker_")) < 2:
        errors.append("world.json needs at least two locker_* anchors (F2 cold locker, F3 dock)")
    for key, least in (("OBJECTIVE.ArenaMinOpenSec", 10), ("OBJECTIVE.ArenaFloorDamage", 100), ("OBJECTIVE.EscortSec", 50)):
        if param(p, key) < least:
            errors.append(f"{key} must be at least {least}")
    return errors


def check_grammar(content, sources):
    errors = []
    p = content["parameters"]
    if param(p, "COMBAT.CommitDisplaceCm") < 300:
        errors.append("COMBAT.CommitDisplaceCm (the gameplay heavy-move push) must be at least 300 cm, apart from the 150 cm look")
    if param(p, "SKILL.AceWallStunSec") * 1000. < 600.:
        errors.append("SKILL.AceWallStunSec must be at least 600 ms")
    if "Sqrt" not in sources.get("area", ""):
        errors.append(f"{GRAMMAR_SOURCES['area']}: a radial area bonus must scale the radius by a square root")
    if "CommitDisplaceCm" not in sources.get("heavy", ""):
        errors.append(f"{GRAMMAR_SOURCES['heavy']}: the heavy-move gate must read COMBAT.CommitDisplaceCm, not the look threshold")
    return errors


def runtime_sources(root):
    """Every runtime header and source outside RUNTIME_LABEL_EXEMPT, by repository-relative posix path."""
    out = {}
    for path in sorted((root / RUNTIME_SOURCE).rglob("*")):
        if path.suffix not in (".cpp", ".h") or not path.is_file():
            continue
        rel = path.relative_to(root).as_posix()
        if not rel.startswith(RUNTIME_LABEL_EXEMPT):
            out[rel] = path.read_text(encoding="utf-8-sig", errors="replace")
    return out


def check_runtime_labels(sources):
    return [f"{path}: runtime code must not load a PrimaryAssetLabel (it re-registers the label's rules on every reload); "
            "read its layers with ULDImpactFxSubsystem::RuntimeLabelLayers"
            for path, text in sorted(sources.items()) if LABEL_LOAD.search(text)]


# The content.json key behind a placeholder field whose name differs from it (LDEffectOps' field rows map the keys).
PLACEHOLDER_KEYS = {
    ("auto_recast", "multiplier"): "damage_ratio", ("hit_haste_other", "refund"): "cooldown",
    ("last_stand", "ratio"): "threshold", ("spellblade_echo", "count"): "charges", ("self_buff", "ratio"): "cut",
    ("reshape", "ratio"): "range", ("reshape", "growth"): "area", ("delivery_amp", "multiplier"): "speed_ratio",
    ("fuel_the_fire", "duration"): "settle_duration",
}
# The placeholder fields a card inherits from a CARDS.* share (LDDemoCardText::FaceValues).
PLACEHOLDER_PARAMETERS = {("combo_cast", "ratio"): "CARDS.FistSkillShare", ("hit_growth", "ratio"): "CARDS.GrowthDeathLoss"}


def _figure(number):
    return f"{number:.2f}".rstrip("0").rstrip(".")


def _quantity_text(quantity, field):
    """A level-1 number as the card face writes it: ratios in percent, seconds as seconds, lengths in metres."""
    if not isinstance(quantity, dict) or not isinstance(quantity.get("value"), (int, float)):
        return None
    number = quantity["value"]
    unit = quantity.get("unit")
    if unit == "ratio":
        number *= 100
    elif unit == "cm" and field in ("radius", "distance", "threshold"):
        number /= 100
    return _figure(number)


def card_placeholder_text(op, field, card, parameters):
    """The rendered number of one [op.field] on a card face, or None when it cannot be read offline.

    A basic rot inherits its duration and cuts from COMBAT.Rot* (LDDemoCardText::FaceValues)."""
    effect = next((e for e in card.get("effects", []) if e.get("op") == op), None)
    if effect is None:
        return None
    key = PLACEHOLDER_KEYS.get((op, field), field)
    if key in effect:
        if field == "growth":
            return _figure((effect[key]["value"] - 1) * 100)
        # A count is a bare number in the data.
        return _figure(effect[key]) if isinstance(effect[key], int) else _quantity_text(effect[key], field)
    if (op, field) in PLACEHOLDER_PARAMETERS:
        try:
            return _figure(param(parameters, PLACEHOLDER_PARAMETERS[op, field]) * 100)
        except KeyError:
            return None
    if op == "rot":
        try:
            if field == "duration":
                return _figure(param(parameters, "COMBAT.RotSec"))
            if field == "ratio":
                return _figure(param(parameters, "COMBAT.RotHealCut") * 100)
            if field == "secondary_ratio":
                return _figure(max(param(parameters, "COMBAT.RotShieldCut"), param(parameters, "COMBAT.RotHealCut")) * 100)
        except KeyError:
            return None
    return None


def card_face_chars(text, card, parameters):
    """CARD_FACE_MAX_CHARS' count of a face sentence: the rendered text, one per character."""
    def rendered(match):
        figure = card_placeholder_text(match.group(1), match.group(2), card, parameters)
        return figure if figure is not None else "0" * UNRESOLVED_PLACEHOLDER_CHARS
    return len(CARD_PLACEHOLDER.sub(rendered, text))


def check_card_faces(content):
    """P3-D: every card's face fits two lines and its foot one, without an ellipsis; the element cards' body tail is off the face."""
    errors = []
    display = {row.get("id"): row for row in content.get("display", [])}
    parameters = content.get("parameters", {})
    for card in content.get("cards", []):
        identity = card.get("id")
        row = display.get(identity)
        if row is None:
            errors.append(f"card {identity} has no display row")
            continue
        face = row.get("description_text", "")
        chars = card_face_chars(face, card, parameters)
        if chars > CARD_FACE_MAX_CHARS:
            errors.append(f"card {identity}: the face sentence is {chars} characters, over {CARD_FACE_MAX_CHARS}: {face}")
        foot = row.get("foot_text", "")
        if len(foot) > CARD_FOOT_MAX_CHARS:
            errors.append(f"card {identity}: the foot line is {len(foot)} characters, over {CARD_FOOT_MAX_CHARS}: {foot}")
        for field in ("description_text", "foot_text", "detail_text"):
            if any(mark in row.get(field, "") for mark in CARD_ELLIPSES):
                errors.append(f"card {identity}: {field} must not be cut with an ellipsis")
        if identity in ELEMENT_CARDS and ("装在本体上" in face or ELEMENT_BODY_TAIL in face):
            errors.append(f"card {identity}: the body-install tail belongs on the foot line and the hover detail, not the face")
    return errors


def removed_tests(diff_text):
    """Test names deleted by a unified diff and not added back anywhere in it."""
    removed, added = set(), set()
    for line in diff_text.splitlines():
        if line.startswith(("---", "+++")):
            continue
        if line.startswith("-"):
            target = removed
        elif line.startswith("+"):
            target = added
        else:
            continue
        body = line[1:]
        for pattern in (AUTOMATION_TEST, TRIAL, PYTHON_TEST):
            target.update(pattern.findall(body))
    return removed - added


def check_removed_tests(root, base):
    resolved = subprocess.run(["git", "-C", str(root), "rev-parse", "--verify", "--quiet", base + "^{commit}"],
                              capture_output=True, text=True)
    if resolved.returncode != 0:
        print(f"WARNING: base {base} does not resolve; the deleted-test guard is skipped.")
        return []
    diff = subprocess.run(["git", "-C", str(root), "diff", "--no-color", "--unified=0", base, "--", *TEST_ROOTS],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    if diff.returncode != 0:
        return [f"git diff against {base} failed: {diff.stderr.strip()}"]
    return [f"regression test '{name}' was deleted since {base}; restore it or register the reason in ALLOWED_REMOVED_TESTS"
            for name in sorted(removed_tests(diff.stdout) - set(ALLOWED_REMOVED_TESTS))]


def check_brawl(root):
    """The 淫人王 offline model's contracts (Scripts/BrawlModel.py over SourceData/Brawl/brawl_mode.json): one-key and
    two-key bursts, delivery parity, slot caps, the evolutions' and signature cards' budgets, the roster's odds."""
    if not (root / "SourceData" / "Brawl" / "brawl_mode.json").is_file():
        return []
    import BrawlModel
    content, brawl = BrawlModel.load(root)
    return BrawlModel.check(BrawlModel.BrawlModel(content, brawl)) + check_brawl_ruleset(root, brawl)


# The model's rules beside the ruleset key that carries each to the engine.
BRAWL_RULE_KEYS = {"release_growth_cap": "BUILD.ReleaseGrowthCap", "followup_same_target_share": "BUILD.FollowupShare",
                   "amps_per_release": "BUILD.AmpsPerRelease", "card_damage_scale": "BUILD.CardDamageScale",
                   "sweet_spot_crit_share": "BUILD.HotHandCritShare"}


def check_brawl_ruleset(root, brawl):
    """The numbers the offline model balances are the ones the brawl match plays: every parameter, build rule, amplifier list
    and craft-row scale of brawl_mode.json equals the ruleset overlay's (SourceData/Demo/Rulesets/brawl.json), and the lock-on's
    cut is not charged a second time over its row scales."""
    overlay = load_json(root, "SourceData/Demo/Rulesets/brawl.json")
    build, errors = overlay["build"], []

    def same(name, model, game):
        if model != game:
            errors.append(f"brawl model and ruleset differ: {name} is {model} in brawl_mode.json, {game} in Rulesets/brawl.json")

    for key, row in brawl["parameters"].items():
        same(f"parameter {key}", row, overlay["parameters"].get(key))
    rules = {key: row["value"] for key, row in build["rules"].items()}
    for key, name in BRAWL_RULE_KEYS.items():
        same(name, brawl["rules"][key], rules[name])
    same("BUILD.AmpsPerSkill", brawl["build"]["amp_per_skill"], rules["BUILD.AmpsPerSkill"])
    for key, name in (("card_cost_scale", "BUILD.CardCostScale"), ("amp_card_cost_scale", "BUILD.AmpCardCostScale"),
                      ("sustain_scale", "BUILD.SustainScale")):
        same(name, brawl["build"][key], rules[name])
    for slot, name in (("q", "Q"), ("w", "W"), ("e", "E"), ("body", "Body")):
        same(f"BUILD.SlotCap{name}", brawl["build"]["slot_caps"][slot], rules[f"BUILD.SlotCap{name}"])
    body = set(brawl["build"]["body_amps"])
    same("build.body_amps", sorted(body), sorted(build["body_amps"]))
    same("build.amp_cards", sorted({card for row in brawl["build"]["amp_classes"].values() for card in row} - body), sorted(build["amp_cards"]))
    scales = {}
    for field, table in (("damage", "ability_damage_scale"), ("cadence", "ability_cadence_scale")):
        for row, value in brawl["combat"][table].items():
            scales.setdefault(row, {})[field] = value
    same("build.skills", scales, build["skills"])
    if any(row.endswith("_targeted") and "damage" in scale for row, scale in build["skills"].items()):
        same("DUEL.LockDamage (the lock-on's price is in its row scales)", 1, overlay["combat"]["DUEL.LockDamage"]["value"])
    # The roster the match plays (LDBrawlRoster.cpp) is the one the model balances.
    code = (root / "Source/Lockdown/Private/Framework/LDBrawlRoster.cpp").read_text(encoding="utf-8")
    played = [(name, family, flaw, int(mean) / 1000, int(sd) / 1000, int(prefer)) for name, family, flaw, mean, sd, prefer in re.findall(
        r'\{TEXT\("([^"]+)"\), TEXT\("[^"]+"\), TEXT\("(\w+)"\), TEXT\("[^"]+"\), TEXT\("\w+"\),\s*'
        r'TEXT\("(\w+)"\), \d+, (\d+), (\d+), \d+, (\d+),', code)]
    model = [(row["name"], row["family"], row["flaw"]["kind"], row["flaw"]["reaction_mean_sec"], row["flaw"]["reaction_sd_sec"],
              row["ideal_cm"]) for row in brawl["roster"]]
    same("roster (LDBrawlRoster.cpp)", model, played)
    return errors


def run(root, base, skip_git=False):
    content = load_json(root, CONTENT)
    world = load_json(root, WORLD)
    sources = {key: (root / path).read_text(encoding="utf-8-sig") if (root / path).is_file() else ""
               for key, path in GRAMMAR_SOURCES.items()}
    errors = [f"{path} is missing; the grammar contract cannot be read" for key, path in GRAMMAR_SOURCES.items()
              if not sources[key]]
    errors += check_economy(content, world) + check_objectives(content, world) + check_grammar(content, sources)
    errors += check_card_faces(content) + check_balance(content) + check_stat_value(content)
    errors += check_runtime_labels(runtime_sources(root))
    # 淫人王 plan v2: the ruleset overlays compile against the classic content, and the classic gameplay tables stay locked.
    import DemoRulesets
    errors += DemoRulesets.check(root)
    errors += check_brawl(root)
    if not skip_git:
        errors += check_removed_tests(root, base)
    return errors


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--base", default="origin/main")
    parser.add_argument("--skip-git", action="store_true", help="leave out the deleted-test guard")
    args = parser.parse_args(argv)
    started = time.perf_counter()
    errors = run(args.root, args.base, args.skip_git)
    for error in errors:
        print("FAIL " + error)
    elapsed = time.perf_counter() - started
    if errors:
        print(f"Offline contracts failed ({len(errors)}) in {elapsed:.2f} s.")
        return 1
    print(f"Offline contracts passed in {elapsed:.2f} s.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
