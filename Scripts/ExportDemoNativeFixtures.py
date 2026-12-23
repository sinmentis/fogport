"""Export compiler-backed, TEST-ONLY inputs for Lockdown.Rules.

Nothing here is a production content source or an approval decision. All output
must be a new directory under this worktree's ignored Artifacts directory.

With --cache the export is kept under that directory, keyed by the hash of every input it reads (this script and the
Scripts modules it imports, SourceData, the generated Demo data and the native id and contract headers), and reused
while the key and every exported file's hash still match. The runtime profile writes only the cases needed by
rules outside the heavy data-import group; the full profile writes every valid mutation and refusal case.
"""
import argparse
from concurrent.futures import ProcessPoolExecutor
from copy import deepcopy
from decimal import Decimal
from fractions import Fraction
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import sys
import time

from CatalogTools import encode
from CIChangeScope import python_closure
import DemoContent as demo
import DemoContentTestFixtures as fixtures
import DemoWorld
from SyncDemoContentData import write_outputs
from SyncDemoWorldData import synchronize as synchronize_world


FORMULAS = (
    "None", "AddFlatThenAdditivePercent", "PointsOverScalePlusPoints", "OncePerPrimaryAttack",
    "FloorP2ThenShieldThenHP", "BaseTimesAdditiveRatio", "BasePlusFlat", "CeilReciprocalMs",
    "CeilBaseWindupTimesBaseOverCurrentAS", "CeilBaseTimesScaleOverScalePlusHaste",
    "CarrySubP2Remainder", "FloorFinalRatioRejectAliveUnderflow",
    "LinearIncrement", "MinVisionTwiceAttackRange",
)
POLICIES = (
    "None", "AddFlatThenAdditivePercent", "Allowed",
    "ContinueServerTime", "PreserveRatio", "ContinueForRemainingContender", "CancelUnsettledNoRefund",
    "BreakOnAggressiveIntent", "OncePerAttackId", "PrimaryBasicAttackHPLost", "Disabled",
    "CarrySubP2Remainder", "StackToLatestExpiry", "ConfirmedCombatHit", "ReturnThenReset", "NotApplicable",
)
BONUS_STATS = (
    "ADFlat", "APFlat", "MaxHPFlat", "ResistFlat", "CooldownHasteFlat",
    "AttackRangeCmFlat", "AttackSpeedBonusRatio", "MoveSpeedBonusRatio", "CritChanceBonusRatio", "ADBonusRatio",
    "HPRegenFlat", "APBonusRatio", "MomentumRegenFlat",
)
TARGETS = ("Self", "Unit", "DirectionProjectile", "DirectionDash", "GroundPoint", "DirectionCone", "DirectionLine")
SKILL_ELEMENTS = ("none", "fire", "water", "shock", "chill", "rot", "gust")
HIT_TYPES = ("targeted", "projectile", "area", "dash", "self")
BUNDLE_PATHS = (
    demo.MANIFEST_OUTPUT, demo.CONTENT_OUTPUT, demo.WORLD_OUTPUT, demo.CONTENT_CONTRACT,
    demo.WORLD_CONTRACT, demo.SCHEMA_SOURCE, demo.IDS_SOURCE, demo.NATIVE_IDS,
    demo.WORLD_SOURCE, demo.WORLD_SCHEMA_SOURCE,
)
PROFILES = ("runtime", "full")


def scalar(value):
    return value[next(key for key in ("p2", "bp", "ms") if key in value)]


def expected_world_projection(compilation):
    world = json.loads(compilation.inputs[demo.WORLD_OUTPUT])

    def point(value=None):
        return {axis.upper(): rational(None if value is None else value[axis]) for axis in ("x", "y", "z")}

    return {
        "MapId": world["map_id"], "LayoutRevision": world["layout_revision"],
        "GeometryRevision": world["geometry_revision"],
        "bSceneLayout": False,
        "SourceDigest": {"Bytes": list(bytes.fromhex(world["source_sha256"]))},
        "AuthorSchemaDigest": {"Bytes": list(bytes.fromhex(world["author_schema_sha256"]))},
        "ApprovalDecision": world["approval"]["decision"],
        "Surfaces": [{"Id": row["id"], "MinCm": point(row["min_cm"]), "MaxCm": point(row["max_cm"])}
                     for row in world["geometry"]["surfaces"]],
        "LevelStepCm": rational(world["geometry"]["elevation"]["level_step_cm"]),
        "Plateaus": [{"Id": row["id"], "Level": row["level"], "PolygonCm": [point(vertex) for vertex in row["polygon_cm"]]}
                     for row in world["geometry"]["elevation"]["plateaus"]],
        "Ramps": [{"Id": row["id"], "LowerLevel": row["lower_level"], "PolygonCm": [point(vertex) for vertex in row["polygon_cm"]]}
                  for row in world["geometry"]["elevation"]["ramps"]],
        "Blockers": [{
            "Id": row["id"], "SurfaceId": row["surface_id"], "Shape": ("polygon", "cylinder").index(row["shape"]),
            "PolygonCm": [point(vertex) for vertex in row.get("polygon_cm", [])],
            "CenterCm": point(row.get("center_cm")), "RadiusCm": rational(row.get("radius_cm")),
            "HeightCm": rational(row["height_cm"]), "BlocksMovement": row["blocks_movement"],
            "BlocksSight": row["blocks_sight"],
        } for row in world["geometry"]["blockers"]],
        "SightSampleHeightCm": rational(world["geometry"]["sight_sample_height_cm"]),
        "CampClearanceCm": rational(world["geometry"]["camp_clearance_cm"]),
        "SpawnOffsetsCm": [point(value) for value in world["placement"]["spawn_offsets_cm"]],
        "SpawnValidationRadiusCm": rational(world["placement"]["spawn_validation_radius_cm"]),
        "ParameterRefs": world["parameter_refs"],
        "Anchors": [{
            # ELDDemoWorldAnchorKind numbers (10 and 12-15 are retired).
            "Id": row["id"], "Kind": {"Spawn": 0, "Camp": 1, "Capture": 2, "Dorm": 3, "Airdrop": 4, "BossWaypoint": 5,
                                      "MiniFlag": 6, "Locker": 7, "RestSpawn": 8, "RestService": 9, "FinalSpawn": 11,
                                      "FinalDelivery": 16, "FinalRespawn": 17, "FinalBoost": 18}[row["kind"]],
            "SurfaceId": row["surface_id"], "PositionCm": point(row["position_cm"]), "PrototypeId": "",
            "Members": [{"Id": member["id"], "PositionCm": point(member["position_cm"]), "PrototypeId": ""}
                        for member in row.get("members", [])],
        } for row in world["anchors"]],
    }


def rational(value=None):
    return {"Numerator": 0, "Denominator": 1} if value is None else {
        "Numerator": value["numerator"], "Denominator": value["denominator"],
    }


# Rational stats keep their exact amount in Cm (range in cm, HP regeneration in hp/s, momentum in momentum/s) and leave Amount 0.
RATIONAL_STATS = frozenset(("AttackRangeCmFlat", "HPRegenFlat", "MomentumRegenFlat"))


def stats(values):
    return [{"Stat": BONUS_STATS.index(key), "Amount": 0 if key in RATIONAL_STATS else scalar(value),
             "Cm": rational(value if key in RATIONAL_STATS else None)}
            for key, value in sorted(values.items())]


def target(value=None):
    value = {} if value is None else value
    return {
        "Mode": TARGETS.index(value.get("mode", "Self")),
        "RangeCm": rational(value.get("range")),
        "ProjectileRadiusCm": rational(value.get("projectile_radius")),
        "ProjectileSpeedCmPerSec": rational(value.get("projectile_speed")),
        "AngleDegrees": rational(value.get("angle")),
        "AttackRangeRatioBp": scalar(value["attack_range_ratio"]) if "attack_range_ratio" in value else 0,
        "AttackRangeBonusCapCm": rational(value.get("attack_range_bonus_cap")),
        "LineHalfWidthCm": rational(value.get("half_width")),
    }


TRIGGERS = ("None", "BasicHit", "AbilityHit", "Damaged", "DashComplete", "AttackSpeedBelow", "MoveSpeedAbove")
# ELDDemoElement, ELDCardForm and ELDCardType in declaration order.
ELEMENTS = ("none", "fire", "water", "electric", "chill", "rot", "gust")
CARD_FORMS = ("", "skill", "dash", "body", "medal", "build")
CARD_TYPES = ("trigger", "modify", "convert", "grow", "element")
# ELDMilestoneStat order: a self_buff's by_stat packages.
MILESTONE_STATS = ("stat_physique", "stat_thick_skin", "stat_strength", "stat_brains", "stat_agility")


def effect(value):
    result = {
        "Opcode": value["opcode"], "BaseP2": 0, "ADRatioBp": 0, "APRatioBp": 0, "MaxHPRatioBp": 0,
        "ResistRatioBp": 0,
        "DurationMs": 0, "DelayMs": 0, "RatioBp": 0,
        "DistanceCm": rational(), "RadiusCm": rational(), "Stats": [],
        "ArmorRatioBp": 0, "IntervalMs": 0, "CriticalMultiplierBp": 0,
        "Trigger": 0, "AmountMs": 0, "StepRate": rational(),
        "MultiplierBp": 0, "Count": 0, "BasicCount": 0, "SecondaryRatioBp": 0, "SecondaryDurationMs": 0,
        "LimitP2": 0, "Element": 0, "AngleDegrees": rational(), "CostRatioBp": 0,
        "ExtraDurationMs": 0, "ExtraDistanceCm": rational(),
        "bCenterOnly": False, "bReverse": False, "bAsDash": False, "bAlwaysCrit": False, "bRelay": False,
        "DeliveryMask": 0, "ScaleStat": 0, "ScaleTerm": 0,
        "ByStat": [],
    }
    # An op read from its registry field rows lands each field in the member its row names.
    fields = demo.EFFECT_FIELDS.get(value.get("op"))
    if fields is not None:
        for field in fields:
            if field.key in value:
                result[field.member] = (rational(value[field.key]) if field.unit in demo.RATIONAL_FIELD_UNITS
                                        else value[field.key] if field.unit in ("Count", "Flag") else scalar(value[field.key]))
        return result
    # The ops with their own importer hook (CustomFields), into the slots it reads them into.
    op = value.get("op")
    if "by_stat" in value:
        result["ByStat"] = [{"Stats": stats(value["by_stat"][stat].get("stats", {})),
                             "ReceiveBp": scalar(value["by_stat"][stat]["receive"]) if "receive" in value["by_stat"][stat] else 0}
                            for stat in MILESTONE_STATS]
    for source, dest in (
        ("base", "BaseP2"), ("ad_ratio", "ADRatioBp"), ("ap_ratio", "APRatioBp"), ("max_hp_ratio", "MaxHPRatioBp"),
        ("duration", "DurationMs"), ("delay", "DelayMs"), ("ratio", "RatioBp"), ("interval", "IntervalMs"),
        ("cooldown", "AmountMs"), ("momentum", "BaseP2"), ("slow", "SecondaryRatioBp"), ("slow_duration", "SecondaryDurationMs"),
        ("burst_ratio", "SecondaryRatioBp"),
        ("chance", "RatioBp"), ("damage_ratio", "SecondaryRatioBp"), ("last_stun", "ExtraDurationMs"),
    ):
        if source in value:
            result[dest] = scalar(value[source])
    for source in ("count", "stacks", "charges"):
        if source in value:
            result["Count"] = value[source]
    for source, dest in (("distance", "DistanceCm"), ("radius", "RadiusCm"), ("burst_radius", "RadiusCm"),
                         ("inner_radius", "DistanceCm"), ("trigger_radius", "DistanceCm")):
        if source in value:
            result[dest] = rational(value[source])
    if "stats" in value:
        result["Stats"] = stats(value["stats"])
    if "trigger" in value:
        result["Trigger"] = TRIGGERS.index(value["trigger"])
    if "element" in value:
        result["Element"] = ELEMENTS.index(value["element"])
    if "crit" in value:
        result["bAlwaysCrit"] = value["crit"]
    if op == "empower_basic":
        if "momentum" in value:
            result["LimitP2"] = scalar(value["momentum"])
            result["BaseP2"] = scalar(value["base"])
        if "breach" in value:
            result["BasicCount"] = value["breach"]
        if "windup_scale" in value:
            result["MultiplierBp"] = scalar(value["windup_scale"])
    elif op == "self_buff" and "cut" in value:
        result["RatioBp"] = scalar(value["cut"])
    elif op == "craft_cost":
        result["DelayMs"] = scalar(value["windup"]) if "windup" in value else 0
        result["RatioBp"] = scalar(value["hp"]) if "hp" in value else 0
        result["MultiplierBp"] = scalar(value["vulnerable"]) if "vulnerable" in value else 0
        result["ExtraDurationMs"] = scalar(value["vulnerable_duration"]) if "vulnerable_duration" in value else 0
    elif op == "delivery_amp":
        result["DeliveryMask"] = 255 if value["delivery"] == "any" else 1 << TARGETS.index(value["delivery"])
        for source, dest in (("area_ratio", "RatioBp"), ("range_ratio", "SecondaryRatioBp"), ("speed_ratio", "MultiplierBp"),
                             ("duration_ratio", "CostRatioBp")):
            result[dest] = scalar(value[source]) if source in value else 0
    elif op == "stat_scale":
        result["ScaleStat"] = ["MaxHP", "Resist", "MoveSpeed", "AD", "AP", "CritChance", "CooldownHaste", "AttackSpeed"].index(value["stat"])
        result["ScaleTerm"] = ["damage", "shield", "impact_damage", "momentum", "area", "control", "knockback",
                                "flight_speed", "knockback_distance", "crit"].index(value["term"])
    elif op == "kill_growth" and "assist_ratio" in value:
        result["RatioBp"] = scalar(value["assist_ratio"])
    elif op == "speed_factor":
        if "threshold" in value:
            result["ExtraDistanceCm"] = rational(value["threshold"])
            result["StepRate"] = rational(value["step"])
        if "step_ratio" in value:
            result["SecondaryRatioBp"] = scalar(value["step_ratio"])
    return result


def values(value):
    return {
        "MomentumCostP2": scalar(value["momentum_cost"]) if "momentum_cost" in value else 0, "CooldownMs": scalar(value["cooldown"]),
        "Effects": [effect(row) for row in value["effects"]],
    }


# ELDDailyModifier (Framework/LDPacingTypes.h) by hotspot id, as LDDemoContentImport.cpp maps AI.HotspotCards.
HOTSPOT_IDS = {"ice": 1, "typhoon": 3, "bumper": 4, "pinball": 5, "swap": 6, "contagion": 8, "overtime": 10, "patrol": 11,
    "hide_and_seek": 12, "bounty": 13, "hot_potato": 14, "tether": 15, "free_skills": 16, "airdrop_rain": 17, "grow_on_kill": 18}


def vocab_mask(keys):
    return sum(1 << demo.CARD_VOCAB.index(key) for key in keys)


def card(row, stat_ids):
    return {
        "Id": row["id"], "NativeId": row["native_id"], "Form": CARD_FORMS.index(row["form"]), "Type": CARD_TYPES.index(row["type"]),
        "StatNativeId": stat_ids[row["stat"]],
        "VocabMask": vocab_mask(row["vocab"]), "ChooseElements": [ELEMENTS.index(element) for element in row.get("choose_element", [])],
        "HostHitTypes": sum(1 << HIT_TYPES.index(kind) for kind in row.get("host_hit_types", [])),
        "bHostControl": bool(row.get("host_control", False)), "bCamp": bool(row.get("camp", False)),
        "RequiresMask": sum(1 << demo.SKILL_CLAUSES.index(key) for key in row.get("requires", [])),
        "Effects": [effect(value) for value in row["effects"]],
    }

