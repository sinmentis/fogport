#pragma once

#include "CoreMinimal.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDCaptureTypes.h"
#include "Vision/LDViewTypes.h"
#include "Development/LDProgressionRules.h"
#include "World/LDFieldPacing.h"

class FLDDemoContentSnapshot;

// Pure opponent strategy over one already-published, authorized read copy (docs/systems/OPPONENT_AI.md §6).
// It never reads a world, actor, clock or hidden state: the server adapter fills the frame from the
// same owner, observation and public projections a human player receives, then submits each intent to its
// owning domain, which revalidates everything at its own commit point.

enum class ELDOpponentMode : uint8
{
    Stopped, DeadWaiting, Disengage, DefendOrHold, Choose, Engage, Contest, Farm, Explore,
    // D26: going for a 天降外卖; not a contest of the circle, so a stop-loss exit from it never counts against the capture.
    Airdrop,
    // P6 spec §10.3: going for a live mini flag or the arena (10, the retired PK mode, is reserved).
    Objective = 11
};

// Bounded diagnostic cause of a decision; never a coordinate or private source.
enum class ELDOpponentReason : uint8
{
    // The final (App Spec §2.2): CarryEmblem walks the own emblem to the gate and channels there, TakeEmblem goes for the
    // emblem on the ground, ChaseCarrier hunts a rival carrier (his visible body or his public marker), AmbushGate waits
    // at the gate for a carrier closer to it, ContestCapture sprays in (or waits by) the turf.
    None, Stopped, ProviderUnavailable, DeadWaiting, Recover, CarryEmblem, TakeEmblem, ChooseOffer,
    EngageTarget, ContestCapture, FarmCamp, Explore, NoLegalTarget,
    TargetSuppressed, ChaseCarrier, AmbushGate, ContestAirdrop, HuntLeader, AvoidBoss,
    // P6 spec §10.3: a live mid-field objective within reach (19-23, the retired PK reasons, are reserved).
    ContestObjective = 24,
    // #305 spec §11.3: a seen, still stocked delivery locker within reach, and the visible second-hand dealer.
    OpenLocker, ChaseDealer,
    // A rest on the city map: once nothing is left to build, the body walks toward the camp it would farm first, which is
    // where its next field life stands.
    RestRoam,
    // A visible rival stronger on both health bars is stepped away from instead of fought.
    AvoidStronger,
    // Phase 2D: a visible point orb (属性回血球) worth more than the farm.
    TakeOrb
};

enum class ELDOpponentSourceSlot : uint8 { Q, W, E, Dash };

// One Q/W/E skill of the own build: a crafted delivery row (craft_<slot>_<delivery>) in its slot.
struct FLDOpponentActive
{
    FString DefinitionId;
    // 0 = Q, 1 = W, 2 = E.
    uint8 Slot = 0;
    // The slot is set to 非攻击 (SetNonAttack).
    bool bNonAttack = false;
};

// A visible enemy warning (a ground point, trap, cone or camp telegraph) about to resolve: its footprint and remaining time.
struct FLDOpponentWarning
{
    FGuid Handle;
    FVector CentreCm = FVector::ZeroVector;
    FVector Heading = FVector::ForwardVector;
    double RadiusCm = 0, LengthCm = 0, AngleDegrees = 0;
    int64 RemainingMs = 0;
    // For logs only: the public look of a pending ground or projectile warning, or cast_<ability> for a cast cue.
    FName Source;
};

// 淫人王 step 2, the duel brain: one visible attack of an enemy contender that will land on the own body if it stands still
// (LDOpponentFrame::ReadDuelThreats). Built only in a brawl duel from public cues, flights and warnings; never a hidden fact.
enum class ELDOpponentDuelThreatKind : uint8 { Lock, Flight, Line, Area, Basic };
struct FLDOpponentDuelThreat
{
    // Stable while the cue, flight or warning lasts (the reaction draw and the answer memory key on it).
    FGuid Handle;
    ELDOpponentDuelThreatKind Kind = ELDOpponentDuelThreatKind::Area;
    // The caster's foot (Lock, Basic, Line and a Flight's launch point) or the footprint's centre (Area).
    FVector OriginCm = FVector::ZeroVector;
    FVector Heading = FVector::ForwardVector;
    // Lock and Basic: the reach past which it misses (with the brawl's slack); Line and Flight: length and half width
    // (the own body's radius included); Area: unused (Warning holds the footprint).
    double ReachCm = 0, WidthCm = 0;
    // Authority ms the cue began (its reaction clock starts there); -1 when only the moment it was first seen is known.
    int64 StartAtMs = -1;
    // Ms until it lands on the own foot (windup left, plus the flight to the own body).
    int64 ImpactInMs = 0;
    // A third punch or a heavy move (worth a parry rather than a walk).
    bool bHeavy = false;
    // A cast still winding up: its ability (FLDObservedUnitView::ActionAbility), 0 for a flight, a basic or an area.
    uint8 Ability = 0;
    // Area only: the warning it reads.
    FLDOpponentWarning Warning;
};

// One bound active source exactly as the authority's availability read reports it; no second cooldown.
struct FLDOpponentSource
{
    ELDOpponentSourceSlot Slot = ELDOpponentSourceSlot::Q;
    FString DefinitionId;
    bool bReady = false;
    // The authority's current reach of this active (the innate dash distance with held boosts); never recomputed.
    int32 RangeCm = 0;
    // The momentum its release would take now, as the own combat view reports it (a crafted skill's build cards included).
    int64 MomentumCostP2 = 0;
    // blink_back: the skill cools down, yet the own view keeps its key pressable because its release's window is open; a
    // press dashes back to what that release left.
    bool bBlinkBack = false;
};

// A Q/W/E skill as the own build makes it (LDOpponentPolicy::EffectiveActive): the delivery blank's target, windup, element and
// values at the own level with its installed build cards composed in.
struct FLDOpponentActiveTerms
{
    bool bCrafted = false;
    FLDDemoTargetDefinition Target;
    int64 WindupMs = 0;
    ELDDemoSkillElement Element = ELDDemoSkillElement::None;
    uint32 VocabMask = 0;
    FLDDemoAbilityValues Values;
    // 势大力沉: the flight damage a directional skill's speed above its slot's blank adds to its hits (bp,
    // FLDCombatActiveTerms::KineticDamageBp).
    int64 KineticDamageBp = 0;
    // 连珠炮 (Phase 2E): the shots of its barrage (0 none), the share each follow-up deals and the window they fire over
    // (FLDCombatActiveTerms).
    int32 BarrageShots = 0;
    int64 BarrageScaleBp = 0;
    int64 BarrageWindowMs = 0;
};

// The points the own build allocated to one catalog stat.
struct FLDOpponentStatPoints
{
    FString StatId;
    int32 Points = 0;
};

// One owned card (copies are separate cards): its serial, definition and, once installed, its target (a Q/W/E skill for a
// build card, the dash or the body for a passive).
struct FLDOpponentCard
{
    uint16 Serial = 0;
    FString DefinitionId;
    ELDCardTargetKind TargetKind = ELDCardTargetKind::None;
    FString TargetActive;
    ELDDemoElement Element = ELDDemoElement::None;
    bool IsInstalled() const { return TargetKind != ELDCardTargetKind::None; }
};

// The current card offer of the own view.
struct FLDOpponentCardOffer
{
    FGuid OfferId;
    uint64 OfferRevision = 0;
    TArray<FString> Options;
};

// 战斗个性 (OPPONENT_AI.md): the combat archetype a seat plays for the whole match. It only moves the strategy's own
// thresholds (LDOpponentPolicy::PersonaTerms); it grants no information, statistic or cooldown.
enum class ELDOpponentPersona : uint8 { Balanced, Berserker, Survivor, Opportunist, Hunter, Count };

// One decision's explanation for DEV traces (LD_AI_SAMPLE at Verbose): what was weighed and what the body believed.
struct FLDOpponentTrace
{
    // The errands ChooseErrand weighed as kind:rate pairs (XP-equivalent per ms; the farm is kind 255).
    TArray<TPair<uint8, double>, TInlineAllocator<10>> Errands;
    // The dossier's win chance (bp) against the nearest visible rival contender; -1 with none in sight.
    int32 NearestWinBp = -1;
    // The own health lost per ms lately (ObserveThreats) and the seconds it lasts at that rate; -1 when unhurt.
    double HurtPerMs = 0;
    int32 LastsMs = -1;
    // This decision began an early retreat (预判撤退 / 对拼中止损).
    bool bBailed = false;
};

// 淫人王 step 2: a brawl roster opponent's duel terms (LDBrawlRoster flaws, the ring it stands in, its innate parry). bOn
// only in a brawl with DUEL.Brain on; everything else ignores it.
enum class ELDOpponentDuelFlaw : uint8 { None, EdgeChase, PredictableRoute, EarlyDash, StaysHome, FixedParry, DrySpell };
// The play families of the roster (LDBrawlRoster order).
enum class ELDOpponentDuelFamily : uint8 { Fists, Push, Element, Zone, Counter, Tempo };
struct FLDOpponentDuel
{
    bool bOn = false;
    ELDOpponentDuelFamily Family = ELDOpponentDuelFamily::Fists;
    ELDOpponentDuelFlaw Flaw = ELDOpponentDuelFlaw::None;
    int64 FlawMs = 0;
    int64 ReactionMeanMs = 300, ReactionSdMs = 80;
    int32 MissBp = 0;
    double PreferCm = 150;
    // The own ring's ball is live (the public board): outside it nobody can act, so the body waits where it stands.
    bool bLive = true;
    // The ring (public static geometry and its live boundary); RingRadiusCm 0 when the body stands in none.
    FVector RingCentreCm = FVector::ZeroVector;
    double RingRadiusCm = 0;
    // The innate parry (DUEL.Parry): whether the ruleset has it, when it is ready, its window; the own action lock.
    bool bParry = false;
    int64 ParryReadyAtMs = 0, ParryWindowMs = 0, ActLockUntilMs = 0;
    // Whether the rails are down (the whole edge is out); RingRadiusCm is then the boundary DuelEdgeLeadMs ahead.
    bool bRailsDown = false;
    // How often it goes in on an open rival, and bluffs with a windup it cuts short (bp); whether the ruleset has the feint
    // (DUEL.Feint) and its momentum price; the own skill windup running now (0: none).
    int32 PunishBp = 0, FeintBp = 0;
    bool bFeint = false;
    int64 FeintCostP2 = 0, WindupFromMs = 0, WindupUntilMs = 0;
    // The decision cadence a duel runs at (the reaction draw takes off half of it).
    int64 TickMs = 100;
};

