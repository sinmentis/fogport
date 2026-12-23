"""Exact approved content baseline, world contract, and world-element function tests on synthetic geometry.

Not a native or play-balance test, and nothing here pins the current map layout.
"""
import collections
from copy import deepcopy
from decimal import Decimal
from fractions import Fraction
import json
import math
from pathlib import Path
import re
import shutil
import tempfile
import unittest
from unittest.mock import patch

from CatalogTools import encode
import DemoContent as content
import DemoWorld as world
import SyncDemoContentData as content_sync
import SyncDemoWorldData as world_sync

# Most tests here recompile a fixture whose world bytes they did not change. The worker process keeps one reuse scope
# open for its lifetime, so an identical world payload is validated and bound once per process instead of per compile.
_WORLD_REUSE = world.reuse_binding_reports()
_WORLD_REUSE.__enter__()


def amount(value):
    return content.quantity(value)


# #148: memes that rule text no longer uses; entry names that contain them (他急了, 无影大比兜) are kept.
RETIRED_RULE_TERMS = ("精神状态", "电量", "力大砖飞", "阴阳怪气", "嘴硬", "心大", "手速", "润速", "整活频率", "物理超度",
                      "精神攻击", "心理防线", "大比兜", "提裤子", "捂裆", "CPU 干烧", "瞅你咋地", "腿软", "上头", "蹲到了",
                      "破防了", "免死金牌", "回暖", "回电")


def r(text):
    return Fraction(text)


def author_units(value):
    """A projected effect in author units (points/hp/mp, seconds, ratios, cm), without its op and opcode."""
    if type(value) in (int, str, bool, tuple):
        return value
    if "unit" in value:
        return amount(value)
    return {key: author_units(child) for key, child in value.items() if key not in ("op", "opcode")}


# Modular skill crafting: one crafted delivery row per Q/W/E slot and delivery, and the build cards after the P2 cards.
CRAFTED_NAMES = {f"craft_{slot}_{delivery}": f"{name}·{slot.upper()}" for slot in ("q", "w", "e")
                 for delivery, name in (("ground", "投掷"), ("directional", "方向"), ("targeted", "锁定"), ("self", "自身"))}
BUILD_FRAMES = {
    "build_blaze": ("烈焰", "build", "element"),
    "build_frost": ("寒霜", "build", "element"),
    "build_heavy": ("重击", "build", "modify"),
    "build_soak": ("泼水", "build", "element"),
    "build_snare": ("绊索", "build", "modify"),
    "build_spark": ("电弧", "build", "element"),
    "build_gravity": ("引力", "build", "modify"),
    "build_wall": ("筑墙", "build", "modify"),
    "build_guard": ("护身", "build", "modify"),
    "build_mend": ("回春", "build", "modify"),
    "build_leech": ("吸血", "build", "modify"),
    # Mechanics phase 2 (PO-approved design change 2026-12-20): the mine became the spring trap.
    "build_mine": ("弹簧陷阱", "build", "modify"),
    "build_hook": ("钩索", "build", "modify"),
    "build_drain": ("夺劲", "build", "modify"),
    "build_blood_pact": ("血契", "build", "modify"),
    "build_recoil": ("后撤", "build", "modify"),
    "build_rot": ("馊掉", "build", "element"),
    "build_gouge": ("剜肉", "body", "modify"),
    "build_breach": ("拆甲", "body", "modify"),
    "build_tonnage": ("吨位碾压", "build", "convert"),
    "build_bulk": ("膀大腰圆", "build", "convert"),
    "build_iron_head": ("铁头功", "build", "convert"),
    "build_run_hit": ("助跑", "build", "convert"),
    "build_hot_hand": ("手感火热", "build", "convert"),
    "build_quick_brain": ("脑子转得快", "build", "convert"),
    "build_rapid_fire": ("连珠炮", "build", "convert"),
    "build_swap": ("乾坤大挪移", "build", "modify"),
    "build_skewer": ("糖葫芦", "build", "modify"),
    "build_contagion": ("传染", "build", "modify"),
    "build_bolt": ("开溜", "build", "modify"),
    "build_shake": ("抖一抖", "build", "modify"),
    "build_pump": ("上头", "build", "modify"),
    "build_refresh": ("再给我来一下", "build", "trigger"),
    "build_long_soak": ("腌入味", "build", "element"),
    "build_louder_blast": ("炸得更响", "build", "element"),
    "build_reaction_refund": ("炸了回本", "build", "trigger"),
    "build_bleed": ("慢慢疼", "body", "modify"),
    "build_skid": ("刹不住车", "build", "modify"),
    "build_turf": ("地头蛇", "build", "modify"),
    "build_stance": ("扎马步", "build", "modify"),
    "build_boomerang": ("回旋镖", "build", "modify"),
    "build_bulldozer": ("推土机", "build", "modify"),
    "build_bouncy": ("弹弹乐", "build", "modify"),
    "build_let_fly": ("让子弹飞", "build", "modify"),
    "build_double_stall": ("双摊位", "build", "modify"),
    "build_hit_back": ("打回去", "build", "modify"),
    "build_all_in": ("梭哈", "build", "modify"),
    "build_ice": ("留痕", "build", "element"),
    "build_wave": ("一波接一波", "build", "element"),
    "build_burn_guard": ("伤害转盾", "build", "convert"),
    "build_ap_push": ("隔山打牛", "build", "convert"),
    "build_tally": ("揍一下记一笔", "body", "grow"),
    "build_ball_kick": ("拿你当球踢", "build", "trigger"),
    "build_bowling": ("人肉保龄球", "build", "trigger"),
    "build_leash": ("拴狗绳", "build", "modify"),
    "build_fan_shot": ("天女散花", "build", "modify"),
    "build_tape": ("警戒封条", "build", "modify"),
    "build_demolish": ("拆迁队", "build", "modify"),
    "build_escort": ("反弹板", "build", "modify"),
    "build_leap": ("空降", "build", "modify"),
    "build_vanish": ("金蝉脱壳", "build", "modify"),
    "build_flop": ("碰瓷", "build", "trigger"),
    "build_desperado": ("亡命之徒", "build", "convert")}
# The recipe names of signature build card combinations, in author order.
RECIPE_NAMES = {
    "recipe_event_horizon": "奇点",
    "recipe_black_hole": "黑洞",
    "recipe_whirlpool": "漩涡",
    "recipe_firewall": "火墙",
    "recipe_moat": "护城河",
    "recipe_minefield": "地雷阵",
    "recipe_pitfall": "陷坑",
    "recipe_harpoon": "鱼叉",
    "recipe_cannonball": "炮弹",
    "recipe_grapple": "擒拿",
    "recipe_iron_wall": "铁壁",
    "recipe_frost_ring": "冰环",
    "recipe_thunderstorm": "雷暴",
    "recipe_shatter": "碎冰",
    "recipe_vampire": "吸血鬼",
    "recipe_bloodletting": "放血",
    "recipe_guerrilla": "游击",
    "recipe_heavy_armor": "重甲",
    "recipe_battering_ram": "撞城锤",
    "recipe_fired_up": "杀红眼",
    # Phase 2E: ten two-card recipes from existing operations (docs/demo/CONTENT_AND_BALANCE.md).
    "recipe_inferno": "炼狱",
    "recipe_steam": "蒸汽",
    "recipe_meteor": "陨石",
    "recipe_switcheroo": "调包",
    "recipe_pickpocket": "扒手",
    "recipe_live_skewer": "串串电",
    "recipe_blood_bull": "放血枪",
    "recipe_fire_and_water": "火水两重天",
    "recipe_spring": "清泉",
    "recipe_bulwark": "铁桶阵",
    # Phase 4 P4-A: physique and thick-skin two-card recipes.
    "recipe_night_market": "封街夜市",
    "recipe_rotten_fist": "腐骨重拳",
    "recipe_shakedown": "街头讹人",
    "recipe_thorn_ball": "滚刀刺猬",
    # 2026-12-18 expansion: ten more recipes (docs/demo/CONTENT_AND_BALANCE.md).
    "recipe_ping_pong": "乒乓",
    "recipe_strike": "全中",
    "recipe_matryoshka": "套娃",
    "recipe_mountain_cow": "隔山打牛阵",
    "recipe_double_harpoon": "连环叉",
    "recipe_debt_collector": "讨债",
    "recipe_pursuit": "追身",
    "recipe_fake_fall": "假摔",
    "recipe_get_lost": "滚远点",
    "recipe_ice_drift": "冰上漂"}
# Each delivery's frame (target mode, range cm or None, windup s, momentum cost, cooldown s) before its slot's Phase 2A
# skeleton scales it (test_all_crafted_delivery_values).
CRAFT_FRAMES = {"ground": ("GroundPoint", 650, r(".25"), 25, 5), "directional": ("DirectionProjectile", 800, r(".2"), 25, 5),
                "targeted": ("Unit", 420, r(".15"), 30, 6), "self": ("Self", None, r(".15"), 25, 6)}


def skill_damage(base, ratio):
    return ("damage", {"ad_ratio": 0, "ap_ratio": r(ratio), "base": base, "max_hp_ratio": 0})


# Every delivery's effects in authored order and author units; "base" grows with the owner's level at runtime.
CRAFT_EFFECTS = {
    "ground": [("ground_impact", {"delay": r(".35"), "inner_radius": 220, "radius": 220}),
               skill_damage(81, ".9")],
    "directional": [skill_damage(100, "1")],
    "targeted": [skill_damage(75, ".75")],
    "self": [("self_area", {"radius": 300}), skill_damage(81, ".9")],
}
# #198 five point-bought stats: native id and the bonuses of one point.
STAT_POINTS = {
    "stat_physique": (27, {"MaxHPFlat": 64, "HPRegenFlat": r(".06")}),
    "stat_thick_skin": (28, {"ResistFlat": r("3.0")}),
    "stat_strength": (29, {"ADFlat": r("3.6"), "CritChanceBonusRatio": r(".0065")}),
    "stat_brains": (30, {"APFlat": 6, "CooldownHasteFlat": 1, "MomentumRegenFlat": r(".12")}),
    "stat_agility": (31, {"AttackSpeedBonusRatio": r(".045"), "MoveSpeedBonusRatio": r(".006")}),
}


# The card library's passives and its build cards kept under card_ ids: name, form and type.
CARD_FRAMES = {
    "card_third_breath": ("第三拳回口气", "body", "trigger"),
    "card_third_shove": ("第三拳滚蛋", "body", "trigger"),
    "card_long_arm": ("隔空抽你", "body", "modify"),
    "card_wide_swing": ("抡圆了打", "body", "modify"),
    "card_muscle_memory": ("熟能生巧", "body", "grow"),
    "card_next_up": ("接着来", "build", "trigger"),
    "card_encore": ("再来一遍", "build", "modify"),
    "card_crowd_hit": ("一群人一起挨", "build", "modify"),
    "card_long_reach": ("站远点照样抽你", "build", "modify"),
    "card_held_breath": ("憋着的气", "build", "convert"),
    "card_practice": ("越用越顺手", "build", "grow"),
    "card_bump_reset": ("撞着就刷新", "body", "trigger"),
    "card_double_dash": ("两段冲刺", "body", "modify"),
    "card_pass_through": ("穿人而过", "body", "modify"),
    "card_head_down": ("闷头撞到底", "body", "modify"),
    "card_ice_trail": ("冲刺留痕", "body", "element"),
    "card_move_turf": ("挪地盘", "body", "element"),
    "card_takedown": ("人头刷新", "body", "trigger"),
    "card_hang_on": ("死扛", "body", "trigger"),
    "card_thick_hide": ("皮糙肉厚", "body", "convert"),
    "card_punch_heal": ("揍人续命", "body", "convert"),
    "card_kill_streak": ("越杀越猛", "body", "grow"),
    "card_live_wire": ("浑身带刺", "body", "element"),
    "card_spellblade_echo": ("咒刃回响", "body", "trigger"),
    "card_heavy_mallet": ("千斤重锤", "body", "convert"),
    "card_skate_blade": ("溜冰场", "body", "trigger"),
    "card_hulking_presence": ("大块头有威慑", "body", "convert"),
    "card_fuel_the_fire": ("火上浇油", "body", "trigger"),
    "card_fist_skill": ("拳里带招", "body", "modify"),
    "card_pin_amp": ("按住了就放大", "body", "trigger"),
    "build_charge": ("蓄力", "build", "modify"),
    "build_shield_store": ("存着别浪费", "build", "convert"),
    "build_gift": ("送你个礼物", "build", "modify"),
    "build_unpack": ("拆开还有", "build", "trigger"),
    "build_share": ("见者有份", "build", "convert"),
    "build_gang": ("拉帮结派", "build", "trigger"),
    "build_tab": ("记在账上", "build", "trigger"),
    "build_on_my_way": ("说到就到", "build", "modify"),
    "build_shield_strike": ("盾厚拳硬", "build", "convert"),
    "card_spiky_hide": ("扎手", "body", "trigger"),
    "card_setup_line": ("先手铺垫", "build", "trigger"),
    "card_combo_chain": ("连招", "build", "modify"),
    "card_charge_up": ("蓄势", "body", "grow"),
    "card_eagle_stance": ("站桩", "body", "modify"),
    "card_heated_up": ("盯死一个", "body", "grow"),
    "card_sticky_fists": ("黏上了", "body", "trigger"),
    "card_hands_first": ("手比脑快", "body", "convert"),
    "build_pass_it_on": ("顺手", "build", "trigger"),
    "build_juggle": ("补一脚", "build", "trigger"),
    "build_no_loitering": ("沉肩闷撞", "build", "modify"),
    "build_shove_through": ("挤开", "build", "modify"),
    "build_blood_money": ("血本", "build", "convert"),
}