def dash_definition(value):
    return {
        "Target": target(value["target"]), "WindupMs": 0, "CooldownFamily": "", "Values": values(value["values"]),
    }


def parameter_projection(parameters):
    vision_range = {
        "NeutralHeightCm": rational(parameters["VISION.NeutralHeightCm"]),
        "FullHeightCm": rational(parameters["VISION.FullHeightCm"]),
        "UphillRadiusBp": scalar(parameters["VISION.UphillRadiusScale"]),
        "DownhillRadiusBp": scalar(parameters["VISION.DownhillRadiusScale"]),
    }
    result = {"VisionRange": vision_range}
    for stat in ("MaxHP", "AD", "AP", "Resist", "HPRegen"):
        rate = stat == "HPRegen"
        result[stat] = {
            suffix + ("" if rate else "P2"): (
                0 if stat == "AP" and suffix == "PerLevel" and f"STAT.{stat}.{suffix}" not in parameters
                else (rational if rate else scalar)(parameters[f"STAT.{stat}.{suffix}"])
            )
            for suffix in ("Base", "PerLevel", "Min", "Max")
        }
    for dest, base, prefix in (
        ("AttackSpeed", "STAT.BaseAttackSpeed", "STAT.AttackSpeed"),
        ("MoveSpeedCmPerSec", "UNIT.MoveSpeedCmPerSec", "STAT.MoveSpeed"),
        ("AttackRangeCm", "UNIT.BasicAttackRangeCm", "STAT.AttackRange"),
    ):
        result[dest] = {"Base": rational(parameters[base]), "Min": rational(parameters[prefix + ".Min"]),
                        "Max": rational(parameters[prefix + ".Max"])}
    for source, dest in (
        ("STAT.AttackSpeedPerLevelRatio", "AttackSpeedPerLevelBp"), ("STAT.CritChance.Base", "CritChanceBaseBp"),
        ("STAT.CritMultiplier", "CritMultiplierBp"), ("STAT.CooldownHaste.Base", "CooldownHasteBaseP2"),
        ("STAT.CooldownHaste.Max", "CooldownHasteMaxP2"), ("SKILL.GrowthPerLevel", "SkillGrowthPerLevelBp"),
        ("SKILL.BlankDamageGrowthPerLevel", "BlankDamageGrowthPerLevelBp"),
        ("UNIT.BasicAttackWindupSec", "BasicAttackWindupMs"),
        ("CAPTURE.SpraySec", "CaptureSprayMs"), ("VISION.SightGraceSec", "VisionSightGraceMs"),
        ("SHOWDOWN.UnlockDelaySec", "ShowdownUnlockDelayMs"), ("SHOWDOWN.DurationSec", "ShowdownDurationMs"),
        ("TURF.CooldownSec", "TurfCooldownMs"), ("TURF.DeliverSec", "TurfDeliverMs"), ("TURF.EmblemLifeSec", "TurfEmblemLifeMs"),
        ("TURF.RespawnSec", "TurfRespawnMs"), ("TURF.MintShieldSec", "TurfMintShieldMs"),
        ("TURF.MintShieldMaxHPRatio", "TurfMintShieldMaxHPBp"),
        ("REST.OpeningBuildSec", "RestOpeningBuildMs"), ("REST.BuildSec", "RestBuildMs"),
        ("REST.ReturnSec", "RestReturnMs"), ("REST.EntryReadyTimeoutSec", "RestEntryReadyTimeoutMs"),
        ("MATCH.WinnerMomentSec", "WinnerMomentMs"), ("LIFE.DisconnectSettleSec", "DisconnectSettleMs"),
        ("MATCH.RematchCountdownSec", "RematchCountdownMs"), ("MATCH.RematchExtendSec", "RematchExtendMs"),
        ("SHOWDOWN.KillHealMaxHPRatio", "ShowdownKillHealMaxHPBp"), ("SHOWDOWN.KillMomentum", "ShowdownKillMomentumP2"),
        ("SHOWDOWN.OvertimeDailyRemainingSec", "ShowdownOvertimeDailyRemainingMs"), ("SHOWDOWN.EmblemPickupFloorSec", "ShowdownEmblemPickupFloorMs"), ("TURF.DeliverKillAdvanceSec", "TurfDeliverKillAdvanceMs"),
        ("COMBAT.DashCancelRecastSec", "DashCancelRecastMs"),
        ("PRESENTATION.ThreatHeavyDamageRatio", "ThreatHeavyDamageBp"), ("PRESENTATION.ThreatAreaDamageRatio", "ThreatAreaDamageBp"),
        ("LIFE.RespawnBaseSec", "RespawnBaseMs"), ("LIFE.RespawnPerLevelSec", "RespawnPerLevelMs"),
        ("LIFE.SpawnChoiceSec", "SpawnChoiceMs"),
        ("LIFE.ProtectionSec", "ProtectionMs"),
        ("REGEN.OutOfCombatDelaySec", "OutOfCombatRegenDelayMs"), ("REWARD.AssistWindowSec", "AssistWindowMs"), ("REWARD.AssistXPRatio", "AssistXPRatioBp"), ("REWARD.CatchupXPRatioPerLevel", "CatchupXPRatioPerLevelBp"), ("REWARD.CatchupXPRatioMax", "CatchupXPRatioMaxBp"), ("REWARD.LevelGapXPStep", "LevelGapXPStepBp"), ("REWARD.LevelGapXPMin", "LevelGapXPMinBp"), ("REWARD.LevelGapXPMax", "LevelGapXPMaxBp"), 
        ("GROWTH.BuildSafeWindowSec", "BuildSafeWindowMs"),
        ("REGEN.OutOfCombatMaxHPRatioPerSec", "OutOfCombatMaxHPRegenBp"),
        ("DORM.OutOfCombatDelaySec", "DormRegenDelayMs"),
        ("DORM.MaxHPRatioPerSec", "DormMaxHPRegenBp"),
        ("CAMP.ReturnDeadEndSec", "CampReturnDeadEndMs"),
        ("CAMP.GrowthHPRatioPerStage", "CampGrowthHPPerStageBp"), ("CAMP.GrowthAttackRatioPerStage", "CampGrowthAttackPerStageBp"),
        ("CAMP.GrowthResistPerStage", "CampGrowthResistPerStageP2"), ("CAMP.GrowthRewardXPRatioPerStage", "CampGrowthRewardXPPerStageBp"), ("CAMP.ThornsShare", "CampThornsShareBp"), ("CAMP.ThreatRiskyHPLoss", "CampThreatRiskyHPLossBp"), ("CAMP.ThreatCannotHPLoss", "CampThreatCannotHPLossBp"), ("UNIT.BodySeparationSpeedRatio", "BodySeparationSpeedBp"), ("CAMP.ClearHealMaxRatio", "CampClearHealMaxBp"), ("CAMP.ClearHealFlat", "CampClearHealFlatP2"), ("CAMP.ClearMomentum", "CampClearMomentumP2"), ("CAMP.ClearOrbSec", "CampClearOrbMs"),
        ("AIRDROP.ExpireSec", "AirdropExpireMs"), ("CAMPMARK.RevealSec", "CampMarkRevealMs"), ("COMMISSION.MidRewardRatio", "CommissionMidRewardBp"),
        ("AIRDROP.AnnounceLeadSec", "AirdropAnnounceLeadMs"), ("LEADER.RefreshSec", "LeaderRefreshMs"), ("LEADER.SurvivalPointSec", "LeaderSurvivalPointMs"),
        ("REWARD.BountyAssistWindowSec", "BountyAssistWindowMs"),
        ("RUNE.GroundSec", "RuneGroundMs"),
        ("RUNE.LowDrop", "RuneLowDropBp"),
        ("RUNE.MidDrop", "RuneMidDropBp"),
        ("RUNE.HighDrop", "RuneHighDropBp"),
        ("RUNE.UpperDrop", "RuneUpperDropBp"),
        ("RUNE.EliteDrop", "RuneEliteDropBp"),
        ("RUNE.AncientDrop", "RuneAncientDropBp"),
        ("RUNE.SpeedWeight", "RuneSpeedWeightBp"),
        ("RUNE.ArcaneWeight", "RuneArcaneWeightBp"),
        ("RUNE.StealthWeight", "RuneStealthWeightBp"),
        ("RUNE.ShieldWeight", "RuneShieldWeightBp"),
        ("RUNE.DamageWeight", "RuneDamageWeightBp"),
        ("RUNE.SpeedSec", "RuneSpeedMs"),
        ("RUNE.ArcaneSec", "RuneArcaneMs"),
        ("RUNE.StealthSec", "RuneStealthMs"),
        ("RUNE.ShieldSec", "RuneShieldMs"),
        ("RUNE.DamageSec", "RuneDamageMs"),
        ("RUNE.SpeedBonus", "RuneSpeedBonusBp"),
        ("RUNE.ArcaneCut", "RuneArcaneCutBp"),
        ("RUNE.ShieldMaxHP", "RuneShieldMaxHPBp"),
        ("RUNE.DamageBaseAD", "RuneDamageBaseADBp"),
        ("RUNE.DamageSpellAmp", "RuneDamageSpellAmpBp"),
        ("AIRDROP.MoveSpeedSec", "AirdropMoveSpeedMs"),
        ("AIRDROP.HealMaxHPRatio", "AirdropHealMaxHPBp"), ("AIRDROP.Momentum", "AirdropMomentumP2"),
        ("AIRDROP.MoveSpeedRatio", "AirdropMoveSpeedBp"),
        ("COMBAT.BreachPerStack", "BreachPerStackP2"), ("COMBAT.BreachSec", "BreachMs"),
        ("COMBAT.BreachResistRatio", "BreachResistRatioBp"), ("STAT.MaxHP.LevelAmpPerLevel", "MaxHPLevelAmpBp"),
        ("COMBAT.BurnPerSec", "BurnPerSecP2"), ("COMBAT.BurnAPRatioPerSec", "BurnAPRatioBp"),
        ("COMBAT.BurnTickSec", "BurnTickMs"), ("COMBAT.BurnSec", "BurnMs"),
        # #198 elements and reactions.
        ("COMBAT.WetSec", "WetMs"), ("COMBAT.WetSlow", "WetSlowBp"), ("COMBAT.ReactionBase", "ReactionBaseP2"),
        ("COMBAT.ReactionPerLevel", "ReactionPerLevelP2"), ("COMBAT.ReactionAPRatio", "ReactionAPRatioBp"), ("COMBAT.ReactionLockSec", "ReactionLockMs"),
        ("COMBAT.FogSec", "FogMs"), ("COMBAT.FogIntervalSec", "FogIntervalMs"),
        ("COMBAT.ConductSlow", "ConductSlowBp"), ("COMBAT.ConductSlowSec", "ConductSlowMs"),
    ):
        result[dest] = scalar(parameters[source])
    result["AirdropLandMs"] = [scalar(value) for value in parameters["AIRDROP.LandSec"]]
    result["FieldSegmentsMs"] = [scalar(value) for value in parameters["MATCH.FieldSegmentSec"]]
    result["ShowdownSprayRatchetMs"] = [scalar(value) for value in parameters["SHOWDOWN.SprayRatchetSec"]]
    for source, dest in (
        ("UNIT.CollisionRadiusCm", "CollisionRadiusCm"), ("VISION.RadiusCm", "VisionRadiusCm"),
        ("CAPTURE.RadiusCm", "CaptureRadiusCm"),
        ("CAMP.ResetArrivalRadiusCm", "CampResetArrivalRadiusCm"),
        ("DORM.RadiusCm", "DormRadiusCm"), ("AIRDROP.PickupRadiusCm", "AirdropPickupRadiusCm"),
        ("LEADER.CircleRadiusCm", "LeaderCircleRadiusCm"), ("LEADER.CircleMaxOffsetCm", "LeaderCircleMaxOffsetCm"),
        ("COMBAT.FogRadiusCm", "FogRadiusCm"),
        ("COMBAT.ConductRadiusCm", "ConductRadiusCm"), ("COMBAT.OverloadRadiusCm", "OverloadRadiusCm"),
        ("COMBAT.BagKickCm", "BagKickCm"),
        ("CAMP.ClearOrbRadiusCm", "CampClearOrbRadiusCm"),
        ("FIELD.SpawnSeparationCm", "FieldSpawnSeparationCm"),
        ("FIELD.SpawnCaptureDistanceCm", "FieldSpawnCaptureDistanceCm"),
        ("FIELD.SpawnPatrolMarginCm", "FieldSpawnPatrolMarginCm"),
        ("FIELD.MapRecoverySeparationCm", "FieldMapRecoverySeparationCm"),
        ("FIELD.MapRecoverySightCm", "FieldMapRecoverySightCm"),
        ("AIRDROP.FieldClearanceCm", "AirdropFieldClearanceCm"),
        ("AIRDROP.FieldSeparationCm", "AirdropFieldSeparationCm"),
        ("PRESENTATION.ThreatWideAreaRadiusCm", "ThreatWideAreaRadiusCm"), ("PRESENTATION.ThreatDisplaceCm", "ThreatDisplaceCm"),
        ("TURF.DeliveryRadiusCm", "TurfDeliveryRadiusCm"), ("TURF.PickupRadiusCm", "TurfPickupRadiusCm"),
        ("SHOWDOWN.RespawnGateThreatCm", "ShowdownRespawnGateThreatCm"), ("SHOWDOWN.RespawnGateGuardCm", "ShowdownRespawnGateGuardCm"),
    ):
        result[dest] = rational(parameters[source])
    for source, dest in (
        ("XP.BaseToNext", "XPBaseToNext"), ("XP.IncreasePerLevel", "XPIncreasePerLevel"),
        ("XP.SteepFromLevel", "XPSteepFromLevel"), ("XP.SteepExtraPerLevel", "XPSteepExtraPerLevel"), ("XP.TailFromLevel", "XPTailFromLevel"), ("XP.TailExtraPerLevel", "XPTailExtraPerLevel"),
        ("REWARD.PlayerXP.Base", "PlayerXPBase"), ("REWARD.PlayerXP.PerLevel", "PlayerXPPerLevel"), ("REWARD.BountyXP", "BountyXP"), ("REWARD.BountyCardOffer", "BountyCardOffer"),
        ("REWARD.BountyPoints", "BountyPoints"), ("REWARD.AssistPoints", "AssistPoints"),
        ("REWARD.KillPointsPerSegment", "KillPointsPerSegment"), ("REWARD.BossStatPoints", "BossStatPoints"),
        ("CAMP.ReturnDeadEndPlans", "CampReturnDeadEndPlans"), ("CAMP.MidCards", "CampMidCards"), ("CAMP.UpperCards", "CampUpperCards"), ("CAMP.HighCards", "CampHighCards"), ("CAMP.EliteCards", "CampEliteCards"),
        ("CAMP.AncientCards", "CampAncientCards"), ("CAMP.CardBaseLevel", "CampCardBaseLevel"), ("CAMP.CardLevelsPerStage", "CampCardLevelsPerStage"), ("CAMP.GrowthStagesPerSegment", "CampGrowthStagesPerSegment"), ("CAMP.GrowthMaxStage", "CampGrowthMaxStage"),
        ("CAMP.UpperOpenSegment", "CampUpperOpenSegment"), ("CAMP.EliteOpenSegment", "CampEliteOpenSegment"), ("CAMP.AncientOpenSegment", "CampAncientOpenSegment"),
        ("AIRDROP.RewardXP", "AirdropRewardXP"), ("AIRDROP.RewardPoints", "AirdropRewardPoints"),
        ("CAMPMARK.HighPoints", "CampMarkHighPoints"), ("CAMPMARK.ElitePoints", "CampMarkElitePoints"), ("COMMISSION.FirstSegment", "CommissionFirstSegment"), ("COMMISSION.BaseXP", "CommissionBaseXP"), ("LEADER.MinLevel", "LeaderMinLevel"),
        ("FIELD.SpawnPoolMin", "FieldSpawnPoolMin"),
        ("RUNE.MapCount", "RuneMapCount"),
        ("FIELD.MapRecoveryCount", "FieldMapRecoveryCount"),
        ("COMBAT.BreachMaxStacks", "BreachMaxStacks"), ("COMBAT.BurnMaxStacks", "BurnMaxStacks"),
        ("COMBAT.OverloadBreachStacks", "OverloadBreachStacks"),
        ("GROWTH.OpeningPoints", "OpeningPoints"), ("GROWTH.PointsPerLevel", "PointsPerLevel"),
        ("TURF.WinScore", "TurfWinScore"), ("TURF.SprayPoints", "TurfSprayPoints"), ("TURF.SprayPointCap", "TurfSprayPointCap"),
        ("SHOWDOWN.KillPoints", "ShowdownKillPoints"), ("SHOWDOWN.RespawnGateKeepCount", "ShowdownRespawnGateKeepCount"),
        ("GROWTH.MaxLevelPointsXP", "MaxLevelPointsXP"), ("GROWTH.MaxLevelPoints", "MaxLevelPoints"),
        ("GROWTH.MaxLevelPointsXPStep", "MaxLevelPointsXPStep"),
        ("AIRDROP.RewardXPF2", "AirdropRewardXPF2"), ("AIRDROP.RewardXPF3", "AirdropRewardXPF3"),
        ("COMMISSION.ElitePoints", "CommissionElitePoints"), ("COMMISSION.MidPoints", "CommissionMidPoints"),
        ("REWARD.BountyMaxPoints", "BountyMaxPoints"), ("REWARD.BountyAssistPoints", "BountyAssistPoints"),
        ("REWARD.BountyAssistXPPerPoint", "BountyAssistXPPerPoint"), ("REWARD.CatchupXPMinLevelGap", "CatchupXPMinLevelGap"),
        ("LIFE.SpawnChoiceCount", "SpawnChoiceCount"),
        ("CHAIN.MaxDepth", "ChainMaxDepth"), ("CHAIN.MaxEffectsPerStep", "ChainMaxEffectsPerStep"),
        ("CHAIN.MinKeySteps", "ChainMinKeySteps"),
    ):
        result[dest] = parameters[source]
    result["Grammar"] = {dest: scalar(parameters[source]) for source, dest in (
        ("COMBAT.CommitProjectileSec", "CommitProjectileMs"), ("COMBAT.CommitGroundSec", "CommitGroundMs"),
        ("COMBAT.CommitLockSec", "CommitLockMs"), ("COMBAT.PinSec", "PinMs"), ("COMBAT.PinImpact", "PinImpactP2"),
        ("COMBAT.PinImpactADRatio", "PinImpactADRatioBp"), ("COMBAT.PassivePushKeepFloor", "PushKeepFloorBp"),
        ("COMBAT.WallReboundRatio", "WallReboundBp"), ("COMBAT.BodyCarryRatio", "BodyCarryBp"),
        ("COMBAT.WallRiseSec", "WallRiseMs"), ("COMBAT.TrapLaunchSec", "TrapLaunchMs"),
        ("COMBAT.DashWallStrikeADRatio", "DashWallStrikeADRatioBp"),
        ("COMBAT.WallShoulderSec", "WallShoulderMs"), ("COMBAT.KnockEndSpeedRatio", "KnockEndSpeedBp"),
        ("COMBAT.BoardEdgeOnRatio", "BoardEdgeOnBp"),
        ("COMBAT.PreInputCooldownTailSec", "PreInputCooldownTailMs"), ("COMBAT.PreInputControlTailSec", "PreInputControlTailMs"),
        ("PRESENTATION.ThreatFarDim", "ThreatFarDimBp"))}
    result["Grammar"].update({dest: rational(parameters[source]) for source, dest in (
        ("COMBAT.PinMinRemainingCm", "PinMinRemainingCm"), ("COMBAT.CommitDisplaceCm", "CommitDisplaceCm"),
        ("COMBAT.TrapLaunchCm", "TrapLaunchCm"),
        ("PRESENTATION.ThreatFarCm", "ThreatFarCm"),
        ("PRESENTATION.ThreatFrameLiftCm", "ThreatFrameLiftCm"))})
    result["Grammar"]["CreationLiveCap"] = parameters["COMBAT.CreationLiveCap"]
    for group in ("Elements", "Ground"):
        result[group] = {}
    for source, kind, dest in (
        ("COMBAT.ShockSec", "s", "Elements.ShockMs"),
        ("COMBAT.ShockEveryNthHit", "int", "Elements.ShockEveryNthHit"),
        ("COMBAT.ShockRatio", "ratio", "Elements.ShockRatioBp"),
        ("COMBAT.ShockSplashRadiusCm", "cm", "Elements.ShockSplashRadiusCm"),
        ("COMBAT.ChillSec", "s", "Elements.ChillMs"),
        ("COMBAT.ChillAttackSlow", "ratio", "Elements.ChillAttackSlowBp"),
        ("COMBAT.ChillMoveSlow", "ratio", "Elements.ChillMoveSlowBp"),
        ("COMBAT.RotSec", "s", "Elements.RotMs"),
        ("COMBAT.RotHealCut", "ratio", "Elements.RotHealCutBp"),
        ("COMBAT.RotShieldCut", "ratio", "Elements.RotShieldCutBp"),
        ("COMBAT.RotPerSec", "points", "Elements.RotPerSecP2"),
        ("COMBAT.RotAPRatioPerSec", "ratio", "Elements.RotAPRatioPerSecBp"),
        ("COMBAT.ElementSkillRatio", "ratio", "Elements.ElementSkillRatioBp"),
        ("COMBAT.BurnSkillRatioPerSec", "ratio", "Elements.BurnSkillRatioPerSecBp"),
        ("COMBAT.RotSkillRatioPerSec", "ratio", "Elements.RotSkillRatioPerSecBp"),
        ("COMBAT.RotTickSec", "s", "Elements.RotTickMs"),
        ("COMBAT.PushSec", "s", "Elements.PushMs"),
        ("COMBAT.ConductRatio", "ratio", "Elements.ConductRatioBp"),
        ("COMBAT.OverloadRatio", "ratio", "Elements.OverloadRatioBp"),
        ("COMBAT.MeltRatio", "ratio", "Elements.MeltRatioBp"),
        ("COMBAT.MethaneRatio", "ratio", "Elements.MethaneRatioBp"),
        ("COMBAT.MethaneBurnStacks", "int", "Elements.MethaneBurnStacks"),
        ("COMBAT.MethaneRadiusCm", "cm", "Elements.MethaneRadiusCm"),
        ("COMBAT.FreezeRootSec", "s", "Elements.FreezeRootMs"),
        ("COMBAT.FermentRotSec", "s", "Elements.FermentRotMs"),
        ("COMBAT.FermentHealCut", "ratio", "Elements.FermentHealCutBp"),
        ("COMBAT.ShatterSkillDamage", "ratio", "Elements.ShatterSkillDamageBp"),
        ("COMBAT.ShatterSec", "s", "Elements.ShatterMs"),
        ("COMBAT.CorrodeBreachStacks", "int", "Elements.CorrodeBreachStacks"),
        ("COMBAT.CorrodeBreachSec", "s", "Elements.CorrodeBreachMs"),
        ("COMBAT.FrostbiteAttackSlow", "ratio", "Elements.FrostbiteAttackSlowBp"),
        ("COMBAT.FrostbiteSec", "s", "Elements.FrostbiteMs"),
        ("GROUND.PuddleRadiusCm", "cm", "Ground.PuddleRadiusCm"),
        ("GROUND.PuddleSec", "s", "Ground.PuddleMs"),
        ("GROUND.PuddleTickSec", "s", "Ground.PuddleTickMs"),
        ("GROUND.IceRadiusCm", "cm", "Ground.IceRadiusCm"),
        ("GROUND.IceSec", "s", "Ground.IceMs"),
        ("GROUND.IceAccelScale", "ratio", "Ground.IceAccelScaleBp"),
        ("GROUND.IceDisplacementScale", "ratio", "Ground.IceDisplacementScaleBp"),
        ("GROUND.FireRadiusCm", "cm", "Ground.FireRadiusCm"),
        ("GROUND.FireSec", "s", "Ground.FireMs"),
        ("GROUND.FireTickSec", "s", "Ground.FireTickMs"),
        ("GROUND.FireBurnStacks", "int", "Ground.FireBurnStacks"),
        ("GROUND.MiasmaRadiusCm", "cm", "Ground.MiasmaRadiusCm"),
        ("GROUND.MiasmaSec", "s", "Ground.MiasmaMs"),
        ("GROUND.MiasmaTickSec", "s", "Ground.MiasmaTickMs"),
        ("GROUND.FieldRadiusCm", "cm", "Ground.FieldRadiusCm"),
        ("GROUND.FieldSec", "s", "Ground.FieldMs"),
        ("GROUND.FieldTickSec", "s", "Ground.FieldTickMs"),
        ("GROUND.FieldRatio", "ratio", "Ground.FieldRatioBp"),
        ("GROUND.MaxPerOwner", "int", "Ground.MaxPerOwner"),
        ("GROUND.MaxTotal", "int", "Ground.MaxTotal"),
    ):
        group, field = dest.split(".")
        value = parameters[source]
        result[group][field] = rational(value) if kind == "cm" else value if kind == "int" else scalar(value)
    # P4-D street props (FLDDemoPropParameters).
    result["Props"] = {}
    for source, kind, dest in (
        ("PushThroughKeep", "ratio", "PushThroughKeepBp"), ("HydrantWetRadiusCm", "cm", "HydrantWetRadiusCm"),
        ("HydrantPuddleSec", "s", "HydrantPuddleMs"), ("OverloadFuseSec", "s", "OverloadFuseMs"),
        ("OverloadRadiusCm", "cm", "OverloadRadiusCm"), ("OverloadBurnStacks", "int", "OverloadBurnStacks"),
        ("CoolerIceRadiusCm", "cm", "CoolerIceRadiusCm"), ("CoolerIceSec", "s", "CoolerIceMs"),
        ("CoolerOrbMomentum", "momentum", "CoolerOrbMomentumP2"), ("CaptureClearCm", "cm", "CaptureClearCm"),
        ("DeliveryClearCm", "cm", "DeliveryClearCm"), ("BridgeClearWidthCm", "cm", "BridgeClearWidthCm"),
        ("LayoutCount", "int", "LayoutCount"), ("LayoutKeepClearCm", "cm", "LayoutKeepClearCm"),
        ("LayoutLaneClearCm", "cm", "LayoutLaneClearCm"),
    ):
        value = parameters["PROP." + source]
        result["Props"][dest] = rational(value) if kind == "cm" else value if kind == "int" else scalar(value)
    m = lambda key: parameters["MILESTONE." + key]
    result["Milestone"] = {
        "Tier1Points": parameters["GROWTH.MilestoneTier1Points"], "Tier2Points": parameters["GROWTH.MilestoneTier2Points"],
        "Tier3Points": parameters["GROWTH.MilestoneTier3Points"],
        "StockpileShieldMaxHPBp": scalar(m("StockpileShieldMaxHPRatio")), "DamagedMomentumBp": scalar(m("DamagedMomentumRatio")),
        "DamagedMomentumIntervalMs": scalar(m("DamagedMomentumIntervalSec")), "FinisherHPBp": scalar(m("FinisherHPRatio")),
        "ScoutRefreshMs": scalar(m("ScoutRefreshSec")), "LeashRegainBp": scalar(m("LeashRegainRatio")), "ReclaimMs": scalar(m("ReclaimSec")),
        "LayersCapBaseBp": scalar(m("LayersCapBaseRatio")), "LayersCapPerResistBp": scalar(m("LayersCapPerResistRatio")),
        "LayersCapMaxBp": scalar(m("LayersCapMaxRatio")), "InstallmentMsPerMomentum": scalar(m("InstallmentSecPerMomentum")),
        "MileageDistanceCm": rational(m("MileageDistanceCm")), "MileageCooldownCutMs": scalar(m("MileageCooldownCutSec")),
        "TakeoverSprayBp": scalar(m("TakeoverSprayRatio")), "HoldShieldMaxHPBp": scalar(m("HoldShieldMaxHPRatio")),
        "PickpocketStacks": m("PickpocketStacks"), "PickpocketWindowMs": scalar(m("PickpocketWindowSec")),
        "PickpocketRegrabMs": scalar(m("PickpocketRegrabSec")), "GhostDelayMs": scalar(m("GhostDelaySec")),
        "AgilityTier2AttackSpeedBp": scalar(m("AgilityTier2AttackSpeedRatio")),
        "AgilityTier3AttackSpeedBp": scalar(m("AgilityTier3AttackSpeedRatio")),
        "PickpocketOverheatStacks": m("PickpocketOverheatStacks"), "ZoneChannelHoldMs": scalar(m("ZoneChannelHoldSec")),
        "ZoneChannelCooldownMs": scalar(m("ZoneChannelCooldownSec")), "HeavyCarryPushCutBp": scalar(m("HeavyCarryPushCutRatio")),
    }
    result["DamageFactorTechCapBp"] = scalar(parameters["DAMAGE.FactorTechCap"])
    result["ChainEndMs"] = scalar(parameters["CHAIN.EndSec"])
    result["Cards"] = {dest: parameters["CARDS." + dest] for dest in (
        "CapacityBase", "LevelsPerSlot", "OfferSize", "FreeRerolls", "RerollsPerRest", "SkipPoints", "OfferEveryLevels",
        "RerollWeightFade", "SellPoints", "HitGrowthContenderProgress", "HitGrowthMonsterProgress")}
    result["Cards"]["RestBuildOffers"] = parameters["REST.BuildOffers"]
    result["Cards"]["RestMechanismOffers"] = parameters["REST.MechanismOffers"]
    result["Cards"]["VocabWeightBp"] = scalar(parameters["CARDS.VocabWeight"])
    result["Cards"]["OfferScoreWeightBp"] = scalar(parameters["CARDS.OfferScoreWeight"])
    for source, dest in (('SkillScaleStrengthAD', 'SkillScaleStrengthADBp'), ('SkillScaleBrainsAP', 'SkillScaleBrainsAPBp'), ('SkillScalePhysiqueMaxHP', 'SkillScalePhysiqueMaxHPBp'), ('SkillScaleThickSkinResist', 'SkillScaleThickSkinResistBp'), ('SkillScaleAgilityAttackSpeed', 'SkillScaleAgilityP2'), ('BasicScaleStrengthAD', 'BasicScaleStrengthADBp'), ('BasicScaleBrainsAP', 'BasicScaleBrainsAPBp'), ('BasicScalePhysiqueMaxHP', 'BasicScalePhysiqueMaxHPBp'), ('BasicScaleThickSkinResist', 'BasicScaleThickSkinResistBp'), ('BasicScaleAgilityAttackSpeed', 'BasicScaleAgilityP2'), ('MalletHandsShare', 'MalletHandsShareBp'), ('DuplicateCopyShare', 'DuplicateCopyShareBp'), ('GrowthRateBonus', 'GrowthRateBonusBp'), ('GrowthDeathLoss', 'GrowthDeathLossBp'), ('GrowthPeakKeep', 'GrowthPeakKeepBp'), ('StanceCounterSlow', 'StanceCounterSlowBp'), ('StanceCounterSlowSec', 'StanceCounterSlowMs')):
        result["Cards"][dest] = scalar(parameters["CARDS." + source])
    result["Cards"]["IdleCarryMs"] = scalar(parameters["CARDS.IdleCarrySec"])
    result["Cards"]["FistSkillShareBp"] = scalar(parameters["CARDS.FistSkillShare"])
    result["Cards"]["FistSkillCooldownMs"] = scalar(parameters["CARDS.FistSkillCooldownSec"])
    o = lambda key: parameters["OBJECTIVE." + key]
    result["Objective"] = {
        "StartMs": scalar(o("StartSec")), "AnnounceLeadMs": scalar(o("AnnounceLeadSec")), "FlagWindowMs": scalar(o("FlagWindowSec")),
        "FlagRadiusCm": rational(o("FlagRadiusCm")), "FlagSprayMs": scalar(o("FlagSpraySec")), "FlagPoints": o("FlagPoints"),
        "ArenaMs": scalar(o("ArenaSec")), "ArenaRadiusCm": rational(o("ArenaRadiusCm")), "ArenaPoints": o("ArenaPoints"),
        "ArenaEntrantsPerPoint": o("ArenaEntrantsPerPoint"),
        "FlagRewardXP": o("FlagRewardXP"), "FlagOrbs": o("FlagOrbs"), "ArenaRewardXP": o("ArenaRewardXP"),
        "ArenaPointsMin": o("ArenaPointsMin"), "ArenaPointsMax": o("ArenaPointsMax"), "ArenaFloorPoints": o("ArenaFloorPoints"),
        "ArenaFloorDamageP2": scalar(o("ArenaFloorDamage")), "ArenaMinOpenMs": scalar(o("ArenaMinOpenSec")), "EscortPoints": o("EscortPoints"),
        "EscortRewardXP": o("EscortRewardXP"), "EscortOrbs": o("EscortOrbs"), "EscortExpireOrbs": o("EscortExpireOrbs"),
        "ArenaCooldownHasteBp": scalar(o("ArenaCooldownHaste")), "EscortMs": scalar(o("EscortSec")),
        "EscortDockMinCm": rational(o("EscortDockMinCm")), "EscortDockMaxCm": rational(o("EscortDockMaxCm")),
        "EscortRouteSeparationCm": rational(o("EscortRouteSeparationCm")),
        "EscortDockPushMinCm": rational(o("EscortDockPushMinCm")), "EscortDockPushMaxCm": rational(o("EscortDockPushMaxCm")),
        "EscortDockPushStepCm": rational(o("EscortDockPushStepCm")), "EscortDockCoreClearCm": rational(o("EscortDockCoreClearCm")),
    }
    result["Brawl"] = {
        "Rounds": parameters["BRAWL.Rounds"],
        "PickMs": scalar(parameters["BRAWL.PickSec"]),
        "EntryMs": scalar(parameters["BRAWL.EntrySec"]),
        "RoundMs": scalar(parameters["BRAWL.RoundSec"]),
        "OvertimeMs": scalar(parameters["BRAWL.OvertimeSec"]),
        "FinalCapMs": scalar(parameters["BRAWL.FinalCapSec"]),
        "FirstLevel": parameters["BRAWL.FirstLevel"],
        "LevelsPerRound": parameters["BRAWL.LevelsPerRound"],
        "OffersPerRound": parameters["BRAWL.OffersPerRound"],
        "KillPoints": parameters["BRAWL.KillPoints"],
        "AssistPoints": parameters["BRAWL.AssistPoints"],
        "CrownKillPoints": parameters["BRAWL.CrownKillPoints"],
        "AssistWindowMs": scalar(parameters["BRAWL.AssistWindowSec"]),
        "AssistMaxHPBp": scalar(parameters["BRAWL.AssistMaxHPRatio"]),
        "RespawnMs": scalar(parameters["BRAWL.RespawnSec"]),
        "RespawnProtectMs": scalar(parameters["BRAWL.RespawnProtectSec"]),
        "FinalLeaderLives": parameters["BRAWL.FinalLeaderLives"],
        "FinalLeaderSeats": parameters["BRAWL.FinalLeaderSeats"],
        "FinalLives": parameters["BRAWL.FinalLives"],
        "ArenaRadiusCm": rational(parameters["BRAWL.ArenaRadiusCm"]),
        "SpawnRingCm": rational(parameters["BRAWL.SpawnRingCm"]),
        "DefaultOpponents": parameters["BRAWL.DefaultOpponents"],
    }
    c = lambda key: parameters["CHASE." + key]
    result["Chase"] = {
        "SonarPulseMs": scalar(c("SonarPulseSec")), "SonarDelayMs": scalar(c("SonarDelaySec")),
        "RouteSeparationCm": rational(c("RouteSeparationCm")), "BoostMs": scalar(c("BoostSec")),
        "BoostCarrierMs": scalar(c("BoostCarrierSec")), "RouteThroatCm": rational(c("RouteThroatCm")),
        "BoostTwinDetourCm": rational(c("BoostTwinDetourCm")),
        "BoostCarrierSpeedBp": scalar(c("BoostCarrierSpeedRatio")), "BoostChaserSpeedBp": scalar(c("BoostChaserSpeedRatio")),
        "BoostSlowWards": c("BoostSlowWards"), "OverheatStallMs": scalar(c("OverheatStallSec")),
        "OverheatProgressCm": rational(c("OverheatProgressCm")), "OverheatGateDistanceCm": rational(c("OverheatGateDistanceCm")),
        "OverheatLifeBurnBp": scalar(c("OverheatLifeBurnScale")),
    }
    result["Economy"] = {
        "ActivePerSegment": parameters["CAMP.ActivePerSegment"], "ActiveHotspotShareBp": scalar(parameters["CAMP.ActiveHotspotShare"]),
        "ActiveMinHigh": parameters["CAMP.ActiveMinHigh"], "ActiveQuadrantUpper": parameters["CAMP.ActiveQuadrantUpper"],
        "ActiveQuadrantLower": parameters["CAMP.ActiveQuadrantLower"], "HotspotSmokeLeadMs": scalar(parameters["CAMP.HotspotSmokeLeadSec"]),
        "BossOrbDelayMs": scalar(parameters["BOSS.OrbDelaySec"]), "BossOrbs": parameters["BOSS.Orbs"],
        "BossOrbPickLimit": parameters["BOSS.OrbPickLimit"], "PointOrbPoints": parameters["ORB.PointOrbPoints"],
        "OrbScatterRadiusCm": rational(parameters["ORB.ScatterRadiusCm"]), "EventPointSoftCap": parameters["FIELD.EventPointSoftCap"],
        "EventPointOverflowBp": scalar(parameters["FIELD.EventPointOverflowRatio"]),
    }
    d = lambda key: parameters["DAILY." + key]
    result["Daily"] = {
        "VoteCandidates": d("VoteCandidates"), "VoteMs": scalar(d("VoteSec")), 
        "TyphoonIntervalMs": scalar(d("TyphoonIntervalSec")), "TyphoonPushCm": rational(d("TyphoonPushCm")),
        "TyphoonWarnMs": scalar(d("TyphoonWarnSec")), "BumperDashCooldownCutBp": scalar(d("BumperDashCooldownCut")),
        "BumperPushCm": rational(d("BumperPushCm")), "PinballBounceRatioBp": scalar(d("PinballBounceRatio")),
        "PinballBounceCount": d("PinballBounceCount"), "PinballTransferRatioBp": scalar(d("PinballTransferRatio")),
        "SwapIntervalMs": scalar(d("SwapIntervalSec")), "SwapWarnMs": scalar(d("SwapWarnSec")),
        "ContagionRadiusCm": rational(d("ContagionRadiusCm")), "ContagionCooldownMs": scalar(d("ContagionCooldownSec")),
        "IceBrakeScaleBp": scalar(d("IceBrakeScale")), "IceAccelScaleBp": scalar(d("IceAccelScale")), "TyphoonProjectileTurnBp": scalar(d("TyphoonProjectileTurn")), "HideStillMs": scalar(d("HideStillSec")), "HideRevealMs": scalar(d("HideRevealSec")), "BountyKillScoreScaleBp": scalar(d("BountyKillScoreScale")), "PotatoFuseMs": scalar(d("PotatoFuseSec")), "PotatoDamageBp": scalar(d("PotatoDamage")), "PotatoPassImmuneMs": scalar(d("PotatoPassImmuneSec")), "PotatoRespawnMs": scalar(d("PotatoRespawnSec")), "TetherReachCm": rational(d("TetherReachCm")), "TetherMs": scalar(d("TetherSec")), "TetherLengthCm": rational(d("TetherLengthCm")), "TetherRetieMs": scalar(d("TetherRetieSec")), "FreeSkillCooldownCutBp": scalar(d("FreeSkillCooldownCut")), "FreeSkillHPCostBp": scalar(d("FreeSkillHPCost")), "AirdropIntervalMs": scalar(d("AirdropIntervalSec")), "GrowPerKillBp": scalar(d("GrowPerKill")), "GrowMaxStacks": d("GrowMaxStacks"),
    }
    a = lambda key: parameters["AFFIX." + key]
    result["Affix"] = {
        "ChanceBp": scalar(a("Chance")), "OvertimeAttackSpeedBp": scalar(a("OvertimeAttackSpeed")),
        "TeambuildXPScaleBp": scalar(a("TeambuildXPScale")),
        "FridgePoints": a("FridgePoints"), "BonusHPBp": scalar(a("BonusHP")), "BonusPoints": a("BonusPoints"),
        "LayoffAttackBp": scalar(a("LayoffAttack")),
        "AuditTelegraphCutBp": scalar(a("AuditTelegraphCut")), "AuditSkillPointsMax": a("AuditSkillPointsMax"), "AuditPoints": a("AuditPoints"),
    }
    x = lambda key: parameters["EXPLORE." + key]
    result["ElementDrop"] = {field: scalar(parameters[key]) for key, field in (("ELEMENT.LevelDropChance", "LevelChanceBp"), ("ELEMENT.KillDropChance", "KillChanceBp"))}
    result["Explore"] = {
        "LockerCount": x("LockerCount"), "LockerRadiusCm": rational(x("LockerRadiusCm")),
        "LockerChannelMs": scalar(x("LockerChannelSec")),
        "LockerPoints": x("LockerPoints"), "PeddlerEarliestMs": scalar(x("PeddlerEarliestSec")),
        "PeddlerLatestMs": scalar(x("PeddlerLatestSec")), "PeddlerOffsetCm": rational(x("PeddlerOffsetCm")),
        "PeddlerHPP2": scalar(x("PeddlerHP")), "PeddlerMoveSpeedCmPerSec": rational(x("PeddlerMoveSpeed")),
        "PeddlerStayMs": scalar(x("PeddlerStaySec")), "PeddlerPoints": x("PeddlerPoints"),
        "LockerEarliestMs": scalar(x("LockerEarliestSec")), "LockerLatestMs": scalar(x("LockerLatestSec")),
        "LockerStayMs": scalar(x("LockerStaySec")),
        "ColdLockerRewardXP": x("ColdLockerRewardXP"), "ColdLockerPoints": x("ColdLockerPoints"),
        "RestDummyMinCm": rational(parameters["REST.DummyMinCm"]), "RestDummyMaxCm": rational(parameters["REST.DummyMaxCm"]),
        "RestDummyResetMs": scalar(parameters["REST.DummyResetSec"]),
    }
    result["Shop"] = {dest: parameters["SHOP." + dest] for dest in (
        "CardSlots", "VocabCardSlots", "CardPrice", "RefreshPrice", "RefreshStep",
        "SkillPointPrice", "SkillPointMaxPerMatch")}
    result["Shop"]["VocabWeightBp"] = scalar(parameters["SHOP.VocabWeight"])
    result["AI"] = {}
    for source, dest in (
        ("RetreatHPRatio", "RetreatHPBp"), ("ResumeFarmHPRatio", "ResumeFarmHPBp"),
        ("HighCampEntryHPRatio", "HighCampEntryHPBp"), ("HighCampReserveHPRatio", "HighCampReserveHPBp"),
        ("LowCampReserveHPRatio", "LowCampReserveHPBp"), ("CaptureReactionBudgetSec", "CaptureReactionBudgetMs"),
        ("DecisionIntervalSec", "DecisionIntervalMs"), ("RetryPolicy.InitialBackoffSec", "RetryInitialBackoffMs"),
        ("RetryPolicy.MaxBackoffSec", "RetryMaxBackoffMs"), ("ExploreRevisitIntervalSec", "ExploreRevisitIntervalMs"),
        ("EngagementBudgetSec", "EngagementBudgetMs"),
    ):
        result["AI"][dest] = scalar(parameters["AI." + source])
    result["AI"]["RetryMaxAttempts"] = parameters["AI.RetryPolicy.MaxAttempts"]
    result["AI"]["CardVocabScore"] = parameters["AI.CardVocabScore"]
    result["AI"]["RecipeScore"] = parameters["AI.RecipeScore"]
    result["AI"]["RecipeCompleteScore"] = parameters["AI.RecipeCompleteScore"]
    result["AI"]["LeaderHuntMaxLevelGap"] = parameters["AI.LeaderHuntMaxLevelGap"]
    result["AI"]["BreakoutChanceBp"] = scalar(parameters["AI.BreakoutChance"])
    result["AI"]["BreakoutCardScore"] = parameters["AI.BreakoutCardScore"]
    result["AI"]["XPBonusBp"] = scalar(parameters["AI.XPBonus"])
    result["AI"]["MaxLevelPointXP"] = parameters["AI.MaxLevelPointXP"]
    result["AI"]["DodgeChanceBp"] = scalar(parameters["AI.DodgeChance"])
    result["AI"]["EnemyGroundPathCostBp"] = scalar(parameters["AI.EnemyGroundPathCost"])
    result["AI"]["ObjectiveEntryHPBp"] = scalar(parameters["AI.ObjectiveEntryHPRatio"])
    result["AI"]["OrbDetourMissingBp"] = scalar(parameters["AI.OrbDetourMissingRatio"])
    result["AI"]["ObjectiveReachCm"] = rational(parameters["AI.ObjectiveReachCm"])
    result["AI"]["CardSkipChanceBp"] = scalar(parameters["AI.CardSkipChance"])
    result["AI"]["HotspotCards"] = [{"Hotspot": HOTSPOT_IDS[row["hotspot"]], "VocabMask": vocab_mask(row["vocab"]),
        "Cards": list(row["cards"]), "Score": row["score"]} for row in parameters["AI.HotspotCards"]]
    for source, dest in (
        ("ReserveReleaseHPRatio", "ReserveReleaseHPBp"), ("ReserveExecuteHPRatio", "ReserveExecuteHPBp"),
        ("ChannelEtaMarginSec", "ChannelEtaMarginMs"), ("PulseTurnWindowSec", "PulseTurnWindowMs"),
        ("CarryStallGuardSec", "CarryStallGuardMs"), ("DeadEmblemMarginSec", "DeadEmblemMarginMs"),
        ("ArenaStayCapSec", "ArenaStayCapMs"), ("ArenaOutmatchMaxHPRatio", "ArenaOutmatchMaxHPBp"),
        ("CampFinishHPRatio", "CampFinishHPBp"), ("BehindCampReserveHPRatio", "BehindCampReserveHPBp"),
        ("OpenWeakTargetHPRatio", "OpenWeakTargetHPBp"),
    ):
        result["AI"][dest] = scalar(parameters["AI." + source])
    result["AI"]["RouteBlockCount"] = parameters["AI.RouteBlockCount"]
    result["AI"]["BridgeBrawlCount"] = parameters["AI.BridgeBrawlCount"]
    for key in ("RouteBlockRadiusCm", "RouteSwitchBacktrackCm", "AmbushGateOffsetCm", "InterceptLeadCm"):
        result["AI"][key] = rational(parameters["AI." + key])
    result["Momentum"] = {
        "MaxP2": scalar(parameters["MOMENTUM.Max"]), "StartP2": scalar(parameters["MOMENTUM.Start"]),
        "CombatPerSec": rational(parameters["MOMENTUM.CombatPerSec"]),
        "BasicPerRefP2": scalar(parameters["MOMENTUM.BasicPerRefInterval"]),
        "BasicRefIntervalMs": scalar(parameters["MOMENTUM.BasicRefIntervalSec"]),
        "SkillHitP2": scalar(parameters["MOMENTUM.SkillHit"]), "ReactionP2": scalar(parameters["MOMENTUM.Reaction"]),
        "IdleDelayMs": scalar(parameters["MOMENTUM.IdleDelaySec"]),
        "IdleReturnPerSec": rational(parameters["MOMENTUM.IdleReturnPerSec"]),
    }
    result["Combo"] = {"StepRatiosBp": [scalar(value) for value in parameters["COMBO.StepRatios"]],
                       "ResetMs": scalar(parameters["COMBO.ResetSec"])}
    result["Empower"] = {
        "bEnabled": parameters["EMPOWER.Enabled"] != 0,
        "ThresholdP2": scalar(parameters["EMPOWER.Threshold"]), "CostP2": scalar(parameters["EMPOWER.Cost"]),
        "CombatPerSec": rational(parameters["EMPOWER.CombatPerSec"]),
        "SkillHitTargets": parameters["EMPOWER.SkillHitTargets"],
        "DerivedReactionP2": scalar(parameters["EMPOWER.DerivedReaction"]),
        "DamagedPerPercentP2": scalar(parameters["EMPOWER.DamagedPerPercent"]),
        "StrikeWindupMs": scalar(parameters["EMPOWER.StrikeExtraWindupSec"]),
        "FistConeLengthCm": rational(parameters["EMPOWER.FistConeLengthCm"]),
        "FistConeAngleDegrees": rational(parameters["EMPOWER.FistConeAngleDeg"]),
        "FistConeRatioBp": scalar(parameters["EMPOWER.FistConeRatio"]),
        "FistPushCm": rational(parameters["EMPOWER.FistPushCm"]),
        "DashContactCap": parameters["EMPOWER.DashContactCap"],
        "QuakeRadiusCm": rational(parameters["EMPOWER.QuakeRadiusCm"]),
        "QuakeSlowBp": scalar(parameters["EMPOWER.QuakeSlow"]), "QuakeSlowMs": scalar(parameters["EMPOWER.QuakeSlowSec"]),
        "ShapeScaleBp": scalar(parameters["EMPOWER.ShapeScale"]), "ExtraCount": parameters["EMPOWER.ExtraCount"],
        "GuardBurstRatioBp": scalar(parameters["EMPOWER.GuardBurstRatio"]),
        "GuardBurstRadiusCm": rational(parameters["EMPOWER.GuardBurstRadiusCm"]),
        "WardFuseMs": scalar(parameters["EMPOWER.WardFuseSec"]),
        "GroundLifeMs": scalar(parameters["EMPOWER.GroundSec"]), "WallStunMs": scalar(parameters["EMPOWER.WallStunSec"]),
        "ConeAngleScaleBp": scalar(parameters["EMPOWER.ConeAngleScale"]),
        "FireBurnStacks": parameters["EMPOWER.ElementFireBurnStacks"],
        "WaterSlowBp": scalar(parameters["EMPOWER.ElementWaterSlow"]), "WaterSlowMs": scalar(parameters["EMPOWER.ElementWaterSlowSec"]),
        "ShockReactionBp": scalar(parameters["EMPOWER.ElementShockReactionRatio"]),
        "RotDurationBp": scalar(parameters["EMPOWER.ElementRotDurationScale"]),
        "ChillRootMs": scalar(parameters["EMPOWER.ElementChillRootSec"]),
    }
    result["SkillRanks"] = {
        "CooldownFloorMs": scalar(parameters["SKILL.CooldownFloorSec"]),
    }
    result["NonAttack"] = {dest: scalar(parameters["SKILL.NonAttack" + source]) for source, dest in (
        ("CostRatio", "CostBp"), ("CooldownRatio", "CooldownBp"), ("GainRatio", "GainBp"))}
    result["Slots"] = {dest: scalar(parameters[source]) for source, dest in (
        ("SKILL.QMinReuseSec", "QMinReuseMs"), ("SKILL.WMinReuseSec", "WMinReuseMs"), ("SKILL.EMinReuseSec", "EMinReuseMs"),
        ("SKILL.AceShapeScale", "AceShapeScaleBp"), ("SKILL.AceWallStunSec", "AceWallStunMs"), ("SKILL.WallLengthCap", "WallLengthCapBp"),
        ("SKILL.BlankScalePhysiquePerPoint", "PhysiquePerPointP2"), ("SKILL.BlankScaleThickSkinPerPoint", "ThickSkinPerPointP2"),
        ("SKILL.BlankScaleStrengthPerPoint", "StrengthPerPointP2"), ("SKILL.BlankScaleBrainsPerPoint", "BrainsPerPointP2"),
        ("SKILL.BlankScaleAgilityPerPoint", "AgilityPerPointP2"))}
    result["Flight"] = {dest: scalar(parameters[source]) for source, dest in (
        ("SKILL.KineticSpeedStepRatio", "KineticStepBp"), ("SKILL.KineticDamagePerStep", "KineticDamagePerStepBp"),
        ("SKILL.KineticPushPerStep", "KineticPushPerStepBp"), ("SKILL.FlightDamageCap", "FlightDamageCapBp"),
        ("SKILL.KineticPushCap", "KineticPushCapBp"), ("PRESENTATION.FlightHeavyBelowRatio", "HeavyBelowBp"),
        ("PRESENTATION.FlightFastRatio", "FastFromBp"), ("PRESENTATION.FlightSupersonicRatio", "SupersonicFromBp"))}
    return result


