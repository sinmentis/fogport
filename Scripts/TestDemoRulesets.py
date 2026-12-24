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
        self.overlay(lambda d: d.update({"parameters": {"STAT.MaxHP.Base": {"unit": "hp", "value": 688}}}))
        _, document = DemoRulesets.compile_ruleset("brawl", self.root)
        classic = json.loads((self.root / CONTENT_OUTPUT).read_text(encoding="utf-8"))
        changed = [key for key in classic["parameters"] if classic["parameters"][key] != document["content"]["parameters"][key]]
        self.assertEqual(changed, ["STAT.MaxHP.Base"])
        for table in DemoRulesets.LOCKED_TABLES:
            if table != "parameters":
                self.assertEqual(document["content"][table], classic[table], table)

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

    def test_the_classic_lock_holds_and_turns_red_on_any_classic_change(self):
        self.assertEqual(DemoRulesets.check_lock(self.root), [])
        payload = self.root / CONTENT_OUTPUT
        document = json.loads(payload.read_text(encoding="utf-8"))
        document["parameters"]["STAT.MaxHP.Min"] = 2
        payload.write_text(json.dumps(document, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        self.assertEqual(len(DemoRulesets.check_lock(self.root)), 1)


if __name__ == "__main__":
    unittest.main()
