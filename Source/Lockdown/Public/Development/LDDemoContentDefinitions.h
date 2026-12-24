#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoContentIds.h"
#include "LDDemoContentDefinitions.generated.h"

USTRUCT()
struct LOCKDOWN_API FLDDemoContentDigest
{
    GENERATED_BODY()

    UPROPERTY() uint8 Bytes[32] = {};

    static bool ParseHex(const FString& Hex, FLDDemoContentDigest& Out, FString& Error);
    FString ToHex() const;
    bool operator==(const FLDDemoContentDigest& Other) const;
    bool operator!=(const FLDDemoContentDigest& Other) const { return !(*this == Other); }
};

USTRUCT()
struct FLDDemoRational
{
    GENERATED_BODY()

    UPROPERTY() int64 Numerator = 0;
    UPROPERTY() int64 Denominator = 1;

    // The value as a double, Invalid when the denominator is not positive.
    double ToDouble(double Invalid = 0.) const { return Denominator > 0 ? double(Numerator) / double(Denominator) : Invalid; }
};

USTRUCT()
struct FLDDemoP2Bounds
{
    GENERATED_BODY()

    UPROPERTY() int64 BaseP2 = 0;
    UPROPERTY() int64 PerLevelP2 = 0;
    UPROPERTY() int64 MinP2 = 0;
    UPROPERTY() int64 MaxP2 = 0;
};

USTRUCT()
struct FLDDemoRateBounds
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoRational Base;
    UPROPERTY() FLDDemoRational PerLevel;
    UPROPERTY() FLDDemoRational Min;
    UPROPERTY() FLDDemoRational Max;
};

USTRUCT()
struct FLDDemoRationalBounds
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoRational Base;
    UPROPERTY() FLDDemoRational Min;
    UPROPERTY() FLDDemoRational Max;
};

USTRUCT()
struct FLDDemoHotspotCards
{
    GENERATED_BODY()

    // ELDDailyModifier (Framework/LDPacingTypes.h) of the hotspot this row weighs for.
    UPROPERTY() uint8 Hotspot = 0;
    UPROPERTY() uint32 VocabMask = 0;
    UPROPERTY() TArray<FString> Cards;
    UPROPERTY() int64 Score = 0;
};

USTRUCT()
struct FLDDemoAIParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 RetreatHPBp = 0;
    UPROPERTY() int64 ResumeFarmHPBp = 0;
    UPROPERTY() int64 HighCampEntryHPBp = 0;
    UPROPERTY() int64 HighCampReserveHPBp = 0;
    UPROPERTY() int64 LowCampReserveHPBp = 0;
    UPROPERTY() int64 CaptureReactionBudgetMs = 0;
    UPROPERTY() int64 DecisionIntervalMs = 0;
    UPROPERTY() int64 RetryMaxAttempts = 0;
    UPROPERTY() int64 RetryInitialBackoffMs = 0;
    UPROPERTY() int64 RetryMaxBackoffMs = 0;
    UPROPERTY() int64 ExploreRevisitIntervalMs = 0;
    UPROPERTY() int64 EngagementBudgetMs = 0;
    // P6 spec §10.3: an AI contender goes for a live mid-field objective within ObjectiveReachCm (XY) of its centre when its
    // health is at least ObjectiveEntryHPBp of its maximum.
    UPROPERTY() int64 ObjectiveEntryHPBp = 0;
    UPROPERTY() FLDDemoRational ObjectiveReachCm;
    // A healthy AI detours out of its errand for a recovery orb in sight only while it misses at least this share of its
    // health or momentum (AI.OrbDetourMissingRatio); a retreating body takes any orb.
    UPROPERTY() int64 OrbDetourMissingBp = 0;
    // An AI contender inside a visible telegraph with its D ready dodges out with this chance (AI.DodgeChance).
    UPROPERTY() int64 DodgeChanceBp = 0;
    // Spec §13: a planned walk weighs its length inside a visible enemy ground state by this (AI.EnemyGroundPathCost).
    UPROPERTY() int64 EnemyGroundPathCostBp = 0;
    // Card picks (spec §13): a candidate scores CardVocabScore per vocabulary key it shares with the AI's installed cards
    // and learned skills; with BreakoutChance an AI takes one breakout preset as its goal at match start and its cards
    // score BreakoutCardScore more.
    UPROPERTY() int64 CardVocabScore = 0;
    // A build card that completes a recipe on its host scores this more; one that leaves the host one copy short of a recipe
    // it belongs to, half of it (AI.RecipeScore; LDOpponentPolicy::BuildCardGain).
    UPROPERTY() int64 RecipeScore = 0;
    // A build card that completes a recipe with the cards already installed on its host scores this on top of RecipeScore
    // (AI.RecipeCompleteScore), beyond the recipe rows the compiled skill already counts, so the pick and the shop weigh it strongly.
    UPROPERTY() int64 RecipeCompleteScore = 0;
    // An AI walks toward the trending leader only while the leader's public level is at most this far above its own.
    UPROPERTY() int64 LeaderHuntMaxLevelGap = 0;
    UPROPERTY() int64 BreakoutChanceBp = 0;
    UPROPERTY() int64 BreakoutCardScore = 0;
    // An offer sharing no vocabulary key with the AI's build is skipped for vouchers with this chance (AI.CardSkipChance).
    UPROPERTY() int64 CardSkipChanceBp = 0;
    // Every XP grant an opponent AI receives (camps, commissions, kills, events) grows by this share (AI.XPBonus).
    UPROPERTY() int64 XPBonusBp = 0;
    // The XP an attribute point is worth to an AI at the top level (AI.MaxLevelPointXP), its own valuation independent of
    // the overflow ladder (GROWTH.MaxLevelPointsXP / MaxLevelPointsXPStep), which only pays points.
    UPROPERTY() int64 MaxLevelPointXP = 0;
    // Phase 2B 热点选牌加权 (AI.HotspotCards): while a row's hotspot runs, an offered card listed by id or sharing one of its
    // vocabulary keys scores the row's Score more (LDOpponentPolicy::SelectCard).
    UPROPERTY() TArray<FLDDemoHotspotCards> HotspotCards;
    // Phase 2F 终局 AI (OPPONENT_AI.md, LDOpponentPolicy TurfBody/EscortBody). While a rival carries the prize, one stun or
    // push-class 打断底牌 is kept for his delivery read unless the own health is below ReserveReleaseHPBp or the target's
    // visible health is at most ReserveExecuteHPBp of its maximum. A read is rushed when the own walk into the gate plus
    // ChannelEtaMarginMs beats its remaining time.
    UPROPERTY() int64 ReserveReleaseHPBp = 0;
    UPROPERTY() int64 ReserveExecuteHPBp = 0;
    UPROPERTY() int64 ChannelEtaMarginMs = 0;
    // A carrier detours by the side route when RouteBlockCount visible rivals stand within RouteBlockRadiusCm of the main
    // route ahead; anyone else heading to the gate takes the side route when BridgeBrawlCount bodies brawl on the main
    // route's own stretch. A carrier turns within PulseTurnWindowMs after a sonar pulse, and walks straight for the gate once
    // CarryStallGuardMs (below CHASE.OverheatStallSec) passed without progress.
    UPROPERTY() int32 RouteBlockCount = 0;
    UPROPERTY() int32 BridgeBrawlCount = 0;
    UPROPERTY() FLDDemoRational RouteBlockRadiusCm;
    // A body on the main route may still turn to the side route while it is at most RouteSwitchBacktrackCm past the fork.
    UPROPERTY() FLDDemoRational RouteSwitchBacktrackCm;
    UPROPERTY() int64 PulseTurnWindowMs = 0;
    UPROPERTY() int64 CarryStallGuardMs = 0;
    // A creation build lays its trap AmbushGateOffsetCm before the gate's edge on the carrier's route (or at the routes'
    // fork); interceptions (a route point, a final respawn) aim InterceptLeadCm ahead of the carrier's estimated place; a
    // prize that cannot reach its gate DeadEmblemMarginMs before it expires is given up.
    UPROPERTY() FLDDemoRational AmbushGateOffsetCm;
    UPROPERTY() FLDDemoRational InterceptLeadCm;
    UPROPERTY() int64 DeadEmblemMarginMs = 0;
    // Review1-C (OPPONENT_AI.md): the arena's expected stay is capped at ArenaStayCapMs; outside the cage only a rival whose
    // pool is above ArenaOutmatchMaxHPBp of the own (or the own health under ResumeFarmHPBp) turns the body away. A camp
    // member under CampFinishHPBp of its health is finished before a rival seen at the sight's edge ends the visit. With no
    // ordinary camp left, a body REWARD.CatchupXPMinLevelGap or more levels behind the median lowers its Low/Mid reserve to
    // BehindCampReserveHPBp. The trending leader, a rival fighting a third contender or one at most OpenWeakTargetHPBp of its
    // health is worth opening and never a stronger rival to flee.
    UPROPERTY() int64 ArenaStayCapMs = 0;
    UPROPERTY() int64 ArenaOutmatchMaxHPBp = 0;
    UPROPERTY() int64 CampFinishHPBp = 0;
    UPROPERTY() int64 BehindCampReserveHPBp = 0;
    UPROPERTY() int64 OpenWeakTargetHPBp = 0;
};

// Build cards (spec §3.12): capacity CapacityBase + floor((level - 1) / LevelsPerSlot); every offer shows OfferSize cards
// drawn by weight without replacement (spec §4.4: OfferScoreWeight per synergy or novelty point in the first two slots,
// VocabWeight for a later candidate sharing a vocabulary key with the build, every bonus fading over RerollWeightFade rerolls
// of one offer); FreeRerolls rerolls at match start and RerollsPerRest more at each mid-match rest.
USTRUCT()
struct FLDDemoCardParameters
{
    GENERATED_BODY()

    UPROPERTY() int32 CapacityBase = 0;
    UPROPERTY() int32 LevelsPerSlot = 0;
    UPROPERTY() int32 OfferSize = 0;
    UPROPERTY() int32 FreeRerolls = 0;
    UPROPERTY() int32 RerollsPerRest = 0;
    UPROPERTY() int64 VocabWeightBp = 0;
    // The weight one synergy or novelty point adds to a first- or second-slot candidate (CARDS.OfferScoreWeight).
    UPROPERTY() int64 OfferScoreWeightBp = 0;
    // The reroll of one offer from which its draw is uniform (CARDS.RerollWeightFade); bonuses fade linearly before it.
    UPROPERTY() int32 RerollWeightFade = 0;
    // Stat points for skipping one card offer (CARDS.SkipPoints).
    UPROPERTY() int32 SkipPoints = 0;
    // Stat points one sold library card pays (CARDS.SellPoints).
    UPROPERTY() int32 SellPoints = 0;
    // Hit-growth progress one primary basic hit adds on a contender and on a camp monster
    // (CARDS.HitGrowthContenderProgress, CARDS.HitGrowthMonsterProgress).
    UPROPERTY() int32 HitGrowthContenderProgress = 0;
    UPROPERTY() int32 HitGrowthMonsterProgress = 0;
    // Each mid-match rest queues this many Rest and RestMechanism offers (REST.BuildOffers, REST.MechanismOffers).
    UPROPERTY() int32 RestBuildOffers = 0;
    UPROPERTY() int32 RestMechanismOffers = 0;
    // A level-up queues a card offer only at levels this divides (1: every level).
    UPROPERTY() int32 OfferEveryLevels = 0;
    // #305: the idle time Y22 and K16 may carry into a fight (CARDS.IdleCarrySec); they count nothing else outside one.
    UPROPERTY() int64 IdleCarryMs = 0;
    // card_fist_skill: a third-punch hit releases the column's skill free at this whole-effect share (CARDS.FistSkillShare),
    // at most once per FistSkillCooldownMs (CARDS.FistSkillCooldownSec).
    UPROPERTY() int64 FistSkillShareBp = 0;
    UPROPERTY() int64 FistSkillCooldownMs = 0;
    // Each distinct build card on a crafted skill adds a term to the skill's base damage by the card's stat
    // (CARDS.SkillScale*): strength x AD, brains x AP, physique x own max HP, thick skin x own resistance (bp), agility per
    // +100% attack speed above the base rate (P2).
    UPROPERTY() int64 SkillScaleStrengthADBp = 0;
    UPROPERTY() int64 SkillScaleBrainsAPBp = 0;
    UPROPERTY() int64 SkillScalePhysiqueMaxHPBp = 0;
    UPROPERTY() int64 SkillScaleThickSkinResistBp = 0;
    UPROPERTY() int64 SkillScaleAgilityP2 = 0;
    // Each distinct body card adds the same kind of term to one extra damage instance per landed basic (CARDS.BasicScale*).
    UPROPERTY() int64 BasicScaleStrengthADBp = 0;
    UPROPERTY() int64 BasicScaleBrainsAPBp = 0;
    UPROPERTY() int64 BasicScalePhysiqueMaxHPBp = 0;
    UPROPERTY() int64 BasicScaleThickSkinResistBp = 0;
    UPROPERTY() int64 BasicScaleAgilityP2 = 0;
    // card_heavy_mallet and card_hands_first installed together keep this share of the mallet's convert_ratio and the
    // extra hit's ratio (CARDS.MalletHandsShare).
    UPROPERTY() int64 MalletHandsShareBp = 0;
    // Phase 2E 同名双卡: a second (and any further) copy of one card on the same host that no completed recipe asks for adds
    // this share of its numbers (CARDS.DuplicateCopyShare); its cost stays whole.
    UPROPERTY() int64 DuplicateCopyShareBp = 10000;
    // Phase 2E 连胜赌注 (越杀越猛, 熟能生巧, 越用越顺手): their layers grow GrowthRateBonusBp faster; each death of the holder
    // loses GrowthDeathLossBp of the current layers, never below GrowthPeakKeepBp of the highest it ever held.
    UPROPERTY() int64 GrowthRateBonusBp = 0;
    UPROPERTY() int64 GrowthDeathLossBp = 0;
    UPROPERTY() int64 GrowthPeakKeepBp = 10000;
    // Phase 2E 街头当身 (碰瓷, 打回去): a third punch a stance blocks slows its puncher StanceCounterSlowBp for StanceCounterSlowMs.
    UPROPERTY() int64 StanceCounterSlowBp = 0;
    UPROPERTY() int64 StanceCounterSlowMs = 0;
};

// Spec §3.13 rest shop: SkillSlots skills and CardSlots cards per stock (VocabCardSlots of the cards drawn with VocabWeight for a
// candidate sharing the build's vocabulary, the rest uniformly), the prices in stat points, the refresh price (RefreshPrice may
// be 0: the rest's first refresh is free) rising RefreshStep per refresh of one rest, one build-card offer (SkillPointPrice, at
// most SkillPointMaxPerMatch per match; the keys keep their former skill-point names).
USTRUCT()
struct FLDDemoShopParameters
{
    GENERATED_BODY()

    UPROPERTY() int32 CardSlots = 0;
    UPROPERTY() int32 VocabCardSlots = 0;
    UPROPERTY() int64 VocabWeightBp = 0;
    UPROPERTY() int32 CardPrice = 0;
    UPROPERTY() int32 RefreshPrice = 0;
    UPROPERTY() int32 RefreshStep = 0;
    UPROPERTY() int32 SkillPointPrice = 0;
    UPROPERTY() int32 SkillPointMaxPerMatch = 0;
};

