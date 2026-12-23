"""Synthetic content with copied world geometry, only in temporary unittest roots.

These numbers, geometry, and approval-shaped test metadata are NOT product approval.
Production tools never import this module and expose no fixture/candidate switch.
"""
from copy import deepcopy
from pathlib import Path
import shutil

from CatalogTools import encode
import DemoContent as demo


def q(unit, value):
    return {"unit": unit, "value": value}


# The approved anchors that hold the Mid and Upper tiers (content.json camps.placements).
MID_ANCHORS = ("l14", "l15", "l18", "l20", "l21", "l22")
UPPER_ANCHORS = ("h01", "h02", "h10", "h12")


def content_fixture():
    parameters = {}
    for stat, unit, base, per_level, minimum, maximum in (
        ("MaxHP", "hp", 100, 10, 1, 10000),
        ("AD", "points", 20, 1, 0, 1000), ("AP", "points", 8, None, 0, 1000),
        ("Resist", "points", 5, 1, 0, 500),
        ("HPRegen", "hp/s", 1.25, 0.25, 0, 100),
    ):
        for suffix, value in (("Base", base), ("PerLevel", per_level), ("Min", minimum), ("Max", maximum)):
            if value is not None:
                parameters[f"STAT.{stat}.{suffix}"] = q(unit, value)
    for key, unit, value in (
        ("STAT.BaseAttackSpeed", "attacks/s", 1), ("STAT.AttackSpeedPerLevelRatio", "ratio", 0.03),
        ("STAT.AttackSpeed.Min", "attacks/s", 0.1), ("STAT.AttackSpeed.Max", "attacks/s", 4),
        ("STAT.CritChance.Base", "ratio", 0), ("STAT.CritMultiplier", "ratio", 1.5),
        ("STAT.CooldownHaste.Base", "points", 0), ("STAT.CooldownHaste.Max", "points", 100),
        ("SKILL.GrowthPerLevel", "ratio", 0.05), ("SKILL.CooldownFloorSec", "s", 0.25),
        ("SKILL.BlankDamageGrowthPerLevel", "ratio", 0.15),
        ("SKILL.NonAttackCostRatio", "ratio", 0.5), ("SKILL.NonAttackCooldownRatio", "ratio", 0.7),
        ("SKILL.NonAttackGainRatio", "ratio", 0.45),
        ("SKILL.QMinReuseSec", "s", 1.7), ("SKILL.WMinReuseSec", "s", 2.4), ("SKILL.EMinReuseSec", "s", 3.5),
        ("SKILL.AceShapeScale", "ratio", 1.3), ("SKILL.AceWallStunSec", "s", 0.5), ("SKILL.WallLengthCap", "ratio", 1.35),
        ("SKILL.BlankScalePhysiquePerPoint", "points", 6), ("SKILL.BlankScaleThickSkinPerPoint", "points", 6),
        ("SKILL.BlankScaleStrengthPerPoint", "points", 6), ("SKILL.BlankScaleBrainsPerPoint", "points", 6),
        ("SKILL.BlankScaleAgilityPerPoint", "points", 6),
        ("SKILL.KineticSpeedStepRatio", "ratio", 0.1), ("SKILL.KineticDamagePerStep", "ratio", 0.05),
        ("SKILL.KineticPushPerStep", "ratio", 0.03), ("SKILL.FlightDamageCap", "ratio", 0.65), ("SKILL.KineticPushCap", "ratio", 0.2),
        ("MOMENTUM.Max", "momentum", 80), ("MOMENTUM.Start", "momentum", 40), ("MOMENTUM.CombatPerSec", "momentum/s", 2),
        ("MOMENTUM.BasicPerRefInterval", "momentum", 8), ("MOMENTUM.BasicRefIntervalSec", "s", 1),
        ("MOMENTUM.SkillHit", "momentum", 4), ("MOMENTUM.Reaction", "momentum", 6),
        ("MOMENTUM.IdleDelaySec", "s", 4), ("MOMENTUM.IdleReturnPerSec", "momentum/s", 8),
        ("COMBO.ResetSec", "s", 1.25),
        ("EMPOWER.Threshold", "momentum", 60), ("EMPOWER.Cost", "momentum", 40), ("EMPOWER.CombatPerSec", "momentum/s", 1),
        ("EMPOWER.DerivedReaction", "momentum", 0), ("EMPOWER.DamagedPerPercent", "momentum", 0),
        ("EMPOWER.StrikeExtraWindupSec", "s", 0.1), ("EMPOWER.FistConeLengthCm", "cm", 250), ("EMPOWER.FistConeAngleDeg", "degrees", 60),
        ("EMPOWER.FistConeRatio", "ratio", 0.5), ("EMPOWER.FistPushCm", "cm", 100), ("EMPOWER.QuakeRadiusCm", "cm", 150),
        ("EMPOWER.QuakeSlow", "ratio", 0.25), ("EMPOWER.QuakeSlowSec", "s", 1), ("EMPOWER.ShapeScale", "ratio", 1.25),
        ("EMPOWER.GuardBurstRatio", "ratio", 0.5), ("EMPOWER.GuardBurstRadiusCm", "cm", 250), ("EMPOWER.WardFuseSec", "s", 0.2),
        ("EMPOWER.GroundSec", "s", 2.5), ("EMPOWER.WallStunSec", "s", 0.5),
        ("EMPOWER.ConeAngleScale", "ratio", 1.75),
        ("EMPOWER.ElementWaterSlow", "ratio", 0.4), ("EMPOWER.ElementWaterSlowSec", "s", 1.25),
        ("EMPOWER.ElementShockReactionRatio", "ratio", 0.5), ("EMPOWER.ElementRotDurationScale", "ratio", 2),
        ("EMPOWER.ElementChillRootSec", "s", 0.5),
        ("AI.DodgeChance", "ratio", 0.5), ("AI.EnemyGroundPathCost", "ratio", 3), ("AI.ObjectiveEntryHPRatio", "ratio", 0.6), ("AI.OrbDetourMissingRatio", "ratio", 0.2), ("AI.ObjectiveReachCm", "cm", 2500), ("AIRDROP.Momentum", "momentum", 30),
        ("UNIT.MoveSpeedCmPerSec", "cm/s", 500), ("STAT.MoveSpeed.Min", "cm/s", 100), ("STAT.MoveSpeed.Max", "cm/s", 1200),
        ("UNIT.CollisionRadiusCm", "cm", 20), ("UNIT.BasicAttackRangeCm", "cm", 100),
        ("STAT.AttackRange.Min", "cm", 40), ("STAT.AttackRange.Max", "cm", 1000),
        ("UNIT.BasicAttackWindupSec", "s", 0.125), ("VISION.RadiusCm", "cm", 1200),
        ("VISION.NeutralHeightCm", "cm", 35), ("VISION.FullHeightCm", "cm", 120),
        ("VISION.UphillRadiusScale", "ratio", 0.75), ("VISION.DownhillRadiusScale", "ratio", 1.25),
        ("CAPTURE.RadiusCm", "cm", 300),
        ("CAPTURE.SpraySec", "s", 3), ("VISION.SightGraceSec", "s", 0.2),
        ("SHOWDOWN.UnlockDelaySec", "s", 10), ("SHOWDOWN.DurationSec", "s", 240),
        ("TURF.CooldownSec", "s", 12), ("TURF.DeliverSec", "s", 1.5), ("TURF.EmblemLifeSec", "s", 15), ("TURF.RespawnSec", "s", 8),
        ("TURF.DeliveryRadiusCm", "cm", 250), ("TURF.PickupRadiusCm", "cm", 150),
        ("TURF.MintShieldMaxHPRatio", "ratio", 0.25), ("TURF.MintShieldSec", "s", 2.5),
        ("REST.OpeningBuildSec", "s", 40), ("REST.BuildSec", "s", 20), ("REST.ReturnSec", "s", 4),
        ("REST.EntryReadyTimeoutSec", "s", 20), ("MATCH.WinnerMomentSec", "s", 4), ("MATCH.RematchCountdownSec", "s", 12), ("MATCH.RematchExtendSec", "s", 8),
        ("SHOWDOWN.KillHealMaxHPRatio", "ratio", 0.3), ("PRESENTATION.ThreatHeavyDamageRatio", "ratio", 0.25), ("PRESENTATION.ThreatAreaDamageRatio", "ratio", 0.15), ("PRESENTATION.ThreatWideAreaRadiusCm", "cm", 357), ("PRESENTATION.ThreatDisplaceCm", "cm", 150), ("PRESENTATION.ThreatFarCm", "cm", 400), ("PRESENTATION.ThreatFarDim", "ratio", 0.4), ("PRESENTATION.ThreatFrameLiftCm", "cm", 4), ("PRESENTATION.FlightHeavyBelowRatio", "ratio", 0.8), ("PRESENTATION.FlightFastRatio", "ratio", 1.25), ("PRESENTATION.FlightSupersonicRatio", "ratio", 1.6), ("SHOWDOWN.KillMomentum", "momentum", 40),
        ("SHOWDOWN.OvertimeDailyRemainingSec", "s", 60), ("SHOWDOWN.EmblemPickupFloorSec", "s", 10), ("SHOWDOWN.RespawnGateThreatCm", "cm", 3000), ("SHOWDOWN.RespawnGateGuardCm", "cm", 1000),
        ("TURF.DeliverKillAdvanceSec", "s", 0.5), ("COMBAT.DashCancelRecastSec", "s", 0.75),
        ("LIFE.RespawnBaseSec", "s", 5), ("LIFE.RespawnPerLevelSec", "s", 0.75), ("LIFE.SpawnChoiceSec", "s", 5),
        ("OBJECTIVE.StartSec", "s", 50), ("OBJECTIVE.AnnounceLeadSec", "s", 8), ("OBJECTIVE.FlagWindowSec", "s", 25),
        ("OBJECTIVE.FlagRadiusCm", "cm", 180), ("OBJECTIVE.FlagSpraySec", "s", 4), ("OBJECTIVE.ArenaSec", "s", 35),
        ("OBJECTIVE.ArenaRadiusCm", "cm", 800),
        ("DAILY.VoteSec", "s", 15), ("DAILY.TyphoonIntervalSec", "s", 25),
        ("DAILY.TyphoonPushCm", "cm", 120), ("DAILY.TyphoonWarnSec", "s", 2), ("DAILY.BumperDashCooldownCut", "ratio", 0.5),
        ("DAILY.BumperPushCm", "cm", 250), ("DAILY.PinballBounceRatio", "ratio", 0.5), ("DAILY.PinballTransferRatio", "ratio", 0.6),
        ("DAILY.SwapIntervalSec", "s", 30), ("DAILY.SwapWarnSec", "s", 3), ("DAILY.ContagionRadiusCm", "cm", 120),
        ("DAILY.ContagionCooldownSec", "s", 2), ("DAILY.IceBrakeScale", "ratio", 0.08), ("DAILY.IceAccelScale", "ratio", 0.4), ("DAILY.TyphoonProjectileTurn", "ratio", 0.4), ("DAILY.HideStillSec", "s", 1.5), ("DAILY.HideRevealSec", "s", 1), ("DAILY.BountyKillScoreScale", "ratio", 1.5), ("DAILY.PotatoFuseSec", "s", 15), ("DAILY.PotatoDamage", "ratio", 0.3), ("DAILY.PotatoPassImmuneSec", "s", 0.4), ("DAILY.PotatoRespawnSec", "s", 4), ("DAILY.TetherReachCm", "cm", 450), ("DAILY.TetherSec", "s", 6), ("DAILY.TetherLengthCm", "cm", 500), ("DAILY.TetherRetieSec", "s", 7), ("DAILY.FreeSkillCooldownCut", "ratio", 0.6), ("DAILY.FreeSkillHPCost", "ratio", 0.02), ("DAILY.AirdropIntervalSec", "s", 15), ("DAILY.GrowPerKill", "ratio", 0.05),
        ("AFFIX.Chance", "ratio", 0.25), ("ELEMENT.LevelDropChance", "ratio", 0.15), ("AFFIX.OvertimeAttackSpeed", "ratio", 0.2),
        ("AFFIX.TeambuildXPScale", "ratio", 1.25), ("AFFIX.BonusHP", "ratio", 0.3), ("AFFIX.LayoffAttack", "ratio", 0.2),
        ("AFFIX.AuditTelegraphCut", "ratio", 0.25),
        ("EXPLORE.LockerRadiusCm", "cm", 120), ("EXPLORE.LockerChannelSec", "s", 2.5),
        ("EXPLORE.LockerEarliestSec", "s", 20), ("EXPLORE.LockerLatestSec", "s", 200), ("EXPLORE.LockerStaySec", "s", 30),
        ("EXPLORE.PeddlerEarliestSec", "s", 60), ("EXPLORE.PeddlerLatestSec", "s", 180), ("EXPLORE.PeddlerOffsetCm", "cm", 500),
        ("EXPLORE.PeddlerHP", "hp", 1500), ("EXPLORE.PeddlerMoveSpeed", "cm/s", 250), ("EXPLORE.PeddlerStaySec", "s", 40),
        ("LIFE.ProtectionSec", "s", 2), ("LIFE.DisconnectSettleSec", "s", 2),
        ("BRAWL.PickSec", "s", 40), ("BRAWL.EntrySec", "s", 5), ("BRAWL.RoundSec", "s", 70), ("BRAWL.OvertimeSec", "s", 5), ("BRAWL.FinalCapSec", "s", 180), ("BRAWL.AssistWindowSec", "s", 8), ("BRAWL.AssistMaxHPRatio", "ratio", 0.2), ("BRAWL.RespawnSec", "s", 3), ("BRAWL.RespawnProtectSec", "s", 2), ("BRAWL.ArenaRadiusCm", "cm", 900), ("BRAWL.SpawnRingCm", "cm", 750),
        ("REGEN.OutOfCombatDelaySec", "s", 4), ("REGEN.OutOfCombatMaxHPRatioPerSec", "ratio", 0.02),
        ("DORM.RadiusCm", "cm", 300), ("DORM.OutOfCombatDelaySec", "s", 2), ("DORM.MaxHPRatioPerSec", "ratio", 0.08),
        ("CAMP.ResetArrivalRadiusCm", "cm", 50),
        ("CAMP.ReturnDeadEndSec", "s", 4),
        ("CAMP.GrowthHPRatioPerStage", "ratio", 0.1), ("CAMP.GrowthAttackRatioPerStage", "ratio", 0.05),
        ("CAMP.GrowthResistPerStage", "points", 1), ("CAMP.GrowthRewardXPRatioPerStage", "ratio", 0.25), ("CAMP.ThornsShare", "ratio", 0.3333), ("CAMP.ThreatRiskyHPLoss", "ratio", 0.4), ("CAMP.ThreatCannotHPLoss", "ratio", 0.8), ("UNIT.BodySeparationSpeedRatio", "ratio", 0.5), ("CAMP.ClearHealMaxRatio", "ratio", 0.1), ("CAMP.ClearHealFlat", "hp", 20), ("CAMP.ClearOrbRadiusCm", "cm", 95), ("CAMP.ClearMomentum", "momentum", 10), ("CAMP.ClearOrbSec", "s", 15),
        ("AIRDROP.ExpireSec", "s", 20), ("AIRDROP.AnnounceLeadSec", "s", 10), ("CAMPMARK.RevealSec", "s", 10), ("COMMISSION.MidRewardRatio", "ratio", 0.5),
        ("AIRDROP.PickupRadiusCm", "cm", 150),
        ("FIELD.SpawnSeparationCm", "cm", 2400),
        ("FIELD.SpawnCaptureDistanceCm", "cm", 2000),
        ("FIELD.SpawnPatrolMarginCm", "cm", 600),
        ("RUNE.GroundSec", "s", 20),
        ("RUNE.LowDrop", "ratio", 0.08),
        ("RUNE.MidDrop", "ratio", 0.12),
        ("RUNE.HighDrop", "ratio", 0.16),
        ("RUNE.UpperDrop", "ratio", 0.20),
        ("RUNE.EliteDrop", "ratio", 0.24),
        ("RUNE.AncientDrop", "ratio", 0.32),
        ("RUNE.SpeedWeight", "ratio", 0.25),
        ("RUNE.ArcaneWeight", "ratio", 0.20),
        ("RUNE.StealthWeight", "ratio", 0.15),
        ("RUNE.ShieldWeight", "ratio", 0.25),
        ("RUNE.DamageWeight", "ratio", 0.15),
        ("RUNE.SpeedSec", "s", 12),
        ("RUNE.ArcaneSec", "s", 16),
        ("RUNE.StealthSec", "s", 30),
        ("RUNE.ShieldSec", "s", 16),
        ("RUNE.DamageSec", "s", 12),
        ("RUNE.SpeedBonus", "ratio", 0.20),
        ("RUNE.ArcaneCut", "ratio", 0.20),
        ("RUNE.ShieldMaxHP", "ratio", 0.15),
        ("RUNE.DamageBaseAD", "ratio", 0.80),
        ("RUNE.DamageSpellAmp", "ratio", 0.15),
        ("FIELD.MapRecoverySeparationCm", "cm", 1400),
        ("FIELD.MapRecoverySightCm", "cm", 1400),
        ("AIRDROP.FieldClearanceCm", "cm", 200),
        ("AIRDROP.FieldSeparationCm", "cm", 1800),
        ("AIRDROP.HealMaxHPRatio", "ratio", 0.15),
        ("AIRDROP.MoveSpeedRatio", "ratio", 0.1), ("AIRDROP.MoveSpeedSec", "s", 4),
        ("LEADER.RefreshSec", "s", 8), ("LEADER.SurvivalPointSec", "s", 24), ("LEADER.CircleRadiusCm", "cm", 1200), ("LEADER.CircleMaxOffsetCm", "cm", 800),
        ("CAMP.ActiveHotspotShare", "ratio", 0.4), ("CAMP.HotspotSmokeLeadSec", "s", 15), ("OBJECTIVE.ArenaFloorDamage", "hp", 1), ("OBJECTIVE.ArenaMinOpenSec", "s", 10),
        ("BOSS.OrbDelaySec", "s", 1.2), ("ORB.ScatterRadiusCm", "cm", 300), ("FIELD.EventPointOverflowRatio", "ratio", 0.5),
        ("REWARD.BountyAssistWindowSec", "s", 8), ("REWARD.CatchupXPRatioPerLevel", "ratio", 0.1), ("REWARD.CatchupXPRatioMax", "ratio", 0.3),
        ("OBJECTIVE.ArenaCooldownHaste", "ratio", 0.2), ("OBJECTIVE.EscortSec", "s", 35), ("OBJECTIVE.EscortDockMinCm", "cm", 4000),
        ("OBJECTIVE.EscortDockMaxCm", "cm", 5500), ("OBJECTIVE.EscortRouteSeparationCm", "cm", 400),
        ("OBJECTIVE.EscortDockPushMinCm", "cm", 80), ("OBJECTIVE.EscortDockPushMaxCm", "cm", 200), ("OBJECTIVE.EscortDockPushStepCm", "cm", 40),
        ("OBJECTIVE.EscortDockCoreClearCm", "cm", 140),
        ("REST.DummyMinCm", "cm", 300), ("REST.DummyMaxCm", "cm", 1200), ("REST.DummyResetSec", "s", 1.5),
        ("REWARD.AssistWindowSec", "s", 10), ("REWARD.AssistXPRatio", "ratio", 0.5), ("REWARD.LevelGapXPStep", "ratio", 0.1), ("REWARD.LevelGapXPMin", "ratio", 0.5), ("REWARD.LevelGapXPMax", "ratio", 1.5), ("ELEMENT.KillDropChance", "ratio", 0.4), ("GROWTH.BuildSafeWindowSec", "s", 2.5),
        ("AI.RetreatHPRatio", "ratio", 0.2), ("AI.ResumeFarmHPRatio", "ratio", 0.6),
        ("AI.HighCampEntryHPRatio", "ratio", 0.85), ("AI.HighCampReserveHPRatio", "ratio", 0.3),
        ("AI.LowCampReserveHPRatio", "ratio", 0.1), ("AI.CaptureReactionBudgetSec", "s", 2),
        ("AI.DecisionIntervalSec", "s", 0.125), ("AI.RetryPolicy.InitialBackoffSec", "s", 0.125),
        ("AI.RetryPolicy.MaxBackoffSec", "s", 0.375), ("AI.ExploreRevisitIntervalSec", "s", 12),
        ("AI.EngagementBudgetSec", "s", 30),
        ("COMBAT.BreachPerStack", "points", 2), ("COMBAT.BreachSec", "s", 3), ("COMBAT.BreachResistRatio", "ratio", 0.1),
        ("STAT.MaxHP.LevelAmpPerLevel", "ratio", 0.05), ("CARDS.MalletHandsShare", "ratio", 0.5), ("CARDS.DuplicateCopyShare", "ratio", 0.65),
        ("CARDS.GrowthRateBonus", "ratio", 0.35), ("CARDS.GrowthDeathLoss", "ratio", 0.35), ("CARDS.GrowthPeakKeep", "ratio", 0.5),
        ("CARDS.StanceCounterSlow", "ratio", 0.3), ("CARDS.StanceCounterSlowSec", "s", 0.6),
        ("CARDS.SkillScaleStrengthAD", "ratio", 0.2), ("CARDS.SkillScaleBrainsAP", "ratio", 0.2),
        ("CARDS.SkillScalePhysiqueMaxHP", "ratio", 0.01), ("CARDS.SkillScaleThickSkinResist", "ratio", 0.2),
        ("CARDS.SkillScaleAgilityAttackSpeed", "points", 20), ("CARDS.BasicScaleStrengthAD", "ratio", 0.04),
        ("CARDS.BasicScaleBrainsAP", "ratio", 0.04), ("CARDS.BasicScalePhysiqueMaxHP", "ratio", 0.002),
        ("CARDS.BasicScaleThickSkinResist", "ratio", 0.04), ("CARDS.BasicScaleAgilityAttackSpeed", "points", 4),
        ("COMBAT.BurnPerSec", "points", 4), ("COMBAT.BurnAPRatioPerSec", "ratio", 0.05),
        ("COMBAT.BurnTickSec", "s", 0.25), ("COMBAT.BurnSec", "s", 2),
        ("MILESTONE.StockpileShieldMaxHPRatio", "ratio", 0.25), ("MILESTONE.DamagedMomentumRatio", "ratio", 0.5),
        ("MILESTONE.DamagedMomentumIntervalSec", "s", 0.75), ("MILESTONE.FinisherHPRatio", "ratio", 0.2),
        ("MILESTONE.ScoutRefreshSec", "s", 2), ("MILESTONE.LeashRegainRatio", "ratio", 0.05), ("MILESTONE.ReclaimSec", "s", 3),
        ("MILESTONE.LayersCapBaseRatio", "ratio", 0.25), ("MILESTONE.LayersCapPerResistRatio", "ratio", 0.002),
        ("MILESTONE.LayersCapMaxRatio", "ratio", 0.45), ("MILESTONE.InstallmentSecPerMomentum", "s", 0.05),
        ("MILESTONE.MileageDistanceCm", "cm", 400), ("MILESTONE.MileageCooldownCutSec", "s", 0.5),
        ("MILESTONE.TakeoverSprayRatio", "ratio", 0.5), ("MILESTONE.HoldShieldMaxHPRatio", "ratio", 0.1),
        ("MILESTONE.PickpocketWindowSec", "s", 3), ("MILESTONE.PickpocketRegrabSec", "s", 1),
        ("MILESTONE.GhostDelaySec", "s", 3), ("MILESTONE.AgilityTier2AttackSpeedRatio", "ratio", 0.2),
        ("MILESTONE.AgilityTier3AttackSpeedRatio", "ratio", 0.45),
        ("MILESTONE.ZoneChannelHoldSec", "s", 2), ("MILESTONE.ZoneChannelCooldownSec", "s", 5),
        ("MILESTONE.HeavyCarryPushCutRatio", "ratio", 0.3),
        ("CHASE.SonarPulseSec", "s", 3), ("CHASE.SonarDelaySec", "s", 0), ("CHASE.RouteSeparationCm", "cm", 400),
        ("CHASE.BoostSec", "s", 2), ("CHASE.BoostCarrierSec", "s", 3), ("CHASE.BoostCarrierSpeedRatio", "ratio", 0.2),
        ("CHASE.RouteThroatCm", "cm", 3000), ("CHASE.BoostTwinDetourCm", "cm", 3000), ("CHASE.BoostChaserSpeedRatio", "ratio", 0.1),
        ("CHASE.OverheatStallSec", "s", 6), ("CHASE.OverheatProgressCm", "cm", 400), ("CHASE.OverheatGateDistanceCm", "cm", 1000),
        ("CHASE.OverheatLifeBurnScale", "ratio", 2),
        ("COMBAT.WetSec", "s", 3), ("COMBAT.WetSlow", "ratio", 0.1),
        ("COMBAT.ReactionBase", "points", 10), ("COMBAT.ReactionPerLevel", "points", 0.5), ("COMBAT.ReactionAPRatio", "ratio", 0.125), ("COMBAT.ReactionLockSec", "s", 2),
        ("COMBAT.FogRadiusCm", "cm", 200), ("COMBAT.FogSec", "s", 2), ("COMBAT.FogIntervalSec", "s", 0.5),
        ("COMBAT.ConductRadiusCm", "cm", 400), ("COMBAT.ConductSlow", "ratio", 0.25), ("COMBAT.ConductSlowSec", "s", 1.25),
        ("COMBAT.OverloadRadiusCm", "cm", 150),
        ("COMBAT.ShockSec", "s", 3.5),
        ("COMBAT.ShockRatio", "ratio", 0.4),
        ("COMBAT.ShockSplashRadiusCm", "cm", 300),
        ("COMBAT.ChillSec", "s", 3),
        ("COMBAT.ChillAttackSlow", "ratio", 0.2),
        ("COMBAT.ChillMoveSlow", "ratio", 0.125),
        ("COMBAT.RotSec", "s", 3),
        ("COMBAT.RotHealCut", "ratio", 0.3), ("COMBAT.RotShieldCut", "ratio", 0.5),
        ("COMBAT.RotPerSec", "points", 4),
        ("COMBAT.RotAPRatioPerSec", "ratio", 0.05),
        ("COMBAT.ElementSkillRatio", "ratio", 0.25),
        ("COMBAT.BurnSkillRatioPerSec", "ratio", 0.04),
        ("COMBAT.RotSkillRatioPerSec", "ratio", 0.025),
        ("COMBAT.RotTickSec", "s", 0.25),
        ("COMBAT.PushSec", "s", 0.1),
        ("COMBAT.CommitProjectileSec", "s", 0.35), ("COMBAT.CommitGroundSec", "s", 0.45), ("COMBAT.CommitLockSec", "s", 0.5),
        ("COMBAT.CommitDisplaceCm", "cm", 320), ("COMBAT.PinMinRemainingCm", "cm", 80), ("COMBAT.PinSec", "s", 0.25), ("COMBAT.PinImpact", "points", 30),
        ("COMBAT.PinImpactADRatio", "ratio", 0.3), ("COMBAT.PassivePushKeepFloor", "ratio", 0.58),
        ("COMBAT.WallReboundRatio", "ratio", 0.2), ("COMBAT.BodyCarryRatio", "ratio", 0.25), ("COMBAT.WallRiseSec", "s", 0.3),
        ("COMBAT.TrapLaunchCm", "cm", 200), ("COMBAT.TrapLaunchSec", "s", 0.2), ("COMBAT.DashWallStrikeADRatio", "ratio", 1),
        ("COMBAT.WallShoulderSec", "s", 0.12), ("COMBAT.KnockEndSpeedRatio", "ratio", 0.6), ("COMBAT.BoardEdgeOnRatio", "ratio", 0.2),
        ("COMBAT.PreInputCooldownTailSec", "s", 0.2), ("COMBAT.PreInputControlTailSec", "s", 0.25),
        ("COMBAT.ConductRatio", "ratio", 1.25),
        ("COMBAT.OverloadRatio", "ratio", 1.75),
        ("COMBAT.MeltRatio", "ratio", 2.5),
        ("COMBAT.MethaneRatio", "ratio", 1.25),
        ("COMBAT.MethaneRadiusCm", "cm", 200),
        ("COMBAT.FreezeRootSec", "s", 0.75),
        ("COMBAT.FermentRotSec", "s", 6),
        ("COMBAT.FermentHealCut", "ratio", 0.45),
        ("COMBAT.ShatterSkillDamage", "ratio", 0.4),
        ("COMBAT.ShatterSec", "s", 3),
        ("COMBAT.CorrodeBreachSec", "s", 5),
        ("COMBAT.FrostbiteAttackSlow", "ratio", 0.25),
        ("COMBAT.FrostbiteSec", "s", 2.5),
        ("COMBAT.BagKickCm", "cm", 400),
        ("GROUND.PuddleRadiusCm", "cm", 150),
        ("GROUND.PuddleSec", "s", 5),
        ("GROUND.PuddleTickSec", "s", 0.25),
        ("GROUND.IceRadiusCm", "cm", 160),
        ("GROUND.IceSec", "s", 4),
        ("GROUND.IceAccelScale", "ratio", 0.4),
        ("GROUND.IceDisplacementScale", "ratio", 1.25),
        ("GROUND.FireRadiusCm", "cm", 170),
        ("GROUND.FireSec", "s", 3),
        ("GROUND.FireTickSec", "s", 0.75),
        ("GROUND.MiasmaRadiusCm", "cm", 190),
        ("GROUND.MiasmaSec", "s", 3.5),
        ("GROUND.MiasmaTickSec", "s", 0.75),
        ("GROUND.FieldRadiusCm", "cm", 175),
        ("GROUND.FieldSec", "s", 4.5),
        ("GROUND.FieldTickSec", "s", 1),
        ("GROUND.FieldRatio", "ratio", 0.25),
        ("PROP.PushThroughKeep", "ratio", 0.6), ("PROP.HydrantWetRadiusCm", "cm", 200), ("PROP.HydrantPuddleSec", "s", 3),
        ("PROP.OverloadFuseSec", "s", 0.5), ("PROP.OverloadRadiusCm", "cm", 250), ("PROP.CoolerIceRadiusCm", "cm", 250),
        ("PROP.CoolerIceSec", "s", 3), ("PROP.CoolerOrbMomentum", "momentum", 15), ("PROP.CaptureClearCm", "cm", 800),
        ("PROP.DeliveryClearCm", "cm", 500), ("PROP.BridgeClearWidthCm", "cm", 450),
        ("PROP.LayoutKeepClearCm", "cm", 700), ("PROP.LayoutLaneClearCm", "cm", 550),
    ):
        parameters[key] = q(unit, value)
    parameters["AIRDROP.LandSec"] = [q("s", 30), q("s", 90), q("s", 150)]
    parameters["MATCH.FieldSegmentSec"] = [q("s", 90), q("s", 90), q("s", 90)]
    parameters["COMBO.StepRatios"] = [q("ratio", 0.75), q("ratio", 1), q("ratio", 1.5)]
    parameters["SHOWDOWN.SprayRatchetSec"] = [q("s", 1), q("s", 2)]
    parameters.update({
        "XP.BaseToNext": 50, "XP.IncreasePerLevel": 10, "XP.SteepFromLevel": 5, "XP.SteepExtraPerLevel": 0, "XP.TailFromLevel": 16, "XP.TailExtraPerLevel": 0,
        "REWARD.PlayerXP.Base": 12, "REWARD.PlayerXP.PerLevel": 2, "REWARD.BountyXP": 20, "REWARD.BountyCardOffer": 4, "AI.RetryPolicy.MaxAttempts": 2,
        "REWARD.BountyPoints": 2, "REWARD.AssistPoints": 1, "REWARD.KillPointsPerSegment": 4, "REWARD.BossStatPoints": 1,
        "REST.BuildOffers": 1, "REST.MechanismOffers": 1, "CARDS.SellPoints": 2,
        "CARDS.HitGrowthContenderProgress": 3, "CARDS.HitGrowthMonsterProgress": 1,
        "TURF.WinScore": 3, "TURF.SprayPoints": 2, "TURF.SprayPointCap": 4, "SHOWDOWN.KillPoints": 1, "SHOWDOWN.RespawnGateKeepCount": 2,
        "EMPOWER.Enabled": 0, "EMPOWER.SkillHitTargets": 3, "EMPOWER.DashContactCap": 3, "EMPOWER.ExtraCount": 2,
        "EMPOWER.ElementFireBurnStacks": 2,
        "RUNE.MapCount": 3,
        "FIELD.SpawnPoolMin": 18, "FIELD.MapRecoveryCount": 10,
        "CAMP.ReturnDeadEndPlans": 2, "CAMP.MidCards": 0, "CAMP.UpperCards": 0, "CAMP.HighCards": 0, "CAMP.EliteCards": 0, "CAMP.AncientCards": 0,
        "CAMP.CardBaseLevel": 1, "CAMP.CardLevelsPerStage": 0, "CAMP.GrowthStagesPerSegment": 3, "CAMP.GrowthMaxStage": 4, "AIRDROP.RewardXP": 150, "AIRDROP.RewardPoints": 2,
        "CAMP.UpperOpenSegment": 2, "CAMP.EliteOpenSegment": 2, "CAMP.AncientOpenSegment": 3,
        "CAMPMARK.HighPoints": 2, "CAMPMARK.ElitePoints": 3,
        "COMMISSION.FirstSegment": 2, "COMMISSION.BaseXP": 200,
        "LEADER.MinLevel": 2,
        "COMBAT.BreachMaxStacks": 4, "COMBAT.BurnMaxStacks": 3, "COMBAT.OverloadBreachStacks": 3,
        "COMBAT.ShockEveryNthHit": 2, "COMBAT.MethaneBurnStacks": 1, "COMBAT.CorrodeBreachStacks": 2, "GROUND.FireBurnStacks": 2, "GROUND.MaxPerOwner": 4, "GROUND.MaxTotal": 24, "PROP.OverloadBurnStacks": 2, "PROP.LayoutCount": 12,
        "GROWTH.OpeningPoints": 2, "GROWTH.PointsPerLevel": 4, "GROWTH.MaxLevelPointsXP": 250, "GROWTH.MaxLevelPoints": 1,
        "GROWTH.MaxLevelPointsXPStep": 250, "AI.MaxLevelPointXP": 250, "AIRDROP.RewardXPF2": 200, "AIRDROP.RewardXPF3": 250,
        "REWARD.BountyMaxPoints": 4, "REWARD.BountyAssistPoints": 2, "REWARD.BountyAssistXPPerPoint": 10, "REWARD.CatchupXPMinLevelGap": 3, "COMMISSION.ElitePoints": 2, "COMMISSION.MidPoints": 1,
        "CAMP.ActivePerSegment": 32, "CAMP.ActiveMinHigh": 4, "CAMP.ActiveQuadrantUpper": 1, "CAMP.ActiveQuadrantLower": 1,
        "OBJECTIVE.FlagRewardXP": 100, "OBJECTIVE.FlagOrbs": 2, "OBJECTIVE.ArenaRewardXP": 200, "OBJECTIVE.ArenaPointsMin": 4,
        "OBJECTIVE.ArenaPointsMax": 6, "OBJECTIVE.ArenaFloorPoints": 2, "OBJECTIVE.EscortPoints": 3, "OBJECTIVE.EscortRewardXP": 250,
        "EXPLORE.ColdLockerRewardXP": 300, "EXPLORE.ColdLockerPoints": 1,
        "AI.HotspotCards": [{"hotspot": "pinball", "vocab": ["knockback"], "cards": [], "score": 2}],
        "OBJECTIVE.EscortOrbs": 3, "OBJECTIVE.EscortExpireOrbs": 2, "BOSS.Orbs": 4, "BOSS.OrbPickLimit": 2, "ORB.PointOrbPoints": 1, "FIELD.EventPointSoftCap": 6,
        "LIFE.SpawnChoiceCount": 3, "OBJECTIVE.FlagPoints": 4, "OBJECTIVE.ArenaPoints": 4,
        "BRAWL.Rounds": 7, "BRAWL.FirstLevel": 4, "BRAWL.LevelsPerRound": 2, "BRAWL.OffersPerRound": 2, "BRAWL.KillPoints": 2, "BRAWL.AssistPoints": 1, "BRAWL.CrownKillPoints": 4, "BRAWL.FinalLeaderLives": 3, "BRAWL.FinalLeaderSeats": 2, "BRAWL.FinalLives": 2, "BRAWL.DefaultOpponents": 5,
        "OBJECTIVE.ArenaEntrantsPerPoint": 3,
        "DAILY.VoteCandidates": 3, "COMBAT.CreationLiveCap": 3, "DAILY.PinballBounceCount": 2, "DAILY.GrowMaxStacks": 8,
        "AFFIX.FridgePoints": 4, "AFFIX.BonusPoints": 4, "AFFIX.AuditSkillPointsMax": 2, "AFFIX.AuditPoints": 2,
        "EXPLORE.LockerCount": 5, "EXPLORE.LockerPoints": 4, "EXPLORE.PeddlerPoints": 4,
        "GROWTH.MilestoneTier1Points": 10, "GROWTH.MilestoneTier2Points": 20, "GROWTH.MilestoneTier3Points": 30,
        "MILESTONE.PickpocketStacks": 2, "MILESTONE.PickpocketOverheatStacks": 1, "CHASE.BoostSlowWards": 1,
        "CARDS.CapacityBase": 5, "CARDS.LevelsPerSlot": 4, "CARDS.OfferSize": 3, "CARDS.FreeRerolls": 2,
        "CARDS.RerollsPerRest": 1, "CARDS.VocabWeight": q("ratio", 1.2), "CARDS.OfferScoreWeight": q("ratio", 0.5), "CARDS.RerollWeightFade": 2, "CARDS.SkipPoints": 1, "CARDS.OfferEveryLevels": 1, "CARDS.IdleCarrySec": q("s", 4), "CARDS.FistSkillShare": q("ratio", 0.45), "CARDS.FistSkillCooldownSec": q("s", 3),
        "SHOP.CardSlots": 3, "SHOP.VocabCardSlots": 1, "SHOP.VocabWeight": q("ratio", 1.8), "SHOP.CardPrice": 3,
        "SHOP.RefreshPrice": 0, "SHOP.RefreshStep": 2, "SHOP.SkillPointPrice": 4,
        "SHOP.SkillPointMaxPerMatch": 2,
        "DAMAGE.FactorTechCap": q("ratio", 500), "CHAIN.MaxDepth": 8, "CHAIN.MaxEffectsPerStep": 64,
        "CHAIN.EndSec": q("s", 2), "CHAIN.MinKeySteps": 2,
        "AI.CardVocabScore": 3, "AI.RecipeScore": 1, "AI.RecipeCompleteScore": 2, "AI.LeaderHuntMaxLevelGap": 1, "AI.BreakoutChance": q("ratio", 0.5), "AI.BreakoutCardScore": 4, "AI.XPBonus": q("ratio", 0.1), "AI.CardSkipChance": q("ratio", 0.2),
        "AI.ReserveReleaseHPRatio": q("ratio", 0.3), "AI.ReserveExecuteHPRatio": q("ratio", 0.2), "AI.ChannelEtaMarginSec": q("s", 0.25),
        "AI.RouteBlockCount": 2, "AI.BridgeBrawlCount": 2, "AI.RouteBlockRadiusCm": q("cm", 300), "AI.RouteSwitchBacktrackCm": q("cm", 800), "AI.PulseTurnWindowSec": q("s", 1),
        "AI.CarryStallGuardSec": q("s", 4), "AI.AmbushGateOffsetCm": q("cm", 400), "AI.InterceptLeadCm": q("cm", 500),
        "AI.DeadEmblemMarginSec": q("s", 1),
        "AI.ArenaStayCapSec": q("s", 15), "AI.ArenaOutmatchMaxHPRatio": q("ratio", 1.5), "AI.CampFinishHPRatio": q("ratio", 0.3),
        "AI.BehindCampReserveHPRatio": q("ratio", 0.05), "AI.OpenWeakTargetHPRatio": q("ratio", 0.6),
    })
    formulas = {
        "StatProjection": "AddFlatThenAdditivePercent", "Resistance": "PointsOverScalePlusPoints",
        "Crit": "OncePerPrimaryAttack", "Damage": "FloorP2ThenShieldThenHP",
        "AttackSpeed": "BaseTimesAdditiveRatio", "MoveSpeed": "BaseTimesAdditiveRatio", "AttackRange": "BasePlusFlat",
        "AttackMoveAcquireRadius": "MinVisionTwiceAttackRange",
        "AttackIntervalMs": "CeilReciprocalMs", "AttackWindupMs": "CeilBaseWindupTimesBaseOverCurrentAS",
        "CooldownMs": "CeilBaseTimesScaleOverScalePlusHaste", "Regen": "CarrySubP2Remainder",
        "ResourceMaxChange": "FloorFinalRatioRejectAliveUnderflow",
        "XPToNext": "LinearIncrement", "ResistanceScale": q("points", 100), "HasteScale": q("points", 100),
    }
    policies = {
        "StatStacking": "AddFlatThenAdditivePercent",
        "MissingSourceCooldown": "ContinueServerTime", "DeadChoiceCommit": "Allowed", "ResourceMaxChange": "PreserveRatio",
        "ReleasedEffectSourceLoss": "ContinueForRemainingContender", "SourceLeave": "CancelUnsettledNoRefund",
        "InvalidAggressionProtection": "BreakOnAggressiveIntent", "CritSampling": "OncePerAttackId",
        "LifestealBasis": "PrimaryBasicAttackHPLost", "LifestealRecursiveTriggers": "Disabled",
        "BasicSecondaryTriggers": "Disabled", "RegenIntegration": "CarrySubP2Remainder",
        "ShieldPolicy": "StackToLatestExpiry", "RootBlocks": ["Move", "Dash"], "CampAggroTrigger": "ConfirmedCombatHit",
        "CampGroupRetaliation": True, "CampReturningDamageable": True, "CampReturningControllable": True,
        "CampResetPolicy": "ReturnThenReset", "CampMomentumPolicy": "NotApplicable",
    }
    # Synthetic crafted delivery rows: one per Q/W/E slot and delivery, sharing the slot's cooldown family.
    damage = {"op": "damage", "base": q("points", 8), "ad_ratio": q("ratio", 0), "ap_ratio": q("ratio", 0.25),
              "max_hp_ratio": q("ratio", 0)}
    deliveries = {
        "ground": ("area", {"mode": "GroundPoint", "range": q("cm", 400)},
                   [{"op": "ground_impact", "radius": q("cm", 150), "inner_radius": q("cm", 80),
                     "delay": q("s", 0.25)}, damage]),
        "directional": ("projectile", {"mode": "DirectionProjectile", "range": q("cm", 350), "projectile_radius": q("cm", 15),
                                       "projectile_speed": q("cm/s", 900)}, [damage]),
        "targeted": ("targeted", {"mode": "Unit", "range": q("cm", 300)}, [damage]),
        "self": ("area", {"mode": "Self"}, [{"op": "self_area", "radius": q("cm", 200)}, damage]),
    }
    abilities = [{"id": f"craft_{slot}_{delivery}", "cooldown_family": f"cd_craft_{slot}", "element": "none", "hit_type": hit_type,
                  "target": deepcopy(target), "windup": q("s", 0.125), "momentum_cost": q("momentum", 6), "cooldown": q("s", 3),
                  "effects": deepcopy(effects)}
                 for slot in ("q", "w", "e") for delivery, (hit_type, target, effects) in deliveries.items()]
    stats = [
        {"id": "stat_physique", "per_point": {"MaxHPFlat": q("hp", 10), "HPRegenFlat": q("hp/s", 0.125)}},
        {"id": "stat_thick_skin", "per_point": {"ResistFlat": q("points", 1)}},
        {"id": "stat_strength", "per_point": {"ADFlat": q("points", 2), "CritChanceBonusRatio": q("ratio", 0.01)}},
        {"id": "stat_brains", "per_point": {"APFlat": q("points", 4), "CooldownHasteFlat": q("points", 2), "MomentumRegenFlat": q("momentum/s", 0.25)}},
        {"id": "stat_agility", "per_point": {"AttackSpeedBonusRatio": q("ratio", 0.02), "MoveSpeedBonusRatio": q("ratio", 0.01)}},
    ]
    # Synthetic cards in native ID order: a basic-hit breach on the body, a build-card repeat, a dash passive and Y25's
    # element choice.
    cards = [
        {"id": "card_third_breath", "form": "body", "stat": "stat_strength", "type": "grow", "vocab": ["basic_hit", "armor"],
         "effects": [{"op": "breach", "basic_stacks": 2}]},
        {"id": "card_encore", "form": "build", "stat": "stat_brains", "type": "modify", "vocab": ["skill_cast"],
         "effects": [{"op": "auto_recast", "delay": q("s", 0.5), "damage_ratio": q("ratio", 0.5)}]},
        {"id": "card_ice_trail", "form": "body", "stat": "stat_agility", "type": "element", "vocab": ["ground"],
         "effects": [{"op": "dash_ice", "width": q("cm", 160), "duration": q("s", 5)}]},
        {"id": "card_live_wire", "form": "body", "stat": "stat_thick_skin", "type": "element", "vocab": ["element", "damaged"],
         "choose_element": ["fire", "water"], "effects": [{"op": "element_aura", "radius": q("cm", 150)}]},
    ]
    monsters = []
    for identity, tier, count, hp, attack, armor, speed in (
        ("monster_scavenger", "Low", 3, 25, 3, 2, 1),
        ("monster_rider", "Mid", 2, 50, 6, 3, 0.9),
        ("monster_guardian", "High", 2, 80, 9, 4, 0.75),
        ("monster_cook", "Upper", 2, 120, 11, 5, 0.7),
        ("monster_advisor", "Elite", 1, 160, 14, 6, 0.6),
        ("monster_director", "Ancient", 1, 220, 18, 8, 0.5),
    ):
        monsters.append({
            "id": identity, "tier": tier, "count_per_camp": count, "hp": q("hp", hp),
            "resist": q("points", armor), "attack": q("points", attack),
            "attack_speed": q("attacks/s", speed), "attack_windup": q("s", 0.125),
            "attack_range": q("cm", 80), "move_speed": q("cm/s", 250), "collision_radius": q("cm", 20),
            "leash_radius": q("cm", 300), "lose_target_grace": q("s", 1),
            "reward_xp": {"Low": 8, "Mid": 14, "High": 20, "Upper": 30, "Elite": 40, "Ancient": 60}[tier],
            "hp_regen": q("hp/s", 0),
            "ap": q("points", 0), "crit_chance": q("ratio", 0),
        })
    for m in monsters:
        m["skill"]={"name":"测试技能","pattern":"Cone","every":3,"windup":q("s",.2),"recovery":q("s",.1),"ratio":q("ratio",1.5),
                    "range":q("cm",100),"radius":q("cm",30),"angle":60,"pulses":1,"pulse_interval":q("s",.3),
                    "pulse_angle":30,"offset":q("cm",40),"passive":q("ratio",0),"evolved_passive":q("ratio",0)}
        m["skill"].update(guard_duration=q("s",.7),evolve_stage=3,echo_stage=6,echo_delay=q("s",.4),echo_ratio=q("ratio",.5),
                          evolved_slow=q("ratio",.15),evolved_slow_duration=q("s",.6),projectile_speed=q("cm/s",400),low_hp_threshold=q("ratio",0),low_hp_haste=q("ratio",0))
    roots={m["tier"]:m for m in monsters}
    for id,tier in [("monster_promoter","Low"),("monster_courier","Low"),("monster_agent","High"),("monster_guard","High"),
                    ("monster_auditor","Elite"),("monster_client","Elite"),("monster_final_client","Ancient"),("monster_property","Ancient"),
                    ("monster_debt_runner","Mid"),("monster_tout","Mid"),("monster_dumper","Upper"),("monster_fumigator","Upper")]:
        m=deepcopy(roots[tier]);m["id"]=id;monsters.append(m)
    # The world references follow the approved world source, so a layout change needs no fixture edit.
    world_anchors = demo.parse_json((demo.ROOT / demo.WORLD_SOURCE).read_bytes(), "test world source")["anchors"]
    named = {kind: sorted(row["id"] for row in world_anchors if row["kind"] == kind) for kind in ("Spawn", "Camp")}
    camps = {
        "monsters": monsters,
        # Three-member homes hold the Low camps, or a Mid pair on the approved Mid anchors; single-member camps are Elite when
        # their id says so (e01..), else Ancient; the other pairs are High, or Upper on the approved Upper anchors.
        "placements": [{"anchor_id": identity, "monster_id": ("monster_rider" if identity in MID_ANCHORS else "monster_scavenger")
                        if identity.startswith("l") else "monster_advisor" if identity.startswith("e")
                        else "monster_director" if identity in ("h09","h11") else "monster_cook" if identity in UPPER_ANCHORS
                        else "monster_guardian"} for identity in named["Camp"]],
    }
    boss = {"id": "monster_dean", "hp": q("hp", 200), "resist": q("points", 5), "attack": q("points", 12),
            "attack_interval": q("s", 1.25), "attack_windup": q("s", 0.25), "attack_range": q("cm", 90), "move_speed": q("cm/s", 200),
            "collision_radius": q("cm", 20), "aggro_radius": q("cm", 150), "attacker_memory": q("s", 2), "appear_at": q("s", 20),
            "leave_at": q("s", 200), "reward_xp": 30}
    # Every native status needs one display row; read them so new statuses need no fixture edit.
    statuses = list(demo.parse_json((demo.ROOT / demo.IDS_SOURCE).read_bytes(), "test native ids")["statuses"])
    identities = ["character_demo", *statuses]
    identities.extend(row["id"] for rows in (abilities, stats, cards, monsters, [boss]) for row in rows)
    display = [{"id": identity, "namespace": "DemoContent", "name_key": identity + ".name",
                "name_text": "测试名称 " + identity, "description_key": identity + ".description",
                "description_text": "TEST ONLY 合成说明 " + "".join(c for c in identity if not c.isdigit()),
                "icon_id": "icon_" + identity} for identity in identities]
    display[0]["portrait_icon_id"] = "portrait_character_demo"
    # Card templates: an active reads [op.field] of its effects, a stat [per_point.<Stat>] of one point.
    next(row for row in display if row["id"] == "craft_q_directional")["description_text"] += " [damage.amount]"
    next(row for row in display if row["id"] == "stat_brains")["description_text"] += " [per_point.APFlat] [per_point.MomentumRegenFlat]"
    next(row for row in display if row["id"] == "card_third_breath")["description_text"] += " [breach.basic_count]"
    # P3-D: a card's optional foot and hover supplementary lines.
    next(row for row in display if row["id"] == "card_encore").update(foot_text="TEST ONLY 合成底栏", detail_text="TEST ONLY 合成补充")
    return {
        "identity": {"schema_version": demo.SCHEMA_VERSION, "handler_revision": demo.HANDLER_REVISION,
                     "projection_revision": demo.PROJECTION_REVISION,
                     "approval": {"status": "approved", "decision": "TEST ONLY: synthetic fixture, not product approval"}},
        "parameters": parameters, "formulas": formulas, "policies": policies,
        "character": {"id": "character_demo", "basic_attack": {"target_mode": "Unit", "ad_ratio": q("ratio", 1)},
                      "dash": {"cooldown": q("s", 10), "distance": q("cm", 120), "duration": q("s", 0.125)}},
        "abilities": abilities, "stats": stats, "cards": cards, "recipes": [], "camps": camps, "boss": boss,
        "progression": {"max_level": 16, "active_slots": 3, "xp_start": 0,
                        "xp_thresholds": [0, 50, 110, 180, 260, 350, 450, 560, 680, 810, 950, 1100, 1260, 1430, 1610, 1800]},
        "world": {"map_id": "demo_world", "spawn_ids": named["Spawn"], "camp_ids": named["Camp"], "capture_id": "capture"},
        "display": display,
    }


