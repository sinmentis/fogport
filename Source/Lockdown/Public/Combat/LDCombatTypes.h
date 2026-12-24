#pragma once

#include "CoreMinimal.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Navigation/LDOrderTypes.h"
#include "Combat/LDAttributeProjection.h"
#include "Development/LDDemoContentIds.h"
#include "Combat/LDChainRules.h"
#include "LDCombatTypes.generated.h"

class AController;

// ---------------------------------------------------------------- sources and entries

// Innate: the D dash every contender has (D19); it is no learned source and is never forgotten.
// 3 was the retired equipment (Gear) source (#144); Innate keeps its number. Card: an installed build card (DefinitionId =
// card id); it is never an entry or a cooldown track. 6 (the retired source-bound final mod) is never reused.
UENUM()
enum class ELDCombatSourceKind : uint8 { None = 0, Basic = 1, Learned = 2, Innate = 4, Card = 5 };

// Activation entry label only; never a source or cooldown identity. Basic comes only from
// Navigation-derived contender attacks and from registered camp members. Dash is the innate D dash.
UENUM()
enum class ELDCombatEntry : uint8 { None = 0, Basic = 1, Q = 2, W = 3, Dash = 4, E = 5 };

USTRUCT()
struct FLDCombatSourceRef
{
    GENERATED_BODY()
    UPROPERTY() ELDCombatSourceKind Kind=ELDCombatSourceKind::None;
    UPROPERTY() FName DefinitionId;   // ability or equipment id; None for contender Basic, creature definition for a monster skill; LDCombatSourceRules::InnateDashId for Innate
    bool operator==(const FLDCombatSourceRef& Other) const
    { return Kind==Other.Kind && DefinitionId==Other.DefinitionId; }
    bool operator!=(const FLDCombatSourceRef& Other) const { return !(*this==Other); }
};

// One attacker's committed positive damage through one source (shield-absorbed part included, as the build blueprint's
// damage facts count it). Contender: the contender credited with the hits; MonsterId: the camp member definition when no
// contender is credited; both empty: an unowned source. A match total of own damage leaves both empty.
// Reaction damage of a death recap also names its rule chain: Reaction (ELDCombatReaction), the consumed element held by
// the victim (Consumed, ELDCombatElement) and Setter, the contender credited with applying it (invalid: not a contender).
USTRUCT()
struct FLDDamageLine
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    UPROPERTY() FName MonsterId;
    UPROPERTY() FLDCombatSourceRef Source;
    UPROPERTY() int64 DamageP2 = 0;
    UPROPERTY() FGuid Setter;
    UPROPERTY() uint8 Consumed = 0;
    UPROPERTY() uint8 Reaction = 0;
    // The environment cause when no skill names it: the ground state (ELDGroundStateKind) a ground tick or methane blast came
    // from, and a burn tick. The death recap names these instead of a bare 'other source'.
    UPROPERTY() uint8 Ground = 0;
    UPROPERTY() bool bBurn = false;
    // P1-E 诚实血盾账本, the owner's death recap only (LDDamageRecap::Summarize): the health these hits really took (overkill
    // past zero excluded) and what they drained from the shield pool, in pool points. -1 everywhere else (match totals,
    // build stats, result seats): not known there, and never derived from DamageP2.
    UPROPERTY() int64 HealthLostP2 = -1;
    UPROPERTY() int64 ShieldBrokenP2 = -1;
    bool HasLedger() const { return HealthLostP2 >= 0 && ShieldBrokenP2 >= 0; }
    bool SameAttacker(const FLDDamageLine& Other) const { return Contender == Other.Contender && MonsterId == Other.MonsterId; }
    bool SameKey(const FLDDamageLine& Other) const
    {
        return SameAttacker(Other) && Source == Other.Source && Setter == Other.Setter && Consumed == Other.Consumed
            && Reaction == Other.Reaction && Ground == Other.Ground && bBurn == Other.bBurn;
    }
};

// B4 死因透视: one contender attacker of a death recap and the crafted skill it hurt the dead life with most in the window
// (Source), with the build cards installed on it at the death (one per copy) and the recipe they completed (none without one).
USTRUCT()
struct FLDRecapBuild
{
    GENERATED_BODY()
    UPROPERTY() FGuid Attacker;
    UPROPERTY() FLDCombatSourceRef Source;
    UPROPERTY() TArray<FName> Cards;
    UPROPERTY() FName Recipe;
};
// One point of a death recap's timeline (ST-03): hits of one attacker and source landing within LDDamageRecap's merge
// window, placed at the latest of them, BeforeMs before the fatal hit. HealthP2 + ShieldP2 is the committed damage
// (FLDDamageLine::DamageP2, overkill included), ShieldP2 the part the shield absorbed. HealthAfterP2/ShieldAfterP2 are the
// victim's pools right after the latest hit. Contender/MonsterId name the attacker as FLDDamageLine does.
USTRUCT()
struct FLDRecapHit
{
    GENERATED_BODY()
    UPROPERTY() int32 BeforeMs = 0;
    UPROPERTY() FGuid Contender;
    UPROPERTY() FName MonsterId;
    UPROPERTY() FLDCombatSourceRef Source;
    UPROPERTY() int64 HealthP2 = 0;
    UPROPERTY() int64 ShieldP2 = 0;
    UPROPERTY() int64 HealthAfterP2 = 0;
    UPROPERTY() int64 ShieldAfterP2 = 0;
    // The pools right before the first hit of the group (the line's start; overkill and heals between merged hits excluded).
    UPROPERTY() int64 HealthBeforeP2 = 0;
    UPROPERTY() int64 ShieldBeforeP2 = 0;
};