// Spec §10.3 (P6) mid-field objectives: StartMs of segment-local field time after each timed segment starts, announced
// AnnounceLeadMs earlier. Segments 1 and 3 hold a spray mini flag (FlagRadiusCm disk, FlagSprayMs of solo spray inside
// FlagWindowMs); segment 2 holds the arena (ArenaRadiusCm around the flagpole for ArenaMs).
USTRUCT()
struct FLDDemoObjectiveParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 StartMs = 0;
    UPROPERTY() int64 AnnounceLeadMs = 0;
    UPROPERTY() int64 FlagWindowMs = 0;
    UPROPERTY() FLDDemoRational FlagRadiusCm;
    UPROPERTY() int64 FlagSprayMs = 0;
    UPROPERTY() int32 FlagPoints = 0;
    UPROPERTY() int64 ArenaMs = 0;
    UPROPERTY() FLDDemoRational ArenaRadiusCm;
    UPROPERTY() int32 ArenaPoints = 0;
    UPROPERTY() int32 ArenaEntrantsPerPoint = 0;
    // Phase 2D headline rewards: a sprayed mini flag pays FlagRewardXP with its FlagPoints and scatters FlagOrbs point orbs;
    // the arena winner takes ArenaRewardXP with ArenaWinnerPoints clamped to [ArenaPointsMin, ArenaPointsMax], and every
    // other entrant who dealt at least ArenaFloorDamageP2 inside keeps ArenaFloorPoints; the F3 escort (Phase 2B) pays its
    // deliverer EscortRewardXP with EscortPoints and scatters EscortOrbs.
    UPROPERTY() int64 FlagRewardXP = 0;
    UPROPERTY() int32 FlagOrbs = 0;
    UPROPERTY() int64 ArenaRewardXP = 0;
    UPROPERTY() int32 ArenaPointsMin = 0;
    UPROPERTY() int32 ArenaPointsMax = 0;
    UPROPERTY() int32 ArenaFloorPoints = 0;
    UPROPERTY() int64 ArenaFloorDamageP2 = 0;
    // Review1-C: the arena settles on its last survivor only once it has been open ArenaMinOpenMs (its 收人 window).
    UPROPERTY() int64 ArenaMinOpenMs = 0;
    UPROPERTY() int32 EscortPoints = 0;
    UPROPERTY() int64 EscortRewardXP = 0;
    UPROPERTY() int32 EscortOrbs = 0;
    // Review1-B: a box whose life runs out bursts EscortExpireOrbs point orbs where it lies last (no headline points or XP).
    UPROPERTY() int32 EscortExpireOrbs = 0;
    // Phase 2B: 擂台战意, a cooldown started inside the open arena runs ArenaCooldownHasteBp faster (divided by 1 + haste);
    // the F3 escort's black box lives EscortMs from the capture point to a locker_* dock whose path is within
    // [EscortDockMinCm, EscortDockMaxCm] and which a second route reaches at least EscortRouteSeparationCm from the first.
    UPROPERTY() int64 ArenaCooldownHasteBp = 0;
    UPROPERTY() int64 EscortMs = 0;
    UPROPERTY() FLDDemoRational EscortDockMinCm;
    UPROPERTY() FLDDemoRational EscortDockMaxCm;
    UPROPERTY() FLDDemoRational EscortRouteSeparationCm;
    // A locker_* point too close to a wall for the dock's clear circle moves its dock centre out by EscortDockPushMinCm to
    // EscortDockPushMaxCm in steps of EscortDockPushStepCm, toward the open street, to a centre whose EscortDockCoreClearCm
    // circle is clear flat ground (the locker point stays inside the dock circle).
    UPROPERTY() FLDDemoRational EscortDockPushMinCm;
    UPROPERTY() FLDDemoRational EscortDockPushMaxCm;
    UPROPERTY() FLDDemoRational EscortDockPushStepCm;
    UPROPERTY() FLDDemoRational EscortDockCoreClearCm;

    // The approved base formula (ArenaPoints + one per full ArenaEntrantsPerPoint entrants) clamped to the headline range.
    int64 ArenaWinnerPoints(int32 Entrants) const
    {
        if (Entrants <= 0 || ArenaPoints <= 0 || ArenaEntrantsPerPoint <= 0) { return 0; }
        const int64 Base = int64(ArenaPoints) + Entrants / ArenaEntrantsPerPoint;
        return ArenaPointsMin > 0 && ArenaPointsMax >= ArenaPointsMin ? FMath::Clamp<int64>(Base, ArenaPointsMin, ArenaPointsMax) : Base;
    }
};

// Phase 2F carrier chase (CHASE.*), shared by the final's emblem and the F3 escort's black box: the carrier's place goes public
// by a sonar pulse every SonarPulseMs, where he stood SonarDelayMs ago (MILESTONE.GhostDelaySec for 跑没影), and in real time
// while he reads at a gate or overheats. The final's two routes from the turf to a gate run at least RouteSeparationCm apart.
// A final_boost_* pad grants BoostCarrierMs of BoostCarrierSpeedBp move speed and BoostSlowWards ignored slows to a carrier,
// and BoostMs of BoostChaserSpeedBp to anyone else. The side route leaves the main one before the main route's last
// RouteThroatCm (its narrow throat); a side route longer than the main one by more than BoostTwinDetourCm gets a second
// derived pad on its middle straight. A carrier farther than OverheatGateDistanceCm of walk from the gate who, outside hard
// control, does not get OverheatProgressCm closer than his best for OverheatStallMs overheats: real-time exposure, his
// emblem's life burning OverheatLifeBurnBp as fast, until he makes that progress.
USTRUCT()
struct FLDDemoChaseParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 SonarPulseMs = 0;
    UPROPERTY() int64 SonarDelayMs = 0;
    UPROPERTY() FLDDemoRational RouteSeparationCm;
    UPROPERTY() int64 BoostMs = 0;
    UPROPERTY() int64 BoostCarrierMs = 0;
    UPROPERTY() int64 BoostCarrierSpeedBp = 0;
    UPROPERTY() FLDDemoRational RouteThroatCm;
    UPROPERTY() FLDDemoRational BoostTwinDetourCm;
    UPROPERTY() int64 BoostChaserSpeedBp = 0;
    UPROPERTY() int32 BoostSlowWards = 0;
    UPROPERTY() int64 OverheatStallMs = 0;
    UPROPERTY() FLDDemoRational OverheatProgressCm;
    UPROPERTY() FLDDemoRational OverheatGateDistanceCm;
    UPROPERTY() int64 OverheatLifeBurnBp = 0;
};

// Phase 2D economy (CONTENT_AND_BALANCE): the hungry camp rotation (World/LDCampActivation.h), the event point orbs
// (属性回血球) and the per-segment event point soft cap.
USTRUCT()
struct FLDDemoEconomyParameters
{
    GENERATED_BODY()

    // CAMP.Active*: each timed segment stands ActivePerSegment camps, ActiveHotspotShareBp of them nearest the segment's
    // hotspot, at least ActiveMinHigh standing as High, and per map quadrant at least ActiveQuadrantUpper Upper-or-Elite
    // and ActiveQuadrantLower Low-or-Mid camps. The minimap smoke column rises HotspotSmokeLeadMs before the hotspot opens.
    UPROPERTY() int32 ActivePerSegment = 0;
    UPROPERTY() int64 ActiveHotspotShareBp = 0;
    UPROPERTY() int32 ActiveMinHigh = 0;
    UPROPERTY() int32 ActiveQuadrantUpper = 0;
    UPROPERTY() int32 ActiveQuadrantLower = 0;
    UPROPERTY() int64 HotspotSmokeLeadMs = 0;
    // BOSS.*: BossOrbDelayMs after the Boss falls BossOrbs point orbs burst around it; one contender picks at most
    // BossOrbPickLimit of them.
    UPROPERTY() int64 BossOrbDelayMs = 0;
    UPROPERTY() int32 BossOrbs = 0;
    UPROPERTY() int32 BossOrbPickLimit = 0;
    // ORB.*: a point orb pays PointOrbPoints attribute points (and the recovery orb's heal); orbs scatter within
    // OrbScatterRadiusCm of their event onto legal ground.
    UPROPERTY() int32 PointOrbPoints = 0;
    UPROPERTY() FLDDemoRational OrbScatterRadiusCm;
    // FIELD.EventPoint*: inside one timed field segment the event points one contender receives beyond EventPointSoftCap
    // pay EventPointOverflowBp of themselves (rounded down over the running total).
    UPROPERTY() int64 EventPointSoftCap = 0;
    UPROPERTY() int64 EventPointOverflowBp = 0;
};

// The stat milestones (GROWTH.MilestoneTier<n>Points, MILESTONE.*): one stat's projected points (allocated plus installed
// cards) at or above TierPoints[n] open tier n+1 of that stat; every tier rule reads the numbers below.
USTRUCT()
struct FLDDemoMilestoneParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 Tier1Points = 0;
    UPROPERTY() int64 Tier2Points = 0;
    UPROPERTY() int64 Tier3Points = 0;
    // 存粮: the overflow shield caps at this share of max HP and lasts until broken.
    UPROPERTY() int64 StockpileShieldMaxHPBp = 0;
    // 挨揍来劲: each damage taken grants this share of MOMENTUM.BasicPerRefInterval, at most once per interval.
    UPROPERTY() int64 DamagedMomentumBp = 0;
    UPROPERTY() int64 DamagedMomentumIntervalMs = 0;
    // 补刀: a basic attack on a monster below this share of its max HP always crits.
    UPROPERTY() int64 FinisherHPBp = 0;
    // 摸底: the camp layer refreshes this often.
    UPROPERTY() int64 ScoutRefreshMs = 0;
    // 游斗: a camp member that leashed away from the holder returns home with at most this share of max HP regained.
    UPROPERTY() int64 LeashRegainBp = 0;
    // 回本: HP paid stays as reclaimable HP this long.
    UPROPERTY() int64 ReclaimMs = 0;
    // 千层: shields never expire; their total caps at max HP x min(LayersCapMaxBp, LayersCapBaseBp + LayersCapPerResistBp x resistance).
    UPROPERTY() int64 LayersCapBaseBp = 0;
    UPROPERTY() int64 LayersCapPerResistBp = 0;
    UPROPERTY() int64 LayersCapMaxBp = 0;
    // 分期: each missing momentum point adds this many ms of cooldown (before haste).
    UPROPERTY() int64 InstallmentMsPerMomentum = 0;
    // 里程: every MileageDistanceCm moved cuts the dash cooldown by MileageCooldownCutMs.
    UPROPERTY() FLDDemoRational MileageDistanceCm;
    UPROPERTY() int64 MileageCooldownCutMs = 0;
    // 接盘: the killer of a contender inside a circle takes this share of the victim's unfinished spray.
    UPROPERTY() int64 TakeoverSprayBp = 0;
    // 盾在人在: a shield of at least this share of max HP keeps a hard control from breaking spray and delivery.
    UPROPERTY() int64 HoldShieldMaxHPBp = 0;
    // 掏兜: PickpocketStacks third-step basic hits on a carrier, each within PickpocketWindowMs of the last, knock his emblem
    // down; he cannot pick it up for PickpocketRegrabMs.
    UPROPERTY() int64 PickpocketStacks = 0;
    UPROPERTY() int64 PickpocketWindowMs = 0;
    UPROPERTY() int64 PickpocketRegrabMs = 0;
    // 跑没影: a carrier's sonar pulse shows where he stood this long ago (CHASE.SonarDelaySec for everyone else).
    UPROPERTY() int64 GhostDelayMs = 0;
    // Phase 2F: an overheated carrier's emblem falls at PickpocketOverheatStacks stacks; 画地为牢 holds a carrier's delivery
    // read like a rival in the gate for at most ZoneChannelHoldMs per zone, once per ZoneChannelCooldownMs per holder in a
    // wave; 重装接盘 cuts the first push a carrier takes in a wave by HeavyCarryPushCutBp (a passive resistance, floor kept).
    UPROPERTY() int64 PickpocketOverheatStacks = 0;
    UPROPERTY() int64 ZoneChannelHoldMs = 0;
    UPROPERTY() int64 ZoneChannelCooldownMs = 0;
    UPROPERTY() int64 HeavyCarryPushCutBp = 0;
    // The agility second and top tiers each add this share of the base attack speed (added to the other attack speed bonuses).
    UPROPERTY() int64 AgilityTier2AttackSpeedBp = 0;
    UPROPERTY() int64 AgilityTier3AttackSpeedBp = 0;
};

// APP_SPEC §2.1 hotspots (今日热点): the vote and the numbers of the hotspots that have any (DAILY.*).
USTRUCT()
struct FLDDemoDailyParameters
{
    GENERATED_BODY()

    // The vote: candidates offered and how long the ballot stays open from the start of the planning window.
    UPROPERTY() int32 VoteCandidates = 0;
    UPROPERTY() int64 VoteMs = 0;
    // 路面结冰: on ice day the ground's braking and acceleration on every body shrink to these shares (the owner predicts with
    // the same values).
    UPROPERTY() int64 IceBrakeScaleBp = 0;
    UPROPERTY() int64 IceAccelScaleBp = 0;
    // 台风: one wind direction per segment; a gust every interval, announced WarnMs before, blows bodies and ground.
    UPROPERTY() int64 TyphoonIntervalMs = 0;
    UPROPERTY() FLDDemoRational TyphoonPushCm;
    UPROPERTY() int64 TyphoonWarnMs = 0;
    // A gust also turns every projectile in flight this share of the way toward the wind.
    UPROPERTY() int64 TyphoonProjectileTurnBp = 0;
    // 碰碰车: the D dash cooldown cut, and how far a dash that runs into a contender knocks him.
    UPROPERTY() int64 BumperDashCooldownCutBp = 0;
    UPROPERTY() FLDDemoRational BumperPushCm;
    // 弹球机: every knockback bounces off walls (share kept, bounces) and passes on to the body it runs into (share kept).
    UPROPERTY() int64 PinballBounceRatioBp = 0;
    UPROPERTY() int32 PinballBounceCount = 0;
    UPROPERTY() int64 PinballTransferRatioBp = 0;
    // 串台: every interval the living contenders swap places in pairs, the pairs announced WarnMs before.
    UPROPERTY() int64 SwapIntervalMs = 0;
    UPROPERTY() int64 SwapWarnMs = 0;
    // 人传人: an element on a contender passes to another within the radius; one body takes a passed element once per cooldown.
    UPROPERTY() FLDDemoRational ContagionRadiusCm;
    UPROPERTY() int64 ContagionCooldownMs = 0;
    // 捉迷藏: a contender standing still this long is hidden from enemies; moving, attacking, casting or taking damage reveals
    // him for RevealMs.
    UPROPERTY() int64 HideStillMs = 0;
    UPROPERTY() int64 HideRevealMs = 0;
    // 悬赏: the score leader is on every minimap; killing him scores the kill this many times.
    UPROPERTY() int64 BountyKillScoreScaleBp = 0;
    // 烫手山芋: a bomb on one contender; a basic hit on another passes it (the passer immune for PassImmuneMs); after FuseMs it
    // takes Damage of the holder's max HP and a new one goes out RespawnMs later.
    UPROPERTY() int64 PotatoFuseMs = 0;
    UPROPERTY() int64 PotatoDamageBp = 0;
    UPROPERTY() int64 PotatoPassImmuneMs = 0;
    UPROPERTY() int64 PotatoRespawnMs = 0;
    // 连体婴: two field contenders whose feet come within TetherReachCm are tied for TetherMs at TetherLengthCm (one partner
    // each); once untied the same two are not tied again for TetherRetieMs.
    UPROPERTY() FLDDemoRational TetherReachCm;
    UPROPERTY() int64 TetherMs = 0;
    UPROPERTY() FLDDemoRational TetherLengthCm;
    UPROPERTY() int64 TetherRetieMs = 0;
    // 技能不要钱: Q/W/E cooldowns cut by this share; each release pays this share of max HP (refused when it would kill).
    UPROPERTY() int64 FreeSkillCooldownCutBp = 0;
    UPROPERTY() int64 FreeSkillHPCostBp = 0;
    // 天降横财: an airdrop every interval, its spot shown to everyone.
    UPROPERTY() int64 AirdropIntervalMs = 0;
    // 越杀越大: each contender kill adds this share of body size, area radius and max HP, up to MaxStacks; death clears it.
    UPROPERTY() int64 GrowPerKillBp = 0;
    UPROPERTY() int32 GrowMaxStacks = 0;
};