def monster_skill(row=None):
    patterns=("Basic","Enrage","Cone","Charge","Projectile","Guard","Circle","SweepLine","EchoCircle","Fan","DoubleCircle","RotatingCone")
    result={"Name":"", "Pattern":0}
    for source,dest in (("every","Every"),("angle","AngleDegrees"),("pulses","Pulses"),("pulse_angle","PulseAngleDegrees"),
                        ("evolve_stage","EvolveStage"),("echo_stage","EchoStage")):
        result[dest]=row[source] if row else 0
    for source,dest in (("windup","WindupMs"),("recovery","RecoveryMs"),("ratio","RatioBp"),("pulse_interval","PulseIntervalMs"),
                        ("passive","PassiveBp"),("evolved_passive","EvolvedPassiveBp"),("guard_duration","GuardDurationMs"),
                        ("echo_delay","EchoDelayMs"),("echo_ratio","EchoRatioBp"),("evolved_slow","EvolvedSlowBp"),
                        ("evolved_slow_duration","EvolvedSlowMs"),("low_hp_threshold","LowHPThresholdBp"),("low_hp_haste","LowHPHasteBp")):
        result[dest]=scalar(row[source]) if row else 0
    for source,dest in (("range","RangeCm"),("radius","RadiusCm"),("offset","OffsetCm"),("projectile_speed","ProjectileSpeedCmPerSec")):
        result[dest]=rational(row[source]) if row else rational()
    if row:result.update(Name=row["name"],Pattern=patterns.index(row["pattern"]))
    return result