// One hard control or knockback the dead life received inside the recap window, clipped to it: it began BeforeMs before
// the fatal hit and lasted DurationMs (diminished as committed, cut at the death). Kind is ELDControlKind. Contender is
// the credited contender (invalid when the victim may not read it), MonsterId the camp member that applied it.
USTRUCT()
struct FLDRecapControl
{
    GENERATED_BODY()
    UPROPERTY() int32 BeforeMs = 0;
    UPROPERTY() int32 DurationMs = 0;
    UPROPERTY() uint8 Kind = 0;
    UPROPERTY() FGuid Contender;
    UPROPERTY() FName MonsterId;
};

// Server-only, never serialized. Resolved from the owning connection, the registered AI or a registered camp member.
struct FLDCombatCaller
{
    FLDMatchContext Match;
    ELDVictimKind Kind=ELDVictimKind::Contender;
    FGuid EntityId;                          // ContenderId, or camp member entity id
    TWeakObjectPtr<AController> Controller;  // human/AI controller; null for camp members
};

// ---------------------------------------------------------------- action requests

UENUM()
enum class ELDCombatTargetKind : uint8 { Missing, Self, Unit, Direction, Point, Prop };

USTRUCT()
struct FLDCombatTarget
{
    GENERATED_BODY()
    UPROPERTY() ELDCombatTargetKind Kind=ELDCombatTargetKind::Missing;
    UPROPERTY() FGuid Observed;                    // Unit, contender callers: observer-local handle
    UPROPERTY() uint32 ObservationEpoch=0;
    UPROPERTY() FVector_NetQuantizeNormal Direction=FVector::ZeroVector; // Direction: planar unit vector
    UPROPERTY() FVector_NetQuantize Point=FVector::ZeroVector;           // Point: requested ground point (GroundPoint skills)
    FLDCombatBodyRef ServerBody;                   // Unit from a registered camp member only; never replicated
};

// Direct request; DirectSequence is monotonic per contender (Q/W/D share it) or per camp member.
USTRUCT()
struct FLDCombatActionRequest
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation=0;
    UPROPERTY() uint32 Life=0;
    UPROPERTY() uint64 DirectSequence=0;
    UPROPERTY() ELDCombatEntry Entry=ELDCombatEntry::None;
    UPROPERTY() FLDCombatTarget Target;
    // Owner view SourceRevision that the input was armed against; a changed source is not re-interpreted.
    UPROPERTY() uint64 ExpectedSourceRevision=0;
};

USTRUCT()
struct FLDCombatCancelRequest
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation=0;
    UPROPERTY() uint32 Life=0;
    UPROPERTY() uint64 ThroughDirectSequence=0;
};

UENUM()
enum class ELDCombatRequestOrigin : uint8 { Direct, Nav };

// Server-side request identity; Nav keys are produced only by the server Navigation order.
struct FLDCombatRequestKey
{
    ELDCombatRequestOrigin Origin=ELDCombatRequestOrigin::Direct;
    uint32 Generation=0;
    FGuid Entity;
    uint32 Life=0;
    uint64 DirectSequence=0;   // Direct
    FLDMoveIdentity Move;      // Nav
    uint64 AttackCycle=0;      // Nav
    bool operator==(const FLDCombatRequestKey& Other) const
    {
        return Origin==Other.Origin && Generation==Other.Generation && Entity==Other.Entity && Life==Other.Life
            && DirectSequence==Other.DirectSequence && Move==Other.Move && AttackCycle==Other.AttackCycle;
    }
};

UENUM()
enum class ELDCombatPhase : uint8 { Queued, Accepted, Released, Finished, Rejected };

UENUM()
enum class ELDCombatReject : uint8
{
    None, InvalidRequest, NotOwner, StaleMatch, StaleLife, StaleRequest, RequestConflict, ReceiptExpired,
    Cancelled, StaleSource, SourceUnavailable, Busy, Cooldown, AttackNotReady,
    MomentumShort, ControlBlocked, TargetUnavailable, InvalidDirection, OutOfRange, Blocked, Dead,
    MatchClosed, AuthorityDataUnavailable, CapacityUnavailable,
    // Phase rejection code retained for combat receipt serialization.
    NotStarted,
    // K12: the release costs health the body cannot pay and live.
    HealthShort,
    // CB-01: a buffered pre-input press whose hold window ran out before the previous action let it start.
    PreInputExpired,
    // CB-04: a locked skill on a body whiffed at its release (it paid half its momentum and its cooldown runs
    // ALDCombatDirector::LockMissCooldownMs): its target left the reach plus LockSlackCm, sight to it broke, or it broke
    // the lock (lock_break) during the windup.
    LockMissOutOfRange, LockMissBlocked, LockMissBroken,
    // CB-04: a new lock on a body inside its lock_break window (UnlockableUntilMs); nothing was paid.
    TargetUnlockable
};

// Owner-only receipt. A Rejected receipt may still carry bProtectionRemoved: the intent broke protection.
USTRUCT()
struct FLDCombatActionReceipt
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation=0;
    UPROPERTY() uint32 Life=0;
    UPROPERTY() ELDCombatRequestOrigin Origin=ELDCombatRequestOrigin::Direct;
    UPROPERTY() uint64 DirectSequence=0;
    UPROPERTY() ELDCombatEntry Entry=ELDCombatEntry::None;
    UPROPERTY() uint64 CombatToken=0;      // 0 until accepted
    UPROPERTY() uint64 ReceiptRevision=0;
    UPROPERTY() ELDCombatPhase Phase=ELDCombatPhase::Rejected;
    UPROPERTY() ELDCombatReject Reject=ELDCombatReject::InvalidRequest;
    UPROPERTY() int64 MissCooldownMs=INDEX_NONE;
    UPROPERTY() bool bProtectionRemoved=false;
    UPROPERTY() uint64 LifeRevision=0;
    // P1-B 预输入上膛: a Queued receipt sent the moment the press (a Direct request or a cast order's Direct request) joined the
    // pre-input queue (ALDCombatDirector::BufferPreInputIntent); its slot shows it chambered until it fires or is refused.
    UPROPERTY() bool bBuffered=false;
};