// Spec §11.2 (P6) camp affixes: a High, Elite or Ancient camp spawn carries one of six with probability ChanceBp.
USTRUCT()
struct FLDDemoAffixParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 ChanceBp = 0;
    UPROPERTY() int64 OvertimeAttackSpeedBp = 0;
    UPROPERTY() int64 TeambuildXPScaleBp = 0;
    UPROPERTY() int32 FridgePoints = 0;
    UPROPERTY() int64 BonusHPBp = 0;
    UPROPERTY() int32 BonusPoints = 0;
    UPROPERTY() int64 LayoffAttackBp = 0;
    UPROPERTY() int64 AuditTelegraphCutBp = 0;
    // The audit clears that pay per contender and match (the key keeps its former skill-point name), each AuditPoints points.
    UPROPERTY() int32 AuditSkillPointsMax = 0;
    UPROPERTY() int32 AuditPoints = 0;
};

// Element drops: a level-up that queues no card offer and a contender kill outside the final field. Each is a chance in
// basis points (ELEMENT.*DropChance) of one ElementCard offer. Camps and field events drop none.
USTRUCT()
struct FLDDemoElementDropParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 LevelChanceBp = 0;
    UPROPERTY() int64 KillChanceBp = 0;
};

// Spec §11.3 (P6) delivery lockers and the second-hand dealer.
USTRUCT()
struct FLDDemoExploreParameters
{
    GENERATED_BODY()

    UPROPERTY() int32 LockerCount = 0;
    UPROPERTY() FLDDemoRational LockerRadiusCm;
    UPROPERTY() int64 LockerChannelMs = 0;
    UPROPERTY() int32 LockerPoints = 0;
    UPROPERTY() int64 LockerEarliestMs = 0;
    UPROPERTY() int64 LockerLatestMs = 0;
    UPROPERTY() int64 LockerStayMs = 0;
    UPROPERTY() int64 PeddlerEarliestMs = 0;
    UPROPERTY() int64 PeddlerLatestMs = 0;
    UPROPERTY() FLDDemoRational PeddlerOffsetCm;
    UPROPERTY() int64 PeddlerHPP2 = 0;
    UPROPERTY() FLDDemoRational PeddlerMoveSpeedCmPerSec;
    UPROPERTY() int64 PeddlerStayMs = 0;
    UPROPERTY() int32 PeddlerPoints = 0;
    // Phase 2B 冷区肥柜: while the F2 arena is open one bulletproof locker stands on a locker_* point of the quadrant diagonal
    // to the segment's busiest one; opening it pays ColdLockerRewardXP and ColdLockerPoints.
    UPROPERTY() int64 ColdLockerRewardXP = 0;
    UPROPERTY() int32 ColdLockerPoints = 0;
    // Phase 2B 弹簧假人: a rest life's own non-fighting dummy stands on open ground [RestDummyMinCm, RestDummyMaxCm] from it;
    // a dummy that was not pushed out of the delivery-gate ring springs back RestDummyResetMs after the push.
    UPROPERTY() FLDDemoRational RestDummyMinCm;
    UPROPERTY() FLDDemoRational RestDummyMaxCm;
    UPROPERTY() int64 RestDummyResetMs = 0;
};

// Momentum (劲), the one skill resource of a contender (CONTENT_AND_BALANCE §3.3, LDMomentum). Camp members hold none.
USTRUCT()
struct FLDDemoMomentumParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 MaxP2 = 0;
    // The value at match start, every new life and every rest start; the idle drift returns to it.
    UPROPERTY() int64 StartP2 = 0;
    // Gain per second while in combat (LastCombatAt within IdleDelayMs), before the brains bonus.
    UPROPERTY() FLDDemoRational CombatPerSec;
    // A primary basic hit gains BasicPerRefP2 x its attack interval / BasicRefIntervalMs (floored to P2).
    UPROPERTY() int64 BasicPerRefP2 = 0;
    UPROPERTY() int64 BasicRefIntervalMs = 0;
    UPROPERTY() int64 SkillHitP2 = 0;
    UPROPERTY() int64 ReactionP2 = 0;
    // IdleDelayMs after the last combat event the bar drifts toward StartP2 at IdleReturnPerSec.
    UPROPERTY() int64 IdleDelayMs = 0;
    UPROPERTY() FLDDemoRational IdleReturnPerSec;
};

// The basic three-step combo (COMBO.*): StepRatiosBp[step - 1] scales a primary basic's own package; a successful
// AttackStart more than ResetMs after the previous one starts again at step 1.
USTRUCT()
struct FLDDemoComboParameters
{
    GENERATED_BODY()

    UPROPERTY() TArray<int64> StepRatiosBp;
    UPROPERTY() int64 ResetMs = 0;
};

// Issue #287 spec §3.10 and §8.1-§8.2 element and reaction terms beyond the #198 water/fire ones (COMBAT.*): shock (every
// ShockEveryNthHit-th direct hit on the holder strikes ShockRatio x R on it and on the applier's other enemies within
// ShockSplashRadiusCm), chill (attack and move slow), rot (heal and shield cut, damage every RotTickMs), the short shove of a
// typhoon (PushMs) and the reactions' ratios of R, stacks, durations and distances.
USTRUCT()
struct FLDDemoElementParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 ShockMs = 0;
    UPROPERTY() int64 ShockEveryNthHit = 0;
    UPROPERTY() int64 ShockRatioBp = 0;
    UPROPERTY() FLDDemoRational ShockSplashRadiusCm;
    UPROPERTY() int64 ChillMs = 0;
    UPROPERTY() int64 ChillAttackSlowBp = 0;
    UPROPERTY() int64 ChillMoveSlowBp = 0;
    UPROPERTY() int64 RotMs = 0;
    UPROPERTY() int64 RotHealCutBp = 0;
    // 馊掉 (Phase 2C): the cut a live rot takes off every new shield (COMBAT.RotShieldCut); heals keep RotHealCutBp.
    UPROPERTY() int64 RotShieldCutBp = 0;
    UPROPERTY() int64 RotPerSecP2 = 0;
    UPROPERTY() int64 RotAPRatioPerSecBp = 0;
    UPROPERTY() int64 ElementSkillRatioBp = 0;
    UPROPERTY() int64 BurnSkillRatioPerSecBp = 0;
    UPROPERTY() int64 RotSkillRatioPerSecBp = 0;
    UPROPERTY() int64 RotTickMs = 0;
    UPROPERTY() int64 PushMs = 0;
    UPROPERTY() int64 ConductRatioBp = 0;
    UPROPERTY() int64 OverloadRatioBp = 0;
    UPROPERTY() int64 MeltRatioBp = 0;
    UPROPERTY() int64 MethaneRatioBp = 0;
    UPROPERTY() int64 MethaneBurnStacks = 0;
    UPROPERTY() FLDDemoRational MethaneRadiusCm;
    UPROPERTY() int64 FreezeRootMs = 0;
    UPROPERTY() int64 FermentRotMs = 0;
    UPROPERTY() int64 FermentHealCutBp = 0;
    UPROPERTY() int64 ShatterSkillDamageBp = 0;
    UPROPERTY() int64 ShatterMs = 0;
    UPROPERTY() int64 CorrodeBreachStacks = 0;
    UPROPERTY() int64 CorrodeBreachMs = 0;
    UPROPERTY() int64 FrostbiteAttackSlowBp = 0;
    UPROPERTY() int64 FrostbiteMs = 0;
};

// Spec §8.3 ground states (GROUND.*): radius, life and tick of each kind, ice's inertia and displacement scales, the fire
// ground's layers, the field's damage ratio and the performance caps per owner and per map.
USTRUCT()
struct FLDDemoGroundParameters
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoRational PuddleRadiusCm;
    UPROPERTY() int64 PuddleMs = 0;
    UPROPERTY() int64 PuddleTickMs = 0;
    UPROPERTY() FLDDemoRational IceRadiusCm;
    UPROPERTY() int64 IceMs = 0;
    UPROPERTY() int64 IceAccelScaleBp = 0;
    UPROPERTY() int64 IceDisplacementScaleBp = 0;
    UPROPERTY() FLDDemoRational FireRadiusCm;
    UPROPERTY() int64 FireMs = 0;
    UPROPERTY() int64 FireTickMs = 0;
    UPROPERTY() int64 FireBurnStacks = 0;
    UPROPERTY() FLDDemoRational MiasmaRadiusCm;
    UPROPERTY() int64 MiasmaMs = 0;
    UPROPERTY() int64 MiasmaTickMs = 0;
    UPROPERTY() FLDDemoRational FieldRadiusCm;
    UPROPERTY() int64 FieldMs = 0;
    UPROPERTY() int64 FieldTickMs = 0;
    UPROPERTY() int64 FieldRatioBp = 0;
    UPROPERTY() int64 MaxPerOwner = 0;
    UPROPERTY() int64 MaxTotal = 0;
};

// P4-D street props (PROP.*, ALDBreakableProp settled by ALDCombatDirector, LDCombatEnvironment.cpp): a push stopped by a
// fragile prop (one hit to break) shatters it and flies on PushThroughKeepBp of its remaining distance. The three real-element
// props use only standard elements and ground states: a hydrant wets every body within HydrantWetRadiusCm and lays a standard
// water ground for HydrantPuddleMs; a vehicle or power box broken by a stray hit warns OverloadFuseMs, then bursts shock and
// OverloadBurnStacks fire layers (an overload) over OverloadRadiusCm (at once when a forced push breaks it); a soda cooler lays
// standard ice of CoolerIceRadiusCm for CoolerIceMs and pops one CoolerOrbMomentumP2 momentum orb (the recovery orb's pickup
// radius and life). Clearance gate: a prop within CaptureClearCm of the capture flagpole, within DeliveryClearCm of a
// final_delivery_* gate, or on a deck whose walkable clear width between two drops is below BridgeClearWidthCm is pure debris.
USTRUCT()
struct FLDDemoPropParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 PushThroughKeepBp = 0;
    UPROPERTY() FLDDemoRational HydrantWetRadiusCm;
    UPROPERTY() int64 HydrantPuddleMs = 0;
    UPROPERTY() int64 OverloadFuseMs = 0;
    UPROPERTY() FLDDemoRational OverloadRadiusCm;
    UPROPERTY() int64 OverloadBurnStacks = 0;
    UPROPERTY() FLDDemoRational CoolerIceRadiusCm;
    UPROPERTY() int64 CoolerIceMs = 0;
    UPROPERTY() int64 CoolerOrbMomentumP2 = 0;
    UPROPERTY() FLDDemoRational CaptureClearCm;
    UPROPERTY() FLDDemoRational DeliveryClearCm;
    UPROPERTY() FLDDemoRational BridgeClearWidthCm;
    // L_Demo's street layout (LDPropLayout): up to LayoutCount props planned once from the map's semantic anchors, field
    // navigation and native collision, each against a wall or edge with a walkable lane of LayoutLaneClearCm in front of it
    // and LayoutKeepClearCm from every anchor.
    UPROPERTY() int64 LayoutCount = 0;
    UPROPERTY() FLDDemoRational LayoutKeepClearCm;
    UPROPERTY() FLDDemoRational LayoutLaneClearCm;
};

// SKILL.*
USTRUCT()
struct FLDDemoSkillRankParameters
{
    GENERATED_BODY()

    // The technical floor of a Q/W/E cooldown after haste (not a gameplay cap).
    UPROPERTY() int64 CooldownFloorMs = 0;
};

USTRUCT()
struct FLDDemoVisionRangeParameters
{
    GENERATED_BODY()
    UPROPERTY() FLDDemoRational NeutralHeightCm;
    UPROPERTY() FLDDemoRational FullHeightCm;
    UPROPERTY() int64 UphillRadiusBp = 0;
    UPROPERTY() int64 DownhillRadiusBp = 0;
    bool IsValid() const
    {
        if (NeutralHeightCm.Denominator<=0 || FullHeightCm.Denominator<=0) { return false; }
        const double Neutral=double(NeutralHeightCm.Numerator)/NeutralHeightCm.Denominator;
        const double Full=double(FullHeightCm.Numerator)/FullHeightCm.Denominator;
        return FMath::IsFinite(Neutral) && FMath::IsFinite(Full) && Neutral>=0 && Full>Neutral
            && UphillRadiusBp>0 && UphillRadiusBp<=10000 && DownhillRadiusBp>=10000 && DownhillRadiusBp<=MAX_int32;
    }
};

// Auto-empower (自动强化, EMPOWER.*): an isolated experiment, off unless Enabled (or the authority's -LDEmpower switch). While
// on, learned Q/W/E cost no momentum and the combat gain is CombatPerSec; an own action of the owner's host started on a bar
// holding ThresholdP2 is empowered and pays CostP2 at its release. The rest are the five processors' and the element layer's
// terms (docs/systems/COMBAT_AND_GROWTH.md "自动强化实验").
USTRUCT()
struct FLDDemoEmpowerParameters
{
    GENERATED_BODY()

    UPROPERTY() bool bEnabled = false;
    UPROPERTY() int64 ThresholdP2 = 0;
    UPROPERTY() int64 CostP2 = 0;
    UPROPERTY() FLDDemoRational CombatPerSec;
    // MOMENTUM.SkillHit reaches at most this many bodies of one release.
    UPROPERTY() int32 SkillHitTargets = 0;
    // MOMENTUM.Reaction of a reaction a periodic, zone or ground hit set off (a player's own hit keeps MOMENTUM.Reaction).
    UPROPERTY() int64 DerivedReactionP2 = 0;
    // Momentum per percent of max HP lost to a hostile hit (0 = off; an A/B switch).
    UPROPERTY() int64 DamagedPerPercentP2 = 0;
    // Strike: the readable windup an empowered strike adds.
    UPROPERTY() int64 StrikeWindupMs = 0;
    // Fist: the empowered punch strikes a cone ahead (others at FistConeRatioBp of its own package) and pushes it away.
    UPROPERTY() FLDDemoRational FistConeLengthCm;
    UPROPERTY() FLDDemoRational FistConeAngleDegrees;
    UPROPERTY() int64 FistConeRatioBp = 0;
    UPROPERTY() FLDDemoRational FistPushCm;
    // Move: an empowered dash passes through at most DashContactCap bodies and quakes where it ends.
    UPROPERTY() int32 DashContactCap = 0;
    UPROPERTY() FLDDemoRational QuakeRadiusCm;
    UPROPERTY() int64 QuakeSlowBp = 0;
    UPROPERTY() int64 QuakeSlowMs = 0;
    // Strike, guard and ward shapes (areas, lengths, angles, windows, lives) scale by ShapeScaleBp; chain bounces and
    // empowered-basic charges gain ExtraCount.
    UPROPERTY() int64 ShapeScaleBp = 0;
    UPROPERTY() int32 ExtraCount = 0;
    // Guard: an empowered shield bursts GuardBurstRatioBp of its grant over GuardBurstRadiusCm when it breaks or lapses.
    UPROPERTY() int64 GuardBurstRatioBp = 0;
    UPROPERTY() FLDDemoRational GuardBurstRadiusCm;
    // Ward: an empowered trap's fuse.
    UPROPERTY() int64 WardFuseMs = 0;
    // Form changes (AUTO_EMPOWER_SPEC §2.3): a strike's native element leaves its ground state for GroundLifeMs; a push
    // strike stuns on a wall; a cone opens ConeAngleScaleBp
    // wider.
    UPROPERTY() int64 GroundLifeMs = 0;
    UPROPERTY() int64 WallStunMs = 0;
    UPROPERTY() int64 ConeAngleScaleBp = 0;
    // The element layer (fire burn layers, water slow, shock discharge share of R, rot duration scale, chill root).
    UPROPERTY() int64 FireBurnStacks = 0;
    UPROPERTY() int64 WaterSlowBp = 0;
    UPROPERTY() int64 WaterSlowMs = 0;
    UPROPERTY() int64 ShockReactionBp = 0;
    UPROPERTY() int64 RotDurationBp = 0;
    UPROPERTY() int64 ChillRootMs = 0;
};

