#!/usr/bin/env python3
"""Rulesets beside the classic match (淫人王 plan v2, "旧模式怎么保住").

A ruleset is an overlay on the reviewed classic content: SourceData/Demo/Rulesets/<name>.json names only the classic
parameters whose value differs (same key, same unit) and the ruleset's own rules. Compiling it applies the overlay to the
author document and runs the classic author validation on the result, so the ruleset's content is a second, complete,
read-only catalog projected exactly like the classic one. The classic inputs and outputs are never touched.

Outputs (generated; never edited by hand):
  Content/Lockdown/Data/Demo/ruleset_<name>.json   the ruleset payload: its whole content and its own rules
  Source/Lockdown/Private/Development/LDDemoRulesetContract.h   the payloads' SHA-256, checked by the native loader

The classic lock: Scripts/ClassicRulesetLock.json pins a digest of the classic gameplay tables (parameters, formulas,
policies, character, abilities, stats, cards, recipes, progression) as compiled. Any change that moves it fails the
offline contracts; a deliberate classic change re-pins it with --rebaseline-classic "<reason>".

  python -B Scripts/DemoRulesets.py            write the outputs
  python -B Scripts/DemoRulesets.py --check    compare outputs and the classic lock; write nothing
"""
import argparse
from copy import deepcopy
from datetime import date
from decimal import Decimal
import hashlib
import json
from pathlib import Path
import sys

from CatalogTools import encode
from DemoContent import (AUTHOR_INPUT_PATHS, CONTENT_OUTPUT, CONTENT_SOURCE, DATA, HANDLER_REVISION, IDS_SOURCE,
                         PROJECTION_REVISION, ROOT, SCHEMA_SOURCE, SCHEMA_VERSION, AuthorSchema, ContentError,
                         _sort_definitions, canonical, parse_json, project_author, read_bytes, require, sha256,
                         validate_definitions, validate_integer_tree, validate_native_ids, validate_numbers)

RULESETS = ("brawl",)
SOURCE = Path("SourceData", "Demo", "Rulesets")
CONTRACT = Path("Source", "Lockdown", "Private", "Development", "LDDemoRulesetContract.h")
LOCK = Path("Scripts", "ClassicRulesetLock.json")
FORMAT = "lockdown-ruleset"
FORMAT_REVISION = 1
# The gameplay tables the classic lock covers ("以旧模式编译出的参数表、技能行和牌表做一份基准摘要").
LOCKED_TABLES = ("parameters", "formulas", "policies", "character", "abilities", "stats", "cards", "recipes", "progression")

# Every rule of a ruleset: unit and inclusive bounds (in the unit as authored). Their projection: s -> ms, ratio -> bp,
# cm and count stay integers. A ruleset declares exactly these keys.
RULES = {
    "brawl": {
        "BRAWL.Seats": ("count", 6, 6),
        "BRAWL.Level": ("count", 1, 16),
        "BRAWL.PickFirstSec": ("s", 5, 120),
        "BRAWL.PickSec": ("s", 5, 120),
        "BRAWL.EntrySec": ("s", 0, 10),
        "BRAWL.BallResetSec": ("s", 1, 10),
        "BRAWL.BallFinishSec": ("s", 0, 5),
        "BRAWL.BallCapSec": ("s", 10, 120),
        "BRAWL.RoundSettleSec": ("s", 0, 10),
        "BRAWL.DuelWins": ("count", 1, 5),
        "BRAWL.PlacementWins": ("count", 1, 5),
        "BRAWL.FinalWins": ("count", 1, 7),
        "BRAWL.FinalLeaderHead": ("count", 0, 6),
        "BRAWL.FirstRoundPicks": ("count", 0, 8),
        "BRAWL.RoundPicks": ("count", 0, 8),
        "BRAWL.OfferSize": ("count", 1, 5),
        "BRAWL.LoserOfferSize": ("count", 1, 6),
        "BRAWL.PickRerolls": ("count", 0, 5),
        "BRAWL.LoserExtraRerolls": ("count", 0, 5),
        "BRAWL.FamilyBias": ("ratio", 0, 1),
        "BRAWL.ArenaRadius": ("cm", 300, 2000),
        "BRAWL.EntryRadius": ("cm", 100, 1900),
        "BRAWL.RailDropSec": ("s", 5, 60),
        "BRAWL.ShrinkSec": ("s", 5, 60),
        "BRAWL.ShrunkRadius": ("cm", 0, 700),
    },
}