// The AI's own authorized projection: owner life, progression and source readiness.
struct FLDOpponentSelf
{
    FGuid ContenderId;
    ELDLifePhase Phase = ELDLifePhase::Unspawned;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
    // The own roster seat (its ground states are its own; 255 = unknown).
    uint8 Seat = 255;
    // DEV A/B only (-LDAILegacySeats / -LDAITacticsOff, OPPONENT_AI.md「同场对照」): the LDOpponentTactic bits this seat plays
    // without; all of them is the strategy as it stood before the 2026-12 AI-intelligence work. Always 0 outside DEV telemetry.
    uint32 TacticsOff = 0;
    // 战斗个性: drawn by the controller at bind (a spread over the roster); the policy never draws it.
    ELDOpponentPersona Persona = ELDOpponentPersona::Balanced;
    int64 HpP2 = 0;
    int64 MaxHpP2 = 0;
    int64 MomentumP2 = 0;
    int64 MaxMomentumP2 = 0;
    // M-12 auto-empower, from the own combat view (the bar's mark and host the owner's HUD shows): the bar an empowered
    // action needs (0 while the experiment is off) and the host entry it applies to.
    int64 EmpowerThresholdP2 = 0;
    ELDCombatEntry EmpowerHost = ELDCombatEntry::None;
    FLDProjectedAttributes Attributes;
    // Authority ms at which the next basic AttackStart may begin; at or before now when ready.
    int64 BasicReadyAtMs = 0;
    // Authority ms until which authorized control blocks voluntary movement; at or before now when free.
    int64 MoveBlockedUntilMs = 0;
    bool bChanneling = false;
    uint64 BuildRevision = 0;
    uint8 Level = 1;
    TArray<FLDOpponentActive> Actives;
    // One row per stat, in the stats' design order (FLDDemoContentDefinitions::StatsInDesignOrder).
    TArray<FLDOpponentStatPoints> StatPoints;
    int64 UnspentPoints = 0;
    // Spec §3.13: the own rest shop (paid from UnspentPoints).
    FLDShopView Shop;
    // Owned cards by serial, the level's card capacity and the current card offer.
    TArray<FLDOpponentCard> Cards;
    int32 CardCapacity = 0;
    TOptional<FLDOpponentCardOffer> CardOffer;
    TArray<FLDOpponentSource> Sources;
    // #153: this adapter's own server-random opening timing (drawn once per match, never a hidden fact): the authority
    // ms from which it makes its countdown build decisions.
    int64 OpeningPickAtMs = 0;
    // D3: the own personal commission (owner view only; Phase None when none was given).
    FLDCommissionView Commission;
    // Review1-C: how many whole levels the own level stands below the median of the contenders in the match (the catch-up XP
    // rule's gap, ALDGrowthDirector::LevelsBehindMedian).
    int32 LevelsBehind = 0;
    // 淫人王 step 2: the duel brain's terms (off outside a brawl).
    FLDOpponentDuel Duel;
};

// Public match state shared with every participant; a sprayer never carries a position.
// Phase 2F: one turf -> gate route pair of the final (static map geometry, LDFieldEscort::FRoutePair's points).
struct FLDOpponentRoute
{
    TArray<FVector> Main;
    TArray<FVector> Side;
};

struct FLDOpponentPublicMatch
{
    ELDMatchPhase Phase = ELDMatchPhase::Faulted;
    int64 NowMs = 0;
    // The public match start (FLDPublicMatchView::StartedAtMs, the opening rest R0 begins).
    int64 StartedAtMs = 0;
    // #198: the public timeline (its build stage is LDProgression::StageForPublic(Phase, Timeline)) and the field
    // progress T at NowMs; #97 camp growth stages count T.
    FLDTimelineView Timeline;
    int64 FieldNowMs = 0;
    // 淫人王: the public board's stage and round (255: not a brawl).
    uint8 BrawlStage = 255;
    uint8 BrawlRound = 0;
    LDProgression::EMatchStage BuildStage() const
    {
        const LDProgression::EMatchStage Shared = LDProgression::StageForPublic(Phase, Timeline);
        return BrawlStage == 255 || Shared == LDProgression::EMatchStage::Closed ? Shared : LDProgression::StageForBrawl(BrawlStage);
    }
    // D26: the public point of the current airdrop while it is announced or on the ground; None otherwise.
    FName AirdropPOI;
    bool bAirdropLanded = false;
    // APP_SPEC §2.1: the running hotspot, the 悬赏 target and the 烫手山芋 holder (public by the hotspot's rule).
    ELDDailyModifier Daily = ELDDailyModifier::None;
    // 终局狂潮: the final's second hotspot (FLDDailyView::SecondaryActive), ruling beside Daily.
    ELDDailyModifier DailySecondary = ELDDailyModifier::None;
    bool HasDaily(ELDDailyModifier Modifier) const { return LDPacing::DailyHas(Daily, DailySecondary, Modifier); }
    // The last vote's result (in a rest: the coming segment's hotspot), for Phase 2B's hotspot card weights.
    ELDDailyModifier DailyVoted = ELDDailyModifier::None;
    FGuid Bounty;
    FGuid PotatoHolder;
    // 连体婴: every rope holding now (FLDDailyView::Tethers).
    TArray<FLDDailyTetherView> Tethers;
    // #198 outer §5: the camps whose public marker is open (revealed and not yet taken) now.
    TArray<FName> MarkedCamps;
    // D27: the public 上热搜 notice; Leader invalid when nobody is named.
    FGuid Leader;
    uint8 LeaderLevel = 0;
    FVector LeaderCircleCentreCm = FVector::ZeroVector;
    // Phase 2D: the leader's public bounty pool (its killer takes it, clamped to REWARD.BountyPoints..BountyMaxPoints).
    uint8 LeaderBountyPool = 0;
    // P6 spec §10.3 / Phase 2B: the public mid-field objective rows of the segment (F1's two flags, the arena, the F3
    // escort), as every participant reads them.
    TArray<FLDObjectiveView> Objectives;
    // Turf Rush (App Spec §2.2), final field only, exactly as every participant's HUD reads it: the turf circle, its state
    // and every contender's spray on it, the full spray time, the delivery gate and the wave's emblem (a carrier's at his
    // last public marker, which never makes his body visible or targetable). TurfRadiusCm is 0 outside the final.
    ELDCircleState TurfState = ELDCircleState::NotOpen;
    FVector TurfCentreCm = FVector::ZeroVector;
    double TurfRadiusCm = 0;
    TArray<FLDSprayView> Sprays;
    int64 SprayMs = 0;
    TArray<FLDDeliveryGateView> Gates;
    TArray<FLDEmblemView> Emblems;
    // The public room roster's contender ids (FLDLobbyView members), as every participant's HUD reads them; the adapter reads
    // it in a rest, where visible contender units outside it are shared training dummies (LDHUD::ObservedContenderName).
    TArray<FGuid> Roster;
    // Phase 2F 终局 (APP_SPEC §2.2), public static geometry and rules every participant can know: the turf -> gate main and
    // side routes (ALDGameMode::GetFinalRoutes, one row per gate; Side empty when the streets give none), the 加速带 pads
    // (FLDShowdownView::BoostPadsCm) and their step radius, the delivery read time and the final's end.
    TArray<FLDOpponentRoute> FinalRoutes;
    TArray<FVector> BoostPadsCm;
    double BoostRadiusCm = 0;
    int64 DeliverMs = 0;
    int64 ShowdownEndsAtMs = 0;
};

enum class ELDOpponentUnitKind : uint8 { Contender, CampMember };

// One currently authorized visible unit. Handles are observer-local and fresh per visibility interval.
struct FLDOpponentUnit
{
    FGuid Handle;
    uint32 Epoch = 0;
    ELDOpponentUnitKind Kind = ELDOpponentUnitKind::Contender;
    FGuid ContenderId;
    FString MonsterId;
    FVector FootCm = FVector::ZeroVector;
    // The support height sight measures it at; unset falls back to FootCm.Z.
    TOptional<double> SightGroundZ;
    // Unset when the field is not authorized or not applicable; never a guessed zero.
    TOptional<int64> HpP2;
    TOptional<int64> MaxHpP2;
    bool bReturning = false;
    bool bProtected = false;
    // The element it visibly holds (ELDCombatElement from its public statuses; 0 = none or not authorized).
    uint8 HeldElement = 0;
    // Spec §11.3: the visible second-hand dealer (its public look).
    bool bPeddler = false;
    // Phase 2F (final and F3 only): how far behind this visible contender, on the own body's line through his foot, the
    // static street (a wall, a rail) stops a push; unset when nothing stands within the probe. Static map geometry only.
    TOptional<double> WallBehindCm;
    // 淫人王 step 2 (read in a brawl duel): its parry window is open (the public ReflectWindow cue), and a root or stun holds it.
    bool bDuelStance = false;
    bool bDuelControlled = false;
    // It stands open after an E or a parry that caught nothing (the public DuelOpen cue), it is being pushed (Shoved), and the
    // skill it winds up now with the time left to its release (the public cast cue; 0 none).
    bool bDuelOpen = false;
    bool bShoved = false;
    uint8 DuelCast = 0;
    int64 DuelCastLeftMs = 0;
};


// A public ground state in sight (spec §13): its kind (ELDGroundStateKind), footprint and whether an enemy owns it.
struct FLDOpponentGround
{
    uint8 Kind = 0;
    FLDObservedGroundState View;
    bool bEnemy = false;
};

// Sign-up and service places are carried only by rest frames, not the field POI list.
// Locker (#305): a delivery locker that is out now (the public match view); never a static place.
// RecoveryOrb: a visible recovery pack from a camp clear or map pickup.
// 7 (the retired PK sign-up) is reserved.
enum class ELDOpponentPOIKind : uint8 { Spawn, Camp, Capture, Dorm, Airdrop, MiniFlag, Locker, RecoveryOrb = 8, PointOrb = 9 };

// Static public place from the approved world and content; never a live occupancy fact.
struct FLDOpponentPOI
{
    FName Id;
    ELDOpponentPOIKind Kind = ELDOpponentPOIKind::Spawn;
    FName SurfaceId;
    FVector FootCm = FVector::ZeroVector;
    // The support height sight measures it at; unset falls back to FootCm.Z.
    TOptional<double> SightGroundZ;
    // Camps only.
    FString MonsterId;
    ELDDemoCampTier Tier = ELDDemoCampTier::Low;
    // Lockers only: Phase 2B's cold-zone locker (FLDLockerView::bCold).
    bool bColdLocker = false;
};