// SKILL.NonAttack* (战术专精, a Q/W/E slot's toggle that replaces its table: LDSkillCraft::ApplyNonAttack/AddNonAttack). CostBp
// and CooldownBp are the shares of the composed momentum cost and cooldown it keeps; GainBp is the delta it adds to the shield
// and heal, the area, the push and pull distance and the creations' health of its release.
USTRUCT()
struct FLDDemoNonAttackParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 CostBp = 0;
    UPROPERTY() int64 CooldownBp = 0;
    UPROPERTY() int64 GainBp = 0;
};

// The Q/W/E slot skeletons (SKILL.<Q|W|E>MinReuseSec, SKILL.Ace*, SKILL.BlankScale*PerPoint): each slot's shortest interval
// between two releases (every cooldown cut and refund stops there); the E slot's native empowerment on every release (its
// shapes x AceShapeScaleBp, and its push into a wall stuns AceWallStunMs); and the AP-equivalent each invested point of a stat
// gives the blank's own direct damage (LDCombatSourceRules::BlankScaleTermP2).
USTRUCT()
struct FLDDemoSlotParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 QMinReuseMs = 0;
    UPROPERTY() int64 WMinReuseMs = 0;
    UPROPERTY() int64 EMinReuseMs = 0;
    UPROPERTY() int64 AceShapeScaleBp = 0;
    UPROPERTY() int64 AceWallStunMs = 0;
    UPROPERTY() int64 PhysiquePerPointP2 = 0;
    UPROPERTY() int64 ThickSkinPerPointP2 = 0;
    UPROPERTY() int64 StrengthPerPointP2 = 0;
    UPROPERTY() int64 BrainsPerPointP2 = 0;
    UPROPERTY() int64 AgilityPerPointP2 = 0;
    // build_wall 筑墙 (SKILL.WallLengthCap): a wall's whole length grows with the skill's area to at most this share of its
    // composed whole length (LDCombatSourceRules::WallLengthCap), so stacked area never seals a whole street.
    UPROPERTY() int64 WallLengthCapBp = 0;

    // Slot 0..2 (Q, W, E); 0 for any other.
    int64 MinReuseMs(int32 Slot) const
    {
        return Slot == 0 ? QMinReuseMs : Slot == 1 ? WMinReuseMs : Slot == 2 ? EMinReuseMs : 0;
    }
    static constexpr int32 AceSlot = 2;
};

// 势大力沉 and the flight look (LDSkillCraft::Kinetic, LDSkillCraft::FlightTierOf): every whole KineticStepBp a learned
// directional flight's speed stands above its slot's blank speed adds
// KineticDamagePerStepBp to its hits' flight damage factor (the key it shares with projectile_flight_amp, the sum at most
// FlightDamageCapBp) and KineticPushPerStepBp to its first contact's push (at most KineticPushCapBp). The look reads the
// whole flight speed over the blank: heavy below HeavyBelowBp, fast from FastFromBp, supersonic from SupersonicFromBp.
USTRUCT()
struct FLDDemoFlightParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 KineticStepBp = 0;
    UPROPERTY() int64 KineticDamagePerStepBp = 0;
    UPROPERTY() int64 KineticPushPerStepBp = 0;
    UPROPERTY() int64 FlightDamageCapBp = 0;
    UPROPERTY() int64 KineticPushCapBp = 0;
    UPROPERTY() int64 HeavyBelowBp = 0;
    UPROPERTY() int64 FastFromBp = 0;
    UPROPERTY() int64 SupersonicFromBp = 0;
};

// Phase 2C combat grammar (COMBAT.Commit*, COMBAT.Pin*, COMBAT.PassivePushKeepFloor, PRESENTATION.ThreatFar*/FrameLift):
// a heavy move (LDCastLook::HeavyMoveOf: a 王牌·E release, a hard control or grab, or a push or pull of at least
// CommitDisplaceCm, decoupled from the threat look's PRESENTATION.ThreatDisplaceCm; what a completed recipe adds never counts)
// winds up at least its carrier's
// commitment window (a flight or line CommitProjectileMs, a ground or self area CommitGroundMs, a locked target CommitLockMs);
// a push stopped by a wall with at least PinMinRemainingCm of its distance left pins its body PinMs longer (not a Stun) and
// hurts it PinImpactP2 + PinImpactADRatioBp x the pusher's AD; passive push resistance keeps 1 / (1 + sum) of a push, never
// below PushKeepFloorBp. Presentation: another body's danger frame dims to ThreatFarDimBp (its charge muted) beyond
// ThreatFarCm of the local body, and the frame stands ThreatFrameLiftCm above the ground ink.
USTRUCT()
struct FLDDemoGrammarParameters
{
    GENERATED_BODY()

    UPROPERTY() int64 CommitProjectileMs = 0;
    UPROPERTY() int64 CommitGroundMs = 0;
    UPROPERTY() int64 CommitLockMs = 0;
    UPROPERTY() FLDDemoRational CommitDisplaceCm;
    UPROPERTY() FLDDemoRational PinMinRemainingCm;
    UPROPERTY() int64 PinMs = 0;
    UPROPERTY() int64 PinImpactP2 = 0;
    UPROPERTY() int64 PinImpactADRatioBp = 0;
    UPROPERTY() int64 PushKeepFloorBp = 0;
    UPROPERTY() FLDDemoRational ThreatFarCm;
    UPROPERTY() int64 ThreatFarDimBp = 0;
    UPROPERTY() FLDDemoRational ThreatFrameLiftCm;
    // Phase 2E pre-input tails (COMBAT.PreInputCooldownTailSec / PreInputControlTailSec): a Q/W/E/D press whose cooldown has at
    // most PreInputCooldownTailMs left, or whose caster's hard control has at most PreInputControlTailMs left, joins the pre-input
    // queue and fires the moment it can (LDCombatPreInput::TailWaitMs).
    UPROPERTY() int64 PreInputCooldownTailMs = 0;
    UPROPERTY() int64 PreInputControlTailMs = 0;
    // Mechanics phase 2 (PO-approved 2026-12-20): every push a wall stops rebounds WallReboundBp of what it had left, and a pushed
    // body that runs into another carries it BodyCarryBp of it (no damage); cards scale both on top. A wall rises for WallRiseMs
    // before it stands (a warning, then it shoulders its footprint clear). A skill keeps CreationLiveCap live walls or traps per
    // copy. A spring trap launches whom it catches TrapLaunchCm over TrapLaunchMs along its set direction. A dash run into an
    // enemy wall strikes it once for DashWallStrikeADRatioBp of the dasher's AD.
    UPROPERTY() int64 WallReboundBp = 0;
    UPROPERTY() int64 BodyCarryBp = 0;
    UPROPERTY() int64 WallRiseMs = 0;
    UPROPERTY() int32 CreationLiveCap = 0;
    UPROPERTY() FLDDemoRational TrapLaunchCm;
    UPROPERTY() int64 TrapLaunchMs = 0;
    UPROPERTY() int64 DashWallStrikeADRatioBp = 0;
    // A rising wall shoulders the bodies on its footprint clear over WallShoulderMs. A knock eases to KnockEndSpeedBp of its
    // mean speed at its end. A board met within BoardEdgeOnBp of edge-on (|cos| of heading to face normal) sends a flight
    // straight back.
    UPROPERTY() int64 WallShoulderMs = 0;
    UPROPERTY() int64 KnockEndSpeedBp = 0;
    UPROPERTY() int64 BoardEdgeOnBp = 0;
};