// ---------------------------------------------------------------- aggressive intent and respawn protection

UENUM()
enum class ELDAggressiveIntentKind : uint8 { AttackUnit, AttackMove, BasicAttack, ActivateCharacter };

UENUM()
enum class ELDAggressionOrigin : uint8 { Navigation, Combat };

// Navigation: original Order/Epoch; Combat: the received DirectSequence with CancelEpoch 0.
// Derived repeat attacks reuse their navigation intent and never mint another removal.
struct FLDAggressionRequestKey
{
    ELDAggressionOrigin Origin=ELDAggressionOrigin::Navigation;
    uint64 Sequence=0;
    uint32 CancelEpoch=0;
};

struct FLDAggressiveIntent
{
    ELDAggressiveIntentKind Kind=ELDAggressiveIntentKind::AttackUnit;
    FLDAggressionRequestKey Request;
};

UENUM()
enum class ELDProtectionOutcome : uint8 { NotProtected, Removed, Rejected };

struct FLDProtectionReceipt
{
    uint32 Generation=0;
    FLDCombatBodyRef Body;
    FLDAggressionRequestKey Request;
    ELDProtectionOutcome Outcome=ELDProtectionOutcome::Rejected;
    bool bProtectionRemoved=false;
    uint64 LifeRevision=0;
    ELDCommitReject Reason=ELDCommitReject::InvalidRequest;
};

// ---------------------------------------------------------------- death facts (Combat -> Life / Growth / Camps / Capture)

UENUM()
enum class ELDNoRewardReason : uint8 { None, NoOwner, SelfInflicted, OwnerLeft };

UENUM()
enum class ELDDeathCause : uint8 { Damage };

struct FLDRewardBasis
{
    FName RewardDefinitionId;                 // contender: character id; camp member: monster id
    uint8 VictimLevelAtDeath=0;               // contender branch only; 0 for camp members
    uint64 VictimBuildRevisionAtDeath=0;      // contender branch only (last build revision Combat installed)
    bool bCreditOwnerEligibleAtDeath=false;   // another contender, still in the match at the fatal time
    ELDNoRewardReason NoRewardReason=ELDNoRewardReason::NoOwner; // None iff eligible
    uint8 CampAffixAtDeath=0;                 // P6 camp member branch only: ELDCampAffix of this life's camp spawn
    bool bPeddlerAtDeath=false;               // P6: the victim was the second-hand dealer
    uint8 CampStageAtDeath=0;                 // #97 camp member branch only: the growth stage this life spawned with
};

// Locked once at the first zero-HP commit; never rebuilt from HP, last attacker or current pawn.
struct FLDCommittedDeath
{
    FLDDeathKey Key;                      // LedgerMatch + VictimKey; the only dedup key
    FLDCombatBodyRef VictimBody;
    FGuid VictimContender;                // invalid for camp members
    FGuid FatalEffectId;                  // fingerprint only
    FGuid CreditOwner;                    // actual contender owner of the fatal effect; invalid = NoOwner
    FLDCombatSourceRef ReleasedSource;    // fingerprint; also the public kill notice's skill (LDGameModeLife)
    uint8 FatalReaction=0;                // ELDCombatReaction of the fatal hit; 0 = not a reaction
    FLDCombatBodyRef SourceBodyAtRelease; // fingerprint only
    FLDRewardBasis RewardBasis;
    // Contender victims with an eligible killer only: the other contenders still in the match whose latest assist
    // contribution fell within REWARD.AssistWindowSec before the fatal hit, sorted. Frozen with the fact.
    TArray<FGuid> Assisters;
    // Phase 2D: the assisters whose latest contribution fell within REWARD.BountyAssistWindowSec (a trending victim's bounty
    // assist share), sorted; a subset of Assisters.
    TArray<FGuid> BountyAssisters;
    // Contender victims only: the damage this life took within RecapWindowMs (REWARD.AssistWindowSec, the assist window)
    // before the fatal hit (LDDamageRecap::Summarize); the camp member definition of a fatal camp hit names that killer.
    TArray<FLDDamageLine> Recap;
    int64 RecapWindowMs=0;
    // ST-03 timeline of the same window (LDDamageRecap::Timeline): hits, controls received and the victim's max health.
    TArray<FLDRecapHit> RecapHits;
    TArray<FLDRecapControl> RecapControls;
    int64 RecapMaxHealthP2=0;
    // Contender victims killed by another contender's crafted skill only: that skill and the build cards installed on it
    // at the fatal hit (one per copy), the composition the public cast look never shows.
    FLDCombatSourceRef FatalSource;
    TArray<FName> FatalCards;
    // The headline recipe those cards completed on that skill at the fatal hit (LDSkillCraft::SkillRecipe); none without one.
    FName FatalRecipe;
    // B4: every contender attacker's main crafted skill of the recap window and its composition (LDDamageRecap::MaxBuilds).
    TArray<FLDRecapBuild> RecapBuilds;
    FName KillerMonsterId;
    ELDDeathCause Cause=ELDDeathCause::Damage;
    double OccurredAtSeconds=0;           // raw authority time of the fatal hit
    int64 OccurredAtMs=0;                 // checked ceil bucket of OccurredAtSeconds
};

// Committed hostile hit for camp retaliation (World consumes it idempotently by HitId). No hidden positions.
struct FLDCombatHostileContact
{
    FGuid HitId;
    FLDCombatBodyRef VictimBody;
    FLDCombatBodyRef SourceBody;   // releasing body (may have died since)
    FGuid CreditOwner;             // contender owner if any
    double OccurredAtSeconds=0;
    bool bDamaging=false;         // positive committed damage, including shield absorption; not control alone
};

// ---------------------------------------------------------------- build change (Growth compound commits -> Combat)