# 淫人王 plan v2 §战斗: the brawl's combat changes, each behind its own switch (DUEL.<Item> 0 or 1) with its values. A ruleset
# declares exactly these keys in its "combat" object; switch, count and cm/s project as integers, the rest as rules do.
# Move speed is the one change made as a classic parameter override (UNIT.MoveSpeedCmPerSec); its switch is that entry.
COMBAT = {
    "brawl": {
        "DUEL.Projectile": ("switch", 0, 1),
        "DUEL.ProjectileSpeed": ("cm/s", 500, 8000),
        "DUEL.GroundDelay": ("switch", 0, 1),
        "DUEL.GroundDelaySec": ("s", 0.1, 2),
        "DUEL.Lock": ("switch", 0, 1),
        "DUEL.LockWindupSec": ("s", 0.05, 1),
        "DUEL.LockSlack": ("cm", 0, 300),
        "DUEL.LockDamage": ("ratio", 0.1, 1),
        "DUEL.BasicReach": ("switch", 0, 1),
        "DUEL.BasicSlack": ("cm", 0, 200),
        "DUEL.DashGuard": ("switch", 0, 1),
        "DUEL.DashGuardSec": ("s", 0, 0.5),
        "DUEL.Parry": ("switch", 0, 1),
        "DUEL.ParryWindowSec": ("s", 0.1, 2),
        "DUEL.ParryCooldownSec": ("s", 1, 60),
        "DUEL.ParryWhiffSec": ("s", 0, 2),
        "DUEL.ParrySlow": ("ratio", 0, 0.9),
        "DUEL.ParrySlowSec": ("s", 0, 3),
        "DUEL.Whiff": ("switch", 0, 1),
        "DUEL.WhiffQWSec": ("s", 0, 2),
        "DUEL.WhiffESec": ("s", 0, 2),
        "DUEL.WhiffMoveScale": ("ratio", 0.1, 1),
        "DUEL.Feint": ("switch", 0, 1),
        "DUEL.FeintRecastSec": ("s", 0, 10),
        "DUEL.FeintMomentum": ("count", 0, 100),
        "DUEL.Stagger": ("switch", 0, 1),
        "DUEL.StaggerSec": ("s", 0.01, 1),
        "DUEL.StaggerSlow": ("ratio", 0, 0.9),
        "DUEL.StaggerSlowSec": ("s", 0, 3),
        "DUEL.StaggerGapSec": ("s", 0, 10),
        "DUEL.Push": ("switch", 0, 1),
        "DUEL.AcePush": ("cm", 0, 2000),
        "DUEL.ThirdPush": ("cm", 0, 2000),
        "DUEL.PushFloor": ("ratio", 0, 4),
        "DUEL.PushPerLost": ("ratio", 0, 4),
        "DUEL.PushCardCap": ("ratio", 1, 4),
        "DUEL.Health": ("switch", 0, 1),
        "DUEL.HealthScale": ("ratio", 0.2, 2),
        "DUEL.Brain": ("switch", 0, 1),
    },
}