USTRUCT()
struct FLDDemoContentParameters
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoP2Bounds MaxHP;
    // A contender's final max HP is multiplied by 1 + this x (level - 1) (STAT.MaxHP.LevelAmpPerLevel); camp members and the
    // Boss keep their own HP.
    UPROPERTY() int64 MaxHPLevelAmpBp = 0;
    UPROPERTY() FLDDemoP2Bounds AD;
    UPROPERTY() FLDDemoP2Bounds AP;
    UPROPERTY() FLDDemoP2Bounds Resist;
    UPROPERTY() FLDDemoRateBounds HPRegen;
    UPROPERTY() FLDDemoRationalBounds AttackSpeed;
    UPROPERTY() int64 AttackSpeedPerLevelBp = 0;
    UPROPERTY() int64 CritChanceBaseBp = 0;
    UPROPERTY() int64 CritMultiplierBp = 0;
    UPROPERTY() int64 CooldownHasteBaseP2 = 0;
    // Linear per-level steps, with a separate rate for the delivery's own direct damage.
    UPROPERTY() int64 SkillGrowthPerLevelBp = 0;
    UPROPERTY() int64 BlankDamageGrowthPerLevelBp = 0;
    UPROPERTY() FLDDemoNonAttackParameters NonAttack;
    UPROPERTY() FLDDemoSlotParameters Slots;
    UPROPERTY() FLDDemoFlightParameters Flight;
    UPROPERTY() FLDDemoGrammarParameters Grammar;
    UPROPERTY() FLDDemoSkillRankParameters SkillRanks;
    UPROPERTY() FLDDemoMomentumParameters Momentum;
    UPROPERTY() FLDDemoComboParameters Combo;
    UPROPERTY() int64 CooldownHasteMaxP2 = 0;
    UPROPERTY() FLDDemoRationalBounds MoveSpeedCmPerSec;
    UPROPERTY() FLDDemoRational CollisionRadiusCm;
    UPROPERTY() FLDDemoRationalBounds AttackRangeCm;
    UPROPERTY() int64 BasicAttackWindupMs = 0;
    UPROPERTY() FLDDemoRational VisionRadiusCm;
    UPROPERTY() FLDDemoVisionRangeParameters VisionRange;
    UPROPERTY() FLDDemoRational CaptureRadiusCm;
    UPROPERTY() int64 CaptureSprayMs = 0;
    // VISION.SightGraceSec: a unit an obstacle just hid stays observed this long (not across range, isolation or a teleport).
    UPROPERTY() int64 VisionSightGraceMs = 0;
    UPROPERTY() int64 ShowdownUnlockDelayMs = 0;
    UPROPERTY() int64 ShowdownDurationMs = 0;
    // The turf progress floors (App Spec §2.2): a spray past a floor never falls back below it within the wave.
    UPROPERTY() TArray<int64> ShowdownSprayRatchetMs;
    // Turf Rush (App Spec §2.2): the wait between the emblem leaving and the turf reopening, the winning number of
    // deliveries, the delivery channel, the emblem's life from its mint, the final field's respawn wait, the delivery
    // gate and pickup radii, the attribute points a completed spray pays and for how many of a contender's sprays, and
    // the sprayer's shield (share of max HP) and its duration.
    UPROPERTY() int64 TurfCooldownMs = 0;
    UPROPERTY() int64 TurfWinScore = 0;
    UPROPERTY() int64 TurfDeliverMs = 0;
    UPROPERTY() int64 TurfEmblemLifeMs = 0;
    UPROPERTY() int64 TurfRespawnMs = 0;
    UPROPERTY() FLDDemoRational TurfDeliveryRadiusCm;
    UPROPERTY() FLDDemoRational TurfPickupRadiusCm;
    UPROPERTY() int64 TurfSprayPoints = 0;
    UPROPERTY() int64 TurfSprayPointCap = 0;
    UPROPERTY() int64 TurfMintShieldMaxHPBp = 0;
    UPROPERTY() int64 TurfMintShieldMs = 0;
    // MATCH.FieldSegmentSec: the length of each of the three timed field segments, in order; the field progress T only
    // advances in the field. Read the segment bounds through LDPacing::FieldSegmentStartMs/EndMs.
    UPROPERTY() TArray<int64> FieldSegmentsMs;
    // #198 rest phases: the R0 and R1-R3 build windows, then the return-to-field countdown.
    UPROPERTY() int64 RestOpeningBuildMs = 0;
    UPROPERTY() int64 RestBuildMs = 0;
    UPROPERTY() int64 RestReturnMs = 0;
    // #198 approved outer parameters §1: a field return whose bodies cannot all stand waits at most this long after its
    // boundary (then it is an explicit fault).
    UPROPERTY() int64 RestEntryReadyTimeoutMs = 0;
    // App Spec §7: the winner moment every client sees before the results page. The page itself stays until every present
    // human votes 再来一局, the Host returns the room or the players leave.
    UPROPERTY() int64 WinnerMomentMs = 0;
    // P4-B: an unexpected disconnect's settle window before the parked protection (LIFE.DisconnectSettleSec); the results
    // page's auto return-to-room countdown once half the online humans voted (MATCH.RematchCountdownSec) and the one
    // 等我十秒 extension a player who has not voted may press (MATCH.RematchExtendSec).
    UPROPERTY() int64 DisconnectSettleMs = 0;
    UPROPERTY() int64 RematchCountdownMs = 0;
    UPROPERTY() int64 RematchExtendMs = 0;
    // SHOWDOWN.KillHealMaxHPRatio: a contender kill in the final field heals the killer this share of its maximum HP.
    UPROPERTY() int64 ShowdownKillHealMaxHPBp = 0;
    // SHOWDOWN.KillMomentum: and gives this much momentum.
    UPROPERTY() int64 ShowdownKillMomentumP2 = 0;
    // SHOWDOWN.KillPoints: and pays the killer this many attribute points through the reward ledger.
    UPROPERTY() int64 ShowdownKillPoints = 0;
    // SHOWDOWN.OvertimeDailyRemainingSec: with this long left in the final field a second final hotspot joins the first.
    UPROPERTY() int64 ShowdownOvertimeDailyRemainingMs = 0;
    // SHOWDOWN.EmblemPickupFloorSec: a contender picking a dropped emblem up with less life left than this tops it up to this
    // much, once per contender per emblem (FLDTurfRush).
    UPROPERTY() int64 ShowdownEmblemPickupFloorMs = 0;
    // SHOWDOWN.RespawnGate*: while an emblem lies within ThreatCm of a delivery gate (or is being delivered), final-field
    // respawn candidates nearer than GuardCm to that gate are skipped, keeping at least KeepCount candidates.
    UPROPERTY() FLDDemoRational ShowdownRespawnGateThreatCm;
    UPROPERTY() FLDDemoRational ShowdownRespawnGateGuardCm;
    UPROPERTY() int64 ShowdownRespawnGateKeepCount = 0;
    // TURF.DeliverKillAdvanceSec: a carrier delivering who kills a contender inside the gate, or knocks one out of it,
    // advances the delivery channel this much.
    UPROPERTY() int64 TurfDeliverKillAdvanceMs = 0;
    // COMBAT.DashCancelRecastSec: a skill or basic attack windup cancelled by the innate dash costs nothing and waits this
    // short recast instead of its cooldown.
    UPROPERTY() int64 DashCancelRecastMs = 0;
    // PRESENTATION.Threat*: a cast's threat tier (LDCastLook::Compose) is heavy at a damage share of the caster level's base
    // max HP of ThreatHeavyDamageBp, or ThreatAreaDamageBp over ground covering a circle of ThreatWideAreaRadiusCm, and when it
    // pushes or pulls at least ThreatDisplaceCm.
    UPROPERTY() int64 ThreatHeavyDamageBp = 0;
    UPROPERTY() int64 ThreatAreaDamageBp = 0;
    UPROPERTY() FLDDemoRational ThreatWideAreaRadiusCm;
    UPROPERTY() FLDDemoRational ThreatDisplaceCm;
    // Spec §10.4 (P6): a field respawn waits RespawnBaseMs + RespawnPerLevelMs x level; the dead contender chooses among
    // SpawnChoiceCount distinct spawn anchors within SpawnChoiceMs (else the first).
    UPROPERTY() int64 RespawnBaseMs = 0;
    UPROPERTY() int64 RespawnPerLevelMs = 0;
    UPROPERTY() int32 SpawnChoiceCount = 0;
    UPROPERTY() int64 SpawnChoiceMs = 0;
    UPROPERTY() int64 ProtectionMs = 0;
    // D21: every contender's recovery, a per-second share of its current maximum HP once this long without combat.
    UPROPERTY() int64 OutOfCombatRegenDelayMs = 0;
    UPROPERTY() int64 OutOfCombatMaxHPRegenBp = 0;
    // D21 (#79): fast recovery for a contender whose foot stands inside a public dorm disk once this long without combat.
    UPROPERTY() FLDDemoRational DormRadiusCm;
    UPROPERTY() int64 DormRegenDelayMs = 0;
    UPROPERTY() int64 DormMaxHPRegenBp = 0;
    UPROPERTY() FLDDemoRational CampResetArrivalRadiusCm;
    // #28: a Returning member with this many consecutive refused path plans, or this long without path progress
    // while free to move, resets where it stands instead of retrying forever.
    UPROPERTY() int64 CampReturnDeadEndPlans = 0;
    UPROPERTY() int64 CampReturnDeadEndMs = 0;
    // #97 camp growth (Development/LDCampGrowth.h): a camp life spawned t after T=0 takes stage
    // Camp growth is fixed for the field segment; each stage adds these shares of the base values.
    UPROPERTY() int64 CampGrowthStagesPerSegment = 0;
    UPROPERTY() int64 CampGrowthMaxStage = 0;
    UPROPERTY() int64 CampGrowthHPPerStageBp = 0;
    UPROPERTY() int64 CampGrowthAttackPerStageBp = 0;
    UPROPERTY() int64 CampGrowthResistPerStageP2 = 0;
    UPROPERTY() int64 CampGrowthRewardXPPerStageBp = 0;
    // Camp rebalance v3 (PO 2026-12-11): the share of its thorns (flat copies and the iron_hedgehog resistance part) a camp
    // member reflects (bp); contenders reflect in full.
    UPROPERTY() int64 CampThornsShareBp = 0;
    // The owner's camp threat read (LDCampThreat): HP lost at or above these shares of the max reads risky / cannot.
    UPROPERTY() int64 CampThreatRiskyHPLossBp = 0;
    UPROPERTY() int64 CampThreatCannotHPLossBp = 0;
    // Walking bodies pass each other; two that overlap are pushed apart at up to this share of the base move speed (full
    // overlap), linear in the overlap depth (UNIT.BodySeparationSpeedRatio).
    UPROPERTY() int64 BodySeparationSpeedBp = 0;
    // Camp cards (Development/LDCampGrowth.h): each Mid / High / Upper / Elite / Ancient spawn carries this many distinct camp
    // cards, at level CardBaseLevel + CardLevelsPerStage * its growth stage (capped at the top level).
    UPROPERTY() int64 CampMidCards = 0;
    UPROPERTY() int64 CampUpperCards = 0;
    UPROPERTY() int64 CampHighCards = 0;
    UPROPERTY() int64 CampEliteCards = 0;
    UPROPERTY() int64 CampAncientCards = 0;
    UPROPERTY() int64 CampCardBaseLevel = 0;
    UPROPERTY() int64 CampCardLevelsPerStage = 0;
    // App Spec §5 (Development/LDCampGrowth.h): the timed field segment (1-based) in which Upper / Elite / Ancient camps
    // first stand; before it their anchors stand in as a lower tier (LDCampGrowth::StandInTier).
    UPROPERTY() int64 CampUpperOpenSegment = 0;
    UPROPERTY() int64 CampEliteOpenSegment = 0;
    UPROPERTY() int64 CampAncientOpenSegment = 0;
    // Recovery packs share the same maximum-HP ratio, flat heal and pickup radius.
    UPROPERTY() int64 CampClearHealMaxBp = 0;
    UPROPERTY() int64 CampClearHealFlatP2 = 0;
    UPROPERTY() FLDDemoRational CampClearOrbRadiusCm;
    UPROPERTY() int64 FieldSpawnPoolMin = 0;
    UPROPERTY() int64 RuneMapCount = 0;
    UPROPERTY() int64 RuneGroundMs = 0;
    UPROPERTY() int64 RuneLowDropBp = 0;
    UPROPERTY() int64 RuneMidDropBp = 0;
    UPROPERTY() int64 RuneHighDropBp = 0;
    UPROPERTY() int64 RuneUpperDropBp = 0;
    UPROPERTY() int64 RuneEliteDropBp = 0;
    UPROPERTY() int64 RuneAncientDropBp = 0;
    UPROPERTY() int64 RuneSpeedWeightBp = 0;
    UPROPERTY() int64 RuneArcaneWeightBp = 0;
    UPROPERTY() int64 RuneStealthWeightBp = 0;
    UPROPERTY() int64 RuneShieldWeightBp = 0;
    UPROPERTY() int64 RuneDamageWeightBp = 0;
    UPROPERTY() int64 RuneSpeedMs = 0;
    UPROPERTY() int64 RuneArcaneMs = 0;
    UPROPERTY() int64 RuneStealthMs = 0;
    UPROPERTY() int64 RuneShieldMs = 0;
    UPROPERTY() int64 RuneDamageMs = 0;
    UPROPERTY() int64 RuneSpeedBonusBp = 0;
    UPROPERTY() int64 RuneArcaneCutBp = 0;
    UPROPERTY() int64 RuneShieldMaxHPBp = 0;
    UPROPERTY() int64 RuneDamageBaseADBp = 0;
    UPROPERTY() int64 RuneDamageSpellAmpBp = 0;
    UPROPERTY() int64 FieldMapRecoveryCount = 0;
    UPROPERTY() FLDDemoRational FieldSpawnSeparationCm;
    UPROPERTY() FLDDemoRational FieldSpawnCaptureDistanceCm;
    UPROPERTY() FLDDemoRational FieldSpawnPatrolMarginCm;
    UPROPERTY() FLDDemoRational FieldMapRecoverySeparationCm;
    UPROPERTY() FLDDemoRational FieldMapRecoverySightCm;
    UPROPERTY() FLDDemoRational AirdropFieldClearanceCm;
    UPROPERTY() FLDDemoRational AirdropFieldSeparationCm;
    // CAMP.ClearMomentum: and gains this much momentum.
    UPROPERTY() int64 CampClearMomentumP2 = 0;
    // CAMP.ClearOrbSec: how long a camp clear recovery orb lies on the ground before it fades (field progress T).
    UPROPERTY() int64 CampClearOrbMs = 0;
    // D26 (#79) / #198 outer §5 airdrop: the drops land at the explicit field progress instants AirdropLandMs (strictly
    // increasing), each public AnnounceLead earlier, and leave unclaimed AirdropExpireMs after landing.
    UPROPERTY() TArray<int64> AirdropLandMs;
    UPROPERTY() int64 AirdropExpireMs = 0;
    UPROPERTY() int64 AirdropAnnounceLeadMs = 0;
    UPROPERTY() FLDDemoRational AirdropPickupRadiusCm;
    UPROPERTY() int64 AirdropRewardXP = 0;
    // Phase 2D: the airdrop XP in the second and third timed field segments (AIRDROP.RewardXP is the first's).
    UPROPERTY() int64 AirdropRewardXPF2 = 0;
    UPROPERTY() int64 AirdropRewardXPF3 = 0;
    // The airdrop XP of timed field segment Segment (0-based; the last for any later one).
    int64 AirdropRewardXPFor(int32 Segment) const
    { return Segment <= 0 ? AirdropRewardXP : Segment == 1 ? AirdropRewardXPF2 : AirdropRewardXPF3; }
    // The attribute points a claimed airdrop adds to its XP (AIRDROP.RewardPoints).
    UPROPERTY() int64 AirdropRewardPoints = 0;
    UPROPERTY() int64 AirdropHealMaxHPBp = 0;
    // The momentum a claimed airdrop adds (AIRDROP.Momentum).
    UPROPERTY() int64 AirdropMomentumP2 = 0;
    UPROPERTY() int64 AirdropMoveSpeedBp = 0;
    UPROPERTY() int64 AirdropMoveSpeedMs = 0;
    // #198 outer §5 camp markers: in each timed field segment a High and an Elite camp are marked CampMarkRevealMs of
    // field progress after the segment starts (World/LDFieldMarkers.h).
    UPROPERTY() int64 CampMarkRevealMs = 0;
    // The attribute points the first clear of a marked High / Elite camp pays (CAMPMARK.HighPoints / ElitePoints).
    UPROPERTY() int64 CampMarkHighPoints = 0;
    UPROPERTY() int64 CampMarkElitePoints = 0;
    // D3 personal commissions (World/LDFieldCommissions.h): from timed field segment CommissionFirstSegment on, each present
    // contender is privately commissioned one Elite and two High camps at the marker reveal; the first of them it clears
    // completes the commission (Phase 2D). The Elite camp pays CommissionBaseXP grown like a camp reward for the segment's
    // stage and CommissionElitePoints; a High camp CommissionMidRewardBp of that XP and CommissionMidPoints.
    UPROPERTY() int64 CommissionFirstSegment = 0;
    UPROPERTY() int64 CommissionBaseXP = 0;
    UPROPERTY() int64 CommissionMidRewardBp = 0;
    UPROPERTY() int32 CommissionElitePoints = 0;
    UPROPERTY() int32 CommissionMidPoints = 0;
    // D27 (#79) 上热搜: the leader is named every LeaderRefreshMs; see World/LDLeaderNotice.h.
    UPROPERTY() int64 LeaderMinLevel = 0;
    UPROPERTY() int64 LeaderRefreshMs = 0;
    // LEADER.SurvivalPointSec: every this long a trending contender stays trending alive adds one point to its bounty pool
    // (Phase 2D; the pool is paid to its killer, REWARD.BountyPoints..BountyMaxPoints).
    UPROPERTY() int64 LeaderSurvivalPointMs = 0;
    UPROPERTY() FLDDemoRational LeaderCircleRadiusCm;
    UPROPERTY() FLDDemoRational LeaderCircleMaxOffsetCm;
    // #147 build v7 keywords (one shared record per target): breach takes BreachPerStack off resistance
    // per stack, up to BreachMaxStacks, for BreachMs refreshed whole by every new stack; burn deals BurnPerSec plus
    // BurnAPRatio x the applier's AP per second per layer (snapshotted per layer), every BurnTickMs from the layer's own
    // application for BurnMs, up to BurnMaxStacks layers (#198). Lifesteal has no cap.
    UPROPERTY() int64 BreachPerStackP2 = 0;
    // Each breach stack takes max(BreachPerStack, this share of the target's resistance) (COMBAT.BreachResistRatio).
    UPROPERTY() int64 BreachResistRatioBp = 0;
    UPROPERTY() int64 BreachMaxStacks = 0;
    UPROPERTY() int64 BreachMs = 0;
    UPROPERTY() int64 BurnPerSecP2 = 0;
    UPROPERTY() int64 BurnAPRatioBp = 0;
    UPROPERTY() int64 BurnTickMs = 0;
    UPROPERTY() int64 BurnMs = 0;
    UPROPERTY() int64 BurnMaxStacks = 0;
    // Elements (CONTENT_AND_BALANCE §4.4, LDCombatElements): one element per target. Burn layers each last BurnMs from their
    // own application and tick every BurnTickMs. Wet lasts WetMs and slows by WetSlowBp. R = ReactionBase + ReactionPerLevel x
    // (L - 1) + ReactionAPRatio x AP of the reaction's trigger. Fog (fire + water): a FogRadiusCm zone for FogMs giving wet
    // every FogIntervalMs to element-free enemies; conduct (water + shock): the primary slowed by ConductSlowBp for
    // ConductSlowMs, the other wet enemies within ConductRadiusCm take R; overload (fire + shock): OverloadBreachStacks of
    // breach, the others within OverloadRadiusCm take R. The other element and reaction terms are Elements, ground states
    // Ground.
    UPROPERTY() int64 WetMs = 0;
    UPROPERTY() int64 WetSlowBp = 0;
    UPROPERTY() int64 ReactionBaseP2 = 0;
    UPROPERTY() int64 ReactionPerLevelP2 = 0;
    UPROPERTY() int64 ReactionAPRatioBp = 0;
    // After a reaction on a body no other reaction happens on it for this long; a different element is not applied meanwhile.
    UPROPERTY() int64 ReactionLockMs = 0;
    UPROPERTY() FLDDemoRational FogRadiusCm;
    UPROPERTY() int64 FogMs = 0;
    UPROPERTY() int64 FogIntervalMs = 0;
    UPROPERTY() FLDDemoRational ConductRadiusCm;
    UPROPERTY() int64 ConductSlowBp = 0;
    UPROPERTY() int64 ConductSlowMs = 0;
    UPROPERTY() FLDDemoRational OverloadRadiusCm;
    UPROPERTY() int64 OverloadBreachStacks = 0;
    // A basic attack on its owner's own bag kicks it this far away from the kicker (LDCombatBagDirector KickOwnBag).
    UPROPERTY() FLDDemoRational BagKickCm;
    UPROPERTY() int64 XPBaseToNext = 0;
    UPROPERTY() int64 XPIncreasePerLevel = 0;
    UPROPERTY() int64 XPSteepFromLevel = 5;
    UPROPERTY() int64 XPSteepExtraPerLevel = 0;
    // Flat extra XP per level-up into TailFromLevel and above (the late-curve tail).
    UPROPERTY() int64 XPTailFromLevel = 16;
    UPROPERTY() int64 XPTailExtraPerLevel = 0;
    UPROPERTY() int64 PlayerXPBase = 0;
    // REWARD.BountyXP: extra XP for the killer of a contender shown trending (上热搜) at its death.
    UPROPERTY() int64 BountyXP = 0;
    // REWARD.BountyCardOffer: the size of the card offer the bounty killer picks one from.
    UPROPERTY() int64 BountyCardOffer = 0;
    // REWARD.BountyPoints / BountyMaxPoints: the bounty killer takes the victim's bounty pool clamped to this range.
    UPROPERTY() int64 BountyPoints = 0;
    UPROPERTY() int64 BountyMaxPoints = 0;
    // REWARD.BountyAssist*: every contender whose assist contribution fell within BountyAssistWindowMs before a bounty death
    // gets BountyAssistPoints more and a full momentum bar.
    UPROPERTY() int64 BountyAssistWindowMs = 0;
    UPROPERTY() int64 BountyAssistPoints = 0;
    // Review1-C: each bounty assister also takes BountyAssistXPPerPoint XP per point of the victim's bounty pool.
    UPROPERTY() int64 BountyAssistXPPerPoint = 0;
    // Review1-C 温和逆风追赶: a contender CatchupXPMinLevelGap or more levels below the median level of the contenders in the
    // match takes CatchupXPRatioPerLevelBp more XP per level of that gap from CatchupXPMinLevelGap on (capped at
    // CatchupXPRatioMaxBp) on his own camp kills and map events; XP only, never points or cards.
    UPROPERTY() int64 CatchupXPMinLevelGap = 0;
    UPROPERTY() int64 CatchupXPRatioPerLevelBp = 0;
    UPROPERTY() int64 CatchupXPRatioMaxBp = 0;
    // REWARD.AssistPoints: stat points for each assister on a contender kill.
    UPROPERTY() int64 AssistPoints = 0;
    // REWARD.KillPointsPerSegment: per field segment, this many first contender kills pay one stat point each.
    UPROPERTY() int64 KillPointsPerSegment = 0;
    // REWARD.BossStatPoints: the attribute points the Boss's last hit pays (Phase 2D: unspent points, no longer per stat).
    UPROPERTY() int64 BossStatPoints = 0;
    UPROPERTY() int64 PlayerXPPerLevel = 0;
    // Contender kills only: a contribution within this window before the death earns an assist; the killer and the
    // assisters split the kill XP.
    UPROPERTY() int64 AssistWindowMs = 0;
    // REWARD.AssistXPRatio: each assister of a contender kill takes this share of its XP; the killer keeps the whole.
    UPROPERTY() int64 AssistXPRatioBp = 0;
    // REWARD.LevelGapXP*: contender kill XP scales by 1 - Step per level the killer is above the victim, clamped to [Min, Max].
    UPROPERTY() int64 LevelGapXPStepBp = 0;
    UPROPERTY() int64 LevelGapXPMinBp = 0;
    UPROPERTY() int64 LevelGapXPMaxBp = 0;
    // #198 points: OpeningPoints at BeginMatch, PointsPerLevel for every level crossed up to the cap, then MaxLevelPoints
    // for each overflow step past the top threshold: the k-th step needs MaxLevelPointsXP + (k - 1) x MaxLevelPointsXPStep
    // more XP (Phase 2D ladder 1,500 / 3,000 / 4,500 ...). A build change commits only BuildSafeWindowMs after the
    // contender's last combat action (GROWTH.BuildSafeWindowSec).
    UPROPERTY() int64 OpeningPoints = 0;
    UPROPERTY() int64 PointsPerLevel = 0;
    UPROPERTY() int64 MaxLevelPointsXP = 0;
    UPROPERTY() int64 MaxLevelPointsXPStep = 0;
    UPROPERTY() int64 MaxLevelPoints = 0;
    UPROPERTY() int64 BuildSafeWindowMs = 0;
    UPROPERTY() FLDDemoAIParameters AI;
    UPROPERTY() FLDDemoCardParameters Cards;
    UPROPERTY() FLDDemoShopParameters Shop;
    UPROPERTY() FLDDemoObjectiveParameters Objective;
    UPROPERTY() FLDDemoEconomyParameters Economy;
    UPROPERTY() FLDDemoChaseParameters Chase;
    UPROPERTY() FLDDemoMilestoneParameters Milestone;
    UPROPERTY() FLDDemoDailyParameters Daily;
    UPROPERTY() FLDDemoAffixParameters Affix;
    UPROPERTY() FLDDemoExploreParameters Explore;
    UPROPERTY() FLDDemoElementDropParameters ElementDrop;
    UPROPERTY() FLDDemoElementParameters Elements;
    UPROPERTY() FLDDemoGroundParameters Ground;
    UPROPERTY() FLDDemoPropParameters Props;
    // Spec §3.7: the product of a hit's damage factors stops at DamageFactorTechCapBp (DAMAGE.FactorTechCap, a technical
    // guard logged as LD_DAMAGE_FACTOR_CAPPED). Spec §3.8: an effect chain stops deriving past ChainMaxDepth steps and one
    // authority step derives at most ChainMaxEffectsPerStep effects (the rest wait for the next step), logged LD_CHAIN_GUARD.
    UPROPERTY() int64 DamageFactorTechCapBp = 0;
    UPROPERTY() int32 ChainMaxDepth = 0;
    UPROPERTY() int32 ChainMaxEffectsPerStep = 0;
    // Spec §6.5: a chain ends ChainEndMs after its last step (CHAIN.EndSec); its key counts from ChainMinKeySteps kinds.
    UPROPERTY() int64 ChainEndMs = 0;
    UPROPERTY() int32 ChainMinKeySteps = 0;
    // EMPOWER.*: the auto-empower experiment (LDAutoEmpower); inert while it is off.
    UPROPERTY() FLDDemoEmpowerParameters Empower;
};