enum class ELDOpponentOrderKind : uint8 { None, MoveGround, AttackUnit, Action };
enum class ELDOpponentOrderStatus : uint8 { None, Pending, Active, Completed, Failed, Cancelled };

// The AI's own latest spatial order as its order receipts report it.
struct FLDOpponentOrder
{
    ELDOpponentOrderKind Kind = ELDOpponentOrderKind::None;
    ELDOpponentOrderStatus Status = ELDOpponentOrderStatus::None;
    FName POI;
    FGuid Handle;
    uint32 Epoch = 0;
    bool IsLive() const { return Status == ELDOpponentOrderStatus::Pending || Status == ELDOpponentOrderStatus::Active; }
};

struct FLDOpponentDecisionFrame
{
    uint32 Generation = 0;
    uint32 ViewRevision = 0;
    FLDOpponentSelf Self;
    FLDOpponentPublicMatch Public;
    TArray<FLDOpponentUnit> Units;
    // Visible enemy warnings (issue #287 spec §13 dodging).
    TArray<FLDOpponentWarning> Warnings;
    // 淫人王 step 2: a brawl duel's visible attacks on the own body (empty outside one).
    TArray<FLDOpponentDuelThreat> DuelThreats;
    // Public ground states in sight (spec §13: never stand in an enemy's).
    TArray<FLDOpponentGround> Grounds;
    TArray<FLDOpponentPOI> POIs;
    FLDOpponentOrder Order;
    // Turf Rush: complete-path lengths from the current pose to the turf centre and to the delivery gate, when the world
    // answered (refreshed about once a second).
    TOptional<double> CapturePathCm;
    TOptional<double> GatePathCm;
    // A build request awaits its final receipt; no second build change is proposed meanwhile.
    bool bBuildChangeInFlight = false;
    // B01 T03-02: a visible camp member that walls off the own kept walk with no way round it (its handle and epoch);
    // invalid otherwise. The policy fights through it.
    FGuid WallingHandle;
    uint32 WallingEpoch = 0;
};

// Walk: the body's own walking, refused for its ground or path from where it stands (#160); fingerprinted by that spot.
// Build: one build command (a delivery placed or changed, a card pick, skip, install or uninstall, a point allocation, a
// final mod, or a rest service: shop purchase, respec), keyed by its kind and subject.
enum class ELDOpponentFailure : uint8 { Path, Engagement, Activation, Build, Walk };

struct FLDOpponentRetryKey
{
    ELDOpponentFailure Category = ELDOpponentFailure::Path;
    FName POI;
    FGuid Target;
    uint8 Slot = 0;
    bool operator==(const FLDOpponentRetryKey& Other) const
    {
        return Category == Other.Category && POI == Other.POI && Target == Other.Target && Slot == Other.Slot;
    }
};

enum class ELDOpponentBodyKind : uint8 { None, Keep, Stop, MoveGround, AttackUnit, Activate };

struct FLDOpponentBodyIntent
{
    ELDOpponentBodyKind Kind = ELDOpponentBodyKind::None;
    FName POI;
    FGuid Handle;
    uint32 Epoch = 0;
    ELDOpponentSourceSlot Source = ELDOpponentSourceSlot::Q;
    ELDDemoTargetMode TargetMode = ELDDemoTargetMode::Self;
    FVector Direction = FVector::ZeroVector;
    // GroundPoint activations: the requested zone centre (#147 active_quick_meeting). A MoveGround without a POI: the
    // ground point clicked, on Surface.
    FVector Point = FVector::ZeroVector;
    // A MoveGround to Point: the walkable surface it is on (the surface of a registered public place); None otherwise.
    FName Surface;
    // Failure memory of MoveGround, AttackUnit and Activate; the final receipt settles against it.
    FLDOpponentRetryKey Key;
};

// Build commands, as a player sends them. ShopBuy: spec §13 rest shop purchase of shelf slot Slot (or the build-card offer)
// of stock OfferRevision. PickCard: a card of the current card offer (installed on its place when a slot is free); InstallCard:
// an owned card into a free slot; DEV build evaluation also skips offers and takes cards off. SetDelivery: the crafted
// delivery row Option into Slot (an empty unlocked slot, or a change of the held delivery).
enum class ELDOpponentBuildKind : uint8
{
    None, AllocatePoints, ShopBuy, Respec, PickCard, InstallCard, SkipCards, UninstallCard, SetDelivery, SetNonAttack,
    SellCard, TradeCards
};

struct FLDOpponentBuildIntent
{
    ELDOpponentBuildKind Kind = ELDOpponentBuildKind::None;
    // PickCard / SkipCards: the offer; PickCard: the option; SetDelivery: the delivery row and Slot 0..2; SetNonAttack: Slot
    // and the toggle (bNonAttack).
    FGuid OfferId;
    uint64 OfferRevision = 0;
    FString Option;
    uint8 Slot = 0;
    bool bNonAttack = false;
    // AllocatePoints: one count per stat, in the stats' design order.
    TArray<uint8> PointCounts;
    // PickCard: the offer (OfferId/OfferRevision) and the card (Option); InstallCard: the owned card. Both carry the target.
    uint16 CardSerial = 0;
    ELDCardTargetKind CardTarget = ELDCardTargetKind::None;
    FString TargetId;
    ELDDemoElement Element = ELDDemoElement::None;
    // SellCard / TradeCards: the distinct library cards given up.
    TArray<uint16> Serials;
    FLDOpponentRetryKey Key;
};

// Phase 2F 终局 AI telemetry (OPPONENT_AI.md「终局遥测」): a final or F3 decision the controller logs as LD_AI_* lines. Never a
// hidden fact: every field comes from the decision frame.
//   ChannelRush: a rival reads at the gate and the own walk in (EtaMs) beats his remaining read (RemainMs): rushing in.
//   ChannelLate: it does not; the body gives the read up (back to the turf).
//   ChannelBreak: an interrupt (Slot: a stun, or a push, pull or swap forecast to break the read) cast at the reading carrier.
//   ReserveHeld: the 打断底牌 (Slot) was kept back from an ordinary cast while a rival carries the prize.
//   Detour: the body turned onto Route (1 the side route); Cause 0 a carrier blocked by Count rivals on the main route,
//   1 a body heading for the gate past Count bodies brawling on the main route's own stretch.
//   Ambush: a creation (Slot) laid at PointCm, Cause 0 the routes' fork, 1 the main route's gate mouth, 2 the side's.
//   RouteIntercept: walking to PointCm on the carrier's route, ahead of his estimated place.
//   DeadEmblem: the prize cannot reach its gate before it expires or the final ends (EtaMs vs RemainMs): given up.
//   StallGuard: the carrier walks straight for the gate before the 8 s stall overheat (EtaMs: ms without progress).
enum class ELDOpponentFinalEvent : uint8
{
    ChannelRush, ChannelLate, ChannelBreak, ReserveHeld, Detour, Ambush, RouteIntercept, DeadEmblem, StallGuard
};

struct FLDOpponentFinalNote
{
    ELDOpponentFinalEvent Event = ELDOpponentFinalEvent::ChannelRush;
    bool bEscort = false;
    uint64 Serial = 0;
    FGuid Carrier;
    ELDOpponentSourceSlot Slot = ELDOpponentSourceSlot::Q;
    int64 EtaMs = -1;
    int64 RemainMs = -1;
    uint8 Route = 0;
    uint8 Cause = 0;
    int32 Count = 0;
    FVector PointCm = FVector::ZeroVector;
};

struct FLDOpponentDecision
{
    ELDOpponentMode Mode = ELDOpponentMode::Stopped;
    ELDOpponentReason Reason = ELDOpponentReason::None;
    FLDOpponentBodyIntent Body;
    FLDOpponentBuildIntent Build;
    TArray<FLDOpponentFinalNote> Notes;
    FLDOpponentTrace Trace;
    // 淫人王 step 2: open the innate parry now (the controller asks Combat; the body intent goes on beside it).
    bool bDuelParry = false;
    // The duel brain's answer this decision, for LD_AI_DUEL: 0 none, 1 walked out, 2 dashed, 3 parried, 4 early dash (flaw),
    // 5 too late to answer; and the threat's kind.
    uint8 DuelAnswer = 0;
    uint8 DuelThreat = 0;
    // Cut the own skill windup short now (a feint; the controller asks Combat).
    bool bDuelFeint = false;
};

// What a domain's final answer to one intent teaches the failure memory (OPPONENT_AI.md §3.3).
// TargetLost covers TargetUnavailable/TargetDied: the unit is dropped, never chased to its last position.
enum class ELDOpponentOutcome : uint8 { Succeeded, Failed, TargetLost };

// Bounded failure memory (§6.5): attempts include the first, the wait doubles up to the cap, and an
// exhausted key stays suppressed until the caller's condition fingerprint changes. Ordinary frames,
// revisions caused by the AI itself and cache expiry never refund attempts.
class LOCKDOWN_API FLDOpponentRetryLedger
{
public:
    // #97: path and engagement keys for every public place of the larger world.
    static constexpr int32 Capacity = LDObservation::MaxUnits;
    bool CanAttempt(const FLDOpponentRetryKey& Key, uint64 Fingerprint, int64 NowMs) const;
    bool IsSuppressed(const FLDOpponentRetryKey& Key, uint64 Fingerprint) const;
    void RecordFailure(const FLDOpponentRetryKey& Key, uint64 Fingerprint, int64 NowMs, const FLDDemoAIParameters& AI);
    void Suppress(const FLDOpponentRetryKey& Key, uint64 Fingerprint);
    void RecordSuccess(const FLDOpponentRetryKey& Key);
    void Reset() { Entries.Reset(); }
    int32 Num() const { return Entries.Num(); }

private:
    struct FEntry
    {
        FLDOpponentRetryKey Key;
        uint64 Fingerprint = 0;
        int64 Attempts = 0;
        int64 RetryAtMs = 0;
        bool bSuppressed = false;
        uint64 Order = 0;
    };
    const FEntry* Find(const FLDOpponentRetryKey& Key) const;
    FEntry& FindOrAdd(const FLDOpponentRetryKey& Key, uint64 Fingerprint);
    TArray<FEntry> Entries;
    uint64 NextOrder = 0;
};

struct FLDOpponentVisit
{
    FName POI;
    int64 VisitedAtMs = 0;
};

// Lead aim (LDOpponentPolicy::LeadPoint): one visible unit's last sighting (its handle and epoch of this visibility interval)
// and the velocity two sightings of that interval show; a unit out of sight is forgotten.
struct FLDOpponentSighting
{
    FGuid Handle;
    uint32 Epoch = 0;
    FVector FootCm = FVector::ZeroVector;
    int64 AtMs = -1;
    FVector VelocityCm = FVector::ZeroVector;
};