// A slot's crafted delivery; its values grow with the owner's level (LDSkillGrowth). bNonAttack: the slot is set to 非攻击
// (LDSkillCraft::ApplyNonAttack).
struct FLDLearnedActiveValue
{
    FName AbilityId;
    ELDCombatEntry Entry=ELDCombatEntry::None;   // Q, W or E
    bool bNonAttack=false;
};

// Complete post-change build. Empty arrays mean "none held"; nothing is merged with the previous build.
struct FLDBuildProjectionInput
{
    uint8 Level=0;
    // #198: the allocated points of each stat that holds any (canonical stat id, positive count).
    TArray<FLDStatPointsValue> StatPoints;
    TArray<FLDLearnedActiveValue> Actives;
    // Installed cards (FLDAttributeBuildValues::Cards), sorted by serial.
    TArray<FLDInstalledCardValue> Cards;
    // DEV test layer (FLDAttributeBuildValues::DevBonuses). Combat owns it: a Growth build change never names it and
    // keeps the installed one; only ALDCombatDirector::DevSetAttribute changes it, without a build revision.
    TArray<FLDDemoStatBonus> DevBonuses;
    // The grow cards' match growth (FLDAttributeBuildValues::CardGrowth). Combat owns it like DevBonuses: a Growth build
    // change keeps the installed one; only Combat's growth handlers change it, without a build revision.
    TArray<FLDDemoStatBonus> CardGrowth;
    // 越杀越大: the living body's kill growth; the projected max HP grows by it once, after every other term. Combat owns
    // it like CardGrowth and clears it at the body's death.
    int64 DailyGrowBp=0;
    uint64 ResultBuildRevision=0;      // strictly increasing
};

// The build revision Combat last installed for this contender (match start: 0 = the empty level-1 build).
struct FLDExpectedBuildVersions
{
    uint64 BuildRevision=0;
};

enum class ELDCombatPrepareError : uint8
{
    None, NotAuthority, StaleMatch, UnknownContender, StaleBuild, InvalidInput, Catalog,
    NumericUnderflow, NumericDomain, CapacityExceeded
};

// One row per learned active after the change; a relearned definition keeps its track inside Combat Prepare.
struct FLDCombatBindingPlan
{
    ELDCombatEntry Entry=ELDCombatEntry::None;
    FLDCombatSourceRef Source;
    FGuid IssuedCooldownId;      // persistent cooldown identity, one per learned definition (per slot for crafted rows)
    int64 ReadyAtMs=0;           // inherited absolute end; <= now means ready
    bool bNewTrack=false;
    // A crafted slot changed its delivery: its cooldown family's existing track now binds Source.DefinitionId.
    bool bRebind=false;
};

// Opaque and move-only; only ALDCombatDirector::ApplyBuildChange consumes it inside the same permit scope.
class FLDPreparedCombatProjection
{
public:
    FLDPreparedCombatProjection(FLDPreparedCombatProjection&&)=default;
    FLDPreparedCombatProjection& operator=(FLDPreparedCombatProjection&&)=default;
    FLDPreparedCombatProjection(const FLDPreparedCombatProjection&)=delete;
    FLDPreparedCombatProjection& operator=(const FLDPreparedCombatProjection&)=delete;
    const TArray<FLDCombatBindingPlan>& Bindings() const { return BindingPlan; }
    const FLDAttributeProjection& Attributes() const { return Projection; }
    bool AppliesToLiveBody() const { return bAlive; }
private:
    friend class ALDCombatDirector;
    FLDPreparedCombatProjection()=default;
    FLDMatchContext Match;
    FGuid Contender;
    FLDExpectedBuildVersions Expected;
    FLDBuildProjectionInput Input;
    FLDAttributeProjection Projection;
    TArray<FLDCombatBindingPlan> BindingPlan;
    uint64 ExpectedSourceRevision=0;
    bool bAlive=false;
    FLDCombatBodyRef Body;
    uint64 ExpectedResourceRevision=0;
    int64 NewHPP2=0, NewMaxHPP2=0;
};

struct FLDCombatPrepareResult
{
    TOptional<FLDPreparedCombatProjection> Value;
    ELDCombatPrepareError Error=ELDCombatPrepareError::None;
    FString Message;
    bool IsSuccess() const { return Value.IsSet() && Error==ELDCombatPrepareError::None; }
};

// ---------------------------------------------------------------- camp members

struct FLDCampResetInput
{
    FLDCombatBodyRef Body;                 // current live CampMember body
    uint64 ReturnEpoch=0;                  // World-owned; reset key = LedgerMatch + Victim + ReturnEpoch
    FVector HomeFootCm=FVector::ZeroVector;
    // #28: World proved this return a dead end (CAMP.ReturnDeadEnd*); the reset applies where the member stands.
    bool bInPlace=false;
    // 游斗: a member that leashed away from a holder of the agility milestone regains at most this share of its maximum HP
    // (10000 = the full reset).
    int64 RegainBp=10000;
    uint64 ExpectedResourceRevision=0;     // from ReadCombatBody
    uint64 ExpectedStateRevision=0;
};

class FLDPreparedCampReset
{
public:
    FLDPreparedCampReset(FLDPreparedCampReset&&)=default;
    FLDPreparedCampReset& operator=(FLDPreparedCampReset&&)=default;
    FLDPreparedCampReset(const FLDPreparedCampReset&)=delete;
    FLDPreparedCampReset& operator=(const FLDPreparedCampReset&)=delete;
private:
    friend class ALDCombatDirector;
    FLDPreparedCampReset()=default;
    FLDCampResetInput Input;
    FLDMatchContext Match;
    int64 MaxHPP2=0;
};

struct FLDCampResetPrepareResult
{
    TOptional<FLDPreparedCampReset> Value;
    bool bAlreadyApplied=false;            // same key already reset: read-only replay, do not Apply
    ELDCombatPrepareError Error=ELDCombatPrepareError::None;
    FString Message;
};