UENUM()
enum class ELDDemoFormula : uint8
{
    None, AddFlatThenAdditivePercent, PointsOverScalePlusPoints, OncePerPrimaryAttack,
    FloorP2ThenShieldThenHP, BaseTimesAdditiveRatio, BasePlusFlat, CeilReciprocalMs,
    CeilBaseWindupTimesBaseOverCurrentAS, CeilBaseTimesScaleOverScalePlusHaste,
    CarrySubP2Remainder, FloorFinalRatioRejectAliveUnderflow,
    LinearIncrement, MinVisionTwiceAttackRange
};

USTRUCT()
struct FLDDemoFormulas
{
    GENERATED_BODY()

    UPROPERTY() ELDDemoFormula StatProjection = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula Resistance = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula Crit = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula Damage = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula AttackSpeed = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula MoveSpeed = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula AttackRange = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula AttackMoveAcquireRadius = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula AttackIntervalMs = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula AttackWindupMs = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula CooldownMs = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula Regen = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula ResourceMaxChange = ELDDemoFormula::None;
    UPROPERTY() ELDDemoFormula XPToNext = ELDDemoFormula::None;
    UPROPERTY() int64 ResistanceScaleP2 = 0;
    UPROPERTY() int64 HasteScaleP2 = 0;
};

UENUM()
enum class ELDDemoPolicy : uint8
{
    None, AddFlatThenAdditivePercent, Allowed,
    ContinueServerTime, PreserveRatio, ContinueForRemainingContender, CancelUnsettledNoRefund,
    BreakOnAggressiveIntent, OncePerAttackId, PrimaryBasicAttackHPLost, Disabled,
    CarrySubP2Remainder, StackToLatestExpiry, ConfirmedCombatHit, ReturnThenReset, NotApplicable
};

UENUM()
enum class ELDDemoRootBlock : uint8 { Move, Dash };

USTRUCT()
struct FLDDemoPolicies
{
    GENERATED_BODY()

    UPROPERTY() ELDDemoPolicy StatStacking = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy MissingSourceCooldown = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy DeadChoiceCommit = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy ResourceMaxChange = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy ReleasedEffectSourceLoss = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy SourceLeave = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy InvalidAggressionProtection = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy CritSampling = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy LifestealBasis = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy LifestealRecursiveTriggers = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy BasicSecondaryTriggers = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy RegenIntegration = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy ShieldPolicy = ELDDemoPolicy::None;
    UPROPERTY() TArray<ELDDemoRootBlock> RootBlocks;
    UPROPERTY() ELDDemoPolicy CampAggroTrigger = ELDDemoPolicy::None;
    UPROPERTY() bool CampGroupRetaliation = false;
    UPROPERTY() bool CampReturningDamageable = false;
    UPROPERTY() bool CampReturningControllable = false;
    UPROPERTY() ELDDemoPolicy CampResetPolicy = ELDDemoPolicy::None;
    UPROPERTY() ELDDemoPolicy CampMomentumPolicy = ELDDemoPolicy::None;
};

// #198: DirectionLine (S09) is a straight band of RangeCm x 2 LineHalfWidthCm in the requested direction; appended last.
UENUM()
enum class ELDDemoTargetMode : uint8 { Self, Unit, DirectionProjectile, DirectionDash, GroundPoint, DirectionCone, DirectionLine };

// stat_scale: the caster stat a build card scales its host by (content order) and the term it grows.
enum class ELDSkillScaleStat : uint8 { MaxHP, Resist, MoveSpeed, AD, AP, CritChance, CooldownHaste, AttackSpeed, Count };
enum class ELDSkillScaleTerm : uint8 { Damage, Shield, ImpactDamage, Momentum, Area, Control, Knockback, FlightSpeed, KnockbackDistance, Crit,
    Count };
// The host terms a build card may require (content "requires", SKILL_CLAUSES order): damage, a push or pull, a hard control
// (stun), a slow, an element, a zone, a bag, a trap, a creation (bag or trap), a flight, a shield, a move of the caster,
// a burn (fire layers), a self gain (shield, heal or self buff) and an anchor (a bag, trap or zone left on the field).
// Flies: the skill sends something flying, a flight of its own or a body it knocks (the three-noun rule 1).
enum class ELDSkillClause : uint8 { Damage, Displace, HardControl, Slow, Element, Zone, Bag, Trap, Creation, Projectile, Shield,
    SelfMove, Burn, SelfGain, Anchor, Flies, Count };
static_assert(uint8(ELDSkillClause::Count) <= 16, "skill clauses fit a uint16 mask");

// When a triggered effect fires: cooldown_refund on a landed primary basic (BasicHit), triggered_shield on an ability hit
// (AbilityHit) or when the holder took positive damage (Damaged).
// #198 B: DashComplete arms an empower_basic of a component when a voluntary dash (D or an active dash) completes with
// a positive displacement (B12).
UENUM()
// AttackSpeedBelow / MoveSpeedAbove: which speed a speed_factor card reads (A10, Y18).
enum class ELDDemoEffectTrigger : uint8 { None, BasicHit, AbilityHit, Damaged, DashComplete, AttackSpeedBelow, MoveSpeedAbove };

// The element a card effect, branch or Y25 choice names (content "fire|water|electric|chill|rot"; electric is the shock
// element). Fire is burn stacks; the others are LDCombatElements marks.
UENUM()
enum class ELDDemoElement : uint8 { None = 0, Fire = 1, Water = 2, Electric = 3, Chill = 4, Rot = 5 };

// The element an active carries (its own or a branch's).
UENUM()
enum class ELDDemoSkillElement : uint8 { None = 0, Fire = 1, Water = 2, Shock = 3, Chill = 4, Rot = 5 };

// How an active reaches its targets (targeted / projectile / area / dash / self).
UENUM()
enum class ELDDemoHitType : uint8 { Targeted = 0, Projectile = 1, Area = 2, Dash = 3, Self = 4 };

// Spec §6.1 card forms: where a card installs (one learned Q/W/E skill, the D dash or the body, which also carries the basic
// attack). 0 (the former basic form) is retired, and so are the skill, dash and medal forms: no card has them.
UENUM()
// Build (modular skill crafting): a build card installs on one crafted Q/W/E skill and
// its effects compose into that skill's release terms (LDSkillCraft); it takes one slot of the shared capacity.
enum class ELDCardForm : uint8 { Skill = 1, Dash = 2, Body = 3, Medal = 4, Build = 5, Count UMETA(Hidden) };

// Spec §6.2 card types; the interface draws each as its own shape.
UENUM()
enum class ELDCardType : uint8 { Trigger = 0, Modify = 1, Convert = 2, Grow = 3, Element = 4, Count UMETA(Hidden) };

// Spec §6.3 vocabulary keys, one bit each of a card's or skill's VocabMask (hidden from the interface; offer weights and
// the AI read them).
enum class ELDCardVocab : uint8
{
    BasicHit, Combo3, SkillHit, SkillCast, Reaction, Element, Dash, DashContact, Knockback,
    WallImpact, Shield, ShieldBreak, Controlled, Control, Damaged, LowHP, Kill, Idle, Ground, Heal, Momentum, AttackSpeed,
    MoveSpeed, Crit, Armor, MaxHP, Area, Range, Count
};

UENUM()
// Recovery: a camp clear's recovery orb. Speed..Damage: the runes. PointOrb (Phase 2D 属性回血球): a headline event's orb, one
// attribute point and the recovery orb's heal for whoever picks it within its event's pick limit.
enum class ELDFieldPickupKind : uint8 { Recovery, Speed, Arcane, Stealth, Shield, Damage, PointOrb };

UENUM()
// Boss is the D26 画饼老板's monster row: one roaming body, never placed in a camp. Elite (#97) is the third camp tier,
// appended after Boss so existing values keep their numbers. Mid (between Low and High) and Upper (between High and Elite)
// are appended likewise; the difficulty order Low < Mid < High < Upper < Elite < Ancient is LDCampGrowth::TierRank, never
// the raw value.
enum class ELDDemoCampTier : uint8 { Low, High, Boss, Elite, Ancient, Mid, Upper };

UENUM()
enum class ELDMonsterPattern : uint8 { Basic, Enrage, Cone, Charge, Projectile, Guard, Circle, SweepLine, EchoCircle, Fan, DoubleCircle, RotatingCone };

USTRUCT()
struct FLDDemoMonsterSkill
{
    GENERATED_BODY()
    UPROPERTY() FString Name;
    UPROPERTY() ELDMonsterPattern Pattern = ELDMonsterPattern::Basic;
    UPROPERTY() int64 Every = 0;
    UPROPERTY() int64 WindupMs = 0;
    UPROPERTY() int64 RecoveryMs = 0;
    UPROPERTY() int64 RatioBp = 0;
    UPROPERTY() FLDDemoRational RangeCm;
    UPROPERTY() FLDDemoRational RadiusCm;
    UPROPERTY() int64 AngleDegrees = 0;
    UPROPERTY() int64 Pulses = 0;
    UPROPERTY() int64 PulseIntervalMs = 0;
    UPROPERTY() int64 PulseAngleDegrees = 0;
    UPROPERTY() FLDDemoRational OffsetCm;
    UPROPERTY() int64 PassiveBp = 0;
    UPROPERTY() int64 EvolvedPassiveBp = 0;
    UPROPERTY() int64 LowHPThresholdBp = 0;
    UPROPERTY() int64 LowHPHasteBp = 0;
    UPROPERTY() int64 GuardDurationMs = 0;
    UPROPERTY() int64 EvolveStage = 0;
    UPROPERTY() int64 EchoStage = 0;
    UPROPERTY() int64 EchoDelayMs = 0;
    UPROPERTY() int64 EchoRatioBp = 0;
    UPROPERTY() int64 EvolvedSlowBp = 0;
    UPROPERTY() int64 EvolvedSlowMs = 0;
    UPROPERTY() FLDDemoRational ProjectileSpeedCmPerSec;
};

UENUM()
enum class ELDDemoBonusStat : uint8
{
    ADFlat, APFlat, MaxHPFlat, ResistFlat, CooldownHasteFlat,
    AttackRangeCmFlat, AttackSpeedBonusRatio, MoveSpeedBonusRatio, CritChanceBonusRatio,
    // Percent of the projected AD; only conditional and timed bonuses may use it (floored to P2 when applied).
    ADBonusRatio,
    // Always-on HP regeneration in hp/s (an exact rational, stored in FLDDemoStatBonus::Cm like the range).
    HPRegenFlat,
    // Percent of the projected AP; timed bonuses only (the D26 Boss approval buff), floored to P2 when applied.
    APBonusRatio,
    // In-combat momentum gain in momentum/s added to MOMENTUM.CombatPerSec (an exact rational in FLDDemoStatBonus::Cm).
    MomentumRegenFlat
};

USTRUCT()
struct FLDDemoStatBonus
{
    GENERATED_BODY()

    UPROPERTY() ELDDemoBonusStat Stat = ELDDemoBonusStat::ADFlat;
    // Stat fixes the unit: P2 points/resources or R4 basis points; the rational stats (range in cm, HP regeneration in hp/s)
    // use Cm and leave Amount 0.
    UPROPERTY() int64 Amount = 0;
    UPROPERTY() FLDDemoRational Cm;
};

// One stat's package of a self_buff by_stat: timed stats and a share by which heals and shields received grow meanwhile.
USTRUCT()
struct FLDDemoStatPackage
{
    GENERATED_BODY()

    UPROPERTY() TArray<FLDDemoStatBonus> Stats;
    UPROPERTY() int64 ReceiveBp = 0;
};

USTRUCT()
struct FLDDemoTargetDefinition
{
    GENERATED_BODY()

    UPROPERTY() ELDDemoTargetMode Mode = ELDDemoTargetMode::Self;
    UPROPERTY() FLDDemoRational RangeCm;
    UPROPERTY() FLDDemoRational ProjectileRadiusCm;
    UPROPERTY() FLDDemoRational ProjectileSpeedCmPerSec;
    UPROPERTY() FLDDemoRational AngleDegrees;
    // Share of the caster's extra basic-attack range (current minus base) added to this cast range, up to
    // AttackRangeBonusCapCm; 0 = none.
    UPROPERTY() int64 AttackRangeRatioBp = 0;
    UPROPERTY() FLDDemoRational AttackRangeBonusCapCm;
    // DirectionLine only: half the band width.
    UPROPERTY() FLDDemoRational LineHalfWidthCm;
};

USTRUCT()
struct FLDDemoEffectDefinition
{
    GENERATED_BODY()