// Threat dossier (OPPONENT_AI.md「威胁档案」): what the own body has seen one rival contender do to it this match, kept across
// visibility intervals and lives (a human remembers who hurt him). Only the own health drops while that rival stood in its
// acquisition radius and nothing else could have hit it (no camp member near, no Boss in sight) are counted, split among the
// rivals then near; ExposureMs is the time any rival stood that near. Never a hidden fact: the own health and the own sight.
// The 2026-12 AI-intelligence tactics, one bit each (FLDOpponentSelf::TacticsOff turns them off for a DEV A/B seat).
namespace LDOpponentTactic
{
    constexpr uint32 Dossier = 1u << 0;      // 威胁档案 win chance and its open / avoid gates
    constexpr uint32 DashReserve = 1u << 1;  // 冲刺预留
    constexpr uint32 FinishLast = 1u << 2;   // 残血收尾
    constexpr uint32 RecoverFarm = 1u << 3;  // 恢复中清野
    constexpr uint32 TurnFight = 1u << 4;    // 回头拼
    constexpr uint32 FinalRegroup = 1u << 5; // 终局重整
    constexpr uint32 WalkFirst = 1u << 6;    // 走位优先
    constexpr uint32 Focus = 1u << 7;        // 集火
    constexpr uint32 StunFirst = 1u << 8;    // 先控后打
    constexpr uint32 DangerMemory = 1u << 9; // 危险记忆
    constexpr uint32 MainHost = 1u << 10;    // 主技能
    constexpr uint32 Poke = 1u << 11;        // 顺手输出
    constexpr uint32 Foresight = 1u << 12;   // 预判撤退 and 对拼中止损
    constexpr uint32 Grudge = 1u << 13;      // 记仇
    constexpr uint32 Persona = 1u << 14;     // 战斗个性 (off: every seat plays Balanced)
    constexpr uint32 All = (1u << 15) - 1;
}

struct FLDOpponentDossier
{
    FGuid Contender;
    double DamageP2 = 0;
    double ExposureMs = 0;
    // Where and when he was last seen (a rival out of sight is still remembered).
    FVector LastSeenCm = FVector::ZeroVector;
    int64 LastSeenMs = -1;
    // His visible health and pool when last seen (unset: not shown).
    int64 LastSeenHpP2 = -1;
    int64 LastSeenMaxHpP2 = -1;
    // 记仇: the run of hits he was last blamed for (its first and latest sample), how often the own body died within
    // GrudgeBlameMs of one, and the fastest such kill as own pool per ms (0: never).
    int64 StreakStartMs = -1;
    int64 LastHurtMs = -1;
    int32 Kills = 0;
    double KillPerMs = 0;
};

// 淫人王 step 2: the duel brain's memory of one life (LDOpponentPolicy duel branch).
struct FLDOpponentDuelMemory
{
    struct FSeen
    {
        FGuid Handle;
        int64 ReactAtMs = 0;
        int64 LastSeenMs = 0;
        bool bIgnored = false;
        bool bAnswered = false;
    };
    // The visible attacks seen lately (at most MaxSeen) and when the body reacts to each.
    static constexpr int32 MaxSeen = 24;
    TArray<FSeen> Seen;
    // The foe this life fights, where and when it was last seen, when it last dashed and last stood in a parry window.
    FGuid Foe;
    FVector FoeLastCm = FVector::ZeroVector;
    int64 FoeLastAtMs = -1, FoeDashAtMs = -1, FoeStanceAtMs = -1;
    // dry_spell: the casts are out until DryUntilMs; bDryArmed while the bar can pay a skill again.
    int64 DryUntilMs = -1;
    bool bDryArmed = true;
    // stays_home: the spot it holds this life.
    FVector HomeCm = FVector::ZeroVector;
    bool bHome = false;
    // Since when the rival has kept out of reach of that spot (-1: he is near it).
    int64 HomeFarSinceMs = -1;
    // Since when the rival has been there to fight (a ball's start), and the own last Q/W/E: a ranged family steps back for
    // DuelKiteMs after a cast and comes in to punch for momentum in between.
    int64 FightSinceMs = -1, CastAtMs = -1;
    // The rival's present open moment: since when, whether this body takes it (one draw each) and when it has seen it.
    int64 FoeOpenSinceMs = -1, PunishAtMs = -1;
    bool bPunish = false;
    int64 FoeShovedAtMs = -1;
    // The skill the rival was last seen winding up and when it was due to leave his hand (a windup gone before is a feint).
    uint8 FoeCast = 0;
    int64 FoeCastEndsAtMs = -1;
    // The own bluff: the cast under way is one, when the last was thrown or considered; the last own ground skill.
    bool bFeint = false;
    int64 FeintRollAtMs = -1, GroundAtMs = -1;
    // early_dash: the foe's current approach was answered with the dash already.
    bool bApproachDashed = false;
    // The ground point of the last duel walk sent (a near repeat keeps that walk instead of re-sending it).
    FVector WalkCm = FVector::ZeroVector;
    // The next moment a seen attack comes due for its reaction (the controller decides then); -1 none.
    int64 WakeAtMs = -1;
};

// Strategy-only memory: never a second body, cooldown or camp table.
struct FLDOpponentPolicyState
{
    uint32 Generation = 0;
    uint32 Life = 0;
    ELDOpponentMode Mode = ELDOpponentMode::Stopped;
    bool bRecovering = false;
    // The public place this recovery escapes toward; kept while it still leads away from visible threats.
    FName RetreatPOI;
    // D26 (#160): the walk to RetreatPOI steps away from the Boss and continues while the Boss stays in sight, so the
    // body does not turn back at the edge of the Boss's band and flip between the escape and its errand.
    bool bEscapingBoss = false;
    // The recovery orb or airdrop a healthy body went for: it keeps that errand while it still wants it, and keeps a live
    // walk there when the point drops out of sight, instead of flipping to the other pickup at every decision.
    FName PickupPOI;
    // B01 M-12: since when a ready auto-empower host has been kept below the threshold (-1: not kept).
    int64 EmpowerHoldSinceMs = -1;
    // #160: the goal of the last walk navigation refused for its ground or path; a different refused goal from the
    // same standing point counts against the body's own walking.
    FLDOpponentRetryKey LastRefusedWalk;
    bool bHasRefusedWalk = false;
    FName VisitPOI;
    int64 VisitEngagedAtMs = 0;
    FName ExplorePOI;
    FGuid TargetHandle;
    uint32 TargetEpoch = 0;
    int64 TargetEngagedAtMs = 0;
    TArray<FLDOpponentVisit> Visits;
    // The own output as measured this match (OutputCorrectionBp): the HP observed lost and the analytic output predicted
    // over the same in-reach intervals on the current target (P2, decayed per sample), and the last observation of it.
    double OutputObservedP2 = 0;
    double OutputPredictedP2 = 0;
    FGuid OutputWatchHandle;
    int64 OutputWatchHpP2 = 0;
    int64 OutputWatchAtMs = 0;
    FLDOpponentRetryLedger Failures;
    // Spec §13 breakout goal: the breakout preset (LDBreakoutPresets) whose cards and stat this AI chases this match, None
    // for none; decided once, at the first card offer seen (BreakoutCard: that offer's goal card, its pick).
    FName BreakoutGoal;
    bool bBreakoutDrawn = false;
    // 淫人王 plan v2: this round's duel rival from the public brawl board (invalid outside a brawl duel).
    FGuid DuelRival;
    // How often each of this rival's skills was seen cut short in its windup, over the whole duel (LDOpponentPolicy::DuelAnswerBp).
    TMap<uint8, int32> DuelFeints;
    FGuid DuelFeintsOf;
    // How often this rival put up his parry with his dash unspent (a body that parries first), over the whole duel.
    int32 DuelParriesFirst = 0;
    FGuid BreakoutOfferId;
    FString BreakoutCard;
    // Turf Rush: the ground point of the last walk this adapter sent in the final field.
    FVector TurfWalkCm = FVector::ZeroVector;
    // Modular skill crafting: the window in which a held delivery was last changed (a rest: 1 + RestIndex; a field segment
    // alive: 10 + FieldSegment); one change per window.
    uint8 DeliverySwapRest = 0;
    // Lead aim: the visible units of the last decision frames (LDOpponentPolicy::LeadPoint).
    TArray<FLDOpponentSighting> Sightings;
    // Phase 2F final play, per prize (the final's emblem serial, or the F3 box's with bit 62 set): which telemetry notes were
    // already given (one bit per ELDOpponentFinalEvent), the route the body walks (0 main, 1 side) as carrier and as anyone
    // else, the chokes its creations already hold (one bit per Ambush cause).
    uint64 PrizeKey = 0;
    uint32 NotedMask = 0;
    uint8 CarryRoute = 0;
    uint8 ChaseRoute = 0;
    uint8 AmbushMask = 0;
    // The carrier's own stall watch, mirroring the public overheat rule on its own walk to the gate: the best walk so far and
    // when it last improved by CHASE.OverheatProgressCm (or came within CHASE.OverheatGateDistanceCm); whether the guard is on.
    double CarryBestCm = -1;
    // The best walk left along the side route since the body entered its corridor (negative: off it): getting
    // CHASE.OverheatProgressCm farther along it is progress as well (Review1-B 切北坡).
    double CarrySideBestCm = -1;
    int64 CarryProgressAtMs = 0;
    bool bStallGuard = false;
    // Combat footwork (OPPONENT_AI.md「走位」): the ground step this body walks between its actions (a kite, a strafe arc, or with
    // bStepOut a walk out of a telegraph) is kept while its walk is live and until StepUntilMs.
    int64 StepUntilMs = 0;
    bool bStepOut = false;
    // Threat dossier: one row per rival contender seen this match (bounded by the roster), and the own health at the last
    // running field decision of this life (-1: none yet) it measures drops against.
    TArray<FLDOpponentDossier> Dossiers;
    int64 ThreatHpP2 = -1;
    int64 ThreatHpAtMs = -1;
    // A recovering body with nothing hostile in sight farms a camp its cost model still clears above the reserve instead of
    // standing still; its own visit's members then do not count as a threat that sends it away (OPPONENT_AI.md「恢复中清野」).
    bool bRecoverFarm = false;
    // 预判撤退: the own health lost per ms, smoothed over the last decisions (ObserveThreats); 记仇: this life's death noted.
    double HurtPerMs = 0;
    bool bDeathNoted = false;
    // 终局重整: since when the body has held at the turf's edge (-1: not holding).
    int64 FinalHoldSinceMs = -1;
    // 淫人王 step 2: the duel brain's memory (reset with each life).
    FLDOpponentDuelMemory Duel;
};