class ApprovedDemoData(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.author = content.compile_author()
        cls.catalog = cls.author.catalog
        cls.world = world.compile_world(author=cls.author)
        cls.root_bundle = content.compile_content()
        cls.data = cls.catalog.data
        cls.geometry = world.Geometry(cls.world.world)
        cls.anchors = {row["id"]: row for row in cls.world.world["anchors"]}

    def test_showdown_rejects_impossible_objective_and_life_clocks(self):
        for key, value in (("TURF.EmblemLifeSec", 330000),
                           ("TURF.CooldownSec", 330000),
                           ("CAPTURE.SpraySec", 330000),
                           ("TURF.MintShieldSec", 330000),
                           ("TURF.WinScore", 10)):
            with self.subTest(key=key):
                data = json.loads(self.root_bundle.outputs[content.CONTENT_OUTPUT])
                if key == "TURF.WinScore":
                    data["parameters"][key] = value
                else:
                    data["parameters"][key]["ms"] = value
                with self.assertRaisesRegex(content.ContentError, "InvalidTiming.*TURF"):
                    content.validate_numbers(data)

    def test_approval_and_complete_selected_directory(self):
        approval = self.data["identity"]["approval"]
        self.assertEqual(approval["status"], "approved")
        # A content-only approval does not rewrite the independently approved world geometry.
        self.assertEqual(self.world.world["approval"]["status"], "approved")
        for text in ("2026-11-02", "D01-D03", "2026-11-04", "#82", "playtest", "not a balance"):
            self.assertIn(text, approval["decision"])
        self.assertNotIn("TEST ONLY", approval["decision"])
        self.assertIn("camera 2250", approval["decision"])
        for text in ("2026-11-07 movement -25%", "flagpole 180s", "vision/leash 1050", "#147 build v7",
                     "2026-11-08 #166 level 16/QWE", "#97 camp growth stages, Elite camp tier",
                     "2026-11-09 #144 equipment, gold and shops removed", "#225: PK +50%",
                     "2026-11-10 #198 v0.11 workshop growth (stats/points/single-level actives) approved: 全部按当前规范批准，进入运行数据"):
            self.assertIn(text, approval["decision"])
        self.assertEqual((len(self.data["abilities"]), len(self.data["stats"]), len(self.data["camps"]["monsters"])), (12, 5, 18))
        self.assertEqual([row["id"] for row in self.data["abilities"]], sorted(CRAFTED_NAMES))
        self.assertFalse({"attributes", "opening_cards"} & set(self.data))
        self.assertEqual((self.data["identity"]["schema_version"], self.data["identity"]["handler_revision"],
                          self.data["identity"]["projection_revision"]), (10, 18, 12))
        self.assertIn("#292 P5 cards, vouchers, rest shop, pick tickets and chains approved", approval["decision"])
        self.assertIn("#287 P2 build cards and P4 elements, reactions, ground states and N1-N3 approved", approval["decision"])
        self.assertFalse({"components", "workshop_capacity"} & (set(self.data) | set(self.data["progression"])))
        self.assertEqual(self.data["character"]["basic_attack"]["interval_ms"], 1177)
        self.assertEqual(self.data["character"]["basic_attack"]["ad_ratio"]["bp"], 10000)

    def test_every_approved_parameter_value_and_unit(self):
        expected = {}
        for stat, unit, values in (
            ("MaxHP", "hp", ("860", "125", "1", "20000")),
            ("AD", "points", ("70", "3.2", "0", "2000")),
            ("AP", "points", ("0", None, "0", "3000")),
            ("Resist", "points", ("18", "1", "0", "1000")),
            ("HPRegen", "hp/s", ("1.60", "0.12", "0", "12")),
        ):
            for suffix, value in zip(("Base", "PerLevel", "Min", "Max"), values):
                if value is not None:
                    expected[f"STAT.{stat}.{suffix}"] = (unit, value)
        for key, unit, value in (
            ("STAT.BaseAttackSpeed", "attacks/s", ".85"), ("STAT.AttackSpeedPerLevelRatio", "ratio", ".02"),
            ("STAT.AttackSpeed.Min", "attacks/s", ".30"), ("STAT.AttackSpeed.Max", "attacks/s", "5"),
            ("STAT.CritChance.Base", "ratio", "0"), ("STAT.CritMultiplier", "ratio", "2"),
            ("STAT.CooldownHaste.Base", "points", "0"), ("STAT.CooldownHaste.Max", "points", "400"),
            # Momentum, combo and overdrive (issue #287 spec §3.3-§3.5, approved with every P1 number).
            ("SKILL.GrowthPerLevel", "ratio", "0.15"), ("SKILL.CooldownFloorSec", "ms", ".3"),
            ("SKILL.BlankDamageGrowthPerLevel", "ratio", "0.205"),
            # 战术专精 (the non-attack toggle) replaces its slot's table: its momentum and cooldown shares and the +45% gain.
            ("SKILL.NonAttackCostRatio", "ratio", ".5"), ("SKILL.NonAttackCooldownRatio", "ratio", ".7"),
            ("SKILL.NonAttackGainRatio", "ratio", ".45"),
            # Phase 2A slot skeletons: each slot's shortest reuse, the ace's native empowerment and the blank's five-stat scale.
            ("SKILL.QMinReuseSec", "ms", "1.7"), ("SKILL.WMinReuseSec", "ms", "2.4"), ("SKILL.EMinReuseSec", "ms", "3.5"),
            ("SKILL.AceShapeScale", "ratio", "1.3"), ("SKILL.AceWallStunSec", "ms", ".65"),
            # P1-C: a wall grows with its area to at most 1.35 x its composed whole length.
            ("SKILL.WallLengthCap", "ratio", "1.35"),
            ("SKILL.BlankScalePhysiquePerPoint", "points", "2"), ("SKILL.BlankScaleThickSkinPerPoint", "points", "3"),
            ("SKILL.BlankScaleStrengthPerPoint", "points", "9"), ("SKILL.BlankScaleBrainsPerPoint", "points", "10"),
            ("SKILL.BlankScaleAgilityPerPoint", "points", "9"),
            # 势大力沉: the flight speed step, its damage and first-contact push per step and the caps.
            ("SKILL.KineticSpeedStepRatio", "ratio", ".1"), ("SKILL.KineticDamagePerStep", "ratio", ".05"),
            ("SKILL.KineticPushPerStep", "ratio", ".03"), ("SKILL.FlightDamageCap", "ratio", ".65"), ("SKILL.KineticPushCap", "ratio", ".2"),
            ("MOMENTUM.Max", "momentum", "100"), ("MOMENTUM.Start", "momentum", "50"),
            ("MOMENTUM.CombatPerSec", "momentum/s", "5"), ("MOMENTUM.BasicPerRefInterval", "momentum", "7.5"),
            ("MOMENTUM.BasicRefIntervalSec", "ms", "1.334"), ("MOMENTUM.SkillHit", "momentum", "5"),
            ("MOMENTUM.Reaction", "momentum", "10"),
            ("MOMENTUM.IdleDelaySec", "ms", "5"),
            ("MOMENTUM.IdleReturnPerSec", "momentum/s", "10"), ("COMBO.ResetSec", "ms", "2.5"),
            # The auto-empower experiment (EMPOWER.*): off by default, its price under its threshold.
            ("EMPOWER.Threshold", "momentum", "60"), ("EMPOWER.Cost", "momentum", "50"),
            ("EMPOWER.CombatPerSec", "momentum/s", "2.5"), ("EMPOWER.ShapeScale", "ratio", "1.4"),
            ("EMPOWER.DerivedReaction", "momentum", "0"), ("EMPOWER.DamagedPerPercent", "momentum", "0"),
            ("EMPOWER.StrikeExtraWindupSec", "ms", ".1"), ("EMPOWER.FistConeLengthCm", "cm", "300"),
            ("EMPOWER.FistConeAngleDeg", "degrees", "60"), ("EMPOWER.FistConeRatio", "ratio", ".5"),
            ("EMPOWER.FistPushCm", "cm", "120"), ("EMPOWER.QuakeRadiusCm", "cm", "200"), ("EMPOWER.QuakeSlow", "ratio", ".3"),
            ("EMPOWER.QuakeSlowSec", "ms", "1"), ("EMPOWER.GuardBurstRatio", "ratio", ".4"),
            ("EMPOWER.GuardBurstRadiusCm", "cm", "300"), ("EMPOWER.WardFuseSec", "ms", ".15"),
            ("EMPOWER.GroundSec", "ms", "3"), ("EMPOWER.WallStunSec", "ms", ".6"),
            ("EMPOWER.ConeAngleScale", "ratio", "2"),
            ("EMPOWER.ElementWaterSlow", "ratio", ".45"), ("EMPOWER.ElementWaterSlowSec", "ms", "1.5"),
            ("EMPOWER.ElementShockReactionRatio", "ratio", ".5"), ("EMPOWER.ElementRotDurationScale", "ratio", "2"),
            ("EMPOWER.ElementChillRootSec", "ms", ".6"),
            ("AI.DodgeChance", "ratio", ".5"), ("AI.EnemyGroundPathCost", "ratio", "3"), ("AI.BreakoutChance", "ratio", "1"), ("AI.XPBonus", "ratio", ".22"),
            ("AI.CardSkipChance", "ratio", ".3"),
            ("CHAIN.EndSec", "ms", "3"), ("CARDS.IdleCarrySec", "ms", "5"), ("CARDS.FistSkillShare", "ratio", ".45"), ("CARDS.FistSkillCooldownSec", "ms", "3"),
            ("DAMAGE.FactorTechCap", "ratio", "1000"), ("AIRDROP.Momentum", "momentum", "80"),
            ("UNIT.MoveSpeedCmPerSec", "cm/s", "240"), ("STAT.MoveSpeed.Min", "cm/s", "138.4"), ("STAT.MoveSpeed.Max", "cm/s", "540"),
            ("UNIT.CollisionRadiusCm", "cm", "40"), ("UNIT.BasicAttackRangeCm", "cm", "250"),
            ("STAT.AttackRange.Min", "cm", "80"), ("STAT.AttackRange.Max", "cm", "1000"),
            ("UNIT.BasicAttackWindupSec", "ms", ".180"), ("VISION.RadiusCm", "cm", "1120"),
            ("VISION.NeutralHeightCm", "cm", "35"), ("VISION.FullHeightCm", "cm", "120"),
            ("VISION.UphillRadiusScale", "ratio", ".75"), ("VISION.DownhillRadiusScale", "ratio", "1.25"),
            ("VISION.SightGraceSec", "ms", ".3"), ("CAPTURE.RadiusCm", "cm", "600"),
            ("CAPTURE.SpraySec", "ms", "8"),
            ("SHOWDOWN.UnlockDelaySec", "ms", "10"), ("SHOWDOWN.DurationSec", "ms", "330"),
            ("TURF.CooldownSec", "ms", "3"), ("TURF.DeliverSec", "ms", "2.5"), ("TURF.EmblemLifeSec", "ms", "75"),
            ("TURF.RespawnSec", "ms", "12"), ("TURF.DeliveryRadiusCm", "cm", "250"), ("TURF.PickupRadiusCm", "cm", "150"),
            ("TURF.MintShieldMaxHPRatio", "ratio", "0.3"), ("TURF.MintShieldSec", "ms", "6"),
            # APP_SPEC §2.1: the rest build windows (R0 60 s, R1-R3 120 s with the 3 s return).
            ("REST.OpeningBuildSec", "ms", "57"), ("REST.BuildSec", "ms", "117"),
            ("REST.ReturnSec", "ms", "3"),
            ("REST.EntryReadyTimeoutSec", "ms", "30"),
            # APP_SPEC §7: the winner moment before the results page.
            ("MATCH.WinnerMomentSec", "ms", "4"), ("MATCH.RematchCountdownSec", "ms", "15"), ("MATCH.RematchExtendSec", "ms", "10"),
            # The rest PK (R1 and R2): sign-up inside the build step, then draw+betting, ready, fight, and settlement+payout.
            # Issue #287 spec §10-§11 (P6): the showdown kill reward, respawn, objectives, hotspots, affixes and hidden things.
            ("SHOWDOWN.KillHealMaxHPRatio", "ratio", "0.2"), ("PRESENTATION.ThreatHeavyDamageRatio", "ratio", ".25"), ("PRESENTATION.ThreatAreaDamageRatio", "ratio", ".15"), ("PRESENTATION.ThreatWideAreaRadiusCm", "cm", "357"), ("PRESENTATION.ThreatDisplaceCm", "cm", "150"), ("PRESENTATION.ThreatFarCm", "cm", "400"), ("PRESENTATION.ThreatFarDim", "ratio", ".4"), ("PRESENTATION.ThreatFrameLiftCm", "cm", "4"), ("PRESENTATION.FlightHeavyBelowRatio", "ratio", ".8"), ("PRESENTATION.FlightFastRatio", "ratio", "1.25"), ("PRESENTATION.FlightSupersonicRatio", "ratio", "1.6"), ("SHOWDOWN.KillMomentum", "momentum", "40"),
            # PO 「好玩 2 倍」: the final-field kill points, overtime second hotspot, gate respawn guard and delivery kill advance.
            ("SHOWDOWN.OvertimeDailyRemainingSec", "ms", "90"), ("SHOWDOWN.EmblemPickupFloorSec", "ms", "15"), ("SHOWDOWN.RespawnGateThreatCm", "cm", "4500"),
            ("SHOWDOWN.RespawnGateGuardCm", "cm", "1400"), ("TURF.DeliverKillAdvanceSec", "ms", ".8"),
            ("COMBAT.DashCancelRecastSec", "ms", "1"),
            ("LIFE.RespawnBaseSec", "ms", "6"), ("LIFE.RespawnPerLevelSec", "ms", "0.8"), ("LIFE.SpawnChoiceSec", "ms", "6"),
            # 淫人王 (docs/brawl): the seven-round arena mode's clocks, assist share and arena.
            ("BRAWL.PickSec", "ms", "40"), ("BRAWL.EntrySec", "ms", "5"), ("BRAWL.RoundSec", "ms", "70"), ("BRAWL.OvertimeSec", "ms", "5"), ("BRAWL.FinalCapSec", "ms", "180"), ("BRAWL.AssistWindowSec", "ms", "8"), ("BRAWL.AssistMaxHPRatio", "ratio", "0.2"), ("BRAWL.RespawnSec", "ms", "3"), ("BRAWL.RespawnProtectSec", "ms", "2"), ("BRAWL.ArenaRadiusCm", "cm", "900"), ("BRAWL.SpawnRingCm", "cm", "750"),
            ("OBJECTIVE.StartSec", "ms", "100"), ("OBJECTIVE.AnnounceLeadSec", "ms", "10"), ("OBJECTIVE.FlagWindowSec", "ms", "30"),
            ("OBJECTIVE.FlagRadiusCm", "cm", "200"), ("OBJECTIVE.FlagSpraySec", "ms", "3"), ("OBJECTIVE.ArenaSec", "ms", "40"),
            ("OBJECTIVE.ArenaRadiusCm", "cm", "900"), ("DAILY.VoteSec", "ms", "20"),
            ("DAILY.TyphoonIntervalSec", "ms", "20"), ("DAILY.TyphoonPushCm", "cm", "800"), ("DAILY.TyphoonWarnSec", "ms", "3"),
            ("DAILY.BumperDashCooldownCut", "ratio", "0.6"), ("DAILY.BumperPushCm", "cm", "300"), ("DAILY.PinballBounceRatio", "ratio", "0.6"),
            ("DAILY.PinballTransferRatio", "ratio", "0.7"), ("DAILY.SwapIntervalSec", "ms", "45"), ("DAILY.SwapWarnSec", "ms", "4"),
            ("DAILY.ContagionRadiusCm", "cm", "150"), ("DAILY.ContagionCooldownSec", "ms", "3"), ("DAILY.IceBrakeScale", "ratio", "0.03"), ("DAILY.IceAccelScale", "ratio", "0.1"), ("DAILY.TyphoonProjectileTurn", "ratio", "0.5"), ("DAILY.HideStillSec", "ms", "2"), ("DAILY.HideRevealSec", "ms", "1.5"), ("DAILY.BountyKillScoreScale", "ratio", "2"), ("DAILY.PotatoFuseSec", "ms", "20"), ("DAILY.PotatoDamage", "ratio", "0.4"), ("DAILY.PotatoPassImmuneSec", "ms", "0.5"), ("DAILY.PotatoRespawnSec", "ms", "5"), ("DAILY.TetherReachCm", "cm", "600"), ("DAILY.TetherSec", "ms", "8"), ("DAILY.TetherLengthCm", "cm", "600"), ("DAILY.TetherRetieSec", "ms", "10"), ("DAILY.FreeSkillCooldownCut", "ratio", "0.7"), ("DAILY.FreeSkillHPCost", "ratio", "0.03"), ("DAILY.AirdropIntervalSec", "ms", "20"), ("DAILY.GrowPerKill", "ratio", "0.08"),
            ("AFFIX.Chance", "ratio", "0.3"), ("ELEMENT.LevelDropChance", "ratio", "0.15"),
            ("AFFIX.OvertimeAttackSpeed", "ratio", "0.3"), ("AFFIX.TeambuildXPScale", "ratio", "1.5"),
            ("AFFIX.BonusHP", "ratio", "0.4"), ("AFFIX.LayoffAttack", "ratio", "0.3"), ("AFFIX.AuditTelegraphCut", "ratio", "0.3"),
            ("EXPLORE.LockerRadiusCm", "cm", "150"), ("EXPLORE.LockerChannelSec", "ms", "3"),
            ("EXPLORE.LockerEarliestSec", "ms", "34"), ("EXPLORE.LockerLatestSec", "ms", "608"), ("EXPLORE.LockerStaySec", "ms", "45"),
            ("EXPLORE.PeddlerEarliestSec", "ms", "135"), ("EXPLORE.PeddlerLatestSec", "ms", "570"), ("EXPLORE.PeddlerOffsetCm", "cm", "600"),
            ("EXPLORE.PeddlerHP", "hp", "1800"), ("EXPLORE.PeddlerMoveSpeed", "cm/s", "224"), ("EXPLORE.PeddlerStaySec", "ms", "60"),
            ("AI.ObjectiveEntryHPRatio", "ratio", "0.6"), ("AI.OrbDetourMissingRatio", "ratio", "0.2"), ("AI.ObjectiveReachCm", "cm", "2500"),
            # Phase 2F 终局 AI (PO-approved master plan §06: the 30% low-health release; the rest are AI tuning pending PO review).
            ("AI.ReserveReleaseHPRatio", "ratio", "0.3"), ("AI.ReserveExecuteHPRatio", "ratio", "0.25"),
            ("AI.ChannelEtaMarginSec", "ms", "0.25"), ("AI.RouteBlockRadiusCm", "cm", "300"), ("AI.PulseTurnWindowSec", "ms", "1"),
            # Review1-B: a body may still turn to the side route up to 800 cm past the fork.
            ("AI.RouteSwitchBacktrackCm", "cm", "800"),
            # Review1-C: the arena stay cap, the 1.6x outmatch pool, the 35% camp finish, the 5% catch-up reserve and the 70% opening.
            ("AI.ArenaStayCapSec", "ms", "18"), ("AI.ArenaOutmatchMaxHPRatio", "ratio", "1.6"), ("AI.CampFinishHPRatio", "ratio", ".35"),
            ("AI.BehindCampReserveHPRatio", "ratio", ".05"), ("AI.OpenWeakTargetHPRatio", "ratio", ".7"),
            ("AI.CarryStallGuardSec", "ms", "5"), ("AI.AmbushGateOffsetCm", "cm", "500"), ("AI.InterceptLeadCm", "cm", "600"),
            ("AI.DeadEmblemMarginSec", "ms", "1"),
            ("LIFE.ProtectionSec", "ms", "3"), ("LIFE.DisconnectSettleSec", "ms", "3"),
            ("REGEN.OutOfCombatDelaySec", "ms", "5"), ("REGEN.OutOfCombatMaxHPRatioPerSec", "ratio", ".015"),
            ("DORM.RadiusCm", "cm", "400"), ("DORM.OutOfCombatDelaySec", "ms", "3"),
            ("DORM.MaxHPRatioPerSec", "ratio", ".1"),
            ("CAMP.ResetArrivalRadiusCm", "cm", "100"),
            ("CAMP.ReturnDeadEndSec", "ms", "6"),
            ("CAMP.GrowthHPRatioPerStage", "ratio", ".3"), ("CAMP.GrowthAttackRatioPerStage", "ratio", ".16"),
            ("CAMP.GrowthResistPerStage", "points", "2"), ("CAMP.GrowthRewardXPRatioPerStage", "ratio", ".12"), ("CAMP.ThornsShare", "ratio", ".3333"), ("CAMP.ThreatRiskyHPLoss", "ratio", ".4"), ("CAMP.ThreatCannotHPLoss", "ratio", ".8"), ("UNIT.BodySeparationSpeedRatio", "ratio", ".5"), ("CAMP.ClearHealMaxRatio", "ratio", ".15"), ("CAMP.ClearHealFlat", "hp", "60"), ("CAMP.ClearOrbRadiusCm", "cm", "95"), ("CAMP.ClearMomentum", "momentum", "25"), ("CAMP.ClearOrbSec", "ms", "20"),
            ("AIRDROP.ExpireSec", "ms", "30"), ("CAMPMARK.RevealSec", "ms", "11"), ("COMMISSION.MidRewardRatio", "ratio", ".6"),
            ("FIELD.SpawnSeparationCm", "cm", "2400"),
            ("FIELD.SpawnCaptureDistanceCm", "cm", "2000"),
            ("FIELD.SpawnPatrolMarginCm", "cm", "600"),
            ("RUNE.GroundSec", "ms", "20"),
            ("RUNE.LowDrop", "ratio", "0.08"),
            ("RUNE.MidDrop", "ratio", "0.12"),
            ("RUNE.HighDrop", "ratio", "0.16"),
            ("RUNE.UpperDrop", "ratio", "0.20"),
            ("RUNE.EliteDrop", "ratio", "0.24"),
            ("RUNE.AncientDrop", "ratio", "0.32"),
            ("RUNE.SpeedWeight", "ratio", "0.25"),
            ("RUNE.ArcaneWeight", "ratio", "0.20"),
            ("RUNE.StealthWeight", "ratio", "0.15"),
            ("RUNE.ShieldWeight", "ratio", "0.25"),
            ("RUNE.DamageWeight", "ratio", "0.15"),
            ("RUNE.SpeedSec", "ms", "12"),
            ("RUNE.ArcaneSec", "ms", "16"),
            ("RUNE.StealthSec", "ms", "20"),
            ("RUNE.ShieldSec", "ms", "16"),
            ("RUNE.DamageSec", "ms", "12"),
            ("RUNE.SpeedBonus", "ratio", "0.20"),
            ("RUNE.ArcaneCut", "ratio", "0.20"),
            ("RUNE.ShieldMaxHP", "ratio", "0.15"),
            ("RUNE.DamageBaseAD", "ratio", "0.5"),
            ("RUNE.DamageSpellAmp", "ratio", "0.15"),
            ("FIELD.MapRecoverySeparationCm", "cm", "1400"),
            ("FIELD.MapRecoverySightCm", "cm", "1400"),
            ("AIRDROP.FieldClearanceCm", "cm", "200"),
            ("AIRDROP.FieldSeparationCm", "cm", "1800"),
            ("AIRDROP.AnnounceLeadSec", "ms", "15"), ("AIRDROP.PickupRadiusCm", "cm", "150"),
            ("AIRDROP.HealMaxHPRatio", "ratio", ".20"),
            ("AIRDROP.MoveSpeedRatio", "ratio", ".20"), ("AIRDROP.MoveSpeedSec", "ms", "8"),
            ("LEADER.RefreshSec", "ms", "10"), ("LEADER.SurvivalPointSec", "ms", "90"), ("LEADER.CircleRadiusCm", "cm", "1500"),
            ("LEADER.CircleMaxOffsetCm", "cm", "1000"),
            # Phase 2D economy: the camp rotation, the headline orbs, the event point soft cap and the bounty assist window.
            ("CAMP.ActiveHotspotShare", "ratio", ".4"), ("CAMP.HotspotSmokeLeadSec", "ms", "15"),
            ("OBJECTIVE.ArenaFloorDamage", "hp", "180"),
            # Review1-C: the arena keeps its door open 12 s before a last survivor settles it.
            ("OBJECTIVE.ArenaMinOpenSec", "ms", "12"), ("BOSS.OrbDelaySec", "ms", "1.2"), ("ORB.ScatterRadiusCm", "cm", "300"),
            ("FIELD.EventPointOverflowRatio", "ratio", ".5"), ("REWARD.BountyAssistWindowSec", "ms", "8"),
            # Review1-C 温和逆风追赶: +15% XP per level from 3 behind the median, capped at +45%.
            ("REWARD.CatchupXPRatioPerLevel", "ratio", ".25"), ("REWARD.CatchupXPRatioMax", "ratio", ".75"),
            # Phase 2B match loop: 擂台战意, the F3 escort and dock band, and the rest spring dummy.
            ("OBJECTIVE.ArenaCooldownHaste", "ratio", ".2"), ("OBJECTIVE.EscortSec", "ms", "55"),
            ("OBJECTIVE.EscortDockMinCm", "cm", "4000"), ("OBJECTIVE.EscortDockMaxCm", "cm", "5500"),
            ("OBJECTIVE.EscortRouteSeparationCm", "cm", "400"),
            # Review1-B: a wall-hugging locker pushes its dock 80-200 cm (40 cm steps) out to a clear 140 cm core.
            ("OBJECTIVE.EscortDockPushMinCm", "cm", "80"), ("OBJECTIVE.EscortDockPushMaxCm", "cm", "200"),
            ("OBJECTIVE.EscortDockPushStepCm", "cm", "40"), ("OBJECTIVE.EscortDockCoreClearCm", "cm", "140"),
            ("REST.DummyMinCm", "cm", "300"), ("REST.DummyMaxCm", "cm", "1200"),
            ("REST.DummyResetSec", "ms", "1.5"),
            ("REWARD.AssistWindowSec", "ms", "15"), ("REWARD.AssistXPRatio", "ratio", "0.30"), ("REWARD.LevelGapXPStep", "ratio", ".12"), ("REWARD.LevelGapXPMin", "ratio", ".4"), ("REWARD.LevelGapXPMax", "ratio", "1.6"), ("ELEMENT.KillDropChance", "ratio", "0.15"), ("GROWTH.BuildSafeWindowSec", "ms", "4"),
            ("AI.RetreatHPRatio", "ratio", ".25"), ("AI.ResumeFarmHPRatio", "ratio", ".45"),
            ("AI.HighCampEntryHPRatio", "ratio", ".80"), ("AI.HighCampReserveHPRatio", "ratio", ".35"),
            ("AI.LowCampReserveHPRatio", "ratio", ".15"), ("AI.CaptureReactionBudgetSec", "ms", "2"),
            ("AI.DecisionIntervalSec", "ms", ".25"), ("AI.RetryPolicy.InitialBackoffSec", "ms", ".25"),
            ("AI.RetryPolicy.MaxBackoffSec", "ms", ".50"), ("AI.ExploreRevisitIntervalSec", "ms", "20"),
            ("AI.EngagementBudgetSec", "ms", "40"),
            ("COMBAT.BreachPerStack", "points", "5"), ("COMBAT.BreachSec", "ms", "4"),
            ("COMBAT.BreachResistRatio", "ratio", ".08"), ("STAT.MaxHP.LevelAmpPerLevel", "ratio", ".07"),
            ("CARDS.SkillScaleStrengthAD", "ratio", ".2"), ("CARDS.SkillScaleBrainsAP", "ratio", ".2"),
            ("CARDS.SkillScalePhysiqueMaxHP", "ratio", ".005"), ("CARDS.SkillScaleThickSkinResist", "ratio", ".22"),
            ("CARDS.SkillScaleAgilityAttackSpeed", "points", "24"), ("CARDS.BasicScaleStrengthAD", "ratio", ".05"),
            ("CARDS.BasicScaleBrainsAP", "ratio", ".05"), ("CARDS.BasicScalePhysiqueMaxHP", "ratio", ".0015"),
            ("CARDS.BasicScaleThickSkinResist", "ratio", ".055"), ("CARDS.BasicScaleAgilityAttackSpeed", "points", "6"),
            ("CARDS.MalletHandsShare", "ratio", ".25"), ("CARDS.DuplicateCopyShare", "ratio", ".65"),
            ("CARDS.GrowthRateBonus", "ratio", ".35"), ("CARDS.GrowthDeathLoss", "ratio", ".35"), ("CARDS.GrowthPeakKeep", "ratio", ".5"),
            ("CARDS.StanceCounterSlow", "ratio", ".3"), ("CARDS.StanceCounterSlowSec", "ms", ".6"),
            ("COMBAT.BurnPerSec", "points", "4.5"), ("COMBAT.BurnAPRatioPerSec", "ratio", ".03"),
            ("COMBAT.BurnTickSec", "ms", ".5"), ("COMBAT.BurnSec", "ms", "3"),
            ("MILESTONE.StockpileShieldMaxHPRatio", "ratio", ".2"), ("MILESTONE.DamagedMomentumRatio", "ratio", ".75"),
            ("MILESTONE.DamagedMomentumIntervalSec", "ms", "1"), ("MILESTONE.FinisherHPRatio", "ratio", "0.25"),
            ("MILESTONE.ScoutRefreshSec", "ms", "3"), ("MILESTONE.LeashRegainRatio", "ratio", "0.05"), ("MILESTONE.ReclaimSec", "ms", "6"),
            ("MILESTONE.LayersCapBaseRatio", "ratio", ".3"), ("MILESTONE.LayersCapPerResistRatio", "ratio", ".001"),
            ("MILESTONE.LayersCapMaxRatio", "ratio", ".5"), ("MILESTONE.InstallmentSecPerMomentum", "ms", "0.15"),
            ("MILESTONE.MileageDistanceCm", "cm", "360"), ("MILESTONE.MileageCooldownCutSec", "ms", "1"),
            ("MILESTONE.TakeoverSprayRatio", "ratio", ".75"), ("MILESTONE.HoldShieldMaxHPRatio", "ratio", ".075"),
            ("MILESTONE.PickpocketWindowSec", "ms", "5"), ("MILESTONE.PickpocketRegrabSec", "ms", "1.5"),
            ("MILESTONE.GhostDelaySec", "ms", "6"), ("MILESTONE.AgilityTier2AttackSpeedRatio", "ratio", ".2"),
            ("MILESTONE.AgilityTier3AttackSpeedRatio", "ratio", ".45"),
            # Phase 2F 终局猫鼠 (PO-approved master plan §06/§02): the 3.5 s sonar pulse (跑没影 keeps 6 s), the 400 cm side route,
            # the final_boost_* pad, the 8 s stall overheat, 画地为牢 holding a read 2.5 s with a 6 s cooldown, 重装接盘 35%.
            ("CHASE.SonarPulseSec", "ms", "3.5"), ("CHASE.SonarDelaySec", "ms", "0"), ("CHASE.RouteSeparationCm", "cm", "400"),
            ("CHASE.BoostSec", "ms", "2.5"), ("CHASE.BoostCarrierSec", "ms", "4"), ("CHASE.BoostCarrierSpeedRatio", "ratio", ".35"),
            ("CHASE.RouteThroatCm", "cm", "3200"), ("CHASE.BoostTwinDetourCm", "cm", "3500"), ("CHASE.BoostChaserSpeedRatio", "ratio", ".1"),
            ("CHASE.OverheatStallSec", "ms", "8"), ("CHASE.OverheatProgressCm", "cm", "500"), ("CHASE.OverheatGateDistanceCm", "cm", "1200"),
            ("CHASE.OverheatLifeBurnScale", "ratio", "2"), ("MILESTONE.ZoneChannelHoldSec", "ms", "2.5"),
            ("MILESTONE.ZoneChannelCooldownSec", "ms", "6"), ("MILESTONE.HeavyCarryPushCutRatio", "ratio", ".35"),
            # #198 elements and reactions (CONTENT_AND_BALANCE §4.4).
            ("COMBAT.WetSec", "ms", "4"), ("COMBAT.WetSlow", "ratio", ".25"),
            ("COMBAT.ReactionBase", "points", "30"), ("COMBAT.ReactionPerLevel", "points", "4"),
            ("COMBAT.ReactionAPRatio", "ratio", ".25"), ("COMBAT.ReactionLockSec", "ms", ".5"), ("COMBAT.FogRadiusCm", "cm", "250"), ("COMBAT.FogSec", "ms", "3"),
            ("COMBAT.FogIntervalSec", "ms", "1"), ("COMBAT.ConductRadiusCm", "cm", "450"), ("COMBAT.ConductSlow", "ratio", ".3"),
            ("COMBAT.ConductSlowSec", "ms", "1.5"), ("COMBAT.OverloadRadiusCm", "cm", "200"),
            ("COMBAT.ShockSec", "ms", "4"),
            ("COMBAT.ShockRatio", "ratio", ".5"),
            ("COMBAT.ShockSplashRadiusCm", "cm", "350"),
            ("COMBAT.ChillSec", "ms", "4"),
            ("COMBAT.ChillAttackSlow", "ratio", ".25"),
            ("COMBAT.ChillMoveSlow", "ratio", ".15"),
            ("COMBAT.RotSec", "ms", "4"),
            ("COMBAT.RotHealCut", "ratio", ".25"),
            # Phase 2C 馊掉: a live rot halves every new shield.
            ("COMBAT.RotShieldCut", "ratio", ".5"),
            ("COMBAT.RotPerSec", "points", "3"),
            ("COMBAT.RotAPRatioPerSec", "ratio", ".03"),
            ("COMBAT.ElementSkillRatio", "ratio", ".5"),
            ("COMBAT.BurnSkillRatioPerSec", "ratio", ".08"),
            ("COMBAT.RotSkillRatioPerSec", "ratio", ".05"),
            ("COMBAT.RotTickSec", "ms", ".5"),
            ("COMBAT.PushSec", "ms", ".12"),
            # Phase 2C combat grammar: the heavy-move commitment windows by carrier, the wall pin and the passive push floor.
            ("COMBAT.CommitProjectileSec", "ms", ".35"), ("COMBAT.CommitGroundSec", "ms", ".45"), ("COMBAT.CommitLockSec", "ms", ".5"),
            # Review1-A: only a push or pull of at least 320 cm commits (decoupled from the 150 cm threat look).
            ("COMBAT.CommitDisplaceCm", "cm", "320"), ("COMBAT.PinMinRemainingCm", "cm", "80"), ("COMBAT.PinSec", "ms", ".25"), ("COMBAT.PinImpact", "points", "30"),
            ("COMBAT.PinImpactADRatio", "ratio", ".3"), ("COMBAT.PassivePushKeepFloor", "ratio", ".58"),
            # Mechanics phase 2: the baseline wall rebound and body carry, a wall's rise, the spring trap launch, a dash on a wall.
            ("COMBAT.WallReboundRatio", "ratio", ".2"), ("COMBAT.BodyCarryRatio", "ratio", ".25"), ("COMBAT.WallRiseSec", "ms", ".3"),
            ("COMBAT.TrapLaunchCm", "cm", "200"), ("COMBAT.TrapLaunchSec", "ms", ".2"), ("COMBAT.DashWallStrikeADRatio", "ratio", "1"),
            ("COMBAT.WallShoulderSec", "ms", ".12"), ("COMBAT.KnockEndSpeedRatio", "ratio", ".6"), ("COMBAT.BoardEdgeOnRatio", "ratio", ".2"),
            # Phase 2E pre-input tails: a press inside a cooldown's last 0.2 s or a hard control's last 0.25 s waits and fires.
            ("COMBAT.PreInputCooldownTailSec", "ms", ".3"), ("COMBAT.PreInputControlTailSec", "ms", ".25"),
            ("COMBAT.ConductRatio", "ratio", "1.5"),
            ("COMBAT.OverloadRatio", "ratio", "1.5"),
            ("COMBAT.MeltRatio", "ratio", "2"),
            ("COMBAT.MethaneRatio", "ratio", "1.5"),
            ("COMBAT.MethaneRadiusCm", "cm", "250"),
            ("COMBAT.FreezeRootSec", "ms", "1.2"),
            ("COMBAT.FermentRotSec", "ms", "8"),
            ("COMBAT.FermentHealCut", "ratio", ".6"),
            ("COMBAT.ShatterSkillDamage", "ratio", ".5"),
            ("COMBAT.ShatterSec", "ms", "4"),
            ("COMBAT.CorrodeBreachSec", "ms", "6"),
            ("COMBAT.FrostbiteAttackSlow", "ratio", ".4"),
            ("COMBAT.FrostbiteSec", "ms", "4"),
            ("COMBAT.BagKickCm", "cm", "400"),
            ("GROUND.PuddleRadiusCm", "cm", "180"),
            ("GROUND.PuddleSec", "ms", "6"),
            ("GROUND.PuddleTickSec", "ms", ".5"),
            ("GROUND.IceRadiusCm", "cm", "180"),
            ("GROUND.IceSec", "ms", "5"),
            ("GROUND.IceAccelScale", "ratio", ".5"),
            ("GROUND.IceDisplacementScale", "ratio", "1.5"),
            ("GROUND.FireRadiusCm", "cm", "180"),
            ("GROUND.FireSec", "ms", "4"),
            ("GROUND.FireTickSec", "ms", "1"),
            ("GROUND.MiasmaRadiusCm", "cm", "200"),
            ("GROUND.MiasmaSec", "ms", "4"),
            ("GROUND.MiasmaTickSec", "ms", ".5"),
            ("GROUND.FieldRadiusCm", "cm", "180"),
            ("GROUND.FieldSec", "ms", "4"),
            ("GROUND.FieldTickSec", "ms", ".5"),
            ("GROUND.FieldRatio", "ratio", "0.15"),
            # P4-D street props (approved).
            ("PROP.PushThroughKeep", "ratio", "0.7"), ("PROP.HydrantWetRadiusCm", "cm", "250"), ("PROP.HydrantPuddleSec", "ms", "4"),
            ("PROP.OverloadFuseSec", "ms", ".65"), ("PROP.OverloadRadiusCm", "cm", "300"), ("PROP.CoolerIceRadiusCm", "cm", "300"),
            ("PROP.CoolerIceSec", "ms", "4"), ("PROP.CoolerOrbMomentum", "momentum", "20"), ("PROP.CaptureClearCm", "cm", "900"),
            ("PROP.DeliveryClearCm", "cm", "600"), ("PROP.BridgeClearWidthCm", "cm", "500"),
            ("PROP.LayoutKeepClearCm", "cm", "800"), ("PROP.LayoutLaneClearCm", "cm", "600"),
            ("CARDS.VocabWeight", "ratio", "1.2"),
            ("CARDS.OfferScoreWeight", "ratio", ".2"),
            ("SHOP.VocabWeight", "ratio", "1.8"),
        ):
            expected[key] = (unit, value)
        for key, value in (
            ("XP.BaseToNext", 110), ("XP.IncreasePerLevel", 43), ("XP.SteepFromLevel", 11), ("XP.SteepExtraPerLevel", 49), ("XP.TailFromLevel", 14), ("XP.TailExtraPerLevel", 602),
            ("TURF.WinScore", 2), ("TURF.SprayPoints", 1), ("TURF.SprayPointCap", 3),
            ("SHOWDOWN.KillPoints", 2), ("SHOWDOWN.RespawnGateKeepCount", 2),
            ("EMPOWER.Enabled", 0), ("EMPOWER.SkillHitTargets", 3), ("EMPOWER.DashContactCap", 3), ("EMPOWER.ExtraCount", 2),
            ("EMPOWER.ElementFireBurnStacks", 3),
            ("REWARD.PlayerXP.Base", 75), ("REWARD.PlayerXP.PerLevel", 22), ("REWARD.BountyXP", 150), ("REWARD.BountyCardOffer", 3), ("AI.RetryPolicy.MaxAttempts", 3),
            ("REWARD.BountyPoints", 3), ("REWARD.AssistPoints", 1), ("REWARD.KillPointsPerSegment", 5), ("REWARD.BossStatPoints", 2),
            ("REST.BuildOffers", 1), ("REST.MechanismOffers", 1), ("CARDS.SellPoints", 2),
            ("CARDS.HitGrowthContenderProgress", 2), ("CARDS.HitGrowthMonsterProgress", 1),
            ("RUNE.MapCount", 3),
            ("FIELD.SpawnPoolMin", 18), ("FIELD.MapRecoveryCount", 10),
            ("CAMP.ReturnDeadEndPlans", 3), ("CAMP.MidCards", 0), ("CAMP.UpperCards", 1), ("CAMP.HighCards", 1), ("CAMP.EliteCards", 2), ("CAMP.AncientCards", 2),
            ("CAMP.CardBaseLevel", 4), ("CAMP.CardLevelsPerStage", 1), ("CAMP.GrowthStagesPerSegment", 3), ("CAMP.GrowthMaxStage", 10), ("AIRDROP.RewardXP", 260), ("AIRDROP.RewardXPF2", 440), ("AIRDROP.RewardXPF3", 620), ("AIRDROP.RewardPoints", 2),
            ("CAMP.UpperOpenSegment", 2), ("CAMP.EliteOpenSegment", 3), ("CAMP.AncientOpenSegment", 3),
            ("CAMPMARK.HighPoints", 1), ("CAMPMARK.ElitePoints", 2), ("COMMISSION.FirstSegment", 2), ("COMMISSION.BaseXP", 225),
            ("LEADER.MinLevel", 5),
            ("COMBAT.BreachMaxStacks", 5), ("COMBAT.BurnMaxStacks", 5), ("COMBAT.OverloadBreachStacks", 2),
            ("COMBAT.ShockEveryNthHit", 3), ("COMBAT.MethaneBurnStacks", 2), ("COMBAT.CorrodeBreachStacks", 3), ("GROUND.FireBurnStacks", 1), ("GROUND.MaxPerOwner", 6), ("GROUND.MaxTotal", 40), ("PROP.OverloadBurnStacks", 1), ("PROP.LayoutCount", 14),
            ("GROWTH.OpeningPoints", 3), ("GROWTH.PointsPerLevel", 3), ("GROWTH.MaxLevelPointsXP", 1500), ("GROWTH.MaxLevelPoints", 1),
            # Phase 2D: the overflow ladder (1,500 / 3,000 / 4,500 ...), the AI's own point value, the headline events, the
            # camp rotation, the bounty pool and the commission points.
            ("GROWTH.MaxLevelPointsXPStep", 1500), ("AI.MaxLevelPointXP", 750),
            ("OBJECTIVE.FlagRewardXP", 300), ("OBJECTIVE.FlagOrbs", 2), ("OBJECTIVE.ArenaRewardXP", 550), ("OBJECTIVE.ArenaPointsMin", 5),
            ("OBJECTIVE.ArenaPointsMax", 7), ("OBJECTIVE.ArenaFloorPoints", 2), ("OBJECTIVE.EscortPoints", 4), ("OBJECTIVE.EscortRewardXP", 680),
            ("OBJECTIVE.EscortOrbs", 3), ("OBJECTIVE.EscortExpireOrbs", 2), ("BOSS.Orbs", 4), ("BOSS.OrbPickLimit", 2), ("ORB.PointOrbPoints", 1), ("FIELD.EventPointSoftCap", 6),
            ("CAMP.ActivePerSegment", 32), ("CAMP.ActiveMinHigh", 4), ("CAMP.ActiveQuadrantUpper", 1), ("CAMP.ActiveQuadrantLower", 2),
            ("REWARD.BountyMaxPoints", 5), ("REWARD.BountyAssistPoints", 2), ("COMMISSION.ElitePoints", 2), ("COMMISSION.MidPoints", 1),
            # Review1-C: 95 XP per bounty pool point to each bounty assister (pending PO confirmation); catch-up from 3 levels behind.
            ("REWARD.BountyAssistXPPerPoint", 65), ("REWARD.CatchupXPMinLevelGap", 3),
            # Issue #287 spec §10-§11 (P6) counts.
            ("LIFE.SpawnChoiceCount", 3), ("OBJECTIVE.FlagPoints", 2), ("OBJECTIVE.ArenaPoints", 3),
            # 淫人王 (docs/brawl): the seven-round arena mode's counts.
            ("BRAWL.Rounds", 7), ("BRAWL.FirstLevel", 4), ("BRAWL.LevelsPerRound", 2), ("BRAWL.OffersPerRound", 2), ("BRAWL.KillPoints", 2), ("BRAWL.AssistPoints", 1), ("BRAWL.CrownKillPoints", 4), ("BRAWL.FinalLeaderLives", 3), ("BRAWL.FinalLeaderSeats", 2), ("BRAWL.FinalLives", 2), ("BRAWL.DefaultOpponents", 5),
            ("OBJECTIVE.ArenaEntrantsPerPoint", 2),
            ("DAILY.VoteCandidates", 3), ("COMBAT.CreationLiveCap", 3), ("DAILY.PinballBounceCount", 1), ("DAILY.GrowMaxStacks", 10), ("AFFIX.FridgePoints", 1),
            ("AFFIX.BonusPoints", 2), ("AFFIX.AuditSkillPointsMax", 1), ("AFFIX.AuditPoints", 1), ("EXPLORE.LockerCount", 4),
            ("EXPLORE.LockerPoints", 1), ("EXPLORE.PeddlerPoints", 2), ("EXPLORE.ColdLockerRewardXP", 550), ("EXPLORE.ColdLockerPoints", 2),
            ("GROWTH.MilestoneTier1Points", 13), ("GROWTH.MilestoneTier2Points", 26), ("GROWTH.MilestoneTier3Points", 39),
            ("MILESTONE.PickpocketStacks", 2), ("MILESTONE.PickpocketOverheatStacks", 1), ("CHASE.BoostSlowWards", 1),
            # Phase 2F 终局 AI: ≥2 rivals on the main route make a carrier detour, ≥2 brawling on the bridge send others by the side.
            ("AI.RouteBlockCount", 2), ("AI.BridgeBrawlCount", 2),
            # Spec §3.8, §3.12 and §13 (P2): card capacity, offers, rerolls, lock, vocabulary weight, the chain guard and the AI.
            ("CARDS.CapacityBase", 6), ("CARDS.LevelsPerSlot", 1), ("CARDS.OfferSize", 3), ("CARDS.FreeRerolls", 3),
            ("CARDS.RerollsPerRest", 1), ("CARDS.RerollWeightFade", 2),
            ("CHAIN.MaxDepth", 16), ("CHAIN.MaxEffectsPerStep", 256), ("AI.CardVocabScore", 2), ("AI.RecipeScore", 2), ("AI.RecipeCompleteScore", 5), ("AI.LeaderHuntMaxLevelGap", 5), ("AI.BreakoutCardScore", 5),
            # Spec §3.13, §6.5 and §13 (P5): offer skips, the rest shop (in stat points), chain ends and the AI's skip.
            ("CARDS.SkipPoints", 2), ("CARDS.OfferEveryLevels", 2), ("SHOP.CardSlots", 4), ("SHOP.VocabCardSlots", 2), ("SHOP.CardPrice", 5), ("SHOP.RefreshPrice", 0), ("SHOP.RefreshStep", 1), ("SHOP.SkillPointPrice", 5), ("SHOP.SkillPointMaxPerMatch", 2), ("CHAIN.MinKeySteps", 3),
        ):
            expected[key] = (None, value)
        expected["COMBO.StepRatios"] = ("ratio", (".75", ".75", "1.1"))
        expected["AIRDROP.LandSec"] = ("ms", ("45", "124", "240", "345", "495", "626"))
        expected["MATCH.FieldSegmentSec"] = ("ms", ("180", "240", "300"))
        expected["SHOWDOWN.SprayRatchetSec"] = ("ms", ("3", "6"))
        # Phase 2B 热点选牌加权: the plan's two examples (弹球机局重击/筑墙, 技能不要钱局回春/护盾).
        expected["AI.HotspotCards"] = ("table", (
            {"hotspot": "pinball", "vocab": ("knockback", "wall_impact"), "cards": ("build_heavy", "build_wall"), "score": 3},
            {"hotspot": "free_skills", "vocab": ("heal", "shield"), "cards": ("build_guard", "build_mend"), "score": 3}))
        self.assertEqual(set(self.data["parameters"]), set(expected))
        for key, (unit, value) in expected.items():
            if unit == "table":
                self.assertEqual(tuple(self.catalog.parameter(key)), value)
                continue
            with self.subTest(key=key):
                actual = self.catalog.parameter(key)
                if unit is None and type(value) is tuple:
                    self.assertEqual(tuple(actual), value)
                elif unit is None:
                    self.assertIs(type(actual), int)
                    self.assertEqual(actual, value)
                elif type(value) is tuple:
                    self.assertEqual([row["unit"] for row in actual], [unit] * len(value))
                    self.assertEqual([amount(row) for row in actual], [Fraction(item) for item in value])
                else:
                    self.assertEqual(actual["unit"], unit)
                    self.assertEqual(amount(actual), Fraction(value))

    def test_explicit_formulas_and_fixed_product_policies(self):
        self.assertEqual(self.data["formulas"]["AttackMoveAcquireRadius"], "MinVisionTwiceAttackRange")
        self.assertEqual(self.data["formulas"]["Resistance"], "PointsOverScalePlusPoints")
        self.assertEqual(self.data["formulas"]["ResourceMaxChange"], "FloorFinalRatioRejectAliveUnderflow")
        self.assertEqual(amount(self.data["formulas"]["ResistanceScale"]), 100)
        self.assertEqual(amount(self.data["formulas"]["HasteScale"]), 100)
        self.assertEqual(self.data["policies"]["RootBlocks"], ("Move", "Dash"))
        self.assertEqual(self.data["policies"]["CampAggroTrigger"], "ConfirmedCombatHit")
        self.assertEqual(self.data["policies"]["MissingSourceCooldown"], "ContinueServerTime")
        self.assertEqual(min(amount(self.catalog.parameter("VISION.RadiusCm")),
                             2 * amount(self.catalog.parameter("UNIT.BasicAttackRangeCm"))), 500)

    def test_respawn_protection_is_display_metadata_not_an_effect_or_duration_change(self):
        ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
        self.assertEqual(ids["statuses"], {"root": 1, "shield": 2, "camp_returning": 3, "respawn_protection": 4,
                                           "slow": 5, "stat_boost": 6, "exposed": 9,
                                           "taunt": 10, "disarm": 12, "stun": 13, "empowered": 14,
                                           "knockback": 20, "silence": 25, "burn": 26,
                                           "attack_slowed": 27, "wet": 30, "electrified": 31, "braced": 32,
                                           "camp_enraged": 34, "camp_guarding": 35, "chilled": 36, "rotten": 37,
                                           "control_guarded": 38, "push_resist": 39, "flop_ready": 40, "lock_free": 41,
                                           "juggled": 42, "shattered": 43, "tethered": 44})
        self.assertFalse({"root", "taunt", "silence", "recast", "brace", "parry_stance", "fan", "channel_cone",
                          "cordon_line", "timed_stat_bonus"} & set(ids["effect_ops"]))
        self.assertEqual((ids["effect_ops"]["damage"], ids["effect_ops"]["dash"], ids["effect_ops"]["heal"]), (1, 8, 280))
        entries = [row for row in self.data["display"] if row["id"] == "respawn_protection"]
        self.assertEqual(len(entries), 1)
        self.assertEqual({key: value for key, value in entries[0].items() if not key.endswith("_text")}, {
            "id": "respawn_protection", "namespace": "DemoContent",
            "name_key": "respawn_protection.name", "description_key": "respawn_protection.description",
            "icon_id": "icon_respawn_protection"})
        self.assertEqual(entries[0]["name_text"], "复活保护")
        self.assertEqual(self.catalog.parameter("LIFE.ProtectionSec"), {"unit": "ms", "ms": 3000})
        for row in self.data["abilities"]:
            self.assertNotIn("respawn_protection", {effect["op"] for effect in content.all_effects(row)})

    def test_display_names_are_the_approved_fog_harbor_names(self):
        # #111 雾港 v2 entry names (CONTENT_AND_BALANCE 3.2/4/5/6.2/12.5); #148 status names use generic game terms.
        self.assertFalse([row["id"] for row in self.data["display"] if re.search(r"_(2a|2b|3a1|3a2|3b1|3b2)$", row["id"])])
        self.assertEqual({row["id"]: row["name_text"] for row in self.data["display"]}, {
            "character_demo": "脆皮大学生",
            "stat_physique": "体格", "stat_thick_skin": "脸皮", "stat_strength": "力道", "stat_brains": "脑力", "stat_agility": "身手",
            # Spec §7 P2 cards.
            **{identity: frame[0] for identity, frame in CARD_FRAMES.items()},
            **CRAFTED_NAMES, **{identity: frame[0] for identity, frame in BUILD_FRAMES.items()}, **RECIPE_NAMES,
            "monster_scavenger": "叼烟的街口马仔", "monster_guardian": "光膀收账佬", "monster_dean": "画饼老板",
            "monster_advisor": "雾港地头蛇",
            "monster_promoter":"贴牛皮癣的飞仔", "monster_courier":"偷外卖的摩的佬", "monster_agent":"放高利贷的打手", "monster_guard":"看场子的门神",
            "monster_auditor":"收保护费的二当家", "monster_client":"码头赌档老千", "monster_director":"走私船大飞哥",
            "monster_final_client":"黑市大庄家", "monster_property":"霸占码头的包租公",
            "monster_rider":"炸街鬼火仔", "monster_debt_runner":"上门收数的烂仔", "monster_tout":"夜市拉客的黄牛党",
            "monster_cook":"地下药厂的毒师", "monster_dumper":"偷排废料的化工佬", "monster_fumigator":"戴防毒面具的清道夫",
            "camp_enraged":"同事离职", "camp_guarding":"正面防守",
            "root": "定身", "shield": "护盾", "camp_returning": "回位", "respawn_protection": "复活保护",
            "slow": "减速", "stat_boost": "增益", "exposed": "破防",
            "taunt": "嘲讽", "disarm": "缴械", "stun": "眩晕", "empowered": "强化普攻",
            "knockback": "击退", "silence": "沉默", "burn": "灼烧", "attack_slowed": "攻速降低",
            "wet": "潮湿", "electrified": "感电", "braced": "顶着揍中", "chilled": "冻", "rotten": "馊",
            "control_guarded": "控制抵挡", "push_resist": "扎马步中", "flop_ready": "碰瓷中", "lock_free": "甩锁",
            "juggled": "颠球", "shattered": "碎冰中", "tethered": "连体中",
        })
        self.assertIn("「来打老子啊」", next(row for row in self.data["display"] if row["id"] == "taunt")["description_text"])
        for row in self.data["display"]:
            with self.subTest(identity=row["id"]):
                self.assertEqual(row["namespace"], "DemoContent")
                self.assertTrue(row["description_text"])
                self.assertIsNone(content.DISPLAY_DESCRIPTION_DIGIT.search(row["description_text"]))
                self.assertIsNone(content.DISPLAY_TEXT_FORBIDDEN.search(row["description_text"]))
                # #148: rule text names attributes, resources, damage, statuses, the basic attack and the dash generically.
                self.assertEqual([term for term in RETIRED_RULE_TERMS if term in row["description_text"]], [])
                # #198: cards have one line; actives and stats read their numbers from placeholders.
                self.assertFalse({"advanced_key", "advanced_text"} & set(row))
                if row["id"] in CRAFTED_NAMES or row["id"] in STAT_POINTS:
                    self.assertIn("[", row["description_text"])
                if row["id"] in CARD_FRAMES:
                    self.assertEqual(row["icon_id"], "icon_" + row["id"])
    def test_respawn_protection_requires_exact_display_keys_without_runtime_state(self):
        author = content.parse_json((content.ROOT / content.CONTENT_SOURCE).read_bytes(), "content author")
        schema = content.AuthorSchema(content.parse_json((content.ROOT / content.SCHEMA_SOURCE).read_bytes(), "content schema"))
        ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
        schema.validate(author)
        projected = content.project_author(schema, author)
        projected["display"] = [row for row in projected["display"] if row["id"] != "respawn_protection"]
        with self.assertRaisesRegex(content.ContentError, "DisplayReference"):
            content.validate_definitions(projected, ids)
        projected = content.project_author(schema, author)
        projected["display"].append(dict(next(row for row in projected["display"] if row["id"] == "respawn_protection")))
        with self.assertRaisesRegex(content.ContentError, "DuplicateId"):
            content.validate_definitions(projected, ids)
        for field in ("name_key", "description_key", "icon_id"):
            projected = content.project_author(schema, author)
            next(row for row in projected["display"] if row["id"] == "respawn_protection")[field] = "unresolved_reference"
            with self.subTest(field=field), self.assertRaisesRegex(content.ContentError, "DisplayReference"):
                content.validate_definitions(projected, ids)
        for field in ("ExpiresAtServerMs", "RespawnAt", "Life", "BodyIdentity", "Source"):
            candidate = content.parse_json((content.ROOT / content.CONTENT_SOURCE).read_bytes(), "content author")
            next(row for row in candidate["display"] if row["id"] == "respawn_protection")[field] = 1
            with self.subTest(field=field), self.assertRaisesRegex(content.ContentError, "UnknownField"):
                schema.validate(candidate)

    def test_respawn_protection_native_mapping_rejects_omission_alias_and_renumbering(self):
        for change in (
            lambda statuses: statuses.pop("respawn_protection"),
            lambda statuses: statuses.update(respawn_protection=3),
            lambda statuses: statuses.update(respawn_protection=5),
            lambda statuses: statuses.update(respawn_protection=True),
            lambda statuses: statuses.update(unknown_protection=statuses.pop("respawn_protection")),
        ):
            ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
            change(ids["statuses"])
            with self.subTest(statuses=ids["statuses"]), self.assertRaises(content.ContentError):
                content.validate_native_ids(content.ROOT, ids)

    def test_all_crafted_delivery_values(self):
        # Every ability is a crafted delivery row of one slot carrying one value set at G=1; a slot's rows share its family.
        # Phase 2A slot skeletons on each delivery's frame: Q 4.0 s / 20 momentum (x0.8 / x0.8) with its windup -15% (whole ms
        # down), W 5.5 s / 25 (x1.1 / x1) with reach and radii +12%, E 8.0 s / 35 (x1.6 / x1.4); a delivery keeps its own premium.
        # 2026-12-20 numbers review: W's blank damage (base and AP ratio) x1.3, E's x1.8, so each slot's damage keeps up with its
        # cooldown and cost.
        skeletons = {"q": (r(".8"), r(".8"), r(".85"), 1), "w": (r("1.1"), 1, 1, r("1.12")), "e": (r("1.6"), r("1.4"), 1, 1)}
        damage_shares = {"q": 1, "w": r("1.3"), "e": r("1.8")}
        for identity in CRAFTED_NAMES:
            delivery = identity.split("_", 2)[2]
            mode, reach, windup, momentum, cooldown = CRAFT_FRAMES[delivery]
            cooldown_share, momentum_share, windup_share, reach_share = skeletons[identity[6]]
            cooldown, momentum = cooldown * cooldown_share, momentum * momentum_share
            windup = Fraction(math.floor(windup * windup_share * 1000), 1000)
            reach = None if reach is None else reach * reach_share
            damage_share = damage_shares[identity[6]]
            effects = [(op, {key: value * reach_share if key in ("radius", "inner_radius")
                             else value * damage_share if op == "damage" and key in ("base", "ap_ratio") else value
                             for key, value in terms.items()})
                       for op, terms in CRAFT_EFFECTS[delivery]]
            with self.subTest(identity=identity):
                row = self.catalog.definition(identity)
                self.assertFalse({"ranks", "branches", "opening", "crafted", "kind", "draftable"} & set(row))
                self.assertEqual((row["target"]["mode"], amount(row["windup"]), row["cooldown_family"]),
                                 (mode, windup, "cd_" + identity[:7]))
                self.assertEqual(amount(row["target"]["range"]) if "range" in row["target"] else None, reach)
                self.assertEqual((amount(row["momentum_cost"]), amount(row["cooldown"])), (momentum, cooldown))
                self.assertEqual([(effect["op"], author_units(effect)) for effect in row["effects"]], effects)
        bolt = self.catalog.definition("craft_q_directional")["target"]
        self.assertEqual((amount(bolt["projectile_radius"]), amount(bolt["projectile_speed"])), (55, 4000))
        wide = self.catalog.definition("craft_w_directional")["target"]
        self.assertEqual(amount(wide["projectile_radius"]), r("61.6"))

    def test_progression_fields(self):
        # Q, W and E open in the rests R0-R2 (no level opens a slot).
        self.assertEqual(set(self.data["progression"]), {"max_level", "active_slots", "xp_start", "xp_thresholds", "xp_to_next"})

    def test_all_cards_in_native_order(self):
        self.assertEqual([row["id"] for row in self.data["cards"]],
                         sorted([*CARD_FRAMES, *BUILD_FRAMES], key=lambda identity: self.catalog.definition(identity)["native_id"]))
        self.assertEqual([row["id"] for row in self.data["recipes"]], list(RECIPE_NAMES))
        # PO 2026-12-09: every recipe has a real effect (no name-only recipe). Phase 2E reuses the nine ids then removed for
        # two-card recipes built from existing operations; none of them names a card the next subtask reworks.
        for row in self.data["recipes"]:
            with self.subTest(recipe=row["id"]):
                self.assertTrue(row["effects"] and all("opcode" in effect for effect in row["effects"]))
                self.assertNotIn("craft_cost", {effect["op"] for effect in row["effects"]})
        reworked = {"build_rapid_fire", "build_hot_hand", "build_flop", "build_hit_back", "build_iron_head", "build_refresh",
                    "build_tonnage", "build_mend", "card_punch_heal", "card_crowd_hit", "build_quick_brain", "build_juggle",
                    "card_kill_streak", "card_muscle_memory", "card_practice"}
        for row in self.data["recipes"][20:30]:
            with self.subTest(recipe=row["id"]):
                self.assertEqual(len(row["cards"]), 2)
                self.assertFalse(reworked & {entry["card"] for entry in row["cards"]})
        # Phase 4 P4-A: the physique and thick-skin pairs the approved plan names (腐骨重拳 deliberately takes 吨位碾压).
        self.assertEqual({row["id"]: tuple(entry["card"] for entry in row["cards"]) for row in self.data["recipes"][30:34]},
                         {"recipe_night_market": ("build_wall", "build_shove_through"),
                          "recipe_rotten_fist": ("build_rot", "build_tonnage"),
                          "recipe_shakedown": ("build_leash", "build_guard"),
                          "recipe_thorn_ball": ("card_live_wire", "card_spiky_hide")})
        # The 2026-12-18 expansion, with the delivery each one needs.
        self.assertEqual({row["id"]: (row["delivery"], tuple(entry["card"] for entry in row["cards"])) for row in self.data["recipes"][34:]},
                         {"recipe_ping_pong": ("DirectionProjectile", ("build_boomerang", "build_bouncy")),
                          "recipe_strike": ("DirectionProjectile", ("build_bowling", "build_bulldozer")),
                          "recipe_matryoshka": ("GroundPoint", ("build_gift", "build_unpack")),
                          "recipe_mountain_cow": ("any", ("build_charge", "build_ap_push")),
                          "recipe_double_harpoon": ("DirectionProjectile", ("build_hook", "build_heavy", "build_snare")),
                          "recipe_debt_collector": ("Unit", ("build_tab", "build_desperado")),
                          "recipe_pursuit": ("Unit", ("build_on_my_way", "build_juggle")),
                          "recipe_fake_fall": ("Self", ("build_flop", "build_hit_back")),
                          "recipe_get_lost": ("body", ("card_third_shove", "card_head_down")),
                          "recipe_ice_drift": ("body", ("card_ice_trail", "card_skate_blade"))})
        # The expansion adds no stun of its own: 连环叉 keeps 鱼叉's crash, 碎冰 and 腐骨重拳 lost theirs.
        effects = {row["id"]: {effect["op"] for effect in row["effects"]} for row in self.data["recipes"]}
        self.assertFalse([identity for identity in list(effects)[34:] if "stun" in effects[identity]])
        self.assertFalse([identity for identity in ("recipe_shatter", "recipe_rotten_fist") if "stun" in effects[identity]])
        # The body recipes (their two body cards sit on the body; LDSkillCraft::BodyRecipes).
        self.assertEqual([row["id"] for row in self.data["recipes"] if row["delivery"] == "body"],
                         ["recipe_thorn_ball", "recipe_get_lost", "recipe_ice_drift"])
        self.assertGreaterEqual(len({entry["card"] for row in self.data["recipes"] for entry in row["cards"]}), 34)
        for identity, (_, form, kind) in BUILD_FRAMES.items():
            self.assertEqual((self.catalog.definition(identity)["form"], self.catalog.definition(identity)["type"]), (form, kind))
        previous = 199
        for identity, (_, form, kind) in CARD_FRAMES.items():
            with self.subTest(identity=identity):
                row = self.catalog.definition(identity)
                self.assertTrue(previous < row["native_id"] <= 420)
                previous = row["native_id"]
                self.assertEqual((row["form"], row["type"]), (form, kind))
                self.assertTrue(1 <= len(row["vocab"]) <= 4 and set(row["vocab"]) <= set(content.CARD_VOCAB))
                self.assertEqual("choose_element" in row, identity == "card_live_wire")
        self.assertEqual(len(CARD_FRAMES), 52)

    def test_five_stat_card_split(self):
        # Phase 4 P4-A: 115 stable ids re-homed to 31:25:21:19:19 (brains, agility, strength, thick skin, physique).
        split = collections.Counter(row["stat"] for row in self.data["cards"])
        self.assertEqual(split, {"stat_brains": 31, "stat_agility": 25, "stat_strength": 21, "stat_thick_skin": 19,
                                 "stat_physique": 19})
        homes = {row["id"]: row["stat"] for row in self.data["cards"]}
        for identity in ("build_rot", "build_wall", "build_bulldozer", "build_charge", "build_leap", "build_double_stall",
                         "build_all_in", "build_tonnage", "build_shove_through"):
            self.assertEqual(homes[identity], "stat_physique", identity)
        for identity in ("card_live_wire", "build_leash", "build_turf", "build_drain", "build_demolish", "build_guard",
                         "build_shield_strike", "card_spiky_hide"):
            self.assertEqual(homes[identity], "stat_thick_skin", identity)
        self.assertEqual(homes["build_no_loitering"], "stat_agility")

    def test_retired_content_ids_stay_reserved_and_absent(self):
        ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
        self.assertEqual(ids["retired_ranges"]["abilities"], [[0, 136]])
        self.assertFalse([identity for identity in ids["abilities"] if not identity.startswith("craft_")])
        self.assertEqual(ids["retired_ranges"]["stats"], [[0, 26]])
        self.assertIn([28, 29], ids["retired_ranges"]["statuses"])
        self.assertFalse({"attributes"} & set(ids) | {"attributes"} & set(ids["retired_ranges"]))
        self.assertFalse({"active_sock_shot", "active_account_banned", "active_dirty_puddle", "active_apology_slide"} & set(ids["abilities"]))
        self.assertFalse([identity for identity in ids["abilities"] if identity.startswith("passive_") or identity == "active_cower"])
        self.assertFalse({"cowering", "contact_guard"} & set(ids["statuses"]))
        self.assertNotIn("STAT.AbilityCritMultiplier", self.data["parameters"])
        self.assertEqual(next(row for row in self.data["display"] if row["id"] == "character_demo")["description_text"],
                         "已成年，一碰就碎但嘴很硬。开局只会普攻；升级攒属性点、挑技能、抽牌。")
        self.assertFalse([row["id"] for row in self.data["display"]
                          if row["id"].startswith(("passive_", "attr_", "opening_")) or row["id"] == "active_cower"])

    def test_camp_perception_fits_inside_vision(self):
        # #97: a camp member's perception (its leash) beyond VISION.RadiusCm would fault the camp decision at T=0.
        author = content.parse_json((content.ROOT / content.CONTENT_SOURCE).read_bytes(), "content author")
        schema = content.AuthorSchema(content.parse_json((content.ROOT / content.SCHEMA_SOURCE).read_bytes(), "content schema"))
        ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
        schema.validate(author)
        projected = content.project_author(schema, author)
        guardian = next(row for row in projected["camps"]["monsters"] if row["id"] == "monster_guardian")
        guardian["leash_radius"].update(numerator=1450, denominator=1)
        content.validate_definitions(projected, ids)
        with self.assertRaisesRegex(content.ContentError, "InvalidGeometry"):
            content.validate_numbers(projected)

    def test_grown_skill_bases_fit_inside_int64_at_the_top_level(self):
        # #147/#198: a base that fits ungrown but overflows once grown for the top level is refused at import,
        # never served as a missing value set.
        author = content.parse_json((content.ROOT / content.CONTENT_SOURCE).read_bytes(), "content author")
        schema = content.AuthorSchema(content.parse_json((content.ROOT / content.SCHEMA_SOURCE).read_bytes(), "content schema"))
        ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
        schema.validate(author)
        projected = content.project_author(schema, author)
        content.validate_definitions(projected, ids)
        bolt = next(row for row in projected["abilities"] if row["id"] == "craft_q_directional")
        bolt["effects"][0]["base"]["p2"] = 6 * 10 ** 14
        with self.assertRaises(content.ContentError):
            content.validate_numbers(projected)

    def approved_projection_inputs(self):
        author = content.parse_json((content.ROOT / content.CONTENT_SOURCE).read_bytes(), "content author")
        schema = content.AuthorSchema(content.parse_json((content.ROOT / content.SCHEMA_SOURCE).read_bytes(), "content schema"))
        ids = content.parse_json((content.ROOT / content.IDS_SOURCE).read_bytes(), "native IDs")
        schema.validate(author)
        return author, schema, ids

    def test_skill_target_and_domain_refusals(self):
        author, schema, ids = self.approved_projection_inputs()

        def ability(data, identity):
            return next(row for row in data["abilities"] if row["id"] == identity)

        def first(data, identity, op):
            return next(effect for effect in ability(data, identity)["effects"] if effect["op"] == op)

        def display(data, identity):
            return next(row for row in data["display"] if row["id"] == identity)

        for name, mutate, code in (
            ("area on a unit target", lambda d: ability(d, "craft_q_targeted")["effects"].append(
                {"op": "self_area", "radius": {"unit": "cm", "numerator": 100, "denominator": 1}}), "TargetEffectMismatch"),
            ("zero-radius area", lambda d: first(d, "craft_q_self", "self_area")["radius"].update(numerator=0), "NumericDomain"),
            ("card placeholder naming an absent effect", lambda d: display(d, "craft_q_directional").update(
                description_text="眩晕 [stun.duration] 秒。"), "CardTemplate"),
            ("stat placeholder on a delivery", lambda d: display(d, "craft_q_directional").update(
                description_text="多 [per_point.APFlat]。"), "CardTemplate"),
            ("stat card naming another stat's bonus", lambda d: display(d, "stat_strength").update(
                description_text="每点 +[per_point.APFlat]。"), "CardTemplate"),
        ):
            projected = content.project_author(schema, author)
            mutate(projected)
            with self.subTest(case=name), self.assertRaisesRegex(content.ContentError, code):
                content.validate_definitions(projected, ids)

    def test_point_bought_stats(self):
        # #198: five stats bought with points; one point adds these flat and additive-percent bonuses.
        self.assertEqual({row["id"]: row["native_id"] for row in self.data["stats"]},
                         {identity: native for identity, (native, _) in STAT_POINTS.items()})
        for identity, (_, bonuses) in STAT_POINTS.items():
            with self.subTest(identity=identity):
                row = self.catalog.definition(identity)
                self.assertEqual(set(row), {"id", "native_id", "per_point"})
                self.assertEqual({key: amount(value) for key, value in row["per_point"].items()}, bonuses)
        texts = {row["id"]: row["description_text"] for row in self.data["display"]}
        self.assertEqual(texts["stat_brains"],
                         "每点技能强度 +[per_point.APFlat]、技能急速 +[per_point.CooldownHasteFlat]、交战时劲回复 +[per_point.MomentumRegenFlat]/秒。")

    def test_expanded_skill_geometry_and_recovery_refusals(self):
        author, schema, ids = self.approved_projection_inputs()
        cases = (
            ("craft_q_ground", "ground_impact", "inner_radius", {"unit": "cm", "numerator": 221, "denominator": 1}, "InvalidGeometry"),
        )
        for identity, op, field, value, error in cases:
            projected = content.project_author(schema, author)
            row = next(item for item in projected["abilities"] if item["id"] == identity)
            effect = next(item for item in row["effects"] if item["op"] == op)
            if value is None:
                del effect[field]
            else:
                effect[field] = value
            with self.subTest(identity=identity, field=field), self.assertRaisesRegex(content.ContentError, error):
                content.validate_definitions(projected, ids)

    def test_innate_dash(self):
        # D19/D20: the innate D dash belongs to the character.
        dash = self.data["character"]["dash"]
        self.assertNotIn("momentum_cost", dash)
        self.assertEqual((dash["cooldown"]["ms"], amount(dash["distance"]), dash["duration"]["ms"]), (6000, 450, 180))

    def test_retired_mechanics_refuse_on_actives(self):
        # #198 deletes the advanced-rank changes end to end: their operations and fields no longer exist.
        author, schema, ids = self.approved_projection_inputs()
        for identity, effect in (
            ("craft_q_targeted", {"op": "execute", "ratio": {"unit": "ratio", "bp": 3000}, "hp_below": {"unit": "ratio", "bp": 5000}}),
            ("craft_q_directional", {"op": "pierce"}), ("craft_q_self", {"op": "dispel_disarm"}),
            ("craft_q_ground", {"op": "recast", "duration": {"unit": "ms", "ms": 1000}}),
            ("craft_w_self", {"op": "brace", "duration": {"unit": "ms", "ms": 1000}}),
        ):
            projected = content.project_author(schema, author)
            next(item for item in projected["abilities"] if item["id"] == identity)["effects"].append(effect)
            with self.subTest(identity=identity, op=effect["op"]), self.assertRaisesRegex(content.ContentError, "MissingHandler"):
                content.validate_definitions(projected, ids)
        for identity, op, field, value in (
            ("craft_q_ground", "ground_impact", "linger", {"unit": "s", "value": 0.5}),
            ("craft_q_directional", "damage", "basic_stacks", 2),
        ):
            candidate = content.parse_json((content.ROOT / content.CONTENT_SOURCE).read_bytes(), "content author")
            row = next(item for item in candidate["abilities"] if item["id"] == identity)
            next(item for item in row["effects"] if item["op"] == op)[field] = value
            with self.subTest(identity=identity, field=field), self.assertRaisesRegex(content.ContentError, "SchemaVariant"):
                schema.validate(candidate)

    def test_no_delivery_damage_scales_with_the_casters_max_hp(self):
        scaled = {row["id"] for row in self.data["abilities"] for effect in row["effects"]
                  if effect["op"] == "damage" and effect["max_hp_ratio"]["bp"] != 0}
        self.assertEqual(scaled, set())

    def test_self_area_damage_refuses_without_its_area(self):
        author, schema, ids = self.approved_projection_inputs()
        projected = content.project_author(schema, author)
        seethe = next(row for row in projected["abilities"] if row["id"] == "craft_q_self")
        seethe["effects"] = [effect for effect in seethe["effects"] if effect["op"] != "self_area"]
        with self.assertRaisesRegex(content.ContentError, "TargetEffectMismatch"):
            content.validate_definitions(projected, ids)

    def test_v7_contracts_reject_misplaced_mechanics(self):
        author, schema, ids = self.approved_projection_inputs()
        for identity, change in (
            ("craft_q_targeted", lambda effects: effects.pop(0)),
            ("craft_q_self", lambda effects: effects.append({"op": "stun", "duration": {"unit": "ms", "ms": 500}})),
            ("craft_q_ground", lambda effects: effects.pop(0)),
            ("craft_q_self", lambda effects: effects.append({"op": "stat_bonus", "stats": {"ADFlat": {"unit": "points", "p2": 100}}})),
        ):
            projected = content.project_author(schema, author)
            change(next(row for row in projected["abilities"] if row["id"] == identity)["effects"])
            with self.subTest(identity=identity), self.assertRaises(content.ContentError):
                content.validate_definitions(projected, ids)

    def test_monster_and_progression_values(self):
        self.assertEqual(self.data["progression"]["xp_thresholds"],
                         (0, 110, 263, 459, 698, 980, 1305, 1673, 2084, 2538, 3084, 3722, 4452, 5876, 7392, 9000))
        self.assertEqual(self.data["progression"]["xp_to_next"],
                         (110, 153, 196, 239, 282, 325, 368, 411, 454, 546, 638, 730, 1424, 1516, 1608))
        self.assertEqual((self.data["progression"]["max_level"], self.data["progression"]["active_slots"]), (16, 3))
        for identity, tier, count, hp, resist, attack, rate, windup, reach, speed, leash, grace, xp, interval in (
            ("monster_scavenger", "Low", 3, 120, 8, 14, ".80", 350, 150, 192, 900, 3000, 24, 1250),
            ("monster_rider", "Mid", 2, 630, 14, 20, ".70", 450, 160, 200, 975, 3500, 84, 1429),
            ("monster_guardian", "High", 2, 945, 20, 35, ".65", 500, 175, 208, 1050, 4000, 128, 1539),
            ("monster_cook", "Upper", 2, 1410, 25, 62, ".60", 500, 175, 208, 1050, 4000, 140, 1667),
            ("monster_advisor", "Elite", 1, 4050, 30, 189, ".60", 500, 175, 208, 1050, 4000, 395, 1667),
            ("monster_director", "Ancient", 1, 6300, 40, 273, ".55", 500, 175, 208, 1050, 4000, 700, 1819),
        ):
            row = self.catalog.definition(identity)
            self.assertEqual((row["tier"], row["count_per_camp"], row["reward_xp"]), (tier, count, xp))
            for key, expected in (("hp", hp), ("resist", resist), ("attack", attack),
                                  ("attack_speed", Fraction(rate)), ("attack_range", reach), ("move_speed", speed),
                                  ("leash_radius", leash), ("perception_radius", leash), ("collision_radius", 40)):
                self.assertEqual(amount(row[key]), expected)
            self.assertEqual((row["attack_windup"]["ms"], row["lose_target_grace"]["ms"],
                              row["attack_interval_ms"]), (windup, grace, interval))
            self.assertTrue(all(amount(row[key]) == 0 for key in ("hp_regen", "ap", "crit_chance")))

    def test_approved_boss(self):
        boss = self.data["boss"]
        self.assertEqual(boss["id"], "monster_dean")
        for key, expected in (("hp", 11000), ("resist", 30), ("attack", 210), ("attack_range", 250),
                              ("move_speed", 180), ("collision_radius", 40), ("aggro_radius", 400)):
            self.assertEqual(amount(boss[key]), expected, key)
        self.assertEqual((boss["attack_interval"]["ms"], boss["attack_windup"]["ms"], boss["attacker_memory"]["ms"],
                          boss["appear_at"]["ms"], boss["leave_at"]["ms"], boss["reward_xp"]), (1500, 500, 5000, 255000, 720000, 800))
        self.assertNotIn("approval", boss)

    def test_world_identity_and_shared_values(self):
        self.assertEqual(self.world.world["map_id"], "demo_world")
        self.assertEqual((self.world.world["schema_version"], self.world.world["projection_revision"]), (5, 5))
        self.assertEqual(content._wire_fraction(self.world.world["geometry"]["sight_sample_height_cm"], "sight"), 120)
        self.assertEqual(content._wire_fraction(self.world.world["geometry"]["camp_clearance_cm"], "clearance"), 300)

    def test_final_field_anchors(self):
        anchors = content.rows_by_id(self.world.world["anchors"], "world anchors")
        self.assertEqual(sorted(identity for identity, row in anchors.items() if row["kind"] == "FinalSpawn"),
                         [f"final_spawn_{slot}" for slot in range(8)])
        self.assertEqual(sorted(identity for identity, row in anchors.items() if row["kind"] == "FinalDelivery"),
                         ["final_delivery_0"])
        self.assertEqual(sorted(identity for identity, row in anchors.items() if row["kind"] == "FinalRespawn"),
                         [f"final_respawn_{slot}" for slot in range(5)])
        self.assertFalse([identity for identity in anchors if identity.startswith("final_turf_")])
        self.assertNotIn("final_capture", anchors)

    def test_exact_placement_and_parameter_references(self):
        placement = self.world.world["placement"]
        self.assertEqual([world.point(row, "offset") for row in placement["spawn_offsets_cm"]],
                         [(0, 0, 0), (100, 0, 0), (50, 87, 0), (-50, 87, 0), (-100, 0, 0), (-50, -87, 0), (50, -87, 0)])
        self.assertEqual(content._wire_fraction(placement["spawn_validation_radius_cm"], "envelope"), 200)
        self.assertEqual(self.world.world["parameter_refs"], (
            "AIRDROP.PickupRadiusCm", "CAMP.ResetArrivalRadiusCm", "CAPTURE.RadiusCm", "DORM.RadiusCm",
            "EXPLORE.LockerRadiusCm", "OBJECTIVE.FlagRadiusCm", "UNIT.BasicAttackRangeCm", "UNIT.CollisionRadiusCm", "VISION.RadiusCm"))

    def test_byte_provenance_and_acyclic_producer_order(self):
        self.assertEqual(self.world.world["source_sha256"], content.sha256((content.ROOT / content.WORLD_SOURCE).read_bytes()))
        self.assertEqual(self.world.world["author_schema_sha256"], content.sha256((content.ROOT / content.WORLD_SCHEMA_SOURCE).read_bytes()))
        self.assertFalse(set(world.OUTPUT_PATHS).intersection(self.world.inputs))
        self.assertFalse(set(content.OUTPUT_PATHS).intersection(self.world.inputs))
        with patch.object(content, "compile_content", side_effect=AssertionError("world depends on generated content root")):
            self.assertEqual(world.compile_world().outputs, self.world.outputs)
        self.assertEqual(set(self.world.world), {
            "schema_version", "projection_revision", "map_id", "layout_revision", "geometry_revision",
            "source_sha256", "author_schema_sha256", "approval", "geometry", "placement", "parameter_refs", "anchors"})
        self.assertNotIn(self.root_bundle.digest.hex(), self.world.outputs[content.WORLD_OUTPUT].decode("utf-8"))
        self.assertEqual(content.verify_runtime_files(content.ROOT, self.root_bundle.digest), self.root_bundle.digest)
        content.check_outputs(content.ROOT, self.root_bundle.outputs)
        world_sync.synchronize(check=True)


def wire(value):
    value = Fraction(value)
    return {"numerator": value.numerator, "denominator": value.denominator}


def vec(x, y, z=0):
    return {"x": wire(x), "y": wire(y), "z": wire(z)}


def box(x0, y0, x1, y1, z=0):
    return [vec(x0, y0, z), vec(x1, y0, z), vec(x1, y1, z), vec(x0, y1, z)]


class WorldReuseScope(unittest.TestCase):
    """reuse_binding_reports as a fresh process sees it: this module's own open scope is set aside for each test."""

    def setUp(self):
        for name, value in (("_reuse", None), ("_reuse_depth", 0)):
            patcher = patch.object(world, name, value)
            patcher.start()
            self.addCleanup(patcher.stop)
        self.validated = []

        def validate(raw):
            self.validated.append(raw)
            return {"anchors": [{"id": raw.decode("ascii")}]}, {"a": {"members": [1, 2]}}

        patcher = patch.object(world, "_validate_payload", validate)
        patcher.start()
        self.addCleanup(patcher.stop)

    def test_outside_a_scope_every_call_validates(self):
        world.validate_payload(b"one")
        world.validate_payload(b"one")
        self.assertEqual(self.validated, [b"one", b"one"])

    def test_identical_payload_validates_once_and_another_payload_validates_again(self):
        with world.reuse_binding_reports():
            first = world.validate_payload(b"one")
            self.assertIs(world.validate_payload(b"one"), first)
            other = world.validate_payload(b"two")
            self.assertEqual(self.validated, [b"one", b"two"])
            self.assertEqual((first[0]["anchors"][0]["id"], other[0]["anchors"][0]["id"]), ("one", "two"))

    def test_a_nested_scope_shares_the_cache_and_the_outermost_exit_drops_it(self):
        with world.reuse_binding_reports():
            world.validate_payload(b"one")
            with world.reuse_binding_reports():
                world.validate_payload(b"one")
            world.validate_payload(b"one")
            self.assertEqual(self.validated, [b"one"])
        self.assertIsNone(world._reuse)
        self.assertEqual(world._reuse_depth, 0)
        with world.reuse_binding_reports():
            world.validate_payload(b"one")
        self.assertEqual(self.validated, [b"one", b"one"])

    def test_a_failing_block_still_closes_its_scope(self):
        with self.assertRaises(RuntimeError), world.reuse_binding_reports():
            with world.reuse_binding_reports():
                world.validate_payload(b"one")
                raise RuntimeError("inside")
        self.assertIsNone(world._reuse)
        self.assertEqual(world._reuse_depth, 0)
        world.validate_payload(b"one")
        self.assertEqual(self.validated, [b"one", b"one"])

    def test_shared_results_are_read_only_at_every_depth(self):
        with world.reuse_binding_reports():
            payload, anchors = world.validate_payload(b"one")
            with self.assertRaises(TypeError):
                payload["anchors"] = ()
            with self.assertRaises(TypeError):
                payload["anchors"][0]["id"] = "changed"
            with self.assertRaises(TypeError):
                anchors["a"]["members"] = ()
            self.assertIsInstance(payload["anchors"], tuple)
            self.assertIsInstance(anchors["a"]["members"], tuple)

    def test_a_non_bytes_payload_is_never_cached(self):
        with world.reuse_binding_reports():
            raw = bytearray(b"one")
            world.validate_payload(raw)
            world.validate_payload(raw)
        self.assertEqual(len(self.validated), 2)


class WorldGeometryFunctions(unittest.TestCase):
    """What each world element does, on a small synthetic world instead of the current map layout."""

    @classmethod
    def setUpClass(cls):
        def polygon(identity, points, height, sight):
            return {"id": identity, "shape": "polygon", "polygon_cm": points, "height_cm": wire(height),
                    "blocks_movement": True, "blocks_sight": sight}
        blockers = [
            polygon("wall", box(-100, -1000, 100, 1000), 200, True),
            polygon("fence", box(-1000, 2000, 1000, 2020), 100, False),
            {"id": "tree", "shape": "cylinder", "center_cm": vec(-2000, -3000), "radius_cm": wire(50), "height_cm": wire(200),
             "blocks_movement": True, "blocks_sight": True},
            {"id": "high_tree", "shape": "cylinder", "center_cm": vec(2200, 300, 150), "radius_cm": wire(50),
             "height_cm": wire(200), "blocks_movement": True, "blocks_sight": True},
        ]
        elevation = {
            "level_step_cm": wire(150),
            "plateaus": [{"id": "hill_1", "level": 1, "polygon_cm": box(2000, -500, 3000, 500, 150)},
                         {"id": "hill_2", "level": 2, "polygon_cm": box(2400, -200, 2800, 200, 300)}],
            "ramps": [{"id": "ramp_0", "lower_level": 0,
                       "polygon_cm": [vec(1700, 100), vec(1700, -100), vec(2000, -100, 150), vec(2000, 100, 150)]}],
        }
        cls.geometry = world.Geometry({"geometry": {
            "surfaces": [{"id": "ground", "min_cm": vec(-5000, -5000), "max_cm": vec(5000, 5000)}],
            "elevation": elevation, "blockers": blockers}})
        cls.radius = Fraction(40)

    def test_wall_blocks_walking_and_sight(self):
        g = self.geometry
        self.assertFalse(g.legal((0, 0, 0), self.radius))
        self.assertFalse(g.legal((-139, 0, 0), self.radius))
        self.assertTrue(g.legal((-140, 0, 0), self.radius))
        self.assertFalse(g.sight_clear((-500, 0, 0), (500, 0, 0)))
        self.assertTrue(g.sight_clear((-500, 1500, 0), (500, 1500, 0)))

    def test_fence_blocks_walking_but_not_sight(self):
        g = self.geometry
        self.assertFalse(g.legal((0, 2010, 0), self.radius))
        self.assertFalse(g.legal((0, 1961, 0), self.radius))
        self.assertTrue(g.legal((0, 1960, 0), self.radius))
        self.assertTrue(g.sight_clear((0, 1500, 0), (0, 2500, 0)))

    def test_tree_blocks_walking_within_body_radius_and_sight_through_its_trunk(self):
        g = self.geometry
        self.assertFalse(g.legal((-2000, -3000 + 89, 0), self.radius))
        self.assertTrue(g.legal((-2000, -3000 + 90, 0), self.radius))
        self.assertFalse(g.sight_clear((-2300, -3000, 0), (-1700, -3000, 0)))
        self.assertTrue(g.sight_clear((-2300, -2950, 0), (-1700, -2950, 0)))

    def test_standing_follows_the_level_under_the_whole_body(self):
        g = self.geometry
        self.assertTrue(g.legal((2500, -400, 150), self.radius))
        self.assertFalse(g.legal((2500, -400, 0), self.radius))
        # A body across a cliff edge stands on no single level.
        self.assertFalse(g.legal((2010, -400, 150), self.radius))
        self.assertFalse(g.legal((1990, -400, 0), self.radius))
        self.assertEqual([g.terrain.tier(p) for p in ((1000, 0), (1850, 0), (2100, 0), (2600, 0))], [0, 1, 2, 4])

    def test_high_ground_sees_low_ground_not_the_reverse(self):
        clear = self.geometry.sight_clear
        ground, ramp, low, high = (1000, 0, 0), (1850, 0, 75), (2100, 0, 150), (2600, 0, 300)
        self.assertEqual((clear(ground, low), clear(low, ground)), (False, True))
        self.assertEqual((clear(ground, ramp), clear(ramp, ground)), (False, True))
        self.assertEqual((clear(ramp, low), clear(low, ramp)), (False, True))
        self.assertEqual((clear(low, high), clear(high, low)), (False, True))
        self.assertTrue(clear(high, (1500, 0, 0)))
        # A plateau between two ground points hides them from each other.
        self.assertFalse(clear((1500, 0, 0), (3500, 0, 0)))
        self.assertTrue(clear((1500, 700, 0), (3500, 700, 0)))

    def test_obstacles_hide_only_from_their_level_and_below(self):
        clear = self.geometry.sight_clear
        self.assertFalse(clear((1000, 0, 0), (-300, 0, 0)))
        self.assertTrue(clear((2100, 0, 150), (-300, 0, 0)))
        self.assertFalse(clear((2050, 300, 150), (2350, 300, 150)))
        self.assertTrue(clear((2500, 150, 300), (2100, 380, 150)))


class AuthorContractUnknownFields(unittest.TestCase):
    """The producer checks each authored object kind with its own field list; an unknown field at every one of them is
    refused. Direct contract calls, no import: the full-import refusal keeps one case per schema node kind."""

    def test_every_author_object_refuses_an_unconsumed_field(self):
        source = content.parse_json((content.ROOT / content.WORLD_SOURCE).read_bytes(), "world author")
        world.validate_author_contract(deepcopy(source))
        blockers = source["geometry"]["blockers"]
        polygon = next(i for i, row in enumerate(blockers) if row["shape"] == "polygon")
        cylinder = next(i for i, row in enumerate(blockers) if row["shape"] == "cylinder")
        place = next(i for i, row in enumerate(source["anchors"]) if "members" not in row)
        camp = next(i for i, row in enumerate(source["anchors"]) if len(row.get("members", ())) == 2)
        for path in ((), ("approval",), ("geometry",), ("geometry", "surfaces", 0), ("geometry", "surfaces", 0, "min_cm"),
                     ("geometry", "surfaces", 0, "max_cm"), ("geometry", "blockers", polygon),
                     ("geometry", "blockers", polygon, "polygon_cm", 3), ("geometry", "blockers", cylinder),
                     ("geometry", "blockers", cylinder, "center_cm"), ("placement",), ("placement", "spawn_offsets_cm", 6),
                     ("anchors", place), ("anchors", place, "position_cm"), ("anchors", camp),
                     ("anchors", camp, "members", 1), ("anchors", camp, "members", 1, "position_cm")):
            with self.subTest(path=path):
                author = deepcopy(source)
                ApprovedDemoRefusals.at(author, path)["unconsumed_value"] = 1
                with self.assertRaisesRegex(content.ContentError, "AuthorField.*unconsumed_value"):
                    world.validate_author_contract(author)


class ApprovedDemoRefusals(unittest.TestCase):
    def setUp(self):
        base = content.ROOT / "Artifacts" / "DemoContent"
        base.mkdir(parents=True, exist_ok=True)
        temporary = tempfile.TemporaryDirectory(prefix="approved-test-", dir=base)
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        for relative in (*content.AUTHOR_INPUT_PATHS, content.WORLD_SOURCE, content.WORLD_SCHEMA_SOURCE):
            target = self.root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(content.ROOT / relative, target)
        self.world = world_sync.synchronize(self.root)
        self.content = content_sync.synchronize(self.root)
        self.originals = {**self.world.outputs, **self.content.outputs}

    def edit(self, relative, change):
        path = self.root / relative
        data = json.loads(path.read_bytes(), parse_float=Decimal)
        change(data)
        # These mutations only alter integer geometry or string metadata.
        path.write_bytes(encode(data))

    def unchanged(self):
        for relative, expected in self.originals.items():
            self.assertEqual((self.root / relative).read_bytes(), expected, str(relative))

    def editable_schema_accepts(self):
        schema = content.parse_json((self.root / content.WORLD_SCHEMA_SOURCE).read_bytes(), "test schema")
        author = content.parse_json((self.root / content.WORLD_SOURCE).read_bytes(), "test author")
        content.AuthorSchema(schema).validate(author)

    @staticmethod
    def at(value, path):
        for key in path:
            value = value[key]
        return value

    def assert_native_author_refusal(self, pattern):
        self.editable_schema_accepts()
        for synchronize in (world_sync.synchronize, content_sync.synchronize):
            with self.assertRaisesRegex(content.ContentError, pattern):
                synchronize(self.root)
            self.unchanged()

    def test_schema_and_author_cannot_add_unconsumed_friction(self):
        self.edit(content.WORLD_SCHEMA_SOURCE,
                  lambda d: d["properties"]["geometry"]["properties"].update(friction={"type": "integer"}))
        self.edit(content.WORLD_SOURCE, lambda d: d["geometry"].update(friction=1))
        self.assert_native_author_refusal("AuthorField.*friction")

    def test_schema_and_author_cannot_change_centimeters_to_meters(self):
        self.edit(content.WORLD_SCHEMA_SOURCE,
                  lambda d: d["properties"]["coordinate_unit"].update(const="m"))
        self.edit(content.WORLD_SOURCE, lambda d: d.update(coordinate_unit="m"))
        self.assert_native_author_refusal("WorldUnit")

    def test_coordinated_schema_extensions_reject_every_nested_author_object_kind(self):
        source_raw = (self.root / content.WORLD_SOURCE).read_bytes()
        schema_raw = (self.root / content.WORLD_SCHEMA_SOURCE).read_bytes()
        # One case per kind of schema node (root object, nested object, array item, each oneOf branch, the shared
        # vector definition); the refusal is the same author-field check at every depth, so more rows repeat it.
        source = json.loads(source_raw)
        cylinder = next(i for i, row in enumerate(source["geometry"]["blockers"]) if row["shape"] == "cylinder")
        place = next(i for i, row in enumerate(source["anchors"]) if "members" not in row)
        camp = next(i for i, row in enumerate(source["anchors"]) if len(row.get("members", ())) == 2)
        cases = (
            ((), ()),
            (("geometry", "surfaces", 0), ("properties", "geometry", "properties", "surfaces", "items")),
            (("geometry", "blockers", cylinder), ("$defs", "blocker", "oneOf", 1)),
            (("anchors", place, "position_cm"), ("$defs", "vector")),
            (("anchors", camp, "members", 1), ("$defs", "anchor", "oneOf", 1, "properties", "members", "items")),
        )
        for author_path, schema_path in cases:
            with self.subTest(path=author_path):
                (self.root / content.WORLD_SOURCE).write_bytes(source_raw)
                (self.root / content.WORLD_SCHEMA_SOURCE).write_bytes(schema_raw)
                self.edit(content.WORLD_SCHEMA_SOURCE,
                          lambda d: self.at(d, schema_path)["properties"].update(unconsumed_value={"type": "integer"}))
                self.edit(content.WORLD_SOURCE, lambda d: self.at(d, author_path).update(unconsumed_value=1))
                self.assert_native_author_refusal("AuthorField.*unconsumed_value")

    def test_schema_cannot_coerce_boolean_or_decimal_author_coordinates(self):
        source_raw = (self.root / content.WORLD_SOURCE).read_bytes()
        schema_raw = (self.root / content.WORLD_SCHEMA_SOURCE).read_bytes()
        for token in (b"true", b"1.0", b"1e0"):
            with self.subTest(token=token):
                (self.root / content.WORLD_SOURCE).write_bytes(source_raw)
                (self.root / content.WORLD_SCHEMA_SOURCE).write_bytes(schema_raw)
                self.edit(content.WORLD_SCHEMA_SOURCE, lambda d: d["$defs"].update(
                    coordinate={"oneOf": [{"type": "number"}, {"type": "boolean"}]}))
                self.edit(content.WORLD_SOURCE,
                          lambda d: d["anchors"][9]["position_cm"].update(x="COORDINATE_TOKEN"))
                path = self.root / content.WORLD_SOURCE
                path.write_bytes(path.read_bytes().replace(b'"COORDINATE_TOKEN"', token))
                self.assert_native_author_refusal("IntegerType")

    def test_schema_descriptions_only_change_schema_provenance(self):
        self.edit(content.WORLD_SCHEMA_SOURCE, lambda d: d.update(
            title="Documented Demo world contract", description="Metadata only; it cannot expand producer semantics."))
        self.edit(content.WORLD_SCHEMA_SOURCE,
                  lambda d: d["$defs"]["vector"].update(description="Integer centimeter coordinates."))
        self.editable_schema_accepts()
        updated = world_sync.synchronize(self.root)
        expected, actual = content.canonical(self.world.world), content.canonical(updated.world)
        self.assertNotEqual(expected["author_schema_sha256"], actual["author_schema_sha256"])
        actual["author_schema_sha256"] = expected["author_schema_sha256"]
        self.assertEqual(actual, expected)
        updated_content = content_sync.synchronize(self.root)
        self.assertEqual(updated_content.outputs[content.CONTENT_OUTPUT], self.content.outputs[content.CONTENT_OUTPUT])
        self.assertNotEqual(updated_content.digest, self.content.digest)
        self.assertEqual(content.verify_runtime_files(self.root, updated_content.digest), updated_content.digest)

    def test_bad_full_world_input_refuses_without_partial_outputs(self):
        original = (self.root / content.WORLD_SOURCE).read_bytes()
        source = json.loads(original)
        rows = source["geometry"]["blockers"]
        # Cases pick their rows by kind, not by a position in one layout's file.
        # The boundary wall reaches farthest from the centre; without it a ground edge stays open.
        reach = lambda row: max(abs(v[a]) for v in row["polygon_cm"] for a in "xy")
        wall = max((i for i, row in enumerate(rows) if row["shape"] == "polygon"), key=lambda i: reach(rows[i]))
        polygon = next(i for i, row in enumerate(rows) if row["shape"] == "polygon")
        tree = next(i for i, row in enumerate(rows) if row["shape"] == "cylinder")
        capture = next(row for row in source["anchors"] if row["kind"] == "Capture")["position_cm"]
        for change in (
            lambda d: d.update(coordinate_unit="m"),
            lambda d: d["approval"].update(status="pending"),
            lambda d: d["geometry"]["blockers"].pop(wall),
            lambda d: d["geometry"]["blockers"][polygon]["polygon_cm"].reverse(),
            lambda d: d["geometry"]["blockers"][polygon]["polygon_cm"][0].update(z=1),
            lambda d: d["geometry"]["blockers"][polygon].update(height_cm=0),
            lambda d: d["geometry"]["blockers"][tree]["center_cm"].update(z=1),
            lambda d: d["geometry"]["blockers"][tree].update(radius_cm=0),
            lambda d: d["geometry"]["blockers"][tree].update(shape="polygon"),
            lambda d: d["geometry"]["blockers"][tree]["center_cm"].update(x=capture["x"], y=capture["y"]),
            lambda d: d["placement"]["spawn_offsets_cm"][1].update(x=300),
            lambda d: d["placement"]["spawn_offsets_cm"][1].update(x=True),
            lambda d: d["parameter_refs"].append("UNAPPROVED.NumericDefault"),
            lambda d: d["geometry"]["surfaces"][0]["min_cm"].update(x=content.INT64_MIN),
        ):
            (self.root / content.WORLD_SOURCE).write_bytes(original)
            with self.subTest(change=change):
                self.edit(content.WORLD_SOURCE, change)
                with self.assertRaises(content.ContentError):
                    world_sync.synchronize(self.root)
                self.unchanged()
        (self.root / content.WORLD_SOURCE).write_bytes(original)

    def test_unknown_schema_and_old_world_projection_are_rejected(self):
        self.edit(content.WORLD_SCHEMA_SOURCE, lambda d: d.update(unknown_keyword=True))
        with self.assertRaisesRegex(content.ContentError, "InvalidSchema"):
            world_sync.synchronize(self.root)
        self.unchanged()
        raw = json.loads(self.world.outputs[content.WORLD_OUTPUT])
        raw["projection_revision"] = 1
        with self.assertRaises(content.ContentError):
            world.validate_payload(encode(content.canonical(raw)))

    def test_root_refuses_self_consistent_but_unauthored_world_bytes(self):
        data = json.loads(self.world.outputs[content.WORLD_OUTPUT])
        next(row for row in data["anchors"] if row["id"] == "s00")["position_cm"]["x"]["numerator"] += 1
        raw = encode(content.canonical(data))
        (self.root / content.WORLD_OUTPUT).write_bytes(raw)
        (self.root / content.WORLD_CONTRACT).write_bytes(world.world_contract_bytes(raw))
        with self.assertRaisesRegex(content.ContentError, "StaleWorldOutput"):
            content_sync.synchronize(self.root)
        for relative, expected in self.content.outputs.items():
            self.assertEqual((self.root / relative).read_bytes(), expected)

    def test_world_contract_write_failure_rolls_back_world_bundle(self):
        self.edit(content.WORLD_SOURCE, lambda d: d.update(layout_revision=3))
        compilation = world.compile_world(self.root)
        install = content_sync._install_output

        def fail(protected, raw):
            if protected.path == self.root / content.WORLD_CONTRACT:
                raise OSError("injected world contract failure")
            install(protected, raw)

        with patch.object(content_sync, "_install_output", side_effect=fail), self.assertRaises(OSError):
            content_sync.write_outputs(self.root, compilation)
        self.unchanged()
        self.assertFalse((self.root / content.DATA / ".compile.lock").exists())

    def test_world_and_content_generation_share_the_same_recovery_gate(self):
        with patch.object(content_sync, "_remove_lock", side_effect=OSError("injected world cleanup failure")):
            with self.assertRaisesRegex(content.ContentError, "RecoveryRequired"):
                content_sync.write_outputs(self.root, self.world)
        journal = json.loads((self.root / content.DATA / ".compile.lock").read_bytes())
        self.assertEqual(journal["bundle_kind"], "world")
        self.assertNotIn("expected_catalog_sha256", journal)
        self.assertEqual(journal["expected_world_sha256"], self.world.digest.hex())
        with self.assertRaisesRegex(content.ContentError, "CompilerBusy"):
            content_sync.write_outputs(self.root, self.content)
        with self.assertRaisesRegex(content.ContentError, "CompilerBusy"):
            world_sync.synchronize(self.root, check=True)
        self.unchanged()


if __name__ == "__main__":
    unittest.main()