def expected_projection(compilation):
    """Independent named-member assertions, not source JSON/hash-only assertions."""
    data = json.loads(compilation.outputs[demo.CONTENT_OUTPUT])
    manifest = json.loads(compilation.outputs[demo.MANIFEST_OUTPUT])
    identity = {
        "Root": compilation.digest.hex(), "Content": manifest["content"]["sha256"], "World": manifest["world"]["sha256"],
        "AuthorSchema": manifest["author_schema_sha256"], "NativeIds": manifest["native_ids_sha256"],
        "NativeContract": manifest["native_contract_sha256"], "Display": manifest["display_sha256"],
        "WorldContract": manifest["world"]["contract"]["sha256"],
    }
    identity = {key: {"Bytes": list(bytes.fromhex(value))} for key, value in identity.items()}
    identity.update({
        "SchemaVersion": manifest["schema_version"], "HandlerRevision": manifest["handler_revision"],
        "ProjectionRevision": manifest["projection_revision"], "WorldSchemaVersion": manifest["world"]["contract"]["schema_version"],
        "WorldProjectionRevision": manifest["world"]["contract"]["projection_revision"],
        "ApprovalStatus": data["identity"]["approval"]["status"], "ApprovalDecision": data["identity"]["approval"]["decision"],
    })
    formulas = {key: FORMULAS.index(value) for key, value in data["formulas"].items() if type(value) is str}
    formulas.update({key + "P2": scalar(data["formulas"][key]) for key in ("ResistanceScale", "HasteScale")})
    policies = {key: POLICIES.index(value) if type(value) is str else
                [("Move", "Dash").index(entry) for entry in value] if type(value) is list else value
                for key, value in data["policies"].items()}
    character = data["character"]
    dash = character["dash"]
    dash_opcode = json.loads(compilation.inputs[demo.IDS_SOURCE])["effect_ops"]["dash"]
    innate_dash = dash_definition({"target": {"mode": "DirectionDash"}, "values": {
        "cooldown": dash["cooldown"],
        "effects": [{"opcode": dash_opcode, "distance": dash["distance"], "duration": dash["duration"]}]}})
    result = {
        "Identity": identity, "Parameters": parameter_projection(data["parameters"]), "Formulas": formulas, "Policies": policies,
        "Character": {"Id": character["id"], "NativeId": character["native_id"], "BasicTarget": 1,
                      "BasicADRatioBp": scalar(character["basic_attack"]["ad_ratio"]),
                      "BasicIntervalMs": character["basic_attack"]["interval_ms"], "Dash": innate_dash},
        "Abilities": [{
            "Id": row["id"], "NativeId": row["native_id"], "Target": target(row["target"]),
            "WindupMs": scalar(row["windup"]), "CooldownFamily": row["cooldown_family"],
            "Element": SKILL_ELEMENTS.index(row["element"]), "HitType": HIT_TYPES.index(row["hit_type"]),
            "VocabMask": vocab_mask(row.get("vocab", [])), "Values": values(row),
        } for row in data["abilities"]],
        "Stats": [{"Id": row["id"], "NativeId": row["native_id"], "PerPoint": stats(row["per_point"])} for row in data["stats"]],
        "Cards": [card(row, {stat["id"]: stat["native_id"] for stat in data["stats"]}) for row in data["cards"]],
        "Recipes": [{
            "Id": row["id"], "bAnyDelivery": row["delivery"] == "any",
            "Delivery": 0 if row["delivery"] in ("any", "body") else TARGETS.index(row["delivery"]),
            "bBody": row["delivery"] == "body",
            "Cards": [{"Card": entry["card"], "Copies": entry["copies"],
                       "Element": ELEMENTS.index(entry["element"]) if "element" in entry else 0} for entry in row["cards"]],
            "Effects": [effect(value) for value in row["effects"]],
            "LayerCard": next((card["native_id"] for card in data["cards"] if card["id"] == row.get("layer_card")), 0),
            "GroundElement": ELEMENTS.index(row["ground_element"]) if "ground_element" in row else 0,
        } for row in data["recipes"]],
        "Monsters": [], "Camps": [{"AnchorId": row["anchor_id"], "MonsterId": row["monster_id"]} for row in data["camps"]["placements"]],
        "Progression": {dest: data["progression"][source] for source, dest in (
            ("max_level", "MaxLevel"), ("active_slots", "ActiveSlots"), ("xp_start", "XPStart"),
            ("xp_thresholds", "XPThresholds"), ("xp_to_next", "XPToNext"),
        )},
        "World": {dest: data["world"][source] for source, dest in (
            ("map_id", "MapId"), ("spawn_ids", "SpawnIds"), ("camp_ids", "CampIds"), ("capture_id", "CaptureId"),
        )},
        "Display": [{
            "Id": row["id"], "Namespace": row["namespace"], "NameKey": row["name_key"], "NameText": row["name_text"],
            "DescriptionKey": row["description_key"], "DescriptionText": row["description_text"],
            "FootText": row.get("foot_text", ""), "DetailText": row.get("detail_text", ""),
            "IconId": row["icon_id"], "PortraitIconId": row.get("portrait_icon_id", ""),
        } for row in data["display"]],
    }
    for row in data["camps"]["monsters"]:
        monster = {"Id": row["id"], "NativeId": row["native_id"], "Tier": {"Low": 0, "High": 1, "Elite": 3, "Ancient": 4, "Mid": 5, "Upper": 6}[row["tier"]]}
        for source, dest in (
            ("count_per_camp", "CountPerCamp"), ("attack_interval_ms", "AttackIntervalMs"), ("reward_xp", "RewardXP"),
        ):
            monster[dest] = row[source]
        for source, dest in (
            ("hp", "HPP2"), ("resist", "ResistP2"), ("attack", "AttackP2"),
            ("attack_windup", "AttackWindupMs"), ("lose_target_grace", "LoseTargetGraceMs"),
            ("ap", "APP2"), ("crit_chance", "CritChanceBp"),
        ):
            monster[dest] = scalar(row[source])
        for source, dest in (
            ("attack_speed", "AttackSpeed"), ("attack_range", "AttackRangeCm"), ("move_speed", "MoveSpeedCmPerSec"),
            ("collision_radius", "CollisionRadiusCm"), ("leash_radius", "LeashRadiusCm"), ("perception_radius", "PerceptionRadiusCm"),
            ("hp_regen", "HPRegenPerSec"),
        ):
            monster[dest] = rational(row[source])
        monster["Skill"]=monster_skill(row["skill"])
        result["Monsters"].append(monster)
    # D26 (#79): the Boss block is its rules plus one Boss-tier monster row after the camp tiers.
    boss = data["boss"]
    interval = scalar(boss["attack_interval"])
    divisor = math.gcd(1000, interval)
    result["Boss"] = {"Id": boss["id"], "AppearAtMs": scalar(boss["appear_at"]), "LeaveAtMs": scalar(boss["leave_at"]),
                      "AggroRadiusCm": rational(boss["aggro_radius"]), "AttackerMemoryMs": scalar(boss["attacker_memory"])}
    result["Monsters"].append({
        "Id": boss["id"], "NativeId": boss["native_id"], "Tier": 2, "CountPerCamp": 1, "Skill":monster_skill(), "AttackIntervalMs": interval,
        "RewardXP": boss["reward_xp"], "HPP2": scalar(boss["hp"]), "ResistP2": scalar(boss["resist"]),
        "AttackP2": scalar(boss["attack"]), "AttackWindupMs": scalar(boss["attack_windup"]),
        "LoseTargetGraceMs": scalar(boss["attacker_memory"]), "APP2": 0, "CritChanceBp": 0,
        "AttackSpeed": {"Numerator": 1000 // divisor, "Denominator": interval // divisor}, "AttackRangeCm": rational(boss["attack_range"]),
        "MoveSpeedCmPerSec": rational(boss["move_speed"]), "CollisionRadiusCm": rational(boss["collision_radius"]),
        "LeashRadiusCm": rational(boss["aggro_radius"]), "PerceptionRadiusCm": rational(boss["aggro_radius"]),
        "HPRegenPerSec": rational(),
    })
    return result


def flatten(value, path="", result=None):
    result = {} if result is None else result
    if type(value) is dict:
        for key, child in value.items():
            flatten(child, f"{path}.{key}" if path else key, result)
    elif type(value) is list:
        result[path + ".#"] = str(len(value))
        for index, child in enumerate(value):
            flatten(child, f"{path}[{index}]", result)
    else:
        result[path] = "true" if value is True else "false" if value is False else str(value)
    return result


def _save(path, raw):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(raw)


def _valid_case(output, name, author=None, world=None, literal=None):
    root = output / name
    initial = fixtures.write_fixture(root)
    if author is not None or literal is not None:
        raw = encode(initial if author is None else author)
        if literal is not None:
            raw = raw.replace(b'"__exact_literal__"', literal)
        _save(root / demo.CONTENT_SOURCE, raw)
    if world is not None:
        _save(root / demo.WORLD_SOURCE, encode(world))
    synchronize_world(root)
    compilation = demo.compile_content(root)
    write_outputs(root, compilation)
    assertions = flatten(expected_projection(compilation))
    _save(root / "native_expected.json", encode(demo.canonical(assertions)))
    _save(root / "native_world_expected.json", encode(demo.canonical(flatten(expected_world_projection(compilation)))))
    return compilation, assertions


def _approved_case(output):
    """Mirror approved authors for tests; never promote synthetic fixture values."""
    root = output / "approved_base"
    for path in (demo.CONTENT_SOURCE, demo.SCHEMA_SOURCE, demo.IDS_SOURCE, demo.NATIVE_IDS,
                 demo.WORLD_SOURCE, demo.WORLD_SCHEMA_SOURCE):
        _save(root / path, (demo.ROOT / path).read_bytes())
    synchronize_world(root)
    compilation = demo.compile_content(root)
    demo.check_outputs(demo.ROOT, compilation.outputs)
    write_outputs(root, compilation)
    _save(root / "native_expected.json", encode(demo.canonical(flatten(expected_projection(compilation)))))
    _save(root / "native_world_expected.json", encode(demo.canonical(flatten(expected_world_projection(compilation)))))
    return compilation


def _bundle(compilation):
    return {path: compilation.outputs[path] if path in compilation.outputs else compilation.inputs[path] for path in BUNDLE_PATHS}


def _tamper(compilation, *, content=None, content_raw=None, world=None, ids=None, manifest_change=None):
    """Create explicitly invalid test bytes, re-signing only to reach native semantic checks."""
    bundle = _bundle(compilation)
    manifest = json.loads(bundle[demo.MANIFEST_OUTPUT])
    if content is not None:
        content_raw = encode(demo.canonical(content))
        manifest["display_sha256"] = demo.sha256(encode(content["display"]))
    if content_raw is not None:
        bundle[demo.CONTENT_OUTPUT] = content_raw
    if world is not None:
        old_hash = demo.sha256(bundle[demo.WORLD_OUTPUT])
        bundle[demo.WORLD_OUTPUT] = encode(demo.canonical(world))
        new_hash = demo.sha256(bundle[demo.WORLD_OUTPUT])
        bundle[demo.WORLD_CONTRACT] = bundle[demo.WORLD_CONTRACT].replace(old_hash.encode("ascii"), new_hash.encode("ascii"))
        manifest["world"]["contract"]["sha256"] = demo.sha256(bundle[demo.WORLD_CONTRACT])
    if ids is not None:
        bundle[demo.IDS_SOURCE] = encode(demo.canonical(ids))
        manifest["native_ids_sha256"] = demo.sha256(bundle[demo.IDS_SOURCE])
    manifest["content"]["sha256"] = demo.sha256(bundle[demo.CONTENT_OUTPUT])
    manifest["world"]["sha256"] = demo.sha256(bundle[demo.WORLD_OUTPUT])
    if manifest_change is not None:
        manifest_change(manifest)
    bundle[demo.MANIFEST_OUTPUT] = encode(demo.canonical(manifest))
    digest = demo.sha256(bundle[demo.MANIFEST_OUTPUT])
    bundle[demo.CONTENT_CONTRACT] = demo.content_contract_bytes(manifest["content"]["sha256"], digest)
    return bundle, digest


def _at(value, path):
    for key in path:
        value = value[key]
    return value


def _quantities(value, path=()):
    if type(value) is dict:
        if set(value) == {"unit", "value"}:
            yield path, value
        else:
            for key, child in value.items():
                yield from _quantities(child, path + (key,))
    elif type(value) is list:
        for index, child in enumerate(value):
            yield from _quantities(child, path + (index,))


_worker_reuse = None


def default_jobs():
    # Windows ProcessPoolExecutor refuses more than 61 workers.
    return min(os.cpu_count() or 1, 61)


def _init_worker():
    # Each worker process keeps its own binding-report reuse for the life of the pool.
    global _worker_reuse
    _worker_reuse = DemoWorld.reuse_binding_reports()
    _worker_reuse.__enter__()


def _case_hashes(output, name):
    """Hashes of the files one case's writer has just written, keyed relative to the export root. Each case writes
    only below its own directory."""
    root = Path(output) / name
    return {p.relative_to(output).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(root.rglob("*")) if p.is_file()}


def _valid_job(output, name, author, world, literal):
    compilation, assertions = _valid_case(output, name, author, world, literal)
    return compilation.digest.hex(), assertions, _case_hashes(output, name)


def _approved_job(output):
    return _approved_case(output).digest.hex(), _case_hashes(output, "approved_base")


class _InlinePool:
    """Runs jobs immediately in this process, for jobs=1."""

    class _Done:
        def __init__(self, value):
            self._value = value

        def result(self):
            return self._value

    def submit(self, function, *args):
        return self._Done(function(*args))

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


def export(output, *, profile="full", value_mutations=True, jobs=None, written=None):
    """Write the selected fixture profile. Valid cases compile in up to `jobs` processes (default: CPU count); the written
    bytes and index order do not depend on `jobs`. When `written` is a dict, each writer records there the hash of
    every file it wrote, keyed relative to `output`."""
    jobs = default_jobs() if jobs is None else jobs
    demo.require(type(jobs) is int and jobs >= 1, "FixtureJobs", output, "jobs must be a positive integer")
    demo.require(profile in PROFILES, "FixtureProfile", output, f"profile must be one of {PROFILES}")
    # Most cases share the fixture world and its binding sections; validate each distinct pair once per process.
    with DemoWorld.reuse_binding_reports():
        return _export(output, profile=profile, value_mutations=value_mutations, jobs=jobs,
                       written={} if written is None else written)


def _export(output, *, profile, value_mutations, jobs, written):
    output = Path(output)
    resolved = output.resolve()
    artifacts = (demo.ROOT / "Artifacts").resolve()
    demo.require(resolved.is_relative_to(artifacts) and resolved != artifacts and not output.exists(),
                 "FixturePath", output, "test output must be a NEW directory below this worktree's Artifacts")
    output = resolved
    output.mkdir(parents=True)
    index = {"format": "demo-native-fixtures-1", "test_only": True, "valid": [], "invalid": []}
    base, base_assertions = _valid_case(output, "base")
    written.update(_case_hashes(output, "base"))
    index["valid"].append({"name": "base", "catalog_sha256": base.digest.hex(), "changed_paths": [], "mutated_quantity": ""})
    pool = _InlinePool() if jobs == 1 else ProcessPoolExecutor(jobs, initializer=_init_worker)
    with pool:
        approved = pool.submit(_approved_job, output)
        pending = []

        def valid(name, author=None, world=None, literal=None, mutated_quantity=""):
            # Snapshot the inputs now: callers reuse and mutate the same author between cases.
            job = pool.submit(_valid_job, output, name, deepcopy(author), deepcopy(world), literal)
            pending.append((name, mutated_quantity, job))

        if profile == "runtime":
            _export_exact_integer_case(valid)
            _export_world_spawn_shift_case(valid)
            _export_runtime_refusal(output, index, base, written)
        else:
            _export_cases(output, index, base, value_mutations, valid, written)
        approved_digest, approved_files = approved.result()
        written.update(approved_files)
        index["valid"].append({"name": "approved_base", "catalog_sha256": approved_digest,
                              "changed_paths": [], "mutated_quantity": ""})
        for name, mutated_quantity, job in pending:
            digest, assertions, files = job.result()
            written.update(files)
            changes = [key for key, value in assertions.items() if not key.startswith("Identity.") and base_assertions.get(key) != value]
            index["valid"].append({"name": name, "catalog_sha256": digest,
                                  "changed_paths": changes, "mutated_quantity": mutated_quantity})
    raw = encode(demo.canonical(index))
    _save(output / "index.json", raw)
    written["index.json"] = hashlib.sha256(raw).hexdigest()
    return index


# #198: the quantities of an active's single value set (its cost, cooldown and every effect term).
ABILITY_VALUE_FIELDS = ("momentum_cost", "cooldown", "effects")


def value_quantity_kind(path):
    """A value quantity's path without its list indices: the projection is the same for every active and effect row,
    so one mutation per kind covers it."""
    return re.sub(r"\[\d+\]", "[]", path)


def _value_mutation(author, path):
    """Change one quantity of an active's value set by the smallest step its storage keeps."""
    changed = deepcopy(author)
    quantity = _at(changed, path)
    delta = Decimal("0.001") if quantity["unit"] == "s" else Decimal("0.01")
    quantity["value"] = float(Decimal(str(quantity["value"])) + delta)
    return changed


def _export_exact_integer_case(valid):
    exact = fixtures.content_fixture()
    exact["parameters"]["AIRDROP.RewardXP"] = 9007199254740993
    valid("exact_integer", exact)


def _export_world_spawn_shift_case(valid):
    world = fixtures.world_source_fixture()
    next(row for row in world["anchors"] if row["id"] == "s00")["position_cm"]["x"] += 1
    valid("world_spawn_shift", world=world)


def _add_invalid(output, index, written, name, bundle, digest, error):
    root = output / name
    for relative, raw in bundle.items():
        _save(root / relative, raw)
        written[(Path(name) / relative).as_posix()] = hashlib.sha256(raw).hexdigest()
    index["invalid"].append({"name": name, "catalog_sha256": digest, "error_contains": error})


def _export_runtime_refusal(output, index, base, written):
    changed = json.loads(base.outputs[demo.CONTENT_OUTPUT])
    changed["future_content"] = 1
    bundle, digest = _tamper(base, content=changed)
    _add_invalid(output, index, written, "unknown_root_field", bundle, digest, "unknown field")


def _export_cases(output, index, base, value_mutations, valid, written):
    exact = fixtures.content_fixture()
    exact["parameters"]["AI.ExploreRevisitIntervalSec"]["value"] = "__exact_literal__"
    valid("int64_max_ms", exact, literal=b"9223372036854775.807")
    valid("above_double_integer", exact, literal=b"9007199254740.993")
    _export_exact_integer_case(valid)
    exact = fixtures.content_fixture()
    exact["parameters"]["STAT.HPRegen.PerLevel"]["value"] = "__exact_literal__"
    valid("exact_rational", exact, literal=b"0.000000000000000001")
    _export_world_spawn_shift_case(valid)
    zero_neutral_vision = fixtures.content_fixture()
    zero_neutral_vision["parameters"]["VISION.NeutralHeightCm"]["value"] = 0
    valid("zero_neutral_vision", zero_neutral_vision)
    unicode_author = fixtures.content_fixture()
    unicode_author["identity"]["approval"]["decision"] = "TEST ONLY \u6d4b\u8bd5 \U0001f9ea"
    valid("unicode_metadata", unicode_author)
    unicode_author["identity"]["approval"]["decision"] = "TEST " + "a" * 4090 + "\U0001f9ea"
    valid("unicode_scalar_boundary", unicode_author)

    if value_mutations:
        author = fixtures.content_fixture()
        paths = [path for path, _ in _quantities(author) if path[0] == "abilities" and path[2] in ABILITY_VALUE_FIELDS]
        kinds = set()
        index_number = -1
        for path in paths:
            source_path = "content" + "".join(f"[{key}]" if type(key) is int else "." + key for key in path) + ".value"
            if value_quantity_kind(source_path) in kinds:
                continue
            kinds.add(value_quantity_kind(source_path))
            index_number += 1
            changed = _value_mutation(author, path)
            native_quantity = base.catalog.field_projection[source_path][0].rsplit(".", 1)[0]
            valid(f"value_field_{index_number:03d}", changed, mutated_quantity=native_quantity)

    data = json.loads(base.outputs[demo.CONTENT_OUTPUT])
    world_data = json.loads(base.inputs[demo.WORLD_OUTPUT])
    ids_data = json.loads(base.inputs[demo.IDS_SOURCE])

    def invalid(name, bundle, digest, error):
        _add_invalid(output, index, written, name, bundle, digest, error)

    def bad_content(name, mutate, error):
        changed = deepcopy(data)
        mutate(changed)
        bundle, digest = _tamper(base, content=changed)
        invalid(name, bundle, digest, error)

    bad_content("unknown_root_field", lambda d: d.update({"future_content": 1}), "unknown field")
    bad_content("negative_neutral_vision",
                lambda d: d["parameters"]["VISION.NeutralHeightCm"].update({"numerator": -1}), "integer outside")
    bad_content("unknown_parameter", lambda d: d["parameters"].update({"STAT.Unknown": 1}), "unknown field")
    bad_content("missing_parameter", lambda d: d["parameters"].pop("STAT.AD.Base"), "missing")
    bad_content("bad_unit", lambda d: d["parameters"]["STAT.MaxHP.Base"].update({"unit": "momentum"}), "unsupported constant")
    bad_content("bad_storage", lambda d: d["parameters"]["STAT.MaxHP.Base"].update({"bp": 10}), "unknown field")
    bad_content("bool_integer", lambda d: d["parameters"].update({"AIRDROP.RewardXP": True}), "integer token")
    bad_content("string_integer", lambda d: d["parameters"].update({"AIRDROP.RewardXP": "10"}), "integer token")
    bad_content("retired_id", lambda d: d["abilities"][0].update({"native_id": 1}), "renumbered native ID")
    bad_content("unknown_id", lambda d: d["abilities"][0].update({"id": "craft_missing"}), "unknown")
    bad_content("alias_id", lambda d: d["abilities"][0].update({"id": "Craft_q_ground"}), "canonical lowercase")
    bad_content("long_id", lambda d: d["abilities"][0].update({"id": "a" * 64}), "string length")
    bad_content("duplicate_ability", lambda d: d["abilities"].__setitem__(1, deepcopy(d["abilities"][0])), "duplicate")
    bad_content("retired_rank_field", lambda d: d["abilities"][0].update({"ranks": []}), "unknown field")
    # The directional Q's first effect is damage and it does not target Self or GroundPoint.
    bolt = lambda d: next(a for a in d["abilities"] if a["id"] == "craft_q_directional")
    bad_content("directional_wrong_target",
                lambda d: bolt(d).update({"target": {"mode": "GroundPoint", "range": {"unit": "cm", "numerator": 500, "denominator": 1}}}),
                "wrong definition target")
    bad_content("wrong_opcode", lambda d: d["abilities"][0]["effects"][0].update({"opcode": 255}), "opcode")
    bad_content("unknown_effect", lambda d: d["abilities"][0]["effects"][0].update({"op": "unknown_op"}), "opcode")
    bad_content("duplicate_effect", lambda d: d["abilities"][0]["effects"].append(deepcopy(d["abilities"][0]["effects"][0])), "duplicate effect")
    bad_content("unknown_effect_field", lambda d: d["abilities"][0]["effects"][0].update({"unexpected": 1}), "unknown field")
    bad_content("retired_effect_op", lambda d: d["abilities"][0]["effects"].append({"op": "pierce", "opcode": 73}), "opcode")
    bad_content("wrong_target", lambda d: bolt(d).update({"target": {"mode": "Self"}}), "wrong definition target")
    bad_content("grown_base_overflow", lambda d: bolt(d)["effects"][0]["base"].update({"p2": 6 * 10 ** 14}),
                "multiplication overflow")
    # Fits the generic top-level step but overflows the blank's direct damage growth.
    bad_content("blank_damage_overflow", lambda d: bolt(d)["effects"][0]["base"].update({"p2": 3 * 10 ** 14}),
                "multiplication overflow")
    bad_content("arena_zero_group", lambda d: d["parameters"].update({"OBJECTIVE.ArenaEntrantsPerPoint": 0}), "integer outside")
    bad_content("blank_growth_limit", lambda d: d["parameters"]["SKILL.BlankDamageGrowthPerLevel"].update({"bp": 10001}),
                "integer outside")
    bad_content("wrong_family", lambda d: d["abilities"][0].update({"cooldown_family": "cd_wrong"}), "cooldown family")
    bad_content("zero_cooldown", lambda d: d["abilities"][0]["cooldown"].update({"ms": 0}), "integer outside")
    bad_content("negative_cost", lambda d: d["abilities"][0]["momentum_cost"].update({"p2": -1}), "integer outside")
    bad_content("coefficient_overflow", lambda d: d["abilities"][0]["effects"][0]["ap_ratio"].update({"bp": demo.INT64_MAX}), "multiplication overflow")
    bad_content("growth_overflow", lambda d: d["parameters"]["STAT.MaxHP.PerLevel"].update({"p2": demo.INT64_MAX}), "multiplication overflow")
    bad_content("inverted_bounds", lambda d: d["parameters"]["STAT.AD.Min"].update({"p2": d["parameters"]["STAT.AD.Max"]["p2"]}), "outside")
    # #198: the five stats name exactly their own per-point bonuses; their numbers never reuse a retired identity.
    stat = lambda d, identity: next(row for row in d["stats"] if row["id"] == identity)
    bad_content("stat_penalty_field", lambda d: d["stats"][0].update({"penalties": {"MaxHPFlat": {"unit": "hp", "p2": 100}}}), "unknown field")
    bad_content("wrong_stat_bonus", lambda d: stat(d, "stat_strength")["per_point"].update({"APFlat": {"unit": "points", "p2": 100}}),
                "wrong stat bonuses")
    bad_content("missing_stat_bonus", lambda d: stat(d, "stat_physique")["per_point"].pop("HPRegenFlat"), "wrong stat bonuses")
    bad_content("zero_stat_bonus", lambda d: stat(d, "stat_thick_skin")["per_point"]["ResistFlat"].update({"p2": 0}), "integer outside")
    bad_content("missing_stat", lambda d: d["stats"].pop(), "array length")
    bad_content("retired_stat_id", lambda d: stat(d, "stat_agility").update({"native_id": 26}), "renumbered native ID")
    bad_content("attribute_card_section", lambda d: d.update({"attributes": []}), "unknown field")
    bad_content("bad_xp_derived", lambda d: d["progression"]["xp_to_next"].__setitem__(0, 1), "XP formula")
    bad_content("retired_reroll_levels", lambda d: d["progression"].update({"reroll_levels": [5]}), "unknown field")
    # Spec §6: cards, their vocabulary, forms and Y25's element choices.
    piece = lambda d, identity: next(row for row in d["cards"] if row["id"] == identity)
    bad_content("card_unsorted", lambda d: d["cards"].reverse(), "ascending native ID")
    bad_content("card_unknown_vocab", lambda d: piece(d, "card_third_breath")["vocab"].append("teleport"), "vocabulary key")
    bad_content("card_unknown_form", lambda d: piece(d, "card_third_breath").update({"form": "wing"}), "unknown card form")
    bad_content("card_op_outside_form", lambda d: piece(d, "card_third_breath")["effects"].append(
        {"op": "auto_recast", "opcode": ids_data["effect_ops"]["auto_recast"], "delay": {"unit": "ms", "ms": 500},
         "damage_ratio": {"unit": "ratio", "bp": 5000}}), "outside the card's form")
    bad_content("card_aura_without_elements", lambda d: piece(d, "card_live_wire").pop("choose_element"), "element aura")
    bad_content("card_active_burn", lambda d: piece(d, "card_third_breath")["effects"][0].update({"stacks": 1}), "primary basic hit")
    bad_content("zero_points_per_level", lambda d: d["parameters"].update({"GROWTH.PointsPerLevel": 0}), "integer outside")
    bad_content("zero_build_safe_window", lambda d: d["parameters"]["GROWTH.BuildSafeWindowSec"].update({"ms": 0}), "integer outside")
    bad_content("retired_choice_parameter", lambda d: d["parameters"].update(
        {"CHOICE.FirstSlotUpgradeChance": {"unit": "ratio", "bp": 7000}}), "unknown field")
    bad_content("inexact_recovery_ratio", lambda d: d["parameters"]["REGEN.OutOfCombatMaxHPRatioPerSec"].update({"bp": 155}), "recovery")
    bad_content("bad_interval", lambda d: d["character"]["basic_attack"].update({"interval_ms": 1}), "interval")
    slow = {"op": "slow", "opcode": ids_data["effect_ops"]["slow"], "ratio": {"unit": "ratio", "bp": 2500},
            "duration": {"unit": "ms", "ms": 1500}}
    bad_content("unexpected_slow", lambda d: d["abilities"][0]["effects"].append(deepcopy(slow)), "missing or extra effect")
    bad_content("full_slow", lambda d: d["abilities"][0]["effects"].append(
        {**deepcopy(slow), "ratio": {"unit": "ratio", "bp": 10000}}), "integer outside")
    # Fields read from the effect op registry's field rows: a required field, a bound, a unit, a positive distance, a count
    # and an unknown field are refused as the importer's per-op code refused them (flags: EffectOpRegistry.FieldRoundTrip).
    card_effect = lambda d, identity: piece(d, identity)["effects"][0]
    bad_content("effect_row_missing_field", lambda d: bolt(d)["effects"][0].pop("ap_ratio"), "missing or multiply consumed field")
    bad_content("effect_row_bound", lambda d: card_effect(d, "card_encore")["damage_ratio"].update({"bp": 10001}), "integer outside")
    bad_content("effect_row_unit", lambda d: card_effect(d, "card_ice_trail")["duration"].update({"unit": "ratio"}),
                "unsupported constant")
    bad_content("effect_row_zero_distance", lambda d: card_effect(d, "card_live_wire")["radius"].update({"numerator": 0}),
                "integer outside")
    bad_content("effect_row_count", lambda d: card_effect(d, "card_third_breath").update({"basic_stacks": 11}), "integer outside")
    bad_content("effect_row_unknown_field", lambda d: card_effect(d, "card_ice_trail").update({"ghost": {"unit": "ms", "ms": 1}}),
                "unknown field")
    bad_content("nonreduced_rational", lambda d: d["parameters"]["UNIT.MoveSpeedCmPerSec"].update({"numerator": 1000, "denominator": 2}), "not reduced")
    bad_content("zero_denominator", lambda d: d["parameters"]["UNIT.MoveSpeedCmPerSec"].update({"denominator": 0}), "integer outside")
    bad_content("wrong_monster", lambda d: d["camps"]["placements"][0].update({"monster_id": "monster_missing"}), "camp/monster")
    bad_content("bad_monster_pattern", lambda d: d["camps"]["monsters"][0]["skill"].update(pattern="Unknown"), "unknown monster attack pattern")
    bad_content("bad_monster_budget", lambda d: d["camps"]["monsters"][0]["skill"].update(pulses=2,ratio={"unit":"ratio","bp":22500}), "total damage budget")
    bad_content("bad_monster_pool", lambda d: d["camps"]["monsters"][0].update(reward_xp=99), "inconsistent camp pool")
    bad_content("bad_perception", lambda d: d["camps"]["monsters"][0]["perception_radius"].update({"numerator": 301}), "perception")
    bad_content("bad_world_ref", lambda d: d["world"]["camp_ids"].__setitem__(-1, "z_missing"), "anchor reference")
    bad_content("duplicate_world_ref", lambda d: d["world"]["spawn_ids"].__setitem__(1, d["world"]["spawn_ids"][0]), "duplicate")
    bad_content("bad_display_key", lambda d: d["display"][0].update({"name_key": "wrong.name"}), "display reference")
    bad_content("missing_display", lambda d: d["display"].pop(), "array length")
    bad_content("extra_portrait", lambda d: d["display"][0].update({"portrait_icon_id": "portrait_wrong"}), "unknown field")
    bad_content("missing_display_text", lambda d: d["display"][0].pop("name_text"), "missing")
    bad_content("display_text_type", lambda d: d["display"][1].update({"name_text": 1}), "expected string")
    bad_content("empty_display_description", lambda d: d["display"][1].update({"description_text": ""}), "string length")
    bad_content("long_display_name", lambda d: d["display"][1].update({"name_text": "\u540d" * 33}), "string length")
    bad_content("display_text_control", lambda d: d["display"][1].update({"description_text": "\u6362\u884c\n\u8bf4\u660e"}), "forbidden character")
    bad_content("display_text_invisible", lambda d: d["display"][1].update({"name_text": "\u540d\u79f0\u200b"}), "forbidden character")
    bad_content("display_text_brace", lambda d: d["display"][1].update({"description_text": "\u9020\u6210{Damage}"}), "forbidden character")
    bad_content("display_text_astral", lambda d: d["display"][1].update({"name_text": "\u540d\U0001f600"}), "forbidden character")
    bad_content("display_text_edge_space", lambda d: d["display"][1].update({"name_text": "\u540d\u79f0\u3000"}), "leading or trailing space")
    bad_content("display_description_digit", lambda d: d["display"][1].update({"description_text": "\u9020\u621070"}), "contains digits")
    bad_content("display_description_wide_digit", lambda d: d["display"][1].update({"description_text": "\u9020\u6210\uff17\uff10"}), "contains digits")
    bad_content("duplicate_display_name", lambda d: d["display"][2].update({"name_text": d["display"][1]["name_text"]}), "duplicate display name")
    display = lambda d, identity: next(row for row in d["display"] if row["id"] == identity)
    bad_content("advanced_display_line", lambda d: display(d, "craft_q_directional").update(
        {"advanced_key": "craft_q_directional.advanced", "advanced_text": "\u8bf4\u660e"}), "unknown field")
    bad_content("effect_line_on_monster", lambda d: display(d, "monster_dean").update(
        {"effect_key": "monster_dean.effect", "effect_text": "说明"}), "unknown field")
    bad_content("absent_card_effect", lambda d: display(d, "craft_q_directional").update({"description_text": "[stun.duration]"}),
                "card placeholder")
    bad_content("stat_card_absent_bonus", lambda d: display(d, "stat_brains").update({"description_text": "[per_point.ADFlat]"}),
                "card placeholder")
    bad_content("per_point_on_active", lambda d: display(d, "craft_q_directional").update({"description_text": "[per_point.APFlat]"}),
                "card placeholder")
    bad_content("card_absent_effect", lambda d: display(d, "card_third_breath").update({"description_text": "[slow.duration]"}),
                "card placeholder")
    # P3-D: foot and hover supplementary lines are card-only plain prose.
    bad_content("supplement_on_active", lambda d: display(d, "craft_q_directional").update({"foot_text": "\u8bf4\u660e"}),
                "belongs only to cards")
    bad_content("supplement_digit", lambda d: display(d, "card_encore").update({"detail_text": "\u7b2c2\u62f3"}), "contains digits")
    bad_content("supplement_placeholder", lambda d: display(d, "card_encore").update({"detail_text": "\u6302[burn.duration]"}),
                "no placeholders")
    bad_content("long_supplement_foot", lambda d: display(d, "card_encore").update({"foot_text": "\u8bf4" * 33}), "string length")
    bad_content("unapproved_metadata", lambda d: d["identity"]["approval"].update({"status": "candidate"}), "approval metadata")
    bad_content("bad_policy", lambda d: d["policies"].update({"MissingSourceCooldown": "Disallowed"}), "unsupported constant")
    bad_content("bad_boolean_policy", lambda d: d["policies"].update({"CampGroupRetaliation": False}), "boolean policy")
    bad_content("bad_formula", lambda d: d["formulas"].update({"Damage": "RoundInstead"}), "unsupported constant")
    bad_content("bad_revision", lambda d: d["identity"].update({"projection_revision": 1}), "integer outside")
    bad_content("missing_acquisition_formula", lambda d: d["formulas"].pop("AttackMoveAcquireRadius"), "missing")
    bad_content("bad_acquisition_formula", lambda d: d["formulas"].update({"AttackMoveAcquireRadius": "UnboundedNearest"}), "unsupported constant")
    bad_content("aliased_root_key", lambda d: d.update({"Parameters": d.pop("parameters")}), "missing")
    bad_content("aliased_parameter", lambda d: d["parameters"].update({"STAT.ad.Base": d["parameters"].pop("STAT.AD.Base")}), "missing")
    bad_content("aliased_target", lambda d: d["abilities"][0]["target"].update({"mode": "directionprojectile"}), "unsupported target")
    bad_content("aliased_policy", lambda d: d["policies"].update({"DeadChoiceCommit": "allowed"}), "unsupported constant")
    bad_content("aliased_approval", lambda d: d["identity"]["approval"].update({"status": "APPROVED"}), "approval metadata")
    bad_content("aliased_display_namespace", lambda d: d["display"][0].update({"namespace": "democontent"}), "display reference")
    bad_content("aliased_formula", lambda d: d["formulas"].update({"Damage": "floorP2ThenShieldThenHP"}), "unsupported constant")

    for name, literal, error in (
        ("int64_overflow", b"9223372036854775808", "int64 token"),
        ("int64_underflow", b"-9223372036854775809", "int64 token"),
        ("decimal_integer", b"10.0", "int64 token"), ("exponent_integer", b"1e1", "int64 token"),
        ("nonfinite_integer", b"1e309", "int64 token"),
    ):
        changed = deepcopy(data)
        changed["parameters"]["AIRDROP.RewardXP"] = "__invalid_literal__"
        raw = encode(demo.canonical(changed)).replace(b'"__invalid_literal__"', literal)
        bundle, digest = _tamper(base, content_raw=raw)
        invalid(name, bundle, digest, error)

    for name, replacement, error in (
        ("invalid_utf8", b"\xc0\xaf", "strict UTF-8"),
        ("lone_surrogate", b"\\ud800", "Unicode"),
    ):
        changed = deepcopy(data)
        changed["identity"]["approval"]["decision"] = "__invalid_string__"
        raw = encode(demo.canonical(changed)).replace(b"__invalid_string__", replacement)
        bundle, digest = _tamper(base, content_raw=raw)
        invalid(name, bundle, digest, error)
    raw = base.outputs[demo.CONTENT_OUTPUT].replace(b"{\n", b'{\n  "abilities": [],\n', 1)
    bundle, digest = _tamper(base, content_raw=raw)
    invalid("duplicate_json_key", bundle, digest, "duplicate object key")
    bundle, digest = _tamper(base, content_raw=base.outputs[demo.CONTENT_OUTPUT] + b"\n")
    invalid("noncanonical_bytes", bundle, digest, "canonical encoding")

    def low_camp(world):
        return next(row for row in world["anchors"] if row["kind"] == "Camp" and len(row["members"]) == 2)

    def tree(world):
        return next(row for row in world["geometry"]["blockers"] if row["shape"] == "cylinder")

    def ramp(world, index=0):
        return world["geometry"]["elevation"]["ramps"][index]

    def plateau(world, index=0):
        return world["geometry"]["elevation"]["plateaus"][index]

    def shift(vertex, axis, amount):
        vertex[axis].update({"numerator": vertex[axis]["numerator"] + amount})

    def cm(value):
        return value["numerator"] / value["denominator"]

    def inner_wall_outside(world):
        surface = world["geometry"]["surfaces"][0]
        polygon = world["geometry"]["blockers"][0]["polygon_cm"]
        edge = surface["max_cm"]["x"]
        edge_x = Fraction(edge["numerator"], edge["denominator"])
        min_x = min(Fraction(v["x"]["numerator"], v["x"]["denominator"]) for v in polygon)
        delta = math.ceil(edge_x - min_x) + 1000
        for vertex in polygon:
            shift(vertex, "x", delta * vertex["x"]["denominator"])

    def detach(world, level):
        # Slide the first ramp of this level 1 m down its own slope, so its high edge leaves the plateau above
        # without reaching any other ground.
        row = next(r for r in world["geometry"]["elevation"]["ramps"] if r["lower_level"] == level)
        p = row["polygon_cm"]
        dx = (cm(p[0]["x"]) + cm(p[1]["x"])) - (cm(p[2]["x"]) + cm(p[3]["x"]))
        dy = (cm(p[0]["y"]) + cm(p[1]["y"])) - (cm(p[2]["y"]) + cm(p[3]["y"]))
        length = (dx * dx + dy * dy) ** 0.5
        for vertex in p:
            for axis, delta in (("x", dx), ("y", dy)):
                shift(vertex, axis, round(100 * delta / length) * vertex[axis]["denominator"])

    def last_waypoint(world):
        return max(i for i, row in enumerate(world["anchors"]) if row["kind"] == "BossWaypoint")

    for name, mutate, error in (
        ("world_missing_anchor", lambda w: w["anchors"].pop(last_waypoint(w)), "four Boss waypoints"),
        ("world_wrong_surface", lambda w: w["anchors"][0].update({"surface_id": "missing_surface"}), "unknown surface"),
        ("world_duplicate_home", lambda w: low_camp(w)["members"].__setitem__(1, deepcopy(low_camp(w)["members"][0])), "duplicate"),
        ("world_member_count", lambda w: low_camp(w)["members"].pop(), "fewer member homes"),
        ("world_out_of_bounds", lambda w: w["anchors"][0]["position_cm"]["y"].update({"numerator": 6000}), "outside"),
        ("world_bad_bounds", lambda w: w["geometry"]["surfaces"][0]["max_cm"]["x"].update({"numerator": -5000}), "nonempty"),
        ("world_bad_flags", lambda w: w["geometry"]["blockers"][0].update({"blocks_movement": False, "blocks_sight": False}), "stops movement"),
        ("world_unknown_field", lambda w: w["anchors"][0].update({"home_default": True}), "unknown field"),
        ("world_aliased_kind", lambda w: w["anchors"][0].update({"kind": "spawn"}), "unknown anchor kind"),
        ("world_old_projection", lambda w: w.update({"projection_revision": 1}), "integer outside"),
        ("world_old_schema", lambda w: w.update({"schema_version": 1}), "integer outside"),
        ("world_clockwise_polygon", lambda w: w["geometry"]["blockers"][0]["polygon_cm"].reverse(), "counterclockwise"),
        ("world_duplicate_vertex", lambda w: w["geometry"]["blockers"][0]["polygon_cm"].__setitem__(1, deepcopy(w["geometry"]["blockers"][0]["polygon_cm"][0])), "counterclockwise"),
        ("world_missing_polygon", lambda w: w["geometry"]["blockers"][0].pop("polygon_cm"), "missing"),
        ("world_missing_offset", lambda w: w["placement"]["spawn_offsets_cm"].pop(), "array length"),
        ("world_duplicate_offset", lambda w: w["placement"]["spawn_offsets_cm"].__setitem__(1, deepcopy(w["placement"]["spawn_offsets_cm"][0])), "overlap"),
        ("world_unknown_shape", lambda w: tree(w).update({"shape": "box"}), "unknown blocker shape"),
        ("world_tree_polygon_field", lambda w: tree(w).update({"polygon_cm": []}), "unknown field"),
        ("world_tree_off_ground", lambda w: tree(w)["center_cm"]["z"].update({"numerator": 1}), "cylinder must stand"),
        ("world_tree_outside", lambda w: tree(w)["center_cm"]["x"].update({"numerator": -4980}), "cylinder must stand"),
        ("world_plateau_height", lambda w: shift(plateau(w)["polygon_cm"][0], "z", 1), "plateau vertex"),
        ("world_plateau_level", lambda w: plateau(w).update({"level": 3}), "integer outside"),
        ("world_ramp_height", lambda w: shift(ramp(w)["polygon_cm"][2], "z", -1), "ramp low edge"),
        ("world_ramp_steep", lambda w: [shift(ramp(w)["polygon_cm"][i], "y", 200) for i in (0, 1)], "steeper"),
        ("world_ramp_skewed", lambda w: shift(ramp(w)["polygon_cm"][3], "y", 50), "parallel"),
        ("world_ramp_detached", lambda w: detach(w, 0), "one level up"),
        ("world_upper_ramp_detached", lambda w: detach(w, 1), "one level up"),
        ("world_tree_on_cliff", lambda w: tree(w)["center_cm"].update({"x": {"numerator": 2900, "denominator": 1},
                                                                      "y": {"numerator": 3700, "denominator": 1}}), "one flat level"),
        ("world_inner_wall_outside", inner_wall_outside, "closing a ground edge"),
        ("world_duplicate_parameter", lambda w: w["parameter_refs"].__setitem__(1, w["parameter_refs"][0]), "parameter reference"),
        ("world_source_identity", lambda w: w.update({"source_sha256": "0" * 64}), "file bytes"),
        ("world_schema_identity", lambda w: w.update({"author_schema_sha256": "0" * 64}), "file bytes"),
        ("signed_world_boundary", lambda w: w["geometry"]["surfaces"][0]["min_cm"]["x"].update({"numerator": demo.INT64_MIN}), "boundary"),
    ):
        changed = deepcopy(world_data)
        mutate(changed)
        bundle, digest = _tamper(base, world=changed)
        invalid(name, bundle, digest, error)

    ids = deepcopy(ids_data)
    ids["abilities"]["craft_q_directional"] = 95
    bundle, digest = _tamper(base, ids=ids)
    invalid("renumbered_id_map", bundle, digest, "integer outside")
    for name, change, error in (
        ("manifest_self_hash", lambda m: m.update({"catalog_sha256": "0" * 64}), "unknown field"),
        ("manifest_revision", lambda m: m.update({"handler_revision": demo.HANDLER_REVISION + 1}), "integer outside"),
        ("manifest_path", lambda m: m["content"].update({"file": "..\\demo_content.json"}), "unsupported constant"),
    ):
        bundle, digest = _tamper(base, manifest_change=change)
        invalid(name, bundle, digest, error)
    for number, path in enumerate(BUNDLE_PATHS):
        bundle = _bundle(base)
        bundle[path] += b"\n"
        invalid(f"byte_identity_{number}", bundle, base.digest.hex(), "mismatch" if path == demo.MANIFEST_OUTPUT else
                "content contract" if path == demo.CONTENT_CONTRACT else "file bytes")
    bundle = _bundle(base)
    bundle.pop(demo.WORLD_OUTPUT)
    invalid("missing_world", bundle, base.digest.hex(), "missing")
    invalid("stale_expected_root", _bundle(base), "0" * 64, "expected root")


CACHE_FORMAT = "demo-native-fixture-cache-2"
CACHE_MANIFEST = "cache.json"
# Cache entries kept beside the current one, for the worktree state before the last input change.
CACHE_KEEP = 1
# A staging directory (<key>.<pid>.tmp) belongs to an export that may still be running in another process; it is removed
# only once it is far older than any export takes, so its writer has certainly ended.
STAGING_STALE_SECONDS = 6 * 3600


def cache_inputs(root=None):
    """Every file the export reads, relative to the project root."""
    root = Path(root or demo.ROOT)
    scripts = Path(__file__).resolve().parent
    files = {f"Scripts/{name}.py" for name in python_closure(scripts, [Path(__file__).stem], Path(__file__).name)}
    for folder in ("SourceData", demo.DATA.as_posix()):
        files.update(p.relative_to(root).as_posix() for p in (root / folder).rglob("*") if p.is_file())
    files.update(p.as_posix() for p in (demo.NATIVE_IDS, demo.CONTENT_CONTRACT, demo.WORLD_CONTRACT))
    return sorted(files)


def cache_key(root=None, profile="full"):
    root = Path(root or demo.ROOT)
    demo.require(profile in PROFILES, "FixtureProfile", root, f"profile must be one of {PROFILES}")
    digest = hashlib.sha256(
        f"{CACHE_FORMAT}\0profile {profile}\0python {sys.version_info[0]}.{sys.version_info[1]}\0".encode())
    for relative in cache_inputs(root):
        raw = (root / relative).read_bytes()
        digest.update(f"{relative}\0{len(raw)}\0".encode())
        digest.update(raw)
    return digest.hexdigest()


def _file_hashes(folder):
    folder = Path(folder)
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in sorted(folder.rglob("*")) if p.is_file() and p.name != CACHE_MANIFEST}