enum class ELDCampCostStatus : uint8 { Ok, NotFeasible, EstimateUnavailable };

struct FLDCampCostInput
{
    int64 CurrentHpP2 = 0;
    int64 MaxHpP2 = 0;
    FLDProjectedAttributes Attributes;
    // Wait before the AI's next basic AttackStart may begin; zero when ready.
    int64 BasicReadyInMs = 0;
    int64 EngagementBudgetMs = 0;
    // The own sustained output against this template relative to one plain basic hit per basic interval (bp): the own
    // skills, crit and combo with the build's cards and stats (LDOpponentPolicy::OwnOutput) times the AI's measured output
    // correction. 10000 keeps the plain basic model.
    int64 OutputScaleBp = 10000;
    // The expected terms of the camp cards a member may carry (LDOpponentPolicy::CampCardExpectation); zero for none.
    int64 ReflectBp = 0;
    int64 LeechBp = 0;
    int64 ExtraMsPerMember = 0;
    int64 AttackSpeedBp = 0;
    int64 ChaseResistPerStackBp = 0;
    int32 ChaseMaxStacks = 0;
};

// The expected camp-card terms of one member of a tier at a stage: each card of the public camp pool is drawn with chance
// CardCount / pool size (LDCampGrowth::RollCards draws without repeats), so each term is that chance times the card's own
// term. Reflection counts the hedgehog's share for the member's resistance; the focus attack speed counts half its stacks.
struct FLDCampCardExpectation
{
    int64 ReflectBp = 0;
    int64 LeechBp = 0;
    int64 ExtraMsPerMember = 0;
    int64 AttackSpeedBp = 0;
    int64 ChaseResistPerStackBp = 0;
    int32 ChaseMaxStacks = 0;
};

// The own sustained single-target output against a resistance (per ms, P2): the plain basic hit per basic interval, and the
// whole output with the combo's mean step, the crit expectation and every attacking Q/W/E skill as the build compiles it
// (direct damage, zone pulses), each cast at its hasted cooldown, all of them slowed together when the momentum the fight
// yields (combat regeneration, basic hits, skill hits) cannot pay them, and the basic attack losing the casts' windups.
struct FLDOwnOutput
{
    double PlainPerMs = 0;
    double TotalPerMs = 0;
    int64 ScaleBp() const { return PlainPerMs > 0 ? int64(FMath::Clamp(TotalPerMs / PlainPerMs, 0., 100.) * 10000.) : 10000; }
};

// Stand-still model of one full public camp template (§6.2, CONTENT_AND_BALANCE §7.2): the own output scales with
// OutputScaleBp, the members' expected camp cards add reflection, leech, a last stand per member, attack speed and the chase
// resistance cut; no own shield, lifesteal, cleave or regeneration credit; retaliation starts at the first confirmed hit and
// a retaliation landing at a member's death time still counts.
struct FLDCampCostEstimate
{
    ELDCampCostStatus Status = ELDCampCostStatus::EstimateUnavailable;
    int64 ClearMs = 0;
    int64 DamageTakenP2 = 0;
    int64 RemainingHpP2 = 0;
    int64 PlayerHits = 0;
    int64 RetaliationHits = 0;
    FString Error;
};

struct FLDOpponentUsage
{
    bool bEngage = false;
    bool bSelfProtect = false;
    bool bMobility = false;
};

struct FLDCaptureUrgencyInput
{
    int64 NowMs = 0;
    int64 DueAtMs = 0;
    bool bInside = false;
    TOptional<double> PathCm;
    FLDDemoRational MoveSpeedCmPerSec;
    int64 MoveBlockedUntilMs = 0;
    int64 ReactionBudgetMs = 0;
};

