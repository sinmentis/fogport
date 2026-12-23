import json
import unittest
from pathlib import Path

import BrawlModel as brawl
import CheckOfflineContracts as gate

ROOT = Path(__file__).resolve().parents[1]


def model():
    content = json.loads((ROOT / "SourceData/Demo/content.json").read_text(encoding="utf-8-sig"))
    content["parameters"]["progression_max"] = content["progression"]["max_level"]
    return brawl.BrawlModel(content)


class BrawlModelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.model = model()

    def test_the_plan_example_all_in_plus_hot_hand_is_over_the_one_skill_line(self):
        pairs = {(kind, a, b) for kind, a, b, _ in self.model.burst_contract_violations("step1")}
        self.assertIn(("two_cards_one_skill_l8", "build_all_in", "build_hot_hand"), pairs)

    def test_the_contract_is_reported_but_not_enforced_before_step_3(self):
        self.assertFalse(gate.BURST_CONTRACT_ENFORCED)
        content = json.loads((ROOT / gate.CONTENT).read_text(encoding="utf-8-sig"))
        self.assertTrue(gate.check_brawl_burst(content))

    def test_auto_points_spend_the_level_budget_plus_one_point_a_card(self):
        for cards in ((), ("build_all_in",), ("build_all_in", "build_hot_hand", "build_tally")):
            points = self.model.auto_points(8, cards)
            budget = int(self.model.p["GROWTH.OpeningPoints"] + self.model.p["GROWTH.PointsPerLevel"] * 7)
            self.assertEqual(sum(points.values()), budget + len(cards))

    def test_two_player_lives_match_the_closed_form(self):
        self.assertAlmostEqual(self.model.two_player_lives(1, 1), 0.5)
        self.assertAlmostEqual(self.model.two_player_lives(2, 1), 0.75)

    def test_six_player_lives_without_crown_focus_land_in_the_plan_band(self):
        odds = self.model.lives_simulation(crown_focus=1.0, trials=8000)
        self.assertTrue(0.25 <= max(odds[:2]) <= 0.35, odds)
        self.assertGreaterEqual(min(odds), 0.08)


if __name__ == "__main__":
    unittest.main()