// Server-only read of one registered body for the camp/AI owner's decisions about *its own* body.
struct FLDCombatBodyRead
{
    FLDCombatBodyRef Body;
    bool bPendingDeath=false;
    int64 HPP2=0, MaxHPP2=0, MomentumP2=0, MaxMomentumP2=0, ShieldP2=0;
    uint64 ResourceRevision=0;
    uint64 StateRevision=0;
    int64 RootedUntilMs=0;               // 0 when not rooted
    bool bActionInProgress=false;
    ELDCombatEntry ActionEntry=ELDCombatEntry::None;  // the winding-up action's entry while bActionInProgress
    int64 ActionReleaseAtMs=0;           // the winding-up action's release instant while bActionInProgress
    int64 NextAttackAtMs=0;
    double AttackRangeCm=0;
    bool bMovementAllowed=false;         // alive, not pending death, neither rooted nor stunned
    bool bAttackAllowed=false;           // alive, not pending death, neither disarmed nor stunned; Root does not block attacks
    bool bBasicAttackReady=false;        // attack allowed, no action in progress and now >= NextAttackAtMs
};

// ---------------------------------------------------------------- owner read model (HUD / AI self)

USTRUCT()
struct FLDCombatEntryView
{
    GENERATED_BODY()
    UPROPERTY() ELDCombatEntry Entry=ELDCombatEntry::None;
    UPROPERTY() ELDCombatSourceKind SourceKind=ELDCombatSourceKind::None;
    UPROPERTY() FName DefinitionId;                  // None = empty slot
    UPROPERTY() uint8 TargetMode=0;                  // ELDDemoTargetMode
    UPROPERTY() int32 RangeCm=0;
    // The lines a skill laying a wall or a tape lays as it would release now (its area included): the wall's whole length and
    // the tape's length, 0 when it lays none. Its HUD preview and drag (ALDPlayerController::LineAimLengthCm).
    UPROPERTY() int32 WallLengthCm=0;
    UPROPERTY() int32 TapeLengthCm=0;
    // Mechanics phase 2 aim shapes, as the release would place them now: the wall's whole thickness; a spring trap's catch
    // radius and launch distance (its drag sets the launch); a standing board's face width (its drag sets the face); a
    // flight's wall bounces and whether it comes back; the push its hits carry (0 for a pull or none).
    UPROPERTY() int32 WallThickCm=0;
    UPROPERTY() int32 TrapRadiusCm=0;
    UPROPERTY() int32 TrapLaunchCm=0;
    UPROPERTY() int32 BoardWidthCm=0;
    UPROPERTY() int32 BoardAheadCm=0;
    UPROPERTY() uint8 FlightBounces=0;
    UPROPERTY() bool bFlightReturns=false;
    UPROPERTY() int32 KnockCm=0;
    // A link_line stake (拉帮结派) as the release would place it now: its post's body radius (0 without one), and whether it
    // stands at the caster's foot rather than on the aim point or the locked target's feet (LDCombatSourceRules::
    // StakeAtCasterFoot). Its line runs to every other live creation of its owner, else back to the owner, at any length.
    UPROPERTY() int32 StakeRadiusCm=0;
    UPROPERTY() bool bStakeAtFeet=false;
    // P1-B 地面投掷超射程规则: a ground skill whose release places a standing creation the player sets on a spot (a wall, a
    // mine, a tape, a stake: LDSkillCraft::PrecisePlacement of its composed effects). Under the Smart overreach rule it walks
    // into range and lands on the clicked point; every other ground skill casts at once on its range's rim.
    UPROPERTY() bool bPrecisePlacement=false;
    // P1-C 单一权威几何: the radii (cm) this release would hit with now, as the authority lays them (ALDCombatDirector::
    // ReleaseGeometryOf: the cards and reshapes, 大块头有威慑 on a self area, 越杀越大 on every radius). AreaRadiusCm: a self
    // skill's area round the feet, any other skill's ground impact (a flight's landing impact), else its self area;
    // ZoneRadiusCm: the widest zone it leaves; ProjectileRadiusCm: a directional flight's half width. 0 where it has none.
    // The aim preview reads only these (LDHUD::AimRadiiOf).
    UPROPERTY() float AreaRadiusCm=0.f;
    UPROPERTY() float ZoneRadiusCm=0.f;
    UPROPERTY() float ProjectileRadiusCm=0.f;
    // 天女散花 on a ground release: its landings (projectile_fan's count, 0 without a fan) and the fan's whole angle; the held
    // aim previews each landing by the authority's own spread (LDGroundFan::Spots).
    UPROPERTY() uint8 GroundFanCount=0;
    UPROPERTY() float GroundFanAngleDegrees=0.f;
    UPROPERTY() int64 MomentumCostP2=0;
    // A learned Q/W/E as it would release now: the product of its card damage factors (K09/K12/K16/K17/K18 and an armed
    // K05; 10000 = none) and the cooldown its next release would issue after haste and cards (0 when unknown).
    UPROPERTY() int64 DamageFactorBp=10000;
    // The same factors one per card (FactorKeys[i] the card, FactorBps[i] its summed bp), for the build page's breakdown.
    UPROPERTY() TArray<FName> FactorKeys;
    UPROPERTY() TArray<int64> FactorBps;
    UPROPERTY() int64 NextCooldownMs=0;
    UPROPERTY() FGuid IssuedCooldownId;              // persistent cooldown identity; owner view only
    UPROPERTY() int64 ReadyAtMs=0;                   // persistent track end; <= now means ready
    UPROPERTY() int64 CooldownMs=0;                  // duration last issued on this track, for the UI ratio
    // 分期: the part of CooldownMs the last release added for its momentum shortfall (0 = none).
    UPROPERTY() int64 InstallmentMs=0;
    // Skill charges (LDCombatSourceRules::SkillCharges, and D05's dash charges on D or a dashing skill); the ready ones follow from ReadyAtMs and CooldownMs at any instant
    // (LDCombatSourceRules::ChargesReady).
    UPROPERTY() uint8 Charges=1;
    // blink_back: until this authority time the cooling key dashes back to the release's creation (free); 0 = no window.
    UPROPERTY() int64 BlinkUntilMs=0;
    // 脑子转得快 (Phase 2E): until this authority time this learned skill's next release takes the quick-wit momentum cut
    // (another skill's hit armed it); 0 = none. The action bar's cyan arcs.
    UPROPERTY() int64 QuickWitUntilMs=0;
    UPROPERTY() ELDCombatReject Unavailable=ELDCombatReject::None; // current blocking reason, display only
};