# 淫人王 build rules (docs/systems/BRAWL_MODEL.md §7): what a release may grow to, what a build may hold and what its cards
# cost, in the "rules" object of a ruleset's "build". Count 0 means no limit. The classic values are FLDBrawlBuild's defaults.
BUILD = {
    "brawl": {
        "BUILD.ReleaseGrowthCap": ("ratio", 1, 3),
        "BUILD.FollowupShare": ("ratio", 0, 1),
        "BUILD.SustainScale": ("ratio", 0.1, 2),
        "BUILD.AmpsPerRelease": ("count", 0, 1),
        "BUILD.AmpsPerSkill": ("count", 0, 4),
        "BUILD.CardDamageScale": ("ratio", 0.1, 2),
        "BUILD.HotHandCritShare": ("ratio", 0, 1),
        "BUILD.CardCostScale": ("ratio", 0, 2),
        "BUILD.AmpCardCostScale": ("ratio", 0, 2),
        "BUILD.SlotCapQ": ("count", 0, 8),
        "BUILD.SlotCapW": ("count", 0, 8),
        "BUILD.SlotCapE": ("count", 0, 8),
        "BUILD.SlotCapBody": ("count", 0, 8),
    },
}
# The build's card lists: the skill amplifiers and the body amplifiers the limits count, and the cards the ruleset never
# deals. Each names classic cards; an amplifier list only cards of its form.
BUILD_CARDS = {"amp_cards": "build", "body_amps": "body", "banned_cards": None}
# "skills": per classic craft row, a scale of its damage row (base and every ratio) and of its cadence (cooldown and
# momentum cost together). They are applied to the ruleset's content, so every reader of the row sees the scaled one.
SKILL_SCALES = ("damage", "cadence")
SKILL_SCALE_BOUNDS = (Decimal("0.2"), Decimal("2"))
# "families" (打法族): the first pick of a match takes one: its three deliveries (Q, W, E) and its core card. Later offers
# draw their first card from its "cards" at BRAWL.FamilyBias. No card belongs to two families.
FAMILY_KEYS = {"id", "name", "core", "skills", "cards"}


def output_path(name):
    return DATA / f"ruleset_{name}.json"


def _project_rule(name, key, row, table=None, section="rules"):
    unit, low, high = (table or RULES)[name][key]
    path = f"{SOURCE}/{name}.json {section}.{key}"
    require(type(row) is dict and set(row) == {"unit", "value"} and row["unit"] == unit, "RulesetRule", path,
            f"a rule is {{unit: {unit}, value}}")
    value = row["value"]
    require(type(value) in (int, float, Decimal) and type(value) is not bool, "RulesetRule", path, "a rule value is a number")
    exact = Decimal(str(value))
    require(Decimal(str(low)) <= exact <= Decimal(str(high)), "RulesetRule", path, f"outside [{low}, {high}]")
    if unit == "s":
        ms = exact * 1000
        require(ms == ms.to_integral_value(), "RulesetRule", path, "seconds resolve to whole milliseconds")
        return {"ms": int(ms), "unit": "ms"}
    if unit == "ratio":
        bp = exact * 10000
        require(bp == bp.to_integral_value(), "RulesetRule", path, "a ratio resolves to whole basis points")
        return {"bp": int(bp), "unit": "ratio"}
    require(exact == exact.to_integral_value(), "RulesetRule", path, "a count or a length is a whole number")
    return int(exact) if unit in ("count", "switch", "cm/s") else {"cm": int(exact), "unit": "cm"}


def _scaled(quantity, scale):
    return {**quantity, "value": (Decimal(str(quantity["value"])) * scale).normalize()}


def _apply_skill_scales(name, skills, author):
    """Scales the named craft rows of the author document in place."""
    source = f"{SOURCE}/{name}.json build.skills"
    require(type(skills) is dict, "RulesetSkill", source, "skills is an object")
    rows = {row["id"]: row for row in author["abilities"]}
    for skill, scales in sorted(skills.items()):
        path = f"{source}.{skill}"
        require(skill in rows and skill.startswith("craft_"), "RulesetSkill", path, "not a classic craft row")
        require(type(scales) is dict and scales and set(scales) <= set(SKILL_SCALES), "RulesetSkill", path,
                "a row scales its damage, its cadence or both")
        exact = {}
        for key, value in scales.items():
            require(type(value) in (int, float, Decimal), "RulesetSkill", path, "a scale is a number")
            exact[key] = Decimal(str(value))
            require(SKILL_SCALE_BOUNDS[0] <= exact[key] <= SKILL_SCALE_BOUNDS[1], "RulesetSkill", path,
                    f"outside [{SKILL_SCALE_BOUNDS[0]}, {SKILL_SCALE_BOUNDS[1]}]")
        row = rows[skill]
        if "cadence" in exact:
            for field in ("momentum_cost", "cooldown"):
                row[field] = _scaled(row[field], exact["cadence"])
        if "damage" in exact:
            for effect in row["effects"]:
                if effect["op"] == "damage":
                    for field in [key for key, value in effect.items() if type(value) is dict]:
                        effect[field] = _scaled(effect[field], exact["damage"])


