"""The ruleset overlay (DemoRulesets.py): a second catalog compiled from the classic one, and the classic lock."""
import json
from pathlib import Path
import shutil
import tempfile
import unittest

import DemoRulesets
from DemoContent import CONTENT_OUTPUT, ContentError

ROOT = Path(__file__).resolve().parents[1]
COPIED = ("SourceData/Demo", "Source/Lockdown/Public/Development/LDDemoContentIds.h", str(CONTENT_OUTPUT.as_posix()),
          "Scripts/ClassicRulesetLock.json")


class RulesetOverlayTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="ld-rulesets-"))
        self.addCleanup(shutil.rmtree, self.root, ignore_errors=True)
        for relative in COPIED:
            source, target = ROOT / relative, self.root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            if source.is_dir():
                shutil.copytree(source, target)
            else:
                shutil.copyfile(source, target)

    def overlay(self, change):
        path = self.root / DemoRulesets.SOURCE / "brawl.json"
        document = json.loads(path.read_text(encoding="utf-8"))
        change(document)
        path.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    def test_an_empty_overlay_compiles_the_classic_content_exactly(self):
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        classic = json.loads((self.root / CONTENT_OUTPUT).read_text(encoding="utf-8"))
        if not document["overridden"]:
            self.assertEqual(document["content"], classic)
        self.assertEqual(document["rules"]["BRAWL.PickSec"], {"ms": 30000, "unit": "ms"})

    def test_an_overridden_parameter_changes_only_itself(self):
        self.overlay(lambda d: (d.update({"parameters": {"STAT.MaxHP.Base": {"unit": "hp", "value": 688}}}),
                                d["build"].update({"skills": {}}),
                                [d["build"]["rules"][key].update({"value": 1}) for key in
                                 ("BUILD.CardDamageScale", "BUILD.CardCostScale", "BUILD.AmpCardCostScale")]))
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        classic = json.loads((self.root / CONTENT_OUTPUT).read_text(encoding="utf-8"))
        changed = [key for key in classic["parameters"] if classic["parameters"][key] != document["content"]["parameters"][key]]
        self.assertEqual(changed, ["STAT.MaxHP.Base"])
        for table in DemoRulesets.LOCKED_TABLES:
            if table != "parameters":
                self.assertEqual(document["content"][table], classic[table], table)

    def cards(self):
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        return {card["id"]: card for card in document["content"]["cards"]}

    def test_the_card_scales_reach_the_compiled_cards(self):
        def scales(d):
            d["build"]["rules"]["BUILD.CardDamageScale"]["value"] = 0.8
            d["build"]["rules"]["BUILD.CardCostScale"]["value"] = 0.5
            d["build"]["rules"]["BUILD.AmpCardCostScale"]["value"] = 0
        self.overlay(scales)
        cards = self.cards()
        row = lambda card, op: next((e for e in cards[card]["effects"] if e["op"] == op), None)
        # 30 + 0.3 AP at 0.8; its cost is a windup, which no scale touches.
        self.assertEqual((row("build_blaze", "damage")["base"]["p2"], row("build_blaze", "damage")["ap_ratio"]["bp"]), (2400, 2400))
        self.assertEqual(row("build_blaze", "craft_cost")["windup"]["ms"], 150)
        self.assertEqual(row("build_heavy", "craft_cost")["momentum"]["p2"], 500)
        self.assertEqual(row("build_frost", "craft_cost")["cooldown"]["ms"], 500)
        # An amplifier whose cost is scaled to nothing has no cost row left; one that also winds up keeps the windup.
        self.assertIsNone(row("card_encore", "craft_cost"))
        self.assertEqual({k for k in row("build_charge", "craft_cost") if k not in ("op", "opcode")}, {"windup"})

    def test_the_finish_fits_inside_the_reset(self):
        self.overlay(lambda d: d["rules"]["BRAWL.BallFinishSec"].update({"value": 3.5}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)

    def test_an_overlay_refuses_an_unknown_parameter_or_a_new_unit(self):
        self.overlay(lambda d: d["parameters"].update({"STAT.NoSuchThing": {"unit": "hp", "value": 1}}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)
        self.setUp()
        self.overlay(lambda d: d["parameters"].update({"STAT.MaxHP.Base": {"unit": "ratio", "value": 0.8}}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)

    def test_an_overlay_value_still_passes_the_classic_validation(self):
        self.overlay(lambda d: d["parameters"].update({"STAT.MaxHP.Base": {"unit": "hp", "value": -5}}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)

    def test_rules_are_exactly_declared_and_bounded(self):
        self.overlay(lambda d: d["rules"].pop("BRAWL.PickSec"))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)
        self.setUp()
        self.overlay(lambda d: d["rules"]["BRAWL.BallCapSec"].update({"value": 500}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)
        # The shrink must end before the technical cap.
        self.setUp()
        self.overlay(lambda d: d["rules"]["BRAWL.BallCapSec"].update({"value": 35}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)

    def test_combat_switches_are_exactly_declared_and_bounded(self):
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        self.assertEqual(set(document["combat"]), set(DemoRulesets.COMBAT["brawl"]))
        self.assertEqual(document["combat"]["DUEL.Parry"], 1)
        self.assertEqual(document["combat"]["DUEL.ProjectileSpeed"], 1400)
        self.assertEqual(document["combat"]["DUEL.ParryWindowSec"], {"ms": 400, "unit": "ms"})
        self.assertEqual(document["combat"]["DUEL.PushPerLost"], {"bp": 15000, "unit": "ratio"})
        self.overlay(lambda d: d["combat"].pop("DUEL.Parry"))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)
        self.setUp()
        self.overlay(lambda d: d["combat"]["DUEL.Parry"].update({"value": 2}))
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)
        self.setUp()
        self.overlay(lambda d: d["combat"]["DUEL.Health"].update({"value": 0}))
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        self.assertEqual(document["combat"]["DUEL.Health"], 0)

    def refused(self, change):
        self.setUp()
        self.overlay(change)
        with self.assertRaises(ContentError):
            DemoRulesets.compile_ruleset("brawl", self.root)

    def test_build_rules_are_exactly_declared_and_name_real_cards(self):
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        build = document["build"]
        self.assertEqual(set(build), {"rules", "amp_cards", "body_amps", "banned_cards"})
        self.assertEqual(set(build["rules"]), set(DemoRulesets.BUILD["brawl"]))
        self.assertEqual(build["rules"]["BUILD.ReleaseGrowthCap"], {"bp": 15000, "unit": "ratio"})
        self.assertEqual(build["rules"]["BUILD.SlotCapQ"], 3)
        self.refused(lambda d: d["build"]["rules"].pop("BUILD.FollowupShare"))
        self.refused(lambda d: d["build"]["rules"]["BUILD.ReleaseGrowthCap"].update({"value": 5}))
        self.refused(lambda d: d["build"]["banned_cards"].append("card_no_such_card"))
        self.refused(lambda d: d["build"]["amp_cards"].append("build_tally"))
        self.refused(lambda d: d["build"]["amp_cards"].append(d["build"]["amp_cards"][0]))

    def test_families_own_their_cards_and_deal_their_core(self):
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        self.assertEqual(len(document["families"]), 8)
        self.assertTrue(all(family["core"] not in document["build"]["banned_cards"] for family in document["families"]))
        self.refused(lambda d: d.pop("families"))
        self.refused(lambda d: d["families"][0].update({"core": "build_heavy"}))
        self.refused(lambda d: d["families"][0]["cards"].append(d["families"][1]["cards"][0]))
        self.refused(lambda d: d["families"][0]["skills"].reverse())
        self.refused(lambda d: d["build"]["banned_cards"].append(d["families"][0]["core"]))

    def test_a_skill_scale_changes_only_its_row(self):
        self.overlay(lambda d: d["build"].update({"skills": {"craft_q_directional": {"damage": 0.7}, "craft_q_ground": {"cadence": 0.77}}}))
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        classic = json.loads((self.root / CONTENT_OUTPUT).read_text(encoding="utf-8"))
        rows = lambda content: {row["id"]: row for row in content["abilities"]}
        before, after = rows(classic), rows(document["content"])
        self.assertEqual(sorted(key for key in before if before[key] != after[key]), ["craft_q_directional", "craft_q_ground"])
        damage = lambda row: next(effect for effect in row["effects"] if effect["op"] == "damage")
        for field, value in damage(before["craft_q_directional"]).items():
            if isinstance(value, dict):
                storage = next(key for key in value if key != "unit")
                self.assertEqual(damage(after["craft_q_directional"])[field][storage] * 10, value[storage] * 7, field)
        self.assertEqual(after["craft_q_directional"]["cooldown"], before["craft_q_directional"]["cooldown"])
        self.assertEqual(damage(after["craft_q_ground"]), damage(before["craft_q_ground"]))
        for field in ("cooldown", "momentum_cost"):
            storage = next(key for key in before["craft_q_ground"][field] if key != "unit")
            self.assertEqual(after["craft_q_ground"][field][storage] * 100, before["craft_q_ground"][field][storage] * 77, field)
        self.refused(lambda d: d["build"]["skills"].update({"craft_q_nowhere": {"damage": 0.7}}))
        self.refused(lambda d: d["build"]["skills"].update({"craft_q_ground": {"damage": 9}}))
        self.refused(lambda d: d["build"]["skills"].update({"craft_q_ground": {"windup": 0.5}}))

    def test_the_classic_lock_holds_and_turns_red_on_any_classic_change(self):
        self.assertEqual(DemoRulesets.check_lock(self.root), [])
        payload = self.root / CONTENT_OUTPUT
        document = json.loads(payload.read_text(encoding="utf-8"))
        document["parameters"]["STAT.MaxHP.Min"] = 2
        payload.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        self.assertEqual(len(DemoRulesets.check_lock(self.root)), 1)


if __name__ == "__main__":
    unittest.main()