namespace LDOpponentPolicy
{
    // Retaliation swings starting at RetaliateFromMs that land at or before DeathMs.
    LOCKDOWN_API int64 RetaliationHits(int64 RetaliateFromMs, int64 DeathMs, int64 IntervalMs, int64 WindupMs);
    LOCKDOWN_API FLDCampCostEstimate EstimateCampCost(const FLDCampCostInput& Input,
        const FLDDemoMonsterDefinition& Monster, const FLDDemoContentSnapshot& Catalog);
    // One species' full camp at Stage against Self: its grown body, its skill pattern's average swing and a guard's extra
    // health, the tier's expected camp cards, and the own output (OwnOutput) times CorrectionBp. Base carries the own HP,
    // attributes, readiness and budget.
    LOCKDOWN_API FLDCampCostEstimate EstimateSpeciesCost(const FLDCampCostInput& Base, const FLDOpponentSelf& Self,
        const FLDDemoMonsterDefinition& Species, uint8 Stage, int64 CorrectionBp, const FLDDemoContentSnapshot& Catalog);
    // False with Error when the basic timing, a skill or a damage evaluation is refused.
    LOCKDOWN_API bool OwnOutput(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, int64 TargetResistP2,
        FLDOwnOutput& Out, FString& Error);
    LOCKDOWN_API FLDCampCardExpectation CampCardExpectation(const FLDDemoContentDefinitions& Content, ELDDemoCampTier Tier,
        int64 MemberResistP2);
    // The measured output correction (bp, 5000..20000): observed HP the own targets lost while in reach over the analytic
    // output predicted for those same moments, both sides with a prior of 300 HP so a few samples move it little.
    LOCKDOWN_API int64 OutputCorrectionBp(const FLDOpponentPolicyState& State);
    // The XP one attribute point is worth to an AI at Level: the level's step over the points it pays; at the top level the
    // AI's own AI.MaxLevelPointXP (Phase 2D: independent of the growing overflow ladder steps).
    LOCKDOWN_API double PointValueXP(const FLDDemoContentDefinitions& Content, uint8 Level);
    LOCKDOWN_API FLDOpponentUsage AbilityUsage(const FLDDemoAbilityDefinition& Ability);
    // The terms Active releases with as the own build makes them, compiled like Combat's ActiveOf: the row's target and windup
    // with the values grown for Self.Level, then LDCombatSourceRules::CompileCardActive over every installed card of
    // Self.Cards (a crafted host's build cards through LDSkillCraft::Compose, then the workshop modifiers such as reshape and
    // hp_cost). A pull the compiler keeps outside the value set is appended to Values. A crafted skill without an element
    // of its own takes its first composed element payload (fire, water, shock, chill, rot). The authority's momentum cost now
    // is FLDOpponentSource::MomentumCostP2. False with Error when the active, its values or a card is not in the catalog or the
    // compiler refuses.
    LOCKDOWN_API bool EffectiveActive(const FLDOpponentSelf& Self, const FLDOpponentActive& Active,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentActiveTerms& Out, FString& Error);
    // What one more copy of build card Card adds to the best learned crafted skill it may go on: the hosts are those the
    // player's install rule accepts (LDProgression::CheckInstall: a legal target, the delivery that carries it and the host
    // terms the card requires; copies stack and a cost past the bar folds into cooldown), a full workshop included. OutScore is AI.CardVocabScore x (the payload operations the card
    // brings that the host lacks, an area, bag, trap, shield or heal counting two, plus one when it strengthens one the host already has) less AI.CardVocabScore x its bound
    // cost's share (added momentum over MOMENTUM.Max, added cooldown and windup over the host's composed cooldown); plus
    // AI.CardVocabScore x its synergy with the host (a quarter per vocabulary key it shares with the host's row and cards, at
    // most two, and a half when it leans to the host's delivery, CardLean) less three quarters per build card already on
    // the host past two, so a build spreads over its slots instead of piling on one; plus AI.RecipeScore + AI.RecipeCompleteScore
    // when it completes a recipe with the cards installed on the host (half AI.RecipeScore when it leaves one a copy short). An
    // element card is placed once per offered element (OutHost.Element). The highest score wins, Q/W/E then element order on
    // ties. IgnoreSerial (an installed copy) is taken off the own build first, so an
    // installed build card scores like a stored one. False for a card that is no build card or has no such host.
    LOCKDOWN_API bool BuildCardGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card,
        FLDCardTarget& OutHost, double& OutScore, uint16 IgnoreSerial = 0);
    // Whether the catalog has a crafted delivery row for every Q/W/E slot (LDProgression::DefaultDelivery); without them the AI
    // places no delivery.
    LOCKDOWN_API bool HasCraftedDeliveries(const FLDDemoContentSnapshot& Catalog);
    // How well delivery Mode suits Slot for the own build cards: +2 per build card on the slot's skill that Mode carries, -2
    // per one it would send back to the library, +1 per stored build card it carries that another learned skill could take now
    // and +2 per one no learned skill can take (BuildCardGain finds no host), a stored card counting only when the slot on
    // Mode (its row and the cards that would move) provides the host terms it requires, +1 per build card on the slot's skill that Mode
    // carries and that leans to Mode (CardLean), +0.5 for the slot's default delivery and -0.25 per other slot already
    // holding a crafted skill of Mode. Playtest 0.17.0: on W or E, +2 when Mode is the build's stat focus delivery (the stat
    // with strictly the most allocated points: strength Unit, physique or thick skin Self, brains GroundPoint, agility
    // DirectionProjectile) and the other of W and E does not already hold it.
    // What build card Card would add (BuildCardGain, at least 0) on the best crafted slot after changing that slot to another
    // delivery that carries it (its cards that delivery cannot carry back in the library); -1 when no change would host it.
    LOCKDOWN_API double SwapHostGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card);
    LOCKDOWN_API double DeliveryScore(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, uint8 Slot,
        ELDDemoTargetMode Mode);
    // The SetDelivery to send: with bAllowFill the lowest empty unlocked slot (LDProgression::UnlockedSlots) and its best
    // delivery; otherwise, with bAllowSwap, the first slot holding a crafted skill whose best other delivery scores at least
    // 1 above its own. Ties go Unit, GroundPoint, DirectionProjectile, Self. OutRow is the crafted row of that slot. False
    // when nothing is to change or the catalog has no crafted deliveries.
    LOCKDOWN_API bool SelectDelivery(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, bool bAllowFill,
        bool bAllowSwap, uint8& OutSlot, FString& OutRow);
    // The delivery a build card leans to by its payload rows, one vote per row: a zone and its payloads, a bag or a trap for
    // GroundPoint; a flight's shape, pierce, return, wall bounce or fan for DirectionProjectile; a shield, heal, self buff,
    // dash, dispel or cleanse for Self; a stun, slow, swap, chain bounce or tether for Unit. False on a tie or without any.
    LOCKDOWN_API bool CardLean(const FLDDemoCardDefinition& Card, ELDDemoTargetMode& OutMode);
    // A support build card: no damage, zone damage, health-share damage, bleed, burn or rot row of its own, and at least one
    // row that helps without hitting (a shield, heal, self buff, dash, control, push or pull, element, zone or creation).
    LOCKDOWN_API bool IsSupportCard(const FLDDemoCardDefinition& Card);
    // The SetNonAttack to send, Q/W/E order: an attacking slot whose installed build cards are at least two thirds support
    // (IsSupportCard), none needing the damage term, turns 非攻击 while another held slot keeps attacking; a 非攻击 slot whose
    // cards fall under half support (or are gone), or that no other slot attacks beside, turns back. Only a change the growth
    // rule admits now (LDProgression::ApplySetNonAttack in Context). False when nothing is to change.
    LOCKDOWN_API bool SelectNonAttack(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog,
        const LDProgression::FBuildContext& Context, uint8& OutSlot, bool& bOutNonAttack);
    // The idle library cards by serial: stored cards without a place now (OpponentCardFit below 0) that no delivery change
    // would host either (SwapHostGain below 0 for a build card).
    LOCKDOWN_API TArray<uint16> IdleCards(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal = NAME_None);
    // What passive card Card (any card that is no build card) adds to the own build (OPPONENT_AI.md §6.4), in BuildCardGain's
    // units: AI.CardVocabScore x (the composed Q/W/E skills sharing a vocabulary key with it, one more when it shares a key
    // with the basic attack, the dash or the body every build has, and one per stat bonus the build uses), scaled by
    // CardCapacity / (CardCapacity + installed passives) so passives give way to build cards as they fill the capacity.
    // IgnoreSerial (an installed copy) is left out of that count. A card without a place now (CardTarget) scores -1.
    LOCKDOWN_API double PassiveGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card,
        uint16 IgnoreSerial = 0);
    // Every unspent point (at most 255 per stat in one command). The relevant set: physique and thick skin always; strength
    // when a Q/W/E skill or the basic attack scales with AD; brains when a Q/W/E skill scales with AP. The primary stat is
    // brought to its second milestone tier, then the secondary to its second, then the primary to its top tier (installed
    // cards' points count, LDMilestones); the rest go each to the relevant stat with the fewest points. Ties go to the stats'
    // design order, which also orders the counts; false without unspent points. A breakout Goal naming a stat makes it
    // relevant and the primary stat.
    LOCKDOWN_API bool AllocatePoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, TArray<uint8>& Out,
        FString& Error, FName Goal = NAME_None);
    // #198 rest respec: some allocated point sits in a stat outside AllocatePoints' relevant set (after a delivery change or a
    // card swap took the last AP or AD scaling away, say). After the respec AllocatePoints spends only into that set, so it
    // does not repeat until the build changes. False with Error when the stat rows are not the catalog's.
    LOCKDOWN_API bool WantsRespec(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FString& Error,
        FName Goal = NAME_None);
    // Spec §13 rest shop: with at least its price in unspent points and some left to buy this match, the build-card offer
    // (OutSlot FLDBuildCommand::ShopSkillPointSlot); otherwise the affordable, unsold shelf card scoring highest like a card
    // pick (SelectCard's score, at least 0). The AI never sells. False when nothing qualifies.
    LOCKDOWN_API bool SelectShopBuy(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, uint8& OutSlot);
    // Rest shop funded by a respec (B02 A13): when the shop holds the build-card offer or a shelf card SelectShopBuy would
    // want (or one of the breakout goal), in SelectShopBuy's order, that the unspent points miss but
    // the spare allocated points cover, the single points back that close the gap (Out: one count per stat in design
    // order). Spare points never cost a reached milestone tier: a stat keeps the points of its reached tier, the primary and
    // secondary stats keep every point below their top tier; stats without a tier give first, the largest first. False when
    // something is affordable already (SelectShopBuy buys it) or nothing qualifies.
    LOCKDOWN_API bool ShopRespecPoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal,
        TArray<uint8>& Out, FString& Error);
    // Spec §13: an offer none of whose cards adds anything (a build card without BuildCardGain or SwapHostGain, a passive
    // with PassiveGain 0 or less) is skipped for vouchers with AI.CardSkipChance (a deterministic draw of the offer).
    LOCKDOWN_API bool WantsCardSkip(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog);
    // Spec §13 breakout goal: with AI.BreakoutChance an AI takes one breakout preset (LDBreakoutPresets) as its goal for the
    // match; None otherwise. The AI decides it at its first card offer (DrawOfferBreakoutGoal); this draw is the fallback when
    // that offer holds no goal card. The generation rotates the presets and each Roster seat takes the next, so the room's AIs
    // take different goals; a contender off the Roster draws from its id and the generation.
    LOCKDOWN_API FName DrawBreakoutGoal(const FGuid& Contender, uint32 Generation, const TArray<FGuid>& Roster,
        const FLDDemoAIParameters& AI);
    // Spec §13 breakout goal at the first card offer: after DrawBreakoutGoal's chance roll, one offered card (OutCard) that
    // belongs to an AI-goal preset, and one such preset holding it (OutGoal), both drawn from the contender's id and the
    // generation. False (None, empty) without an offer, on a failed roll, or when no offered card belongs to a preset.
    LOCKDOWN_API bool DrawOfferBreakoutGoal(const FLDOpponentSelf& Self, uint32 Generation, const FLDDemoAIParameters& AI,
        FString& OutCard, FName& OutGoal);
    // How far the build has come toward Goal: its cards installed (each copy).
    LOCKDOWN_API void BreakoutProgress(const FLDOpponentSelf& Self, FName Goal, int32& OutCards, int32& OutCardsTotal);
    // Spec §13 card pick: a build card scores its BuildCardGain (half its SwapHostGain without a host now, below every other
    // option when neither applies), a passive its PassiveGain; AI.BreakoutCardScore more when it belongs to Goal, plus a
    // jitter in [0, 1) drawn from the offer and the card; the highest score wins (WantsCardSkip decides a skip first). Build
    // cards and passives share the capacity, so the pick weighs them on one scale. False without an offer.
    // Phase 2B 热点选牌加权: while Hotspot runs, an option its AI.HotspotCards row lists by id or shares a vocabulary key with
    // scores the row's Score more (HotspotCardBonus).
    LOCKDOWN_API bool SelectCard(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, FString& OutCard,
        FString& Error, ELDDailyModifier Hotspot = ELDDailyModifier::None);
    LOCKDOWN_API double HotspotCardBonus(const FLDDemoContentDefinitions& Content, ELDDailyModifier Hotspot, const FLDDemoCardDefinition& Card);
    // The installed cards (each counts against CardCapacity).
    LOCKDOWN_API int32 InstalledCards(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog);
    // The place the AI puts a card (LDProgression::DefaultCardTarget over the own build; a build card's BuildCardGain host);
    // false when none exists now.
    LOCKDOWN_API bool CardTarget(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card,
        FLDCardTarget& Out);
    // The stored card with a place that goes in next while a capacity slot is free: the card that fits the build best (a build
    // card's BuildCardGain, a passive's PassiveGain, the Goal's cards more), serial order on a tie.
    LOCKDOWN_API bool SelectCardInstall(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, uint16& OutSerial,
        FLDCardTarget& OutTarget, FName Goal = NAME_None);
    // B01 T04-04: with every capacity slot taken, the installed card (OutSerial) to take off because a stored card with a
    // place fits the build strictly better; SelectCardInstall then puts the better card in. False when nothing fits better.
    LOCKDOWN_API bool SelectCardSwap(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, uint16& OutSerial);
    // True when a public deadline (a rival's spray completing, an emblem expiring) leaves no more than travel, control and
    // reaction budget. An unknown path or zero speed is conservatively urgent; it never divides by zero.
    LOCKDOWN_API bool IsCaptureDefenseUrgent(const FLDCaptureUrgencyInput& Input);
    LOCKDOWN_API uint64 Fingerprint(ELDOpponentFailure Category, const FLDOpponentSelf& Self);
    LOCKDOWN_API FLDOpponentDecision Decide(const FLDOpponentDecisionFrame& Frame,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentPolicyState& State);
    // Consumes a domain's final result for an intent; success clears, failure backs off or suppresses, and a
    // lost unit target is suppressed for this visibility interval and released as the current target.
    LOCKDOWN_API void RecordOutcome(FLDOpponentPolicyState& State, const FLDOpponentRetryKey& Key,
        ELDOpponentOutcome Outcome, const FLDOpponentSelf& Self, int64 NowMs, const FLDDemoAIParameters& AI);
    // #160: the admission answer to a walk (a ground move or attack chase). A refusal for its ground
    // or path that names a different goal than the last one counts once against the body's own walking from where it
    // stands; within the retry policy every new walk waits, and once it is spent none is sent until the body has moved
    // or respawned. Any admitted walk clears it.
    LOCKDOWN_API void RecordWalkAdmission(FLDOpponentPolicyState& State, const FLDOpponentRetryKey& Goal, bool bRefusedForGround,
        const FLDOpponentSelf& Self, int64 NowMs, const FLDDemoAIParameters& AI);
    // The build step exactly as Decide makes it (OPPONENT_AI.md §6.4): a delivery into an empty unlocked slot or, once per
    // window, a delivery change (SelectDelivery); a 攻击/非攻击 toggle (SelectNonAttack); the card offer's skip or pick
    // (WantsCardSkip, SelectCard); a stored card into a free slot (SelectCardInstall) or a swap (SelectCardSwap); the idle
    // library cards (IdleCards: LDProgression::CardTradeCount of them traded for a build-card offer, fewer sold in a rest
    // window); a respec (WantsRespec, then
    // ShopRespecPoints' single points back for a purchase); the shop (SelectShopBuy); then every unspent point when allocating
    // is allowed. False when nothing applies, a build request is in flight or failure memory holds the step back.
    LOCKDOWN_API bool DecideFollowUpBuild(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
        FLDOpponentPolicyState& State, FLDOpponentBuildIntent& Out);
    // Issue #287 spec §13 path cost: the length of a walked ground polyline, its part inside a visible enemy ground state
    // weighed by CostBp (AI.EnemyGroundPathCost; 10000 = 1). Sampled every GroundPathSampleCm along each segment.
    LOCKDOWN_API double GroundWeightedCm(TConstArrayView<FVector> Points, TConstArrayView<FLDOpponentGround> Grounds, int64 CostBp);
    // Detour waypoints for a walk From -> To: for each visible enemy ground state the straight walk passes through or
    // near, one point on either side of it just outside its footprint. Empty when no enemy ground state is in the way.
    LOCKDOWN_API void GroundDetours(const FVector& From, const FVector& To, TConstArrayView<FLDOpponentGround> Grounds,
        TArray<FVector>& Out);
    constexpr double GroundPathSampleCm = 25.;
    constexpr double GroundDetourMarginCm = 120.;
    // A visible body that does not step aside for a walk (a camp member at its home), as a disc of its collision radius.
    struct FBodyDisc
    {
        FVector CentreCm = FVector::ZeroVector;
        double RadiusCm = 0;
    };
    // The first body (index into Bodies) a walked polyline runs into within its first LookaheadCm, for a walker of
    // WalkerRadiusCm: its path passes closer to the body's centre than the two radii. A body within that clearance of
    // the polyline's end is the walk's destination, not an obstacle, and a first leg that comes no more than BodyGrazeCm
    // closer to a body than the walker already stands (it slides past a body it touches) is not blocked by it.
    // INDEX_NONE when nothing is in the way. OutAlong is the direction of the segment that meets the body.
    LOCKDOWN_API int32 BlockingBody(TConstArrayView<FVector> Points, TConstArrayView<FBodyDisc> Bodies, double WalkerRadiusCm,
        double LookaheadCm, FVector& OutAlong);
    // Detour waypoints around one blocking body for a walk heading Along: on either side, at the walker's clearance plus one
    // to three GroundDetourMarginCm (a wider step clears a group of bodies), nearest first.
    LOCKDOWN_API void BodyDetours(const FBodyDisc& Body, const FVector& Along, double WalkerRadiusCm, TArray<FVector>& Out);
    // The visible camp member the frame names as walling off the own walk (FLDOpponentDecisionFrame::WallingHandle), or null.
    LOCKDOWN_API const FLDOpponentUnit* WallingUnit(const FLDOpponentDecisionFrame& Frame);
    constexpr double BodyLookaheadCm = 1200.;
    constexpr double BodyGrazeCm = 25.;
    constexpr int64 BodyRerouteIntervalMs = 1000;
    // A walker this much beyond touching distance of a walling body counts as pressed against it.
    constexpr double BodyPressedCm = 30.;
    // A kept walk that has stalled (its walker at FootCm moved no more than BodyGrazeCm since PreviousFootCm, one body route
    // check earlier) while pressed against a body on the side it walks toward (TowardCm): that body (index into Bodies),
    // nearest first; INDEX_NONE otherwise. BlockingBody lets a walker already in contact graze past a body its route turns
    // away from, and finds nothing when the route from the foot cannot be queried, yet the native capsule can be wedged
    // against that body for good (a walker on a low ledge over a camp member at its foot, L_Demo telemetry 2026-12-08).
    // A body whose foot is a walker height (WalkerHeightCm) or more above or below the walker's cannot overlap it vertically
    // (another floor) and never walls the walk.
    LOCKDOWN_API int32 StalledAgainstBody(const FVector& FootCm, const FVector& PreviousFootCm, const FVector& TowardCm,
        TConstArrayView<FBodyDisc> Bodies, double WalkerRadiusCm, double WalkerHeightCm);
    // B01 T04-03: how far inside the final street ring a body keeps; one outside Radius - margin walks back to Radius - 2 x margin.
    // Issue #287 spec §13: an enemy warning on the own foot is dashed out of once it lands within this many ms.
    constexpr int64 DodgeLeadMs = 450;
    // B01: a ready damaging cast at least CloseInMinRangeCm long whose target stands beyond it but within basic-attack reach
    // plus CloseInSlackCm is stepped into, to CloseInMarginCm inside its reach.
    constexpr double CloseInMinRangeCm = 120.;
    constexpr double CloseInSlackCm = 50.;
    constexpr double CloseInMarginCm = 40.;
    // B01 M-12: the longest a ready Q/W/E auto-empower host is kept for the threshold before it is cast unempowered.
    constexpr int64 EmpowerHoldMaxMs = 3000;
    // 技能不要钱: below this share of max HP no Q/W/E is cast (each costs health); the dash stays free.
    constexpr int64 FreeSkillStopHPBp = 3000;
    // Lead aim: a directional skill flight is aimed at where its target will be when it lands. The fastest sighted velocity
    // it extrapolates, the longest lead and the oldest sighting it pairs with the current one (FLDOpponentSighting).
    constexpr double MaxLeadSpeedCmPerSec = 1000.;
    constexpr int64 MaxLeadMs = 1500;
    constexpr int64 MaxLeadSampleGapMs = 1000;
    // The point a release from From meets a target at TargetFoot moving at VelocityCm: its foot plus the velocity times
    // FixedMs (windup, a ground delay) and the flight from From at SpeedCmPerSec (0: none), refined twice, at most MaxLeadMs.
    LOCKDOWN_API FVector LeadPoint(const FVector& From, const FVector& TargetFoot, const FVector& VelocityCm, int64 FixedMs,
        double SpeedCmPerSec);
    // Records the frame's visible units as sightings (LDOpponentPolicy::FLDOpponentSighting): a unit seen in the same
    // visibility interval within MaxLeadSampleGapMs gets the velocity between its two feet (capped at MaxLeadSpeedCmPerSec);
    // every unit out of sight is dropped. Decide calls it on every running field frame.
    LOCKDOWN_API void ObserveMotion(const FLDOpponentDecisionFrame& Frame, FLDOpponentPolicyState& State);
    // Threat dossier (FLDOpponentDossier): the own health drop since the last sample of this life (within ThreatSampleGapMs)
    // is split among the visible rival contenders within AcquireRadiusCm when no camp member stands within that radius and
    // no Boss (BossId) is in sight; each of them gains the span as exposure. Every visible rival's last sighting is kept.
    // Decide calls it on every running field frame.
    LOCKDOWN_API void ObserveThreats(const FLDOpponentDecisionFrame& Frame, FLDOpponentPolicyState& State, double AcquireRadiusCm,
        const FString& BossId);
    // The rival's damage on the own body per ms (P2): his observed rate blended with the mirror prior PriorPerMs (the own
    // output scaled by his visible pool over the own) at a weight of ThreatPriorWeightMs of exposure.
    LOCKDOWN_API double RivalDamagePerMs(const FLDOpponentPolicyState& State, const FGuid& Rival, double PriorPerMs);
    // The chance to win a straight fight from the two kill times: the time he needs to kill the own body over the sum of
    // both (0.5 when they are equal; 0 when either is unknown or zero).
    LOCKDOWN_API double DuelWinChance(double OwnKillMs, double HisKillMs);
    // Threat dossier constants (placeholders, OPPONENT_AI.md「威胁档案」): the prior's weight in ms of exposure, the longest gap
    // between two health samples that still counts, a new fight needs at least ThreatOpenWinBp, and a rival the own body wins
    // against below ThreatAvoidWinBp counts as stronger and is stepped away from.
    constexpr double ThreatPriorWeightMs = 4000.;
    constexpr int64 ThreatSampleGapMs = 1000;
    constexpr int64 ThreatOpenWinBp = 3500;
    constexpr int64 ThreatAvoidWinBp = 2500;
    // 冲刺预留: with a rival contender in sight the innate dash is kept for dodging; it chases only a rival at or below this share
    // of his visible health (a kill within reach), a reading carrier or a sprayer.
    constexpr int64 DashChaseExecuteBp = 3500;
    // 残血收尾: a body that falls below AI.RetreatHPRatio while the last visible member of its camp is under AI.CampFinishHPRatio
    // finishes it when nothing hostile is in sight and the own health is at least this share.
    constexpr int64 FinishCampMinHPBp = 1000;
    // 终局重整: a body outside the turf waits this far outside its edge, at most FinalHoldMaxMs, while a visible rival inside it
    // would beat it alone (below FinalEnterWinBp) and is not fighting anyone else; inside the turf, a body under AI.ResumeFarmHPRatio
    // facing such a rival steps out to that edge.
    constexpr double FinalHoldOutsideCm = 400.;
    constexpr int64 FinalHoldMaxMs = 8000;
    constexpr int64 FinalEnterWinBp = 3500;
    // 集火 (OPPONENT_AI.md): a rival another visible contender stands next to dies this much faster (his time to die is
    // scaled by ThreatBrawlKillBp), and of the rivals in attack reach the one the own body wins against most is hit; the
    // current target is kept unless another wins by FocusSwitchWinBp more.
    constexpr int64 ThreatBrawlKillBp = 7000;
    constexpr int64 FocusSwitchWinBp = 1500;
    // 危险记忆: a camp within DangerCampRadiusCm of where a rival the own body would lose to (below ThreatAvoidWinBp) was seen in
    // the last DangerRecallMs pays DangerCampRateBp of its rate, so the farm turns to another camp while he is likely there.
    constexpr int64 DangerRecallMs = 15000;
    constexpr double DangerCampRadiusCm = 1500.;
    constexpr int64 DangerCampRateBp = 2500;
    // 预判撤退 / 对拼中止损 (OPPONENT_AI.md): above the retreat line but under AI.ResumeFarmHPRatio, with a rival contender in
    // the acquisition radius, the body starts its recovery early when at the smoothed rate it is losing health it lasts less
    // than ForesightLeadMs and does not win the fight (a dossier win chance under one half), or when that win chance has
    // fallen under the persona's bail line. HurtSmoothing is the weight of the newest sample.
    constexpr int64 ForesightLeadMs = 3000;
    constexpr double HurtSmoothing = .3;
    // 记仇: a death within GrudgeBlameMs of a rival's last blamed hit is his kill; his damage rate is then never read below
    // GrudgeWeight of the own pool over that kill's time (at least GrudgeMinKillMs).
    constexpr int64 GrudgeBlameMs = 3000;
    constexpr int64 GrudgeStreakGapMs = 5000;
    constexpr int64 GrudgeMinKillMs = 1500;
    constexpr double GrudgeWeight = .5;

    // 战斗个性: the thresholds one archetype plays by (bp). Balanced is the strategy's own constants.
    struct FLDOpponentPersonaTerms
    {
        int64 OpenWinBp;     // a new fight needs this win chance (ThreatOpenWinBp)
        int64 AvoidWinBp;    // a rival under this win chance is stepped away from (ThreatAvoidWinBp)
        int64 BailWinBp;     // a fight under way is left under this win chance
        int64 LeadBp;        // scales ForesightLeadMs (how early the body leaves a losing trade)
        int64 BrawlKillBp;   // ThreatBrawlKillBp: how much a third contender on the rival is worth
        int64 LeaderBonusBp; // added to the focus score of the trending leader in reach
    };
    LOCKDOWN_API FLDOpponentPersonaTerms PersonaTerms(ELDOpponentPersona Persona);
    LOCKDOWN_API const TCHAR* PersonaName(ELDOpponentPersona Persona);
    // 记仇: the own body died at NowMs; the rival blamed for its last hits (if any) is charged with the kill.
    LOCKDOWN_API void NoteDeath(FLDOpponentPolicyState& State, int64 NowMs, int64 OwnMaxHpP2);

    // 主技能: the build card score's stacking penalty skips the main host (the damaging skill holding the most build cards),
    // which earns MainHostCardScore of AI.CardVocabScore per build card already on it while it holds fewer than MainHostCardCap;
    // from the cap on it weighs a new card down exactly as a crowded host with that many cards did before.
    constexpr double MainHostCardScore = .25;
    constexpr int32 MainHostCardCap = 4;
    // The velocity the sightings show for Unit (zero for a unit first seen, still or out of sight).
    LOCKDOWN_API FVector SightedVelocity(const FLDOpponentPolicyState& State, const FLDOpponentUnit& Unit);
    // Phase 2F 推人几何预判, the one forecast every push decision of the final uses: a push of PushCm from TargetFootCm along
    // Direction keeps LDCombatSourceRules::PassivePushKeepBp(ResistSumBp, COMBAT.PassivePushKeepFloor) of its distance (an
    // unset resistance, as a rival's hidden build always is to an AI, takes the floor: the shortest push the rules allow); a
    // static wall WallCm behind the target stops it there and LDCombatSourceRules::WallImpactOutcome judges the rest of the
    // push (a pin is no stun and breaks no read, D0; only an UpgradeStunMs push stuns). bLeavesCircle: the landing lies
    // outside the circle (its edge counts inside).
    struct FLDPushForecast
    {
        double TravelCm = 0;
        FVector LandCm = FVector::ZeroVector;
        bool bLeavesCircle = false;
        bool bPinned = false;
        int64 PinMs = 0;
        int64 StunMs = 0;
        // Whether it breaks a delivery read in the circle (D0: leaving it, or a true stun).
        bool Breaks() const { return bLeavesCircle || StunMs > 0; }
    };
    LOCKDOWN_API FLDPushForecast ForecastPush(const FLDDemoGrammarParameters& Grammar, const FVector& TargetFootCm, const FVector& Direction,
        double PushCm, TOptional<int64> ResistSumBp, TOptional<double> WallCm, int64 UpgradeStunMs, const FVector& CircleCentreCm,
        double CircleRadiusCm);
    // Phase 2F 预判复活点拦截 (ALDGameMode::ChooseSpawnForAI): the final respawn (index into RespawnsCm) an AI stands up at while
    // a rival carries the emblem: the carrier's place along Route (his public marker's, plus SpeedCmPerSec times its age
    // MarkerAgeMs) and LeadCm more is the earliest he can be cut off; the respawn whose own place along the route lies there or
    // beyond and nearest it wins; none ahead, the one nearest the gate (the route's end). INDEX_NONE without a route or respawn.
    LOCKDOWN_API int32 InterceptRespawn(TConstArrayView<FVector> RespawnsCm, TConstArrayView<FVector> RouteCm, const FVector& MarkerCm,
        int64 MarkerAgeMs, double SpeedCmPerSec, double LeadCm);
    // 烫手山芋: a body without the bomb keeps away from its holder seen within this distance.
    constexpr double PotatoKeepAwayCm = 900.;
    // A dodge clears the outline by this much, and passes no visible body's foot closer than this (two capsules).
    constexpr double DodgeClearanceCm = 90.;
    // Combat footwork (OPPONENT_AI.md「走位」): between actions a ranged build backs off from a rival within its basic reach this
    // many degrees off the straight retreat (diagonally), and any other body circles its rival by an arc of at most
    // FootworkArcMaxDeg degrees.
    constexpr double FootworkKiteTurnDeg = 45.;
    constexpr double FootworkArcMaxDeg = 45.;
    // True when FootCm stands in Warning's public outline (a disc, a line of half-width RadiusCm, or a cone of LengthCm);
    // OutAway is the unit way out (sideways from a line or cone, outward from a disc).
    LOCKDOWN_API bool WarningCovers(const FLDOpponentWarning& Warning, const FVector& FootCm, FVector* OutAway = nullptr);
    // 淫人王 step 2, the duel brain (docs/systems/BRAWL_MODE.md 「第 2 步」):
    // the ring's middle (predictable_route reads a rival this near its centre as holding it), the edge band a body fights
    // shy of (all but edge_chase step back in from it; a rival this near the edge is open to a push), the ground left between
    // the own body and the edge, the reach at which a rival counts as closing in (early_dash), how long a rival's spent dash
    // (D cools 6 s) and spent parry (12 s) leave him open to the held E, and the margin a parry window must have left when
    // the blow lands.
    constexpr double DuelMiddleCm = 200.;
    constexpr double DuelEdgeBandCm = 250.;
    constexpr double DuelEdgeKeepCm = 150.;
    // Once the rails are down a body reads the edge this far ahead, and a body this near it walks in before anything else.
    constexpr int64 DuelEdgeLeadMs = 1500;
    constexpr double DuelEdgeUrgentCm = 40.;
    // Feints: only a windup this long can bluff, cut after this share of it; one chance is drawn at most this often.
    constexpr int64 DuelFeintWindupMs = 300;
    constexpr double DuelFeintShare = .6;
    constexpr int64 DuelFeintGapMs = 3000;
    // The bodies' own ways: 莽子 punches between casts for this long after one; 老包's E follows its ground skill within this.
    constexpr int64 DuelWeaveMs = 900;
    constexpr int64 DuelZoneLockMs = 2500;
    // 钉哥's push: the ground a rival may have behind him on the push line for it to reach the edge.
    constexpr double DuelPushLineCm = 340.;
    // How likely a windup of a skill already seen cut short Feints times this duel is still answered (bp): a quarter less for
    // each, never under 40%.
    LOCKDOWN_API int32 DuelAnswerBp(int32 Feints);
    // How long after a rival opens up a body that takes the moment goes in: half its reaction (it has watched the whole windup
    // that missed), less half the cadence, at least 60 ms.
    LOCKDOWN_API int64 DuelPunishDelayMs(const FLDOpponentDuel& Duel);
    constexpr double DuelCloseInCm = 300.;
    constexpr int64 DuelDashOpenMs = 4000;
    constexpr int64 DuelParryOpenMs = 10000;
    constexpr int64 DuelParryMarginMs = 60;
    // The public cooldowns of the dash and the parry in this mode: what a body that watches the rival counts on.
    constexpr int64 DuelDashBackMs = 6000;
    constexpr int64 DuelParryBackMs = 12000;
    // 莽子's way round a parry: against a rival seen to parry before he dashes, its lock-on skill (which a parry always
    // catches) waits while his parry may be up; the fists and the close skills go on and draw it. ParryAgoMs: since his last
    // window, -1 none this ball.
    LOCKDOWN_API bool DuelHoldsLock(int32 ParriesFirst, int64 ParryAgoMs);
    // stays_home: how long a rival may keep away from its spot before it moves the spot next to him.
    constexpr int64 DuelHomePatienceMs = 6000;
    // How long a ranged family keeps its distance after a cast before it comes in to punch, and how far into a ball every
    // body presses: no E held back, no distance kept (18 s, when the plan's rails drop).
    constexpr int64 DuelKiteMs = 1200;
    constexpr int64 DuelPressMs = 18000;
    // The reaction time to one visible attack: a stable normal draw of the roster's mean and spread (fixed_parry: the mean,
    // every time), clamped to [mean - 2 spread, mean + 3 spread] and at least 120 ms, less half the duel cadence (the
    // decision that answers comes on average that late).
    LOCKDOWN_API int64 DuelReactionMs(const FLDOpponentDuel& Duel, const FGuid& Threat, const FGuid& Self);
    // Whether the attack lands on a body at FootCm (an Area reads its warning) and, if so, the shortest way out of it
    // (OutAway, a unit vector) and how far that is (OutExitCm, the own body's radius included).
    LOCKDOWN_API bool DuelThreatCovers(const FLDOpponentDuelThreat& Threat, const FVector& FootCm, FVector* OutAway = nullptr,
        double* OutExitCm = nullptr);
    // The roster flaw named in LDBrawlRoster (None for an unknown name).
    LOCKDOWN_API ELDOpponentDuelFlaw DuelFlawOf(const TCHAR* Name);