// Control blocks for status display; the authority checks stay in Combat.
UENUM()
enum class ELDCombatControlBlock : uint8
{
    None=0, Move=1, Basic=2, Cast=4, Displacement=8
};

USTRUCT()
struct FLDCombatStatusView
{
    GENERATED_BODY()
    UPROPERTY() uint8 StatusId=0;                    // ELDDemoStatusId
    UPROPERTY() int64 ExpiresAtMs=0;
    UPROPERTY() int64 AmountP2=0;                    // shield amount; 0 otherwise
    UPROPERTY() uint8 ControlBlocks=0;               // ELDCombatControlBlock bits
    UPROPERTY() bool bIsPassive=false;
    UPROPERTY() uint8 Stacks=1;                      // #147 breach and burn layers; 1 otherwise
    UPROPERTY() FGuid SourceContender;              // ST-03: the applier when another roster contender; invalid for self, camps and none
};

USTRUCT()
struct FLDCombatAttributeRowView
{
    GENERATED_BODY()
    UPROPERTY() uint8 Attribute=0;                   // ELDProjectedAttribute
    UPROPERTY() FLDDemoRational Base;
    UPROPERTY() FLDDemoRational Level;
    UPROPERTY() FLDDemoRational Choices;             // #198: the allocated stat points' flat term
    UPROPERTY() FLDDemoRational Cards;               // the installed cards' flat term (Y13, grow cards)
    UPROPERTY() FLDDemoRational PercentBonus;        // summed additive ratio terms of the build, the DEV layer excluded
    UPROPERTY() FLDDemoRational Dev;                 // DEV test layer flat term; zero outside a DEV test session
    UPROPERTY() FLDDemoRational DevPercent;          // DEV test layer ratio term
    UPROPERTY() FLDDemoRational Temporary;           // timed/conditional flat terms of the current life
    UPROPERTY() FLDDemoRational TemporaryPercent;    // timed/conditional ratio terms minus the strongest slow (signed)
    UPROPERTY() FLDDemoRational Final;
    UPROPERTY() bool bClamped=false;
};

// Action-cue facts of one body life at authority ms: the last released action, the dash end and the last landed hit
// (body state), plus the action winding up (filled when read). LDCombatCues selects the visible cue from them.
// One build card trigger as its owner's receipt (owner-only): the card's key, the skill it rode where one did (an encore's
// repeated skill), the authority instant and a director-wide serial so two triggers in one instant both arrive.
USTRUCT()
struct FLDCardTriggerCue
{
    GENERATED_BODY()
    UPROPERTY() FName Card;
    UPROPERTY() FName Host;
    UPROPERTY() int64 AtMs=0;
    UPROPERTY() uint32 Serial=0;
};

USTRUCT()
struct FLDCombatCueFacts
{
    GENERATED_BODY()
    UPROPERTY() bool bActing=false;
    UPROPERTY() bool bActingBasic=false;
    UPROPERTY() int64 ActingStartedAtMs=0;
    UPROPERTY() int64 ActingReleaseAtMs=0;
    UPROPERTY() bool bReleasedBasic=false;
    // The combo step (1..3) of the released basic; 0 for a released ability (hit feel picks its tier from it).
    UPROPERTY() uint8 ReleasedComboStep=0;
    UPROPERTY() int64 ReleasedStartedAtMs=0;
    UPROPERTY() int64 ReleasedAtMs=0;                // 0 = nothing released in this life
    // The learned Q/W/E of the acting non-basic action, else of the last released one (None for a basic or the innate
    // dash): the own body's skill look survives a release snapshot that already cleared the action slot.
    UPROPERTY() FName CastDefinitionId;
    UPROPERTY() int64 DashUntilMs=0;
    UPROPERTY() int64 LastHitAtMs=0;                 // 0 = not hit in this life
    UPROPERTY() FGuid LastHitId;                      // identity of the last resolved hit in this life
    UPROPERTY() uint8 LastHitLook=0;                  // ELDObservedHitLook; recent server-resolved hit presentation only
    UPROPERTY() uint8 LastHitFlags=0;                 // LDObservation::EHitFlags for this hit
    // Spec §12: the last reaction this life suffered (ELDCombatReaction) and when; observers float its name over the body.
    UPROPERTY() uint8 LastReaction=0;
    UPROPERTY() int64 LastReactionAtMs=0;
    // The incoming element that set it off (ELDCombatElement): the reaction's ink (the pair is symmetric).
    UPROPERTY() uint8 LastReactionElement=0;
    // The last body event without a hit (LDObservation::EBodyEvent) and when; 0 = none in this life.
    UPROPERTY() uint8 LastEventCue=0;
    UPROPERTY() int64 LastEventCueAtMs=0;
    UPROPERTY() int64 LastCleanseAtMs=-1;   // Successful dispel on this body life, independent of other events.
    // The owner's hit receipt: the last blow this life landed (LDCombatCues::ConfirmsDealt). Owner-only; it never names
    // or locates the target.
    UPROPERTY() int64 LastDealtAtMs=0;               // 0 = nothing landed in this life
    UPROPERTY() uint8 LastDealtLook=0;               // ELDObservedHitLook
    UPROPERTY() uint8 LastDealtFlags=0;              // LDObservation::EHitFlags
    // The receipt's blow came from a supersonic skill flight (LDSkillCraft::EFlightTier): it holds and kicks like a critical
    // hit (LDHitFeel::ConfirmOf).
    UPROPERTY() bool bLastDealtSupersonic=false;
    // Owner-only receipts of damage over time (burn ticks, periodic pulses), which never stamp the receipt above. Each is a
    // ring of LDCombatCues::PeriodicSlots rows written at Serial % slots (Serial counts every row of this life), so a
    // replication carries only the rows that changed.
    // Dealt: the raw hit id of each tick this life dealt; the owner's client matches LDObservation::ScopedHitId(its
    // handle, id) against a visible unit's RecentHitId. It never names or locates the target.
    UPROPERTY() TArray<FGuid> PeriodicDealtIds;
    UPROPERTY() uint32 PeriodicDealtSerial=0;
    // Taken: the HP each tick on this body took, by an opaque source key (LDCombatCues::PeriodicSourceKey, salted with
    // this life's identity, which the client never sees): it groups ticks by source without naming the source.
    UPROPERTY() TArray<uint32> PeriodicTakenSources;
    UPROPERTY() TArray<int32> PeriodicTakenP2;
    UPROPERTY() uint32 PeriodicTakenSerial=0;
    // Owner-only timestamp of the last tactical world pickup (slipper drop or recovery orb) in this life.
    UPROPERTY() int64 LastPickupAtMs=0;
    UPROPERTY() int64 LastRecoveryPackAtMs=0;
    // Owner-only (CB-05): the last own basic that swung at nothing because its committed target left sight during the
    // windup; 0 = none in this life.
    UPROPERTY() int64 LastMissAtMs=0;
    // Owner-only (CB-02): the last innate dash clamped to no distance by an enemy right ahead; 0 = none in this life.
    UPROPERTY() int64 LastDashStoppedAtMs=0;
    // Owner-only receipt of the last rune taking effect on this body (a refresh of an active rune stamps it again) and its
    // ELDFieldPickupKind.
    UPROPERTY() int64 LastRuneAtMs=0;
    UPROPERTY() uint8 LastRuneKind=0;
    // Owner-only: the build cards that triggered for this contender recently (ALDCombatDirector::CardTriggerCueMs), oldest
    // first; the HUD tells each new serial once.
    UPROPERTY() TArray<FLDCardTriggerCue> CardTriggers;
};