def vector(x, y, z=0):
    return {axis: {"numerator": value, "denominator": 1} for axis, value in zip(("x", "y", "z"), (x, y, z))}


def world_source_fixture():
    source = demo.parse_json((demo.ROOT / demo.WORLD_SOURCE).read_bytes(), "test world source")
    source["approval"] = dict(content_fixture()["identity"]["approval"])
    return source


def world_fixture():
    from DemoWorld import project_author

    source = world_source_fixture()
    return project_author(source, encode(source), (demo.ROOT / demo.WORLD_SCHEMA_SOURCE).read_bytes())


def write_world(root, world):
    """Inject test-only wire bytes, including intentionally invalid cases."""
    from DemoWorld import world_contract_bytes

    raw = encode(demo.canonical(world))
    payload = Path(root) / demo.WORLD_OUTPUT
    payload.parent.mkdir(parents=True, exist_ok=True)
    payload.write_bytes(raw)
    contract = Path(root) / demo.WORLD_CONTRACT
    contract.parent.mkdir(parents=True, exist_ok=True)
    contract.write_bytes(world_contract_bytes(raw))


def write_fixture(root):
    from SyncDemoWorldData import synchronize

    root = Path(root)
    for relative in (demo.SCHEMA_SOURCE, demo.IDS_SOURCE, demo.NATIVE_IDS, demo.WORLD_SCHEMA_SOURCE):
        target = root / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(demo.ROOT / relative, target)
    content = deepcopy(content_fixture())
    (root / demo.CONTENT_SOURCE).write_bytes(encode(content))
    (root / demo.WORLD_SOURCE).write_bytes(encode(world_source_fixture()))
    synchronize(root)
    return content