def _apply_card_scales(name, build, author):
    """The build rules that are plain numbers of a card, applied to the author document in place: every build card's damage
    rows (BUILD.CardDamageScale; the stat term CARDS.SkillScale* a card also adds stays whole, as in the offline model) and
    the momentum and cooldown of its craft_cost row (BUILD.CardCostScale, an amplifier's BUILD.AmpCardCostScale; never its
    windup). A cost scaled to nothing leaves the row, and an emptied row leaves the card. The server's charge, the owner's
    price and the opponents' plan then read one number."""
    rules = {key: Decimal(str(row["value"])) for key, row in build["rules"].items()}
    amps = set(build["amp_cards"])
    for card in author["cards"]:
        if card["form"] != "build":
            continue
        cost = rules["BUILD.AmpCardCostScale" if card["id"] in amps else "BUILD.CardCostScale"]
        kept = []
        for effect in card["effects"]:
            if effect["op"] == "damage":
                for field in [key for key, value in effect.items() if type(value) is dict]:
                    effect[field] = _scaled(effect[field], rules["BUILD.CardDamageScale"])
            elif effect["op"] == "craft_cost":
                for field in ("momentum", "cooldown"):
                    if field in effect:
                        effect[field] = _scaled(effect[field], cost)
                        if effect[field]["value"] == 0:
                            del effect[field]
                if set(effect) == {"op"}:
                    continue
            kept.append(effect)
        card["effects"] = kept


def _project_build(name, build, author):
    source = f"{SOURCE}/{name}.json"
    shape = {"rules", "skills", *BUILD_CARDS}
    require(type(build) is dict and set(build) == shape, "RulesetBuild", source, "build declares " + ", ".join(sorted(shape)))
    rules = build["rules"]
    require(type(rules) is dict and set(rules) == set(BUILD[name]), "RulesetBuild", source,
            "a ruleset declares exactly its build rules: "
            + ", ".join(sorted(set(BUILD[name]) ^ set(rules if type(rules) is dict else {}))))
    projected = {"rules": {key: _project_rule(name, key, rules[key], BUILD, "build") for key in sorted(rules)}}
    forms = {card["id"]: card["form"] for card in author["cards"]}
    for key, form in BUILD_CARDS.items():
        cards = build[key]
        path = f"{source} build.{key}"
        require(type(cards) is list and all(type(card) is str for card in cards) and len(set(cards)) == len(cards),
                "RulesetBuildCards", path, "a list of distinct card ids")
        for card in cards:
            require(card in forms and form in (None, forms.get(card)), "RulesetBuildCards", f"{path}.{card}",
                    f"not a classic {form + ' ' if form else ''}card")
        projected[key] = sorted(cards)
    return projected


def _project_families(name, families, build, author):
    source = f"{SOURCE}/{name}.json families"
    require(type(families) is list and len(families) >= 3, "RulesetFamilies", source, "a list of at least three families")
    cards = {card["id"] for card in author["cards"]}
    rows = {row["id"] for row in author["abilities"]}
    seen, owned = set(), set()
    for family in families:
        require(type(family) is dict and set(family) == FAMILY_KEYS and type(family["id"]) is str and family["id"] not in seen
                and type(family["name"]) is str and family["name"].strip(), "RulesetFamilies", source,
                "a family declares id, name, core, skills and cards, each id once")
        path = f"{source}.{family['id']}"
        seen.add(family["id"])
        skills, members = family["skills"], family["cards"]
        require(type(skills) is list and len(skills) == 3 and all(
            type(row) is str and row in rows and row.startswith(f"craft_{slot}_") for slot, row in zip("qwe", skills)),
            "RulesetFamilies", path, "skills are its Q, W and E craft rows")
        require(type(members) is list and len(set(members)) == len(members) and set(members) <= cards and not set(members) & owned,
                "RulesetFamilies", path, "cards are classic cards of this family alone")
        owned |= set(members)
        require(family["core"] in members and family["core"] not in build["banned_cards"], "RulesetFamilies", path,
                "the core is one of its cards and is dealt")
    return deepcopy(families)