USTRUCT()
struct FLDCombatPreviewBonus
{
    GENERATED_BODY()
    UPROPERTY() TArray<FLDDemoStatBonus> Stats;
    UPROPERTY() int64 ExpiresAtMs=0;
    // What granted it (a card, rune, airdrop or route exit id), so the owner can name a temporary bonus (PV-04).
    UPROPERTY() FName SourceDefinition;
};

USTRUCT()
struct FLDCombatPreviewSlow
{
    GENERATED_BODY()
    UPROPERTY() int64 RatioBp=0;
    UPROPERTY() int64 ExpiresAtMs=0;
};

// One installed growth card's current count on the owner's build, by card copy (Serial): K16 whole idle seconds of its ready
// skill and Y22 of no damage (the counted ones: in a fight, and the carry before it), K17 contender hits of its skill this
// match, K18 other skills released inside its window, Y23 whole seconds on the own ground state, Y24 open tally marks. The
// card's step times Count is its current bonus. A copy without a row counts 0. Owner-only.
USTRUCT()
struct FLDCombatCardStackView
{
    GENERATED_BODY()
    UPROPERTY() uint16 Serial=0;
    UPROPERTY() FName CardId;
    UPROPERTY() int32 Count=0;
};

// Single owner publication of the Combat self projection; consumers reject an older Revision.
USTRUCT()
struct FLDCombatOwnerView
{
    GENERATED_BODY()
    UPROPERTY() uint32 Generation=0;
    UPROPERTY() uint32 Life=0;
    UPROPERTY() uint64 Revision=0;
    UPROPERTY() int64 AsOfMs=0;
    UPROPERTY() bool bHasBody=false;
    UPROPERTY() int64 HPP2=0;
    UPROPERTY() int64 MaxHPP2=0;
    UPROPERTY() int64 MomentumP2=0;
    UPROPERTY() int64 MaxMomentumP2=0;
    // Spec §6.5: this owner's recent counted chain ends (oldest first; each serial once).
    UPROPERTY() TArray<FLDChainEndView> Chains;
    UPROPERTY() int64 ShieldP2=0;
    // 回本 (physique milestone): HP paid for an action that damage dealt before ReclaimUntilMs heals back (0 = none).
    UPROPERTY() int64 ReclaimP2=0;
    UPROPERTY() int64 ReclaimUntilMs=0;
    // 千层: the cap of the lasting shield at the current max HP and resistance (0 without the tier). 盾在人在: the shield a
    // channel needs to hold against control (0 without the top tier).
    UPROPERTY() int64 ShieldCapP2=0;
    UPROPERTY() int64 HoldShieldNeedP2=0;
    // 掏兜: the carrier this contender's stacks are on and how many, until PickpocketUntilMs (0 stacks = none).
    UPROPERTY() FGuid PickpocketTarget;
    UPROPERTY() int32 PickpocketStacks=0;
    UPROPERTY() int64 PickpocketUntilMs=0;
    // Match counts for the one-line notices (FLDCombatEntityRecord): 游斗 held a member's HP, 掏兜 knocked an emblem loose
    // (Knocked) or knocked the own one loose (KnockedOff).
    UPROPERTY() uint32 LeashHeldCount=0;
    UPROPERTY() uint32 KnockedCount=0;
    UPROPERTY() uint32 KnockedOffCount=0;
    // Phase 2F: 画地为牢 held a carrier's read for this contender; 重装接盘 cut a push on him; a 加速带 pad sped him.
    UPROPERTY() uint32 ZoneChannelHoldCount=0;
    UPROPERTY() uint32 HeavyCarryCount=0;
    UPROPERTY() uint32 BoostCount=0;
    // Current effective HP regeneration in points/second; owner-only display, not writable resource state.
    UPROPERTY() double HPRegenPerSec=0;
    // The combo step of the last released basic (0 = none) and its AttackStart; a start after COMBO.ResetSec is step 1.
    UPROPERTY() uint8 ComboStep=0;
    UPROPERTY() int64 ComboStartMs=0;
    UPROPERTY() uint64 SourceRevision=0;
    // Inputs needed to reproduce this owner's build and temporary projection without mutating authority state.
    UPROPERTY() uint64 InstalledBuildRevision=0;
    UPROPERTY() bool bPreviewLiving=false;
    UPROPERTY() bool bPreviewFinalField=false;
    UPROPERTY() TArray<FLDDemoStatBonus> PreviewDevBonuses;
    // The grow cards' match growth Combat installed (Y19-Y21, LDAttributeProjection's CardGrowth term), living or dead.
    UPROPERTY() TArray<FLDDemoStatBonus> CardGrowth;
    // A12: the focus stacks of this life while they last (0 when none); the preview adds their haste like the authority.
    UPROPERTY() int32 PreviewFocusHits=0;
    // The growth cards' counts (FLDCombatCardStackView): whole steps and counts, so a row changes at most once a second.
    UPROPERTY() TArray<FLDCombatCardStackView> CardStacks;
    UPROPERTY() TArray<FLDCombatPreviewBonus> PreviewBonuses;
    UPROPERTY() TArray<FLDCombatPreviewSlow> PreviewMoveSlows;
    UPROPERTY() TArray<FLDCombatPreviewSlow> PreviewAttackSlows;
    UPROPERTY() TArray<FLDCombatEntryView> Entries;  // Q, W, Dash
    UPROPERTY() TArray<FLDCombatStatusView> Statuses;
    UPROPERTY() int64 NextAttackAtMs=0;
    UPROPERTY() ELDCombatEntry ActionEntry=ELDCombatEntry::None;
    UPROPERTY() ELDCombatPhase ActionPhase=ELDCombatPhase::Finished; // Accepted while a windup is pending
    UPROPERTY() uint64 ActionToken=0;
    UPROPERTY() int64 ActionReleaseAtMs=0;
    // 连珠炮 (Review1-A): the direct request whose barrage is still firing and its last shot's authority time (0 = none): the
    // owner client syncs its aim for it meanwhile (ALDPlayerController::ServerBarrageAim, throttled).
    UPROPERTY() uint64 BarrageSequence=0;
    UPROPERTY() int64 BarrageUntilMs=0;
    // Voluntary movement is blocked (Root or Stun); the client movement prediction reads it.
    UPROPERTY() bool bRooted=false;
    UPROPERTY() float MoveSpeedCmPerSec=0;
    // Spec §8.3: the own body stands on an enemy's ice: it accelerates and brakes at this scale (1 elsewhere); the client
    // movement prediction reads the same authoritative parameter.
    UPROPERTY() float MoveAccelScale=1.f;
    // Its braking deceleration and ground friction scales (路面结冰: a released body slides, a turn drifts).
    UPROPERTY() float MoveBrakeScale=1.f;
    UPROPERTY() float MoveFrictionScale=1.f;
    // 越杀越大: the own body's size growth in percent (0 normal).
    UPROPERTY() uint8 GrowPct=0;
    UPROPERTY() float AttackRangeCm=0;
    UPROPERTY() TArray<FLDCombatAttributeRowView> Attributes;
    UPROPERTY() bool bOutOfCombatRegenActive=false;
    // D21 (#79): the own body stands in a dorm, and the dorm's fast recovery is running.
    // The own body's action cue facts; the owner selects its cue with LDCombatCues at the public clock.
    UPROPERTY() FLDCombatCueFacts Cues;
    // #198 combat window (absolute authority ms): until here the contender counts as in combat for the HUD's fold of the
    // field summary (#219); <= now means out of combat, 0 means no combat action yet. Persists across lives. #222: no build
    // command reads it.
    UPROPERTY() int64 BuildSafeAtMs=0;
    // The server-fixed duration of this life's respawn wait, for the owning player's countdown only.
    UPROPERTY() int64 RespawnDurationMs=0;
    // Auto-empower (LDAutoEmpower): whether the authority runs the experiment, the host the next empowered action takes and
    // its processor (ELDEmpowerProcessor), whether the owner chose it, the last host request judged, the bar it needs and
    // its price, and this life's empowered actions with the last one's instant (the owner's notice).
    UPROPERTY() bool bUnlimitedSkills=false;
    UPROPERTY() bool bEmpowerEnabled=false;
    UPROPERTY() ELDCombatEntry EmpowerHost=ELDCombatEntry::None;
    UPROPERTY() uint8 EmpowerProcessor=0;
    UPROPERTY() bool bEmpowerHostChosen=false;
    UPROPERTY() uint64 EmpowerHostSequence=0;
    UPROPERTY() int64 EmpowerThresholdP2=0;
    UPROPERTY() int64 EmpowerCostP2=0;
    UPROPERTY() int32 Empowerments=0;
    UPROPERTY() int64 LastEmpowerAtMs=0;
    // 淫人王 step 2 (DUEL.Parry / DUEL.Whiff; all 0 outside a brawl): the innate parry (F): whether this ruleset has it, when it
    // is ready again, until when its window is open (0 when closed), and until when a whiff or a parry that caught nothing
    // leaves the owner unable to start a basic or a skill (walking stays free).
    UPROPERTY() bool bDuelParry=false;
    UPROPERTY() int64 DuelParryReadyAtMs=0;
    UPROPERTY() int64 DuelParryUntilMs=0;
    UPROPERTY() int64 DuelActLockUntilMs=0;
};