def _cache_valid(entry, key, profile):
    try:
        manifest = json.loads((entry / CACHE_MANIFEST).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return False
    return (isinstance(manifest, dict) and manifest.get("format") == CACHE_FORMAT and manifest.get("key") == key
            and manifest.get("profile") == profile
            and manifest.get("files") == _file_hashes(entry))


def _prune(cache, current):
    entries = [p for p in cache.iterdir() if p.is_dir() and p != current]
    staging = [p for p in entries if p.name.endswith(".tmp")]
    entries = [p for p in entries if p not in staging]
    stale = [p for p in entries if not (p / CACHE_MANIFEST).is_file()]
    stale += [p for p in staging if time.time() - p.stat().st_mtime > STAGING_STALE_SECONDS]
    kept = sorted((p for p in entries if p not in stale), key=lambda p: (p / CACHE_MANIFEST).stat().st_mtime, reverse=True)
    for path in stale + kept[CACHE_KEEP:]:
        # Another run may still read an old entry; whatever cannot be removed now goes on a later run.
        shutil.rmtree(path, ignore_errors=True)


def export_cached(cache, *, profile="full", jobs=None, root=None):
    """Return (fixture directory, reused) for the current inputs, exporting only when no valid entry exists."""
    cache = Path(cache)
    resolved = cache.resolve()
    artifacts = (demo.ROOT / "Artifacts").resolve()
    demo.require(resolved.is_relative_to(artifacts) and resolved != artifacts, "FixturePath", cache,
                 "the fixture cache must be a directory below this worktree's Artifacts")
    demo.require(profile in PROFILES, "FixtureProfile", cache, f"profile must be one of {PROFILES}")
    key = cache_key(root, profile)
    entry = resolved / key
    if _cache_valid(entry, key, profile):
        os.utime(entry / CACHE_MANIFEST)
        _prune(resolved, entry)
        return entry, True
    shutil.rmtree(entry, ignore_errors=True)
    demo.require(not entry.exists(), "FixtureCache", entry, "an invalid cache entry could not be removed")
    resolved.mkdir(parents=True, exist_ok=True)
    staging = resolved / f"{key}.{os.getpid()}.tmp"
    shutil.rmtree(staging, ignore_errors=True)
    written = {}
    try:
        export(staging, profile=profile, jobs=jobs, written=written)
        demo.require(cache_key(root, profile) == key, "InputsChanged", cache, "fixture inputs changed during the export")
        # The manifest is what the export wrote, not what is on disk afterwards; a file lost or added meanwhile refuses.
        demo.require(_file_hashes(staging) == written, "FixtureCache", staging, "staged fixtures differ from what the export wrote")
    except BaseException:
        shutil.rmtree(staging, ignore_errors=True)
        raise
    manifest = {"format": CACHE_FORMAT, "profile": profile, "key": key, "files": written}
    (staging / CACHE_MANIFEST).write_text(json.dumps(manifest, sort_keys=True), encoding="utf-8")
    try:
        staging.rename(entry)
    except OSError:
        # A concurrent run published the same key first; use that entry if it is complete.
        shutil.rmtree(staging, ignore_errors=True)
        demo.require(_cache_valid(entry, key, profile), "FixtureCache", entry, "could not publish the exported fixtures")
    _prune(resolved, entry)
    return entry, False


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--output", type=Path, help="export into this new directory")
    target.add_argument("--cache", type=Path, help="reuse or refresh the input-keyed export below this directory")
    parser.add_argument("--profile", choices=PROFILES, default="full",
                        help="runtime writes only cases needed outside the import group; full writes every case")
    parser.add_argument("--jobs", type=int, default=None, help="worker processes for valid cases (default: CPU count)")
    args = parser.parse_args()
    try:
        if args.cache:
            path, reused = export_cached(args.cache, profile=args.profile, jobs=args.jobs)
            print(f"TEST ONLY: {'reused native fixtures for unchanged inputs' if reused else 'exported native fixtures for changed inputs'}: {path}")
            print(f"FIXTURES={path}")
            return
        index = export(args.output, profile=args.profile, jobs=args.jobs)
    except (demo.ContentError, OSError) as error:
        parser.exit(1, f"Demo native fixture export failed: {error}\n")
    print(f"TEST ONLY: {len(index['valid'])} valid and {len(index['invalid'])} refusal cases: {args.output}")


if __name__ == "__main__":
    main()
