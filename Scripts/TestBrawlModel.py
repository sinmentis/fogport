"""Tests for the 淫人王 offline model (Scripts/BrawlModel.py over SourceData/Brawl/brawl_mode.json)."""
import copy
import json
import unittest

import BalanceModel
import BrawlModel as B


class BrawlModelTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.content, cls.brawl = B.load()
        cls.model = B.BrawlModel(copy.deepcopy(cls.content), copy.deepcopy(cls.brawl))

    def test_overlay_leaves_the_classic_parameters_alone(self):
        content = copy.deepcopy(self.content)
        before = json.dumps(content, sort_keys=True)
        model = B.BrawlModel(content, copy.deepcopy(self.brawl))
        self.assertEqual(before, json.dumps(content, sort_keys=True))
        classic = BalanceModel.Model(content)
        for key, row in self.brawl["parameters"].items():
            self.assertEqual(model.p[key], row["value"])
            self.assertNotEqual(classic.p[key], row["value"], f"{key} is in the overlay but not changed")
            self.assertEqual(content["parameters"][key]["unit"], row["unit"])

    def test_overlay_refuses_a_unit_change(self):
        brawl = copy.deepcopy(self.brawl)
        brawl["parameters"]["COMBAT.ElementSkillRatio"] = {"unit": "points", "value": 1}
        with self.assertRaises(ValueError):
            B.BrawlModel(copy.deepcopy(self.content), brawl)

    def test_release_gains_add_and_hold_at_the_brawl_cap(self):
        m = self.model
        support = m.worst_support("e")
        out = m.key_burst("e", "directional", ["build_charge"], ("build_tally",), support, breakdown=True)
        self.assertLessEqual(out["package"], m.rules["release_growth_cap"] + 1e-9)
        runtime = {**m.rules, "release_growth_cap": 3.0, "amps_per_release": 0}
        out = m.key_burst("e", "directional", ["build_charge"], ("build_tally",), support, runtime, breakdown=True)
        # charge +0.8 and the doubled low-health tally add (LDCombatSourceRules::ReleaseGrowth), not multiply.
        low = m.eff("build_tally", "tally_double")
        self.assertGreater(out["package"], 1.8)
        self.assertLessEqual(out["package"], 3.0 + 1e-9)
        self.assertIsNotNone(low)

    def test_recasts_carry_no_release_amplifier(self):
        m = self.model
        out = m.key_burst("e", "directional", ["build_all_in", "card_encore"], (), m.NEUTRAL, breakdown=True)
        self.assertGreater(out["package"], 1.0)
        self.assertEqual(out["repeat_package"], 1.0)

    def test_an_evolved_pair_is_one_card_with_the_evolution(self):
        m = self.model
        self.assertEqual(m.resolve(["build_snare", "build_snare", "build_blaze"]), ["build_snare@ii", "build_blaze"])
        self.assertEqual(m.resolve(["build_blaze", "build_blaze"]), ["build_blaze", "build_blaze"])
        stun = m.eff("build_snare@ii", "stun")
        self.assertGreater(B.num(stun["duration"]), B.num(m.eff("build_snare", "stun")["duration"]))

    def test_a_held_card_has_only_its_own_place(self):
        m = self.model
        layout = {"q": ["build_blaze"], "w": [], "e": [], "body": []}
        faces = ("directional",) * 3
        self.assertEqual(m.placeable(layout, "build_blaze", faces), ["q"])
        layout["q"].append("build_blaze")
        self.assertEqual(m.placeable(layout, "build_blaze", faces), [])
        full = {"q": ["build_blaze", "build_frost", "build_spark"], "w": [], "e": [], "body": []}
        self.assertNotIn("q", m.placeable(full, "build_heavy", faces))

    def test_installment_waits_longer_for_each_missing_point(self):
        m = self.model
        layouts = m.signature_layouts(4)
        starved = min(layouts, key=lambda l: m.rotation(layout=l)["throttle"])
        self.assertLess(m.rotation(layout=starved)["throttle"], 1.0)
        totals = [m.rotation(layout=starved, mods={"installment": k})["total"] for k in (0.05, 0.15, 0.6, 2.0)]
        self.assertEqual(totals, sorted(totals, reverse=True))

    def test_a_longer_push_rings_out_more_often(self):
        m = self.model
        shares = [m.ring_out_share(d) for d in (0, 100, 300, 600, 900)]
        self.assertEqual(shares, sorted(shares))
        self.assertEqual(shares[0], 0.0)

    def test_two_keys_never_reuse_a_card(self):
        m = self.model
        for row in m.two_key_contract():
            first = {B.base_card(c) for c in row["first_cards"]} | set(row["body"])
            second = {B.base_card(c) for c in row["second_cards"]}
            self.assertFalse(first & second, row)

    def test_one_target_effects_are_worth_nothing_in_a_duel(self):
        m = self.model
        s = m.body()
        for card in ("build_skewer", "build_contagion", "build_share"):
            ch = m.utility_channels([card], "w", "directional", s)
            self.assertEqual(sum(ch.values()), 0.0, card)

    def test_control_and_defense_stay_out_of_damage_output(self):
        m = self.model
        snare = {"q": ["build_snare"], "w": [], "e": [], "body": []}
        guard = {"q": ["build_guard"], "w": [], "e": [], "body": []}
        blank = m.rotation()
        self.assertGreater(m.rotation(layout=snare)["control"], 0.0)
        self.assertGreater(m.rotation(layout=guard)["defense"], 0.0)
        self.assertEqual(blank["control"], 0.0)
        # A stun lengthens the opponent's time to kill: duel power above one with no more damage.
        self.assertGreater(m.duel(snare, opp_layout={"q": [], "w": [], "e": [], "body": []}), 1.0)

    def test_card_costs_do_not_reach_the_one_key_burst(self):
        m = B.BrawlModel(copy.deepcopy(self.content), copy.deepcopy(self.brawl))
        before = [round(r["damage"], 6) for r in m.burst_contract()]
        m.build_rules["card_cost_scale"] = 1.0
        m.__dict__.pop("_burst_cache", None)
        after = [round(r["damage"], 6) for r in m.burst_contract()]
        self.assertEqual(before, after)

    def test_the_brawl_contracts_hold(self):
        self.assertEqual(B.check(self.model), [])


if __name__ == "__main__":
    unittest.main()