def _compile_author_document(root, author, inputs):
    """compile_author (DemoContent.py) over an in-memory author document: the same schema, ids and validation."""
    require(type(author) is dict and type(author.get("identity")) is dict
            and type(author["identity"].get("approval")) is dict
            and author["identity"]["approval"].get("status") == "approved",
            "ApprovalRequired", CONTENT_SOURCE, "production content requires an explicit reviewed decision")
    schema = AuthorSchema(parse_json(inputs[SCHEMA_SOURCE], SCHEMA_SOURCE))
    schema.validate(author)
    ids = parse_json(inputs[IDS_SOURCE], IDS_SOURCE)
    validate_native_ids(root, ids)
    fields = {}
    data = project_author(schema, author, fields)
    require(data["identity"]["schema_version"] == SCHEMA_VERSION
            and data["identity"]["handler_revision"] == HANDLER_REVISION
            and data["identity"]["projection_revision"] == PROJECTION_REVISION,
            "ContractRevision", CONTENT_SOURCE, "compiler and author revisions differ")
    validate_definitions(data, ids)
    validate_numbers(data)
    _sort_definitions(data, fields)
    validate_integer_tree(data, "compiled ruleset content")
    return canonical(data)


def compile_ruleset(name, root=ROOT):
    """The ruleset's payload bytes (canonical) and its parsed document."""
    root = Path(root)
    require(name in RULESETS, "UnknownRuleset", name, "not a declared ruleset")
    inputs = {relative: read_bytes(root, relative) for relative in AUTHOR_INPUT_PATHS}
    source = SOURCE / f"{name}.json"
    overlay = parse_json(read_bytes(root, source), source)
    require(type(overlay) is dict and set(overlay) == {"ruleset", "decision", "parameters", "rules", "combat", "build",
                                                         "families"}
            and overlay["ruleset"] == name, "RulesetShape", source,
            "a ruleset declares ruleset, decision, parameters, rules, combat, build and families")
    require(type(overlay["decision"]) is str and overlay["decision"].strip(), "RulesetShape", source,
            "a ruleset names its approved decision")
    author = parse_json(inputs[CONTENT_SOURCE], CONTENT_SOURCE)
    classic_parameters = author.get("parameters")
    require(type(overlay["parameters"]) is dict, "RulesetShape", source, "parameters is an object")
    derived = deepcopy(author)
    for key, row in sorted(overlay["parameters"].items()):
        require(key in classic_parameters, "RulesetParameter", f"{source} parameters.{key}",
                "an overlay only changes a declared classic parameter")
        require(type(row) is dict and row.get("unit") == classic_parameters[key].get("unit"), "RulesetParameter",
                f"{source} parameters.{key}", "an overlay keeps the classic parameter's unit")
        require(row != classic_parameters[key], "RulesetParameter", f"{source} parameters.{key}",
                "an overlay entry that equals the classic value is noise")
        derived["parameters"][key] = deepcopy(row)
    build = _project_build(name, overlay["build"], author)
    families = _project_families(name, overlay["families"], build, author)
    _apply_skill_scales(name, overlay["build"]["skills"], derived)
    _apply_card_scales(name, overlay["build"], derived)
    content = _compile_author_document(root, derived, inputs)
    rules = overlay["rules"]
    require(type(rules) is dict and set(rules) == set(RULES[name]), "RulesetRules", source,
            "a ruleset declares exactly its rules: " + ", ".join(sorted(set(RULES[name]) ^ set(rules if type(rules) is dict else {}))))
    projected = {key: _project_rule(name, key, rules[key]) for key in sorted(rules)}
    combat = overlay["combat"]
    require(type(combat) is dict and set(combat) == set(COMBAT[name]), "RulesetCombat", source,
            "a ruleset declares exactly its combat keys: " + ", ".join(sorted(set(COMBAT[name]) ^ set(combat if type(combat) is dict else {}))))
    fight = {key: _project_rule(name, key, combat[key], COMBAT, "combat") for key in sorted(combat)}
    if name == "brawl":
        require(projected["BRAWL.EntryRadius"]["cm"] < projected["BRAWL.ArenaRadius"]["cm"], "RulesetRule", source,
                "the entry points stand inside the arena")
        require(projected["BRAWL.ShrunkRadius"]["cm"] < projected["BRAWL.ArenaRadius"]["cm"]
                and projected["BRAWL.RailDropSec"]["ms"] + projected["BRAWL.ShrinkSec"]["ms"] < projected["BRAWL.BallCapSec"]["ms"],
                "RulesetRule", source, "the ring shrinks, and ends its shrink before the technical cap")
        require(projected["BRAWL.BallFinishSec"]["ms"] + 1000 <= projected["BRAWL.BallResetSec"]["ms"], "RulesetRule", source,
                "the finish leaves at least a second of the reset to stand up again")
    document = canonical({
        "format": FORMAT,
        "format_revision": FORMAT_REVISION,
        "ruleset": name,
        "classic_payload_sha256": sha256(read_bytes(root, CONTENT_OUTPUT)),
        "overridden": sorted(overlay["parameters"]),
        "content": content,
        "rules": projected,
        "combat": fight,
        "build": build,
        "families": families,
    })
    return encode(document), document