    // Opcode is checked against ELDDemoEffectOp; reservations are not battle handlers.
    // Field use per op: Slow RatioBp+DurationMs; SelfArea RadiusCm;
    // LowHpStatBonus RatioBp (HP threshold)+Stats; ControlDamageAmp RatioBp.
    UPROPERTY() uint16 Opcode = 0;
    UPROPERTY() int64 BaseP2 = 0;
    UPROPERTY() int64 ADRatioBp = 0;
    UPROPERTY() int64 APRatioBp = 0;
    // Damage only: coefficient of the caster's own max HP, snapshotted at release.
    UPROPERTY() int64 MaxHPRatioBp = 0;
    // Coefficient of the caster's resistance on heavy shields, slams and parries (#345).
    UPROPERTY() int64 ResistRatioBp = 0;
    UPROPERTY() int64 DurationMs = 0;
    UPROPERTY() int64 DelayMs = 0;
    UPROPERTY() int64 RatioBp = 0;
    UPROPERTY() FLDDemoRational DistanceCm;
    UPROPERTY() FLDDemoRational RadiusCm;
    UPROPERTY() TArray<FLDDemoStatBonus> Stats;
    // Thorns: resistance scaling of the reflection, per-attacker repeat window and critical-hit multiplier; it answers
    // primary basic hits from any side.
    UPROPERTY() int64 ArmorRatioBp = 0;
    UPROPERTY() int64 IntervalMs = 0;
    UPROPERTY() int64 CriticalMultiplierBp = 0;
    // Generic trigger/entry selectors of triggered effects (cooldown_refund, triggered_shield).
    UPROPERTY() ELDDemoEffectTrigger Trigger = ELDDemoEffectTrigger::None;
    // A cooldown cut (hit_haste_other, reaction_haste, basic_cooldown_cut).
    UPROPERTY() int64 AmountMs = 0;
    // lifesteal: multiplier against a low-HP target.
    UPROPERTY() int64 MultiplierBp = 0;
    // nth_basic_bonus: every Count-th landed basic; zone: its pulse count; empower_basic: its charges.
    UPROPERTY() int32 Count = 0;
    // #147 breach/burn: Count is the stacks one hit of an active applies, or a passive applies per Q/W hit;
    // BasicCount the stacks a passive applies per primary basic hit.
    UPROPERTY() int32 BasicCount = 0;
    // #112 handlers (LDCombatMechanics): a second ratio and duration (an attached slow).
    UPROPERTY() int64 SecondaryRatioBp = 0;
    UPROPERTY() int64 SecondaryDurationMs = 0;
    // dash_contact_refund caps actual momentum grants; this cap never grows with level. brace: the record cap (grows with G).
    UPROPERTY() int64 LimitP2 = 0;
    // overcap_extra_hit (A09): every StepRate attacks per second past the attack-speed maximum adds RatioBp extra-hit chance.
    UPROPERTY() FLDDemoRational StepRate;
    // #198 B basic_element: the element a primary basic applies (Water/Electric/Fire); None for every other operation.
    UPROPERTY() ELDDemoElement Element = ELDDemoElement::None;
    // #198 F workshop terms: a cone angle (spread_unit, compress_cone).
    UPROPERTY() FLDDemoRational AngleDegrees;
    UPROPERTY() int64 CostRatioBp = 0;
    // Optional terms of some operations (field use per op in docs/systems/COMBAT_AND_GROWTH.md): a third duration (a
    // wall or centre stun, a last-charge stun), a second distance (a trap's wire) and the remaining switches.
    UPROPERTY() int64 ExtraDurationMs = 0;
    UPROPERTY() FLDDemoRational ExtraDistanceCm;
    UPROPERTY() bool bCenterOnly = false;
    // dash: against the aim (a backward dash).
    UPROPERTY() bool bReverse = false;
    UPROPERTY() bool bAsDash = false;
    UPROPERTY() bool bAlwaysCrit = false;
    UPROPERTY() bool bRelay = false;
    // delivery_amp: one bit per ELDDemoTargetMode its learned skills use (all bits = any delivery).
    UPROPERTY() uint8 DeliveryMask = 0;
    // stat_scale: ELDSkillScaleStat and ELDSkillScaleTerm; the ratio is RatioBp.
    UPROPERTY() uint8 ScaleStat = 0;
    UPROPERTY() uint8 ScaleTerm = 0;
    // self_buff by_stat: one package per point-bought stat in ELDMilestoneStat order (empty, or all five); the release
    // gives the package of the stat its holder has the most points in (the earlier stat on a tie).
    UPROPERTY() TArray<FLDDemoStatPackage> ByStat;
    // #198 F workshop field use (content.json key -> field): damage_ratio MultiplierBp (a damage multiplier of the target's
    // package), ratio RatioBp (a geometry/time multiplier or a share), cooldown_ratio SecondaryRatioBp, cost_ratio CostRatioBp,
    // angle AngleDegrees, range_cap and radius RadiusCm, distance DistanceCm, stun_duration/root_duration SecondaryDurationMs,
    // cap_ratio MultiplierBp (C01's max-HP cap), momentum BaseP2 + momentum_cap LimitP2 (C07), base BaseP2 (a damage/shield base,
    // or the grown cap of C08's store and C11's heal), delay DelayMs, interval IntervalMs, duration DurationMs, count Count.
    // #147/#198 field use (docs/systems/COMBAT_AND_GROWTH.md): silence DurationMs; breach/burn Count+BasicCount;
    // zone Count pulses at DelayMs + k x IntervalMs inside DurationMs; zone_slow RatioBp every IntervalMs for DurationMs;
    // zone_burn Count+IntervalMs; knockback DistanceCm+DurationMs; channel_cone SecondaryRatioBp+SecondaryDurationMs (a
    // slow on the last wave only); empower_basic Count (charges), Stats (while charged);
    // triggered_shield Damaged IntervalMs, SecondaryRatioBp+RadiusCm (burst on break); thorns SecondaryRatioBp+
    // SecondaryDurationMs (move-only slow); control_damage_amp SecondaryRatioBp (low-HP targets count too); lifesteal
    // SecondaryRatioBp+MultiplierBp (multiplier against low-HP targets); low_hp_stat_bonus SecondaryRatioBp (basic lifesteal).
    // #198 session A: wet/electrify/zone_wet no fields (terms from the COMBAT element parameters); chain_bounce Count
    // (extra targets) RadiusCm RatioBp (kept share per bounce) IntervalMs; brace DurationMs RatioBp (damage cut) LimitP2
    // (record cap) RadiusCm BaseP2 (answer base) SecondaryRatioBp (record share); zone_haste RatioBp (owner move speed
    // inside).
    // #198 B component forms (a component's effects; actives never carry them): burn/breach BasicCount only (stacks per
    // primary basic hit); thorns IntervalMs 0 = no per-attacker repeat window; nth_basic_bonus Count (every Count-th landed
    // primary basic) + DistanceCm + DurationMs (a knockback of the primary target away from the holder, no damage);
    // empower_basic Trigger DashComplete + DurationMs + Count (charges per armed package); ledger BaseP2+ADRatioBp+APRatioBp
    // per entry, Count entries cash out, DurationMs without a new entry clears the unlocked entries;
    // basic_element Element; basic_damage_scale RatioBp (0 < ratio < 1, the primary basic's own package only);
    // idle_ready_amp DelayMs (ready and idle) + RatioBp (next native direct damage bonus); active_element no fields (the
    // install binds the active and element, FLDDemoComponentDefinition::Binding).
    // Skill rules on native direct hits (IsNativeDirectHit): cast_hit_refund RatioBp (share of the momentum the release
    // paid, once per release); distance_amp DistanceCm (minimum 2D foot distance) + RatioBp (damage bonus); alternate_amp
    // DurationMs (window after the previous Q/W/E release) + RatioBp (bonus of a different active); triggered_shield
    // AbilityHit uses the Damaged fields (BaseP2, MaxHPRatioBp, DurationMs, IntervalMs).
    // Mods M13-M15 (derived hits of the host release, never deriving further): projectile_return MultiplierBp
    // (share of the return flight); projectile_pierce Count (extra bodies) + MultiplierBp (share per extra body);
    // chain_extra Count (extra chain hops); echo_impact DelayMs + MultiplierBp (share of the echo) + SecondaryRatioBp
    // (host cooldown multiplier).
    // Connectors C13-C16 (host native direct hits; derived hits qualify, per-release budgets bound them):
    // hit_haste_other AmountMs (cut of every other learned active's remaining cooldown, once per release; also a hosted
    // dash's first enemy contact); setup_mark DurationMs (mark on the struck enemy) + RatioBp (bonus of a different
    // active's next native direct hit on it); reaction_haste AmountMs (cut of the host's remaining cooldown when it
    // triggers an element reaction, once per release); multi_hit_momentum BaseP2 (momentum per distinct enemy beyond the
    // first) + LimitP2 (momentum cap per release).
    // Mods M16-M20 (forced moves are real knockbacks of the host's source): zone_tether RatioBp (zone radius
    // share; the zone follows the caster); defense_shove DistanceCm + DurationMs (shove) + RadiusCm (shove reach) +
    // RatioBp (host shield share); final_knockback DistanceCm + DurationMs (last empowered package / final wave knockback)
    // + CostRatioBp (S17 attack-speed share; S22 loses its final slow); empower_reach DistanceCm (basic range while a host
    // package is pending) + MultiplierBp (package share); pull DistanceCm + DurationMs (S15 taunt pull) + RadiusCm
    // (closest centre distance a pull leaves).
    // Connectors C17-C21: zone_relocate no fields (a hosted dash completion moves the holder's newest live zone or
    // armed trap to its foot, once per zone life); stored_force RatioBp (share of the absorbed / braced amount stored) +
    // DurationMs (store window; a different learned active's next native direct hit cashes it); empower_spend no fields
    // (another active's native direct hit spends one pending host package as an added hit); control_widen RatioBp (area
    // bonus of the next different active release) + DurationMs (token window after the host's hard control);
    // zone_detonate RatioBp (share of the zone's remaining damage pulses paid at once).
    // Issue #287 P4 (docs/systems/COMBAT_AND_GROWTH.md): rot RatioBp (heal and shield cut) + DurationMs, 0 = COMBAT.Rot*;
    // chill no fields; dash_ice RadiusCm (path width) + DurationMs;
    // ground_relocate and double_stall no fields; ground_growth RatioBp (factor per interval) + IntervalMs.

    // Composed only (never authored): the ground layer a zone row belongs to, the native id of the build card that laid it
    // (0 for the delivery's own). Each distinct zone card of a skill is its own zone (LDSkillCraft::AddCopy).
    uint16 Layer = 0;
    // Composed only (never authored): the share (bp) of this row the skill's completed recipes added (LDSkillCraft::Compose):
    // 10000 for a row a recipe laid, a recipe's part of the distance of a push or pull row it merged into, 0 otherwise.
    // 配方豁免 (PO 2026-12): that share never makes the skill a heavy move (LDCastLook::HeavyMoveOf).
    uint16 RecipeShareBp = 0;

    ELDDemoEffectOp GetOp() const { return static_cast<ELDDemoEffectOp>(Opcode); }

    // A hard control this effect is itself (a stun).
    bool IsControl() const { return GetOp() == ELDDemoEffectOp::Stun; }
    // The duration of a control another delivery carries (a wall stun, a centre stun, a last-charge stun); null when it
    // carries none. K05/K11 count these.
    int64* ComposedControlMs()
    {
        switch (GetOp())
        {
        case ELDDemoEffectOp::Knockback: case ELDDemoEffectOp::GroundImpact: case ELDDemoEffectOp::EmpowerBasic:
            return ExtraDurationMs > 0 ? &ExtraDurationMs : nullptr;
        default: return nullptr;
        }
    }
    bool HasControl() const { return IsControl() || const_cast<FLDDemoEffectDefinition*>(this)->ComposedControlMs() != nullptr; }
};

// The one value set of an active; its fixed amounts grow with the owner's level (LDSkillGrowth).
USTRUCT()
struct FLDDemoAbilityValues
{
    GENERATED_BODY()

    UPROPERTY() int64 MomentumCostP2 = 0;
    UPROPERTY() int64 CooldownMs = 0;
    UPROPERTY() TArray<FLDDemoEffectDefinition> Effects;
};

// Modular skill crafting: every ability is a delivery blank (ground / directional / targeted / self) of one Q/W/E slot; the
// build cards installed on it compose into its release terms (LDSkillCraft::Compose).
USTRUCT()
struct FLDDemoAbilityDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    UPROPERTY() uint8 NativeId = 0;
    UPROPERTY() FLDDemoTargetDefinition Target;
    UPROPERTY() int64 WindupMs = 0;
    UPROPERTY() FString CooldownFamily;
    UPROPERTY() ELDDemoSkillElement Element = ELDDemoSkillElement::None;
    UPROPERTY() ELDDemoHitType HitType = ELDDemoHitType::Targeted;
    // Spec §6.3: the vocabulary (ELDCardVocab bits).
    UPROPERTY() uint32 VocabMask = 0;
    UPROPERTY() FLDDemoAbilityValues Values;

    ELDDemoAbilityId GetNativeId() const { return static_cast<ELDDemoAbilityId>(NativeId); }
};

// #198: one of the five point-bought stats; each allocated point adds PerPoint (flat and additive percent terms).
USTRUCT()
struct FLDDemoStatDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    UPROPERTY() uint8 NativeId = 0;
    UPROPERTY() TArray<FLDDemoStatBonus> PerPoint;

    ELDDemoStatId GetNativeId() const { return static_cast<ELDDemoStatId>(NativeId); }
};

// Spec §6-§7: one build card. A card has no rarity: every card is one slot of the workshop capacity and may be owned and
// installed more than once (each copy its own slot; copies add their numbers and fire their triggers once each).
USTRUCT()
struct FLDDemoCardDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    UPROPERTY() uint16 NativeId = 0;
    UPROPERTY() ELDCardForm Form = ELDCardForm::Body;
    UPROPERTY() ELDCardType Type = ELDCardType::Trigger;
    // Each installed copy adds one point to this stat in the attribute projection (and toward its milestones); never to
    // unspent points.
    UPROPERTY() uint8 StatNativeId = 0;
    // One bit per ELDCardVocab key.
    UPROPERTY() uint32 VocabMask = 0;
    // Y25: the elements an install may choose; empty for every other card.
    UPROPERTY() TArray<ELDDemoElement> ChooseElements;
    // Spec §7.2 skill cards that fit only some hosts: one bit per ELDDemoHitType the host must deliver (0 = any), and a host
    // that controls (root, stun, silence, disarm or taunt in its level-1 value set).
    UPROPERTY() uint8 HostHitTypes = 0;
    UPROPERTY() bool bHostControl = false;
    // A build card's host terms (one bit per ELDSkillClause) that its skill must provide (its blank or any installed card,
    // itself included). No key limits a card to one copy or bars it beside another (product decision 2026-12).
    UPROPERTY() uint16 RequiresMask = 0;
    // A body card a camp spawn may carry (camp; Development/LDCampGrowth.h RollCards).
    UPROPERTY() bool bCamp = false;
    // Fixed amounts use the holder's generic skill growth.
    UPROPERTY() TArray<FLDDemoEffectDefinition> Effects;

    ELDDemoCardId GetNativeId() const { return static_cast<ELDDemoCardId>(NativeId); }
    ELDDemoStatId GetStat() const { return static_cast<ELDDemoStatId>(StatNativeId); }
};

// One build card a recipe asks for, at least Copies times.
USTRUCT()
struct FLDDemoRecipeCard
{
    GENERATED_BODY()

    FLDDemoRecipeCard() = default;
    FLDDemoRecipeCard(FName InCard, int32 InCopies, ELDDemoElement InElement = ELDDemoElement::None)
        : Card(InCard), Copies(InCopies), Element(InElement) {}

    UPROPERTY() FName Card;
    UPROPERTY() int32 Copies = 1;
    // A card with element choices: the element its copies hold (None: any copy counts).
    UPROPERTY() ELDDemoElement Element = ELDDemoElement::None;
};

// A recipe names a crafted skill that holds a signature combination of build cards (LDSkillCraft::MatchRecipes: every recipe a
// skill completes acts, a wider one superseding one it contains, and its component copies pay no craft_cost momentum, health
// or windup); its name and icon are the display row of its id, its description the one sentence of what it adds.
USTRUCT()
struct FLDDemoRecipeDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    // Any crafted delivery, or only Delivery.
    UPROPERTY() bool bAnyDelivery = true;
    UPROPERTY() ELDDemoTargetMode Delivery = ELDDemoTargetMode::Self;
    // Phase 4 P4-A body recipe (delivery "body"): its cards are body cards the body holds (LDSkillCraft::BodyRecipe), its rows
    // act as one more body card's; no skill delivery matches it.
    UPROPERTY() bool bBody = false;
    UPROPERTY() TArray<FLDDemoRecipeCard> Cards;
    // What the completed recipe adds to its skill, once (LDSkillCraft::RecipeRows): build-card rows, fixed amounts grown with
    // the level like a card's; never a cost.
    UPROPERTY() TArray<FLDDemoEffectDefinition> Effects;
    // The native id of the recipe card whose ground layer its zone rows join (0: it has none).
    UPROPERTY() uint16 LayerCard = 0;
    // The element its ground_mark row leaves (None: it has none).
    UPROPERTY() ELDDemoElement GroundElement = ELDDemoElement::None;
};