#if WITH_DEV_AUTOMATION_TESTS
    // Decide and DecideFollowUpBuild reuse EffectiveActive, BuildCardGain and SwapHostGain results within the one call, keyed by
    // every build input each reads. While alive this turns the reuse off on the calling thread (the parity tests' reference).
    struct LOCKDOWN_API FScopedScoreMemoOff
    {
        FScopedScoreMemoOff();
        ~FScopedScoreMemoOff();
        FScopedScoreMemoOff(const FScopedScoreMemoOff&) = delete;
        FScopedScoreMemoOff& operator=(const FScopedScoreMemoOff&) = delete;
    private:
        bool bWasDisabled = false;
    };
    // The results reused so far on the calling thread.
    LOCKDOWN_API uint64 ScoreMemoHits();
#endif
#if WITH_DEV_AUTOMATION_TESTS
    // DEV build evaluation (docs/systems/BUILD_EVALUATION.md): the production engagement of one visible unit exactly as
    // Decide engages it (activation order §6.3, dash chase, then the basic attack, with the same failure memory). A fixed
    // evaluation strategy chooses only whom to engage; how to fight stays this policy's. None when the frame cannot
    // initialize the policy context.
    LOCKDOWN_API FLDOpponentBodyIntent EngageUnit(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
        FLDOpponentPolicyState& State, const FLDOpponentUnit& Target);
    // The production walk to one public place (keeps a live walk there and honours refused-walk memory). None when the
    // place is unknown or the context cannot initialize.
    LOCKDOWN_API FLDOpponentBodyIntent WalkTo(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
        FLDOpponentPolicyState& State, FName POI);
    // The production warning dodge (Decide's first body step) without its AI.DodgeChance roll: every frame warning due
    // within its window on the own foot is dashed out of with the ready D; with D cooling down, a warning the body can walk
    // out of before it lands is walked out of. Unset when none applies.
    LOCKDOWN_API TOptional<FLDOpponentBodyIntent> DodgeWarning(const FLDOpponentDecisionFrame& Frame,
        const FLDDemoContentSnapshot& Catalog, FLDOpponentPolicyState& State);
#endif
}