def contract_bytes(digests):
    lines = ["#pragma once", "// Generated by Scripts/DemoRulesets.py; do not edit.",
             f"#define LD_DEMO_RULESET_FORMAT_REVISION {FORMAT_REVISION}"]
    for name in RULESETS:
        lines.append(f'#define LD_DEMO_RULESET_{name.upper()}_SHA256 TEXT("{digests[name]}")')
    return ("\n".join(lines) + "\n").encode("ascii")


def classic_lock_digest(root=ROOT):
    """SHA-256 of the classic gameplay tables as compiled (canonical JSON of LOCKED_TABLES, in that order)."""
    payload = parse_json(read_bytes(Path(root), CONTENT_OUTPUT), CONTENT_OUTPUT)
    locked = {table: payload[table] for table in LOCKED_TABLES}
    raw = json.dumps(locked, ensure_ascii=False, sort_keys=True, separators=(",", ":")).encode("utf-8")
    return hashlib.sha256(raw).hexdigest()


def build_outputs(root=ROOT):
    outputs, digests = {}, {}
    for name in RULESETS:
        raw, _ = compile_ruleset(name, root)
        outputs[output_path(name)] = raw
        digests[name] = sha256(raw)
    outputs[CONTRACT] = contract_bytes(digests)
    return outputs


def check_lock(root=ROOT):
    lock = parse_json(read_bytes(Path(root), LOCK), LOCK)
    actual = classic_lock_digest(root)
    return [] if lock.get("digest") == actual else [
        f"the classic gameplay tables changed (digest {actual}, locked {lock.get('digest')}); the classic match must stay "
        f"exactly as it is. A deliberate, approved classic change re-pins it: python -B Scripts/DemoRulesets.py "
        f"--rebaseline-classic \"<reason>\""]


def check(root=ROOT):
    errors = check_lock(root)
    try:
        outputs = build_outputs(root)
    except (OSError, ValueError) as error:
        return errors + [f"rulesets do not compile: {error}"]
    for relative, raw in outputs.items():
        path = Path(root) / relative
        if not path.is_file() or path.read_bytes() != raw:
            errors.append(f"{relative.as_posix()} is stale; run python -B Scripts/DemoRulesets.py")
    return errors


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--rebaseline-classic", metavar="REASON")
    args = parser.parse_args(argv)
    try:
        if args.rebaseline_classic is not None:
            require(args.rebaseline_classic.strip(), "LockReason", LOCK, "a re-pin names its reason")
            lock = {"digest": classic_lock_digest(args.root), "tables": list(LOCKED_TABLES),
                    "reason": args.rebaseline_classic.strip(), "pinned": date.today().isoformat()}
            (args.root / LOCK).write_bytes(encode(lock))
            print(f"PASS classic lock re-pinned: {lock['digest']}")
            return 0
        if args.check:
            errors = check(args.root)
            for error in errors:
                print("FAIL " + error, file=sys.stderr)
            if errors:
                return 2
            print("PASS rulesets check")
            return 0
        for relative, raw in build_outputs(args.root).items():
            path = args.root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            if not path.is_file() or path.read_bytes() != raw:
                path.write_bytes(raw)
                print(f"wrote {relative.as_posix()}")
        print("PASS rulesets generation")
        return 0
    except (OSError, ValueError, ContentError) as error:
        print(f"FAIL rulesets: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