USTRUCT()
struct FLDDemoDashDefinition
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoTargetDefinition Target;
    UPROPERTY() int64 WindupMs = 0;
    UPROPERTY() FString CooldownFamily;
    UPROPERTY() FLDDemoAbilityValues Values;
};

USTRUCT()
struct FLDDemoCharacterDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    UPROPERTY() uint8 NativeId = 0;
    UPROPERTY() ELDDemoTargetMode BasicTarget = ELDDemoTargetMode::Unit;
    UPROPERTY() int64 BasicADRatioBp = 0;
    UPROPERTY() int64 BasicIntervalMs = 0;
    // D19 innate D dash of every contender, projected into the active shape Combat executes: DirectionDash target,
    // no windup, one value set with no momentum cost, the approved cooldown and a single Dash effect.
    UPROPERTY() FLDDemoDashDefinition Dash;
};

// D26 (#79) 画饼老板 Boss: the boss-only rules. Its body stats are the Monsters row with Id and Tier Boss (aggro radius as
// its perception radius), so Combat, vision and rewards find it like any monster.
USTRUCT()
struct FLDDemoBossDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    // #198 outer §5: field progress T of its single appearance and of its departure if it is still alive then.
    UPROPERTY() int64 AppearAtMs = 0;
    UPROPERTY() int64 LeaveAtMs = 0;
    UPROPERTY() FLDDemoRational AggroRadiusCm;
    UPROPERTY() int64 AttackerMemoryMs = 0;
};

USTRUCT()
struct FLDDemoMonsterDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    UPROPERTY() uint8 NativeId = 0;
    UPROPERTY() ELDDemoCampTier Tier = ELDDemoCampTier::Low;
    UPROPERTY() FLDDemoMonsterSkill Skill;
    UPROPERTY() int64 CountPerCamp = 0;
    UPROPERTY() int64 HPP2 = 0;
    UPROPERTY() int64 ResistP2 = 0;
    UPROPERTY() int64 AttackP2 = 0;
    UPROPERTY() FLDDemoRational AttackSpeed;
    UPROPERTY() int64 AttackWindupMs = 0;
    UPROPERTY() int64 AttackIntervalMs = 0;
    UPROPERTY() FLDDemoRational AttackRangeCm;
    UPROPERTY() FLDDemoRational MoveSpeedCmPerSec;
    UPROPERTY() FLDDemoRational CollisionRadiusCm;
    UPROPERTY() FLDDemoRational LeashRadiusCm;
    UPROPERTY() FLDDemoRational PerceptionRadiusCm;
    UPROPERTY() int64 LoseTargetGraceMs = 0;
    UPROPERTY() int64 RewardXP = 0;
    UPROPERTY() FLDDemoRational HPRegenPerSec;
    UPROPERTY() int64 APP2 = 0;
    UPROPERTY() int64 CritChanceBp = 0;
};

USTRUCT()
struct FLDDemoCampPlacement
{
    GENERATED_BODY()

    UPROPERTY() FString AnchorId;
    UPROPERTY() FString MonsterId;
};

// The approved level cap (#166). The importer accepts exactly this max_level, and every bound on a committed level
// (result rows included) reads it here instead of repeating the number.
namespace LDDemoProgression
{
    inline constexpr int32 MaxLevel = 16;
}

USTRUCT()
struct FLDDemoProgressionDefinition
{
    GENERATED_BODY()

    UPROPERTY() int32 MaxLevel = 0;
    UPROPERTY() int32 ActiveSlots = 0;
    UPROPERTY() int64 XPStart = 0;
    UPROPERTY() TArray<int64> XPThresholds;
    UPROPERTY() TArray<int64> XPToNext;
};

USTRUCT()
struct FLDDemoWorldReferences
{
    GENERATED_BODY()

    UPROPERTY() FString MapId;
    UPROPERTY() TArray<FString> SpawnIds;
    UPROPERTY() TArray<FString> CampIds;
    UPROPERTY() FString CaptureId;
};

USTRUCT()
struct FLDDemoDisplayDefinition
{
    GENERATED_BODY()

    UPROPERTY() FString Id;
    UPROPERTY() FString Namespace;
    UPROPERTY() FString NameKey;
    UPROPERTY() FString NameText;
    UPROPERTY() FString DescriptionKey;
    // Active and stat descriptions are card templates (LDDemoCardText).
    UPROPERTY() FString DescriptionText;
    // P3-D, cards only (empty otherwise): the face's bottom foot line ("可装技能 · 装本体改为第二拳起挂烫") and the hover
    // popup's dark supplementary line with the edge cases the two-line face sentence leaves out. Plain text, no placeholders.
    UPROPERTY() FString FootText;
    UPROPERTY() FString DetailText;
    UPROPERTY() FString IconId;
    UPROPERTY() FString PortraitIconId;
};

USTRUCT()
struct FLDDemoContentIdentity
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoContentDigest Root;
    UPROPERTY() FLDDemoContentDigest Content;
    UPROPERTY() FLDDemoContentDigest World;
    UPROPERTY() FLDDemoContentDigest AuthorSchema;
    UPROPERTY() FLDDemoContentDigest NativeIds;
    UPROPERTY() FLDDemoContentDigest NativeContract;
    UPROPERTY() FLDDemoContentDigest Display;
    UPROPERTY() FLDDemoContentDigest WorldContract;
    UPROPERTY() int32 SchemaVersion = 0;
    UPROPERTY() int32 HandlerRevision = 0;
    UPROPERTY() int32 ProjectionRevision = 0;
    UPROPERTY() int32 WorldSchemaVersion = 0;
    UPROPERTY() int32 WorldProjectionRevision = 0;
    UPROPERTY() FString ApprovalStatus;
    UPROPERTY() FString ApprovalDecision;
};

// 淫人王 plan v2 §战斗 (step 2): the brawl ruleset's combat changes, each behind its own switch (SourceData/Demo/Rulesets/
// brawl.json "combat", Scripts/DemoRulesets.py COMBAT). Only the brawl catalog (LDDemoRuleset::Load) sets any of them; the
// classic and practice catalogs keep every switch off, so their combat runs exactly as before. Times ms, lengths cm, ratios bp.
struct LOCKDOWN_API FLDBrawlCombat
{
    // Directional flights leave at ProjectileSpeed instead of their blank's speed (cards keep their share of it).
    bool bProjectile=false;
    double ProjectileSpeedCmPerSec=1400.;
    // A ground impact lands GroundDelayMs after its release (its blank's delay replaced; cards keep their share).
    bool bGroundDelay=false;
    int64 GroundDelayMs=500;
    // Lock-on (Unit) releases: at least LockWindupMs of windup, LockSlackCm past range before the lock misses, direct damage x
    // LockDamageBp.
    bool bLock=false;
    int64 LockWindupMs=400;
    double LockSlackCm=60.;
    int64 LockDamageBp=8000;
    // A basic attack whose target stands further than its range + BasicSlackCm at release misses.
    bool bBasicReach=false;
    double BasicSlackCm=30.;
    // The innate D: no hit lands on the dasher for its first DashGuardMs.
    bool bDashGuard=false;
    int64 DashGuardMs=100;
    // Everyone's innate parry (ELDCombatEntry::Parry): a ParryWindowMs window that catches one hit (no damage, no control) and
    // slows its attacker; ParryCooldownMs; a window that caught nothing leaves its owner unable to act for ParryWhiffMs.
    bool bParry=false;
    int64 ParryWindowMs=400, ParryCooldownMs=12000, ParryWhiffMs=850, ParrySlowBp=3000, ParrySlowMs=600;
    // Every damaging Q/W/E release starts its own recovery at once: no basic, skill or dash for WhiffQWMs after a Q or W, and
    // after an E until WhiffEMs past the moment it reaches the rival (its flight passes him, its landing bursts). A hit of
    // that skill ends it. An E's and a parry whiff's recovery moves at WhiffMoveBp of the walk and shows on the body.
    bool bWhiff=false;
    int64 WhiffQWMs=250, WhiffEMs=750, WhiffMoveBp=5000;
    // Cancelling the own skill windup (S, the dash, a parry) costs FeintMomentumP2 and puts the skill on FeintRecastMs.
    bool bFeint=false;
    int64 FeintRecastMs=1000, FeintMomentumP2=500;
    // A heavy move's hit, a third punch and a crit stagger a contender StaggerMs (it stands, its windup runs on) and slow it
    // StaggerSlowBp for StaggerSlowMs (never on top of another slow); at most once per StaggerGapMs per target. The stagger is
    // no control: it takes no step of the hard-control chain or budget and leaves the dash free.
    bool bStagger=false;
    int64 StaggerMs=150, StaggerSlowBp=3000, StaggerSlowMs=400, StaggerGapMs=1500;
    // E carries AcePushCm of its own and the third punch ThirdPushCm; another contender's push travels
    // base x (PushFloorBp + PushPerLostBp x missing life share), its cards growing it at most PushCardCapBp; 梭哈 grows no distance.
    bool bPush=false;
    double AcePushCm=320., ThirdPushCm=120.;
    int64 PushFloorBp=5000, PushPerLostBp=15000, PushCardCapBp=15000;
    // Every body's final max HP x HealthScaleBp.
    bool bHealth=false;
    int64 HealthScaleBp=8000;
    // The opponents' 1v1 fight brain (LDOpponentPolicy, brawl duels).
    bool bBrain=false;

    bool AnyOn() const
    {
        return bProjectile || bGroundDelay || bLock || bBasicReach || bDashGuard || bParry || bWhiff || bFeint || bStagger || bPush
            || bHealth || bBrain;
    }
};

// 打法族 (brawl.json "families"): the first pick of a brawl takes one, its three deliveries and its core card.
struct LOCKDOWN_API FLDBrawlFamily
{
    FName Id;
    FString Name;
    FName Core;
    // The Q, W and E delivery rows.
    TArray<FName> Skills;
    TArray<FName> Cards;
};

// 淫人王 build rules (docs/systems/BRAWL_MODEL.md §7; brawl.json "build", Scripts/DemoRulesets.py BUILD): what one release may
// grow to, what a build may hold and what its cards cost. The defaults are the classic rules, and only the brawl catalog
// (LDDemoRuleset::Load) changes them. Ratios bp; a count of 0 is no limit. The section's per-row skill scales are not here:
// they are compiled into the ruleset's ability rows, as the card damage and card cost shares are into its cards.
struct LOCKDOWN_API FLDBrawlBuild
{
    // A release's summed growth (梭哈, 蓄力, 亡命 …) holds at this share of its compiled package.
    int64 ReleaseGrowthCapBp = 30000;
    // What a press's further hits on a body it already struck (barrage, fan, repeat) deal (FLDCombatPress).
    int64 FollowupShareBp = 10000;
    // Every heal and shield.
    int64 SustainBp = 10000;
    // Amplifiers one release counts: the skill's own first, then the body's, then a waiting 先手铺垫 mark.
    int32 AmpsPerRelease = 0;
    // Amplifiers one skill may hold.
    int32 AmpsPerSkill = 0;
    // The damage rows build cards add to their skill. Already in the ruleset's cards (DemoRulesets.py): never applied again.
    int64 CardDamageBp = 10000;
    // The share of the usual crit bonus 手感火热's sure crit adds.
    int64 HotHandCritBp = 10000;
    // The momentum and cooldown a card adds to its skill (never its windup); amplifiers have their own share. Already in the
    // ruleset's cards too.
    int64 CardCostBp = 10000;
    int64 AmpCardCostBp = 10000;
    // Cards one host may hold: Q, W, E (the craft slots 0..2) and the body.
    static constexpr int32 BodySlot = 3;
    int32 SlotCaps[4] = {0, 0, 0, 0};
    TArray<FName> AmpCards;
    TArray<FName> BodyAmps;
    // Never offered.
    TArray<FName> BannedCards;

    // The families (empty in the classic match, whose offers never read them) and the share of brawl offers whose first card
    // comes from the picker's own (BRAWL.FamilyBias).
    TArray<FLDBrawlFamily> Families;
    int64 FamilyBiasBp = 0;

    bool IsAmp(FName Card) const { return AmpCards.Contains(Card) || BodyAmps.Contains(Card); }
    const FLDBrawlFamily* Family(FName Id) const
    {
        return Families.FindByPredicate([Id](const FLDBrawlFamily& Each) { return Each.Id == Id; });
    }
    // The family a BrawlFamily offer's option stands for.
    const FLDBrawlFamily* FamilyOfCore(FName Card) const
    {
        return Families.FindByPredicate([Card](const FLDBrawlFamily& Each) { return Each.Core == Card; });
    }
    // Whether a place can be full while the workshop still has room.
    bool HasInstallLimits() const
    { return AmpsPerSkill > 0 || SlotCaps[0] > 0 || SlotCaps[1] > 0 || SlotCaps[2] > 0 || SlotCaps[BodySlot] > 0; }
};

USTRUCT()
struct LOCKDOWN_API FLDDemoContentDefinitions
{
    GENERATED_BODY()

    UPROPERTY() FLDDemoContentIdentity Identity;
    UPROPERTY() FLDDemoContentParameters Parameters;
    UPROPERTY() FLDDemoFormulas Formulas;
    UPROPERTY() FLDDemoPolicies Policies;
    UPROPERTY() FLDDemoCharacterDefinition Character;
    UPROPERTY() TArray<FLDDemoAbilityDefinition> Abilities;
    UPROPERTY() TArray<FLDDemoStatDefinition> Stats;
    // Spec §7: the build cards, in native id order.
    UPROPERTY() TArray<FLDDemoCardDefinition> Cards;
    // The crafted skill names, in author order (an earlier row wins a specificity tie).
    UPROPERTY() TArray<FLDDemoRecipeDefinition> Recipes;
    UPROPERTY() TArray<FLDDemoMonsterDefinition> Monsters;
    UPROPERTY() TArray<FLDDemoCampPlacement> Camps;
    UPROPERTY() FLDDemoBossDefinition Boss;
    UPROPERTY() FLDDemoProgressionDefinition Progression;
    UPROPERTY() FLDDemoWorldReferences World;
    UPROPERTY() TArray<FLDDemoDisplayDefinition> Display;
    // Not authored content: the ruleset's combat switches (all off outside the brawl catalog; LDDemoRuleset::Load).
    FLDBrawlCombat Combat;
    // Likewise the ruleset's build rules (the classic ones outside the brawl catalog).
    FLDBrawlBuild Build;

    // #198: the point-bought stats in their design order 体格, 脸皮, 力道, 脑力, 身手 (ascending native id). Stats itself is
    // id-sorted like every catalog list; every per-stat array (build points, AllocatePoints counts, received points, owner
    // view rows, UI rows, AI ties) is indexed in this order.
    TArray<const FLDDemoStatDefinition*> StatsInDesignOrder() const;
    // Index of StatId in StatsInDesignOrder, or INDEX_NONE.
    int32 StatDesignIndex(const FString& StatId) const;
    // The display row of a content id (the first one, ids compared without case), or null. The interface names things
    // through this table many times per build and per painted label; game thread only.
    const FLDDemoDisplayDefinition* FindDisplay(const FString& Id) const;
    // The card or ability row of a content id (ids compared without case, like FString ==), or null.
    const FLDDemoCardDefinition* FindCard(FStringView Id) const;
    const FLDDemoAbilityDefinition* FindAbility(FStringView Id) const;

private:
    // Row of each display id, built on the first lookup of a table of DisplayIndexedRows rows. Not part of the content.
    mutable TMap<FString, int32> DisplayIndex;
    mutable int32 DisplayIndexedRows = INDEX_NONE;
};
