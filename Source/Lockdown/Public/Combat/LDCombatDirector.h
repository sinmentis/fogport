#pragma once
#include "CoreMinimal.h"
#include "Combat/LDDashContactRules.h"
#include "GameFramework/Actor.h"
#include "Combat/LDCombatEvaluationTypes.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDAssistRules.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDCombatPreInput.h"
#include "Combat/LDDamageRecap.h"
#include "Combat/LDChainRules.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDProtoFlags.h"
#include "Combat/LDCombatMechanics.h"
#include "Combat/LDMonsterRules.h"
#include "Combat/LDCombatKeywords.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDMomentum.h"
#include "Combat/LDAutoEmpower.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDBuildBlueprint.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDViewTypes.h"
struct FLDCampCard;
struct FLDDailyTetherView;

#include "LDCombatDirector.generated.h"

namespace LDAirdrop { struct FCandidate; }

struct FLDAirdropRewardFact
{
    int64 HpBeforeP2 = 0;
    int64 HpAfterP2 = 0;
    int64 MomentumBeforeP2 = 0;
    int64 MomentumAfterP2 = 0;
    int64 MoveSpeedBonusUntilMs = 0;
};

// Which momentum book a change goes to (the LD_MOMENTUM line of a life or rest, LDMomentum::FLedger).
enum class ELDMomentumBook : uint8 { Basic, Combat, Skill, Reaction, Other, Idle, Spent };

class ALDCharacter;
class ULDCharacterMovementComponent;
class ALDGameMode;
class ILDLifeAuthority;
class ALDPlayerController;
class FLDDemoContentSnapshot;
enum class ELDGrowthReason : uint16;
struct FLDDemoAbilityDefinition;
struct FLDDemoAbilityValues;
namespace LDTactical { struct FOutOfCombatRecovery; }
struct FLDDemoTargetDefinition;
struct FLDInnateDashTerms;
struct FLDNativeMotionBatch;
struct FLDCombatDashContact;

// What one release shares across all of its hits: PaidMomentumP2 is the
// momentum this release really paid (after K08). Factors are the damage factors the release
// locked (K09/K12/K16/K17, Y22), carried by every native direct hit of it. MomentumStruck holds the bodies whose first native
// direct hit of this release already gained MOMENTUM.SkillHit; bAutoRecast marks a
// K06 repeat (it never repeats again).
struct FLDCombatHit;
struct FLDReleaseCardSnapshot;
// 淫人王 build rules: one press of a skill, shared by its release, its fanned flights, its barrage's follow-up shots and its
// repeats (each has a cast ledger of its own). Kept in every ruleset; only the brawl's FLDBrawlBuild reads it.
struct FLDCombatPress
{
    // The bodies it already struck: a further hit deals BUILD.FollowupShare.
    TArray<FLDCombatBodyRef> Struck;
    // An amplifier already acted on it (BUILD.AmpsPerRelease).
    bool bAmpUsed=false;
};
struct FLDCombatCastLedger
{
    TSharedPtr<FLDCombatPress> Press;
    TSharedPtr<const FLDReleaseCardSnapshot> ReleaseCards;
    TArray<FLDCombatBodyRef> MomentumStruck;
    // The bodies this release already hard-controlled: one release controls each body once (bounces, pierces, pulses and
    // repeats included).
    TArray<FLDCombatBodyRef> ControlStruck;
    // tether: the release already tied its first body.
    bool bTethered=false;
    // The bodies it tied so far (tether count).
    int32 Ties=0;
    // swap: the release already traded places (with a body or one of its owner's bags).
    bool bSwapped=false;
    int64 PaidMomentumP2=0;
    // The momentum the release's card and payload grants may still return (LDSkillCraft::RefundRoom): at most its compiled
    // cost in all (GrantCastRefund), so no skill and passive set gains net momentum from its own release.
    int64 RefundCapP2=0, RefundedP2=0;
    // hp_paid_damage: the damage the health this release paid turns into, settled once by its first native hit.
    int64 PaidHealthDamageP2=0;
    FLDCombatSourceRef PaidHealthCard;
    TArray<FLDDamageFactor> Factors;
    int64 RuneSpellAmpBp = 0;
    bool bAutoRecast=false;
    // Hit riders of this release (a build card's momentum gain, momentum steal and dash back, LDCombatBranchDirector.cpp):
    // applied by every native direct hit it lands. RiderStruck: the bodies a once-per-target rider already reached.
    TArray<FLDDemoEffectDefinition> Riders;
    TArray<FLDCombatBodyRef> RiderStruck;
    // hit_refund: the share of its own remaining cooldown the release returns on its first native hit (once).
    int64 HitRefundBp=0;
    bool bHitRefunded=false;
    // Phase 2E 点名换人 (hit_refund): the share a contender without the holder's mark returns instead (once per release, at
    // most once per the slot's FreshWindowMs: FLDCombatTrack::FreshRefundReadyAtMs), the mark the release's contender hits
    // leave (RefreshMarkMs) and what the release already returned (RefundedBp of the cooldown left when it first refunded).
    int64 FreshRefundBp=0, FreshWindowMs=0, RefreshMarkMs=0, RefundedBp=0;
    bool bFreshRefunded=false;
    // Phase 2E 手感火热: the release's first struck body already took (or missed) its sweet spot.
    bool bSweetTaken=false;
    // Phase 2E 人堆增压: the enemy contenders the release struck so far (crowd_surge counts them).
    TArray<FLDCombatBodyRef> CrowdStruck;
    // projectile_return on the release: its 后撤 (dash_back) comes back to where it started.
    bool bRecoilReturns=false;
    // 淫人王 step 2: the release struck an enemy contender, or was caught by a parry or a dash guard (the whiff judgement and
    // the cast telemetry, ALDCombatDirector::AdvanceDuel).
    bool bDuelStruck=false, bDuelParried=false, bDuelGuarded=false;
    // Auto-empower: the caster's serial of an empowered release (0 = none); its hits never give their caster momentum.
    int32 EmpowerSerial=0;
    // Source inheritance: the release's payload template (BuildReleasePayload). Every carrier the release leaves behind (zone,
    // tether, bag, trap, link line, stored shield, tab) reads its riders and settles from it (DerivedHit).
    TSharedPtr<const FLDCombatHit> SourcePayload;
    // Anti-recursion: a derived settle reaches each body once per release and trigger (TakeDerived); derived hits never
    // start another derived settle, refund or momentum.
    TArray<TPair<uint16,FGuid>> DerivedSettled;
    bool TakeDerived(uint16 Kind, const FGuid& Target)
    {
        const TPair<uint16,FGuid> Key(Kind,Target);
        if (DerivedSettled.Contains(Key)) { return false; }
        DerivedSettled.Add(Key);
        return true;
    }
    // Self yields deferred or shared by a re-routing card (share_yield): the release's shield, heal and self
    // buff amounts, granted later by their own rule instead of at release.
    int64 YieldShieldP2=0, YieldShieldMs=0, YieldHealP2=0;
    TOptional<FLDDemoEffectDefinition> YieldBuff;
    // share_yield: the bodies the release struck so far (at most its count).
    int32 YieldHits=0;
    // share_yield: the deferred share periodic hits (zone pulses) granted so far, at most YieldPulseCapBp.
    int64 YieldPulseBp=0;
    static constexpr int64 YieldPulseCapBp=5000;
    // The caster and exit of the release: deferred yields go back to it.
    FLDCombatBodyRef Caster;
    FLDCombatSourceRef Exit;
    // A dragged ground release (tape, wall): the planar unit line its creations lie along; zero lays them square to the throw.
    FVector LineAlong=FVector::ZeroVector;
    // Re-routing atoms of the release (shield_store, zone_attach, creation_burst, share_yield, link_line, tab,
    // blink_back), read by the carriers they re-route.
    TArray<FLDDemoEffectDefinition> Routes;
    const FLDDemoEffectDefinition* Route(ELDDemoEffectOp Op) const
    { return Routes.FindByPredicate([Op](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==Op; }); }
    // A self-yield route defers the release's shield, heal and self buff (one row at most: copies merge in LDSkillCraft::AddCopy).
    const FLDDemoEffectDefinition* SelfYieldRoute() const
    {
        return Routes.FindByPredicate([](const FLDDemoEffectDefinition& Row)
        {
            const ELDDemoEffectOp Op=Row.GetOp();
            return Op==ELDDemoEffectOp::ShareYield;
        });
    }
    // zone_attach: the first body that touched one of the release's creations, its owner too (they ride it).
    FLDCombatBodyRef AttachTo;
    // When the creations were first seen riding it (their public Attached cue); -1 before.
    int64 AttachCuedAtMs=-1;
    // shield_store: a shield branch carries a copy of the release payload until break or expiry.
    bool bStored=false;
};

// The empowered shield-layer and dash-end terms of one life (LDCombatBranchDirector.cpp, LDCombatEmpowerDirector.cpp).
struct FLDCombatBranchState
{
    // A build card's self_buff cut: hits from other bodies keep 1 - GuardBp of their share until GuardUntilMs.
    int64 GuardBp=0, GuardUntilMs=0;
    // A build card's bound self vulnerability: hits from other bodies deal ExposedBp more until ExposedUntilMs.
    int64 ExposedBp=0, ExposedUntilMs=0;
    // A self_buff by_stat package's received share: new heals and shields grow by ReceiveBp until ReceiveUntilMs.
    int64 ReceiveBp=0, ReceiveUntilMs=0;
    // A new heal or shield of AmountP2 grown by a live received share (after any rot cut).
    int64 ReceivedP2(int64 AmountP2, int64 NowMs) const
    {
        if (AmountP2<=0 || ReceiveBp<=0 || ReceiveUntilMs<=NowMs) { return AmountP2; }
        return AmountP2+AmountP2/10000*ReceiveBp+AmountP2%10000*ReceiveBp/10000;
    }
    // The burst terms bound to the standing shield, keyed by the grant's effect: they burst when the shield breaks (or runs
    // out) by their own terms; an entry ends with the shield it was bound to (PoolSerial).
    struct FShieldBranch
    {
        FGuid EffectId;
        uint32 PoolSerial=0;
        TOptional<FLDDemoEffectDefinition> BreakBurst;
        FLDCombatSourceRef Exit;
        // Auto-empower: an empowered guard's burst also goes off when the shield runs out (EmpowerShieldBurst).
        bool bBurstOnLapse=false;
        // Auto-empower: the serial of the empowered release that granted this term (0 = ordinary); every burst of the
        // shield (its own, S13 A1's, Y06's) is part of that action (rule E1).
        int32 EmpowerSerial=0;
        // shield_store: the release whose payload copy the shield holds (StoredP2: the shield's amount when stored).
        TSharedPtr<FLDCombatCastLedger> Stored;
        int64 StoredP2=0;
        // Phase 2E 护身 (guard_rebound): another contender breaking the shield pushes the holder's enemies off; a lapse unbroken
        // returns a share of ReboundHost's remaining cooldown.
        TOptional<FLDDemoEffectDefinition> Rebound;
        FLDCombatSourceRef ReboundHost;
        FName ReboundCard;
    };
    TArray<FShieldBranch> ShieldBranches;
    FShieldBranch& ShieldBranchFor(const FGuid& EffectId, uint32 PoolSerial)
    {
        if (FShieldBranch* Known=ShieldBranches.FindByPredicate([&EffectId](const FShieldBranch& Row) { return Row.EffectId==EffectId; }))
        { return *Known; }
        FShieldBranch& Added=ShieldBranches.AddDefaulted_GetRef();
        Added.EffectId=EffectId;
        Added.PoolSerial=PoolSerial;
        return Added;
    }
    // Auto-empower: an empowered dash's quake, placed at the foot where the dash ends, Delay after it.
    TOptional<FLDDemoEffectDefinition> DashEndBurst;
    FLDCombatSourceRef DashEndExit;
    FGuid DashEndEffectId;
    int64 DashEndAtMs=0;
    TSharedPtr<FLDCombatCastLedger> DashEndLedger;
};


enum class ELDCombatActionKind : uint8 { Basic, Ability };

// One card effect a body holds, resolved from the approved catalog (ALDCombatDirector::CollectPassiveEffects): one installed
// copy's effect, its fixed amounts grown for the holder's level. Held by value: the projection it came from may be replaced
// while the caller still reads it. Copies of one card are separate refs (Serial); their numbers add into one damage factor
// (Key) and their triggers fire once each.
struct FLDPassiveEffectRef
{
    FName Key;                      // card id: the damage factor group of its copies
    uint16 Serial=0;                // the installed copy
    FLDCombatSourceRef Source;      // Kind Card, DefinitionId = card id
    FLDDemoEffectDefinition Effect;
    ELDCardTargetKind TargetKind=ELDCardTargetKind::None;
    // Skill: the learned active it sits on; Y25: the chosen element.
    FName Active;
    ELDDemoElement Element=ELDDemoElement::None;
    // The level the copy grew for (its term's projected level; a recipe's, the level its rows grew for). A camp member's
    // cards carry the stage's card level (LDCampGrowth::CardLevel) while its growth level stays 1 (GrowthLevelOf).
    uint8 Level=0;

    // A passive (body) card's operations that act on every dash: the innate D and a learned skill's dash (DemoContent.DASH_CARD_OPS).
    static bool IsDashCardOp(ELDDemoEffectOp Op)
    {
        switch (Op)
        {
        case ELDDemoEffectOp::DashContactReset: case ELDDemoEffectOp::EmpowerBasic: case ELDDemoEffectOp::DashSplit:
        case ELDDemoEffectOp::DashPhase: case ELDDemoEffectOp::DashIce: case ELDDemoEffectOp::GroundRelocate:
        case ELDDemoEffectOp::DashRam:
            return true;
        default:
            return false;
        }
    }

    // Whether this card sits on Exit: a learned skill, the innate D, or the body, which carries the primary basic and, for its
    // dash operations, the innate D and (bExitDashes: Exit is a learned skill whose release dashes) that skill's dash.
    // A passive rule's copy acts for Exit: a body (passive) copy for every source of its holder, a build card's copy only
    // for the skill it sits on (ALDCombatDirector::HostedOn).
    bool ActsFor(const FLDCombatSourceRef& Exit) const { return TargetKind!=ELDCardTargetKind::Skill || Targets(Exit); }
    bool Targets(const FLDCombatSourceRef& Exit, bool bExitDashes=false) const
    {
        switch (TargetKind)
        {
        case ELDCardTargetKind::Body:
            return Exit.Kind==ELDCombatSourceKind::Basic || (IsDashCardOp(Effect.GetOp()) && (Exit.Kind==ELDCombatSourceKind::Innate
                || (bExitDashes && Exit.Kind==ELDCombatSourceKind::Learned)));
        case ELDCardTargetKind::Skill: return Exit.Kind==ELDCombatSourceKind::Learned && Exit.DefinitionId==Active;
        case ELDCardTargetKind::Dash: return Exit.Kind==ELDCombatSourceKind::Innate;
        default: return false;
        }
    }
};

// bulk_shove as its release took it: the copies on the moving skill and whether its slot is 非攻击 (no damage). The dash
// contact and the leap landing read this snapshot, so installing or moving the card later changes no move already under way.
struct FLDCombatShoveTerms
{
    TArray<FLDPassiveEffectRef> Shoves;
    bool bNonAttack=false;
    // The release's push modifiers (FLDCombatActiveTerms::PushScaleBp, PushAddCm): the shove goes as much farther.
    int64 PushScaleBp=10000;
    double PushAddCm=0;
};

struct FLDReleaseCardSnapshot
{
    TArray<FLDPassiveEffectRef> Strikes, Spends, Guards, Leeches, Hastes, Setups, Flights;
};

struct FLDRunUpSample
{
    double NetCm=0;
    double SpeedCmPerSec=0;
};

struct LOCKDOWN_API FLDRunUpHistory
{
    void Record(const FLDNativeMotionBatch& Batch, int64 WindowMs);
    double NetCm(double NowSeconds, int64 WindowMs) const;
    void Reset() { Steps.Reset(); }
private:
    struct FStep { double Start, End; FVector2D Delta; };
    TArray<FStep> Steps;
};

// One learned active (or the innate D) as its release compiles it: the authored target and value set with the build and skill
// cards on it (K08/K09 cooldown and cost, K12 health cost, K06 repeats, D05 split dash) applied.
struct FLDCombatActiveTerms
{
    FLDRunUpSample RunUp;
    bool bUsesRunUp=false;
    FLDDemoTargetDefinition Target;
    FLDDemoAbilityValues Values;
    int64 WindupMs=0;
    // Native direct damage package multiplier, applied as the hits' PackageScaleBp.
    int64 PackageScaleBp=10000;
    // The innate D's distance and cooldown multipliers; a learned active's are already in Values.
    int64 DashScaleBp=10000;
    int64 CooldownScaleBp=10000;
    // A build card's pull on this release (its knockback turned toward the caster) as the shared handlers read it.
    TOptional<FLDPassiveEffectRef> Pull;
    TOptional<FLDDemoEffectDefinition> PullTerms;
    // K12: the release pays HPCostBpPerMomentum of max HP per momentum of its cost instead of momentum (copies add).
    int64 HPCostBpPerMomentum=0;
    // K06: AutoRecasts repeats of this release, each AutoRecastDelayMs after the previous, at AutoRecastScaleBp; each repeat
    // replays the whole barrage below (ScheduleBarrage). CompileRelease holds (1 + repeats) x shots x fanned flights within
    // LDSkillCraft::MaxProjectilesPerCast.
    int32 AutoRecasts=0;
    int64 AutoRecastDelayMs=0, AutoRecastScaleBp=0;
    // Phase 2E 连珠炮 (rapid_fire): BarrageShots shots in all over BarrageWindowMs, the ones after the first derived at
    // BarrageScaleBp without their push; a locked one breaks past BarrageBreakBp of its cast range (0 shots: none).
    int32 BarrageShots=0;
    int64 BarrageWindowMs=0, BarrageScaleBp=0, BarrageBreakBp=0;
    // D05 两段冲刺 (product decision 2026-12, charges_300cm): every copy adds DashExtraCharges one dash charge to the dash (the
    // innate D or a learned skill that dashes its caster), each recovering on its own and never expiring; one dash then runs
    // DashChargeDistanceCm (grown by DashScaleBp like the dash it replaces).
    int32 DashExtraCharges=0;
    FLDDemoRational DashChargeDistanceCm;
    // K07: the multiplier the reshapes put into this release's areas (10000 without one): its radii. BandAreaBp: the one its
    // band widths took (a flight's or line's width, a tape's length; LDQuantity::ELDAreaShape), the same unless an area grew
    // as covered ground (战术专精, Review1-A).
    int64 AreaBp=10000;
    int64 BandAreaBp=10000;
    // build_wall 筑墙: the whole length its walls may grow to (LDCombatSourceRules::WallLengthCap of the composed terms,
    // SKILL.WallLengthCap); every later area growth (ScaleReleaseArea, home_turf at release) holds them to it. Zero: no cap.
    FLDDemoRational WallLengthCap;
    // stat_scale crit: the release's native hits crit at this chance (bp; FLDCombatHit::SkillCritChanceBp).
    int64 SkillCritChanceBp=0;
    // stat_scale flight_speed (rule B): what the release sends travelling goes this much faster (cm/s): its flight (already in
    // Target), its caster's dash or leap, the bags it leaves when they are kicked (FLDCombatHit::TravelSpeedBonusCmPerSec).
    double TravelSpeedBonusCmPerSec=0;
    // 势大力沉 on a learned directional flight (LDSkillCraft::Kinetic): its slot blank's flight speed (cm/s, 0 for any other
    // release), the flight damage its hits add (bp, FLDCombatHit::KineticDamageBp) and its first contact's push growth (bp).
    double BlankFlightCmPerSec=0;
    int64 KineticDamageBp=0;
    int64 KineticPushBp=0;
    // 王牌·E: this release is an E slot's and carries its native empowerment (SKILL.Ace*: shapes grown, push wall stun).
    bool bAceEmpowered=false;
    // A heavy move (LDCastLook::HeavyMoveOf: a hard control, a grab or a long push) commits its caster to the ground for its
    // windup (ApplyCommitWindow); a light release's windup leaves its caster free to walk (ALDCombatDirector::HoldsGround).
    bool bHeavyCommit=false;
    // stat_scale knockback (rule B): the kick of the bags it leaves grows by this much (bp over x1; FLDCombatHit::KickPushBp).
    int64 TravelPushDeltaBp=0;
    // What grew this release's pushes (stat_scale knockback and its flat distance, charge, home_turf, "效果变大", K05): the
    // push a card makes without a knockback of its own (bulk_shove) grows x PushScaleBp, then by PushAddCm.
    int64 PushScaleBp=10000;
    double PushAddCm=0;
    FLDEmpowerShape EmpowerShape;
    // 淫人王 step 2 (FLDBrawlCombat::bPush): the release's own push before its cards grew it (0: none, or not a brawl), and
    // whether 梭哈 still grows its distances (false in a brawl).
    double DuelPushBaseCm=0;
    bool bAllInKeepsDistance=true;
};

// A watched knockback: its first real blocking fact answers once (a wall stun, the library push answers, a bouncy wall).
struct FLDCombatHit;
struct FLDCombatKnockbackImpact
{
    FGuid EffectId;
    FLDCombatBodyRef Holder;
    FGuid CreditOwner;
    FVector Direction=FVector::ZeroVector;
    FLDCombatSourceRef PushSource;
    int64 HolderADP2=0, HolderAPP2=0;
    int64 EndMs=0;
    // The push's wall pin upgrade (FLDCombatHit::KnockbackWallStunMs): a true Stun instead of the pin.
    int64 WallStunMs=0;
    // stat_scale impact_damage: the damage the pushed body takes when a wall or a body stops the push.
    int64 ImpactP2=0;
    // The r2 push answers (push_crash, push_transfer, push_rebound, impact_magic): the push itself (its hit, start and
    // distance) so a transfer or a rebound can hand on what is left of it.
    bool bLibrary=false;
    TSharedPtr<const FLDCombatHit> Push;
    int64 StartMs=0;
    double PushCm=0;
    // The distance the body already flew in earlier legs of this push (a rebound, a transfer): a flight amp counts it.
    double PriorFlownCm=0;
};

// What one original action (its EffectId) already took from one installed card copy (K01/K25/D02 once-per-release cuts,
// D01's one refresh).
struct FLDCombatEffectBudget
{
    FGuid EffectId;
    FName Card;
    uint16 Serial=0;
    int64 AtMs=0;
};

// K04: a mark one holder's host skill left on one target life; a different skill's next native direct hit on it takes the
// bonus and consumes it.
struct FLDCombatSetupMark
{
    FLDCombatBodyRef Target;
    FName Card;
    uint16 Serial=0;
    FName Host;
    int64 ExpiresAtMs=0;
};


// C-12: a ground impact's landing, locked when its action is accepted and published from the first windup frame
// (ReadObservedProjectiles); the release lands there and its ground effect keeps ObservedKey.
struct FLDCombatLandingPreview
{
    FVector CentreCm=FVector::ZeroVector;
    double RadiusCm=0, InnerRadiusCm=0;
    int64 ImpactAtMs=0;
    FGuid ObservedKey;
    // 天女散花: the fanned landings after the aimed one (GroundFanSpots from the accepting foot, LandFanSpots), locked and
    // published with the aimed one; the release lays its fanned impacts there under these keys.
    TArray<FVector> FanCentresCm;
    TArray<FGuid> FanKeys;
};

// C-12: a learned unit skill in its windup aimed at one contender: its caster, the time to its release and the skill.
struct FLDCombatIncomingLock
{
    FGuid SourceEntity;
    int64 RemainingMs=0;
    uint8 Ability=0;
};

// One accepted, not yet released action of one body life. Dies with the life.
struct FLDCombatAction
{
    FLDRunUpSample RunUp;
    ELDCombatActionKind Kind=ELDCombatActionKind::Basic;
    FLDCombatRequestKey Key;
    uint64 Token=0;
    ELDCombatEntry Entry=ELDCombatEntry::None;
    FLDCombatSourceRef Source;
    FLDCombatTarget Target;
    FLDCombatBodyRef TargetBody;
    TWeakObjectPtr<class ALDBreakableProp> Breakable;
    uint32 BreakableSerial = 0;
    // A basic swung at its owner's own bag (ObservedKey): its release kicks the bag (KickOwnBag).
    FGuid KickBag;
    FVector Direction=FVector::ZeroVector;
    FVector TargetPoint=FVector::ZeroVector;  // GroundPoint: the requested point (planar use only)
    int64 StartedAtMs=0;
    int64 ReleaseAtMs=0;
    uint64 SourceRevision=0;
    bool bMonsterSpecial=false;
    // A contender basic: the combo step its AttackStart took and the attack interval it committed (momentum income).
    uint8 ComboStep=0;
    int64 BasicIntervalMs=0;
    // K06 / A08: a free repeat of a release at AutoRecastScaleBp of its damage (no momentum, no cooldown, no further repeat).
    bool bAutoRecast=false;
    int64 AutoRecastScaleBp=10000;
    // A08: the share scales the whole effect (damage, shields, heals and control durations), not only its damage.
    bool bWholeEffectShare=false;
    // Phase 2E 连珠炮: a barrage's follow-up shot (1.. after the release; 0 = none), its barrage and its locked break share.
    FGuid BarrageId;
    uint8 BarrageShot=0;
    int64 BarrageBreakBp=0;
    // Spec §6.5: the chain a free repeat (K06, A08) continues; unset for a player's own action (it opens one).
    FGuid ChainId;
    // The press a repeat or a follow-up shot belongs to; unset for the pressed action (its release opens one).
    TSharedPtr<FLDCombatPress> Press;
    // Auto-empower: the owner's own action of its host, started on a bar holding EMPOWER.Threshold (a repeat never is).
    bool bEmpowered=false;
    ELDEmpowerProcessor EmpowerProcessor=ELDEmpowerProcessor::None;
    // A single-package fist skill already paid for this empowered punch.
    bool bEmpowerPrepaid=false;
    TOptional<FLDCombatLandingPreview> Landing;
    // A ground point's caster foot when it was accepted: a light windup may walk on, and its release still lays every fanned
    // landing, bag and zone from where the aim was taken (the preview's origin), never from the foot it walked to.
    TOptional<FVector> AcceptFootCm;
    // C-09: a committing windup (a branch's lengthened start or S17 2B's heavier basic): public until its release.
    bool bCommitWindup=false;
    // A heavy move's windup (FLDCombatActiveTerms::bHeavyCommit): its caster holds its ground until the release.
    bool bPinsGround=false;
    // charge: the caster's own slow while this windup charges (ended with the action, released or cut).
    FGuid ChargeSlowId;
};

// A K06 repeat of one release, due at DueMs: the same action toward the same target or direction (LDCombatCards.cpp).
struct FLDCombatAutoRecast
{
    FLDCombatBodyRef Body;
    FLDCombatAction Action;
    int64 DueMs=0;
    // The card that queued it (K06 card_encore, A08 card_fist_skill).
    FName Card;
};

// K03: a learned skill's latest native hit on a contender life by one contributor (the assist window decides).
struct FLDSkillContribution
{
    FGuid Contributor;
    FName Skill;
    int64 AtMs=0;
};

struct FLDBodyCombatState
{
    FLDRunUpHistory RunUp;
    FGuid Identity;
    FLDVictimKey Victim;
    // #198 rest phases (Combat/LDCombatRest.cpp): rest lives share one group; field bodies have
    // none. A suspended body (frozen world during a rest) takes and deals nothing.
    FGuid IsolationGroup;
    bool bSuspended=false;
    bool bInfiniteDummyHealth=false;
    // Phase 2B 弹簧假人: the rest life whose own sandbag this body is (invalid for every other body); only its owner reaches it.
    FGuid RestDummyOwner;
    // Damage past the shield for this body's most recent visible hit while its HP was held full.
    int64 LastDummyHitP2=0;
    struct FResources
    {
        // Momentum lives here beside HP and the shield; its maximum is the fixed MOMENTUM.Max.
        int64 HpP2=0,MaxHpP2=0,MomentumP2=0,ShieldP2=0;
        uint64 Revision=0;
    } Resources;
    int64 HealthAfterHit(int64 RemainingHpP2) const { return bInfiniteDummyHealth ? Resources.MaxHpP2 : RemainingHpP2; }
    FLDBasicTiming BasicTiming;
    // Effective attributes: BuildProjection plus the temporary terms below (LDAttributeProjection::ApplyTemporary).
    FLDAttributeProjection AttributeProjection;
    // The installed build (or monster) projection without temporary terms.
    FLDAttributeProjection BuildProjection;
    // The temporary terms AttributeProjection currently includes.
    FLDTemporaryAttributeTerms AppliedTemporary;
    uint64 AttributeRevision=0;
    TOptional<FLDObservedPublicFacts> PublicFacts;
    FName MonsterId;                       // CampMember bodies only
    uint8 CampStage=0;                     // #97 CampMember bodies only: growth stage fixed for this life
    ELDCampAffix CampAffix=ELDCampAffix::None; // P6 CampMember bodies only: the affix of this life's camp spawn
    bool bPeddler=false;                   // P6: the second-hand dealer (flees, never attacks)
    int32 LayoffStacks=0;                  // P6 layoff affix: one +LayoffAttack per fallen camp mate
    uint64 StateRevision=1;                // statuses/action changes; resources use Resources.Revision
    TArray<FLDCombatRoot> Roots;
    TArray<FLDCombatSlow> Slows;
    TArray<FLDCombatTimedBonus> TimedBonuses;
    // The rune shield's deadline: the rune counts as held while it has not passed and the shield it fed still stands.
    int64 RuneShieldUntilMs = 0;
    bool bRuneStealthBroken = false;
    // 捉迷藏: when this body's foot last moved (4 cm), where it stood then, and whether it is hidden from enemies now.
    int64 DailyMovedAtMs = 0;
    FVector DailyStillFootCm = FVector::ZeroVector;
    bool bHasDailyStillFoot = false;
    bool bDailyHidden = false;
    bool HasRune(ELDFieldPickupKind Kind, int64 NowMs) const;
    // Hard-control diminishing returns of this life (LDCombatControl::DiminishHardControl).
    FLDHardControlChain HardControl;
    // Crowd protection: the forced-displacement diminishing and steady window, and the rolling hard-control budget.
    FLDDisplacementChain Displacement;
    FLDHardControlBudget ControlBudget;
    // reflect_stance: enemy flights reaching this body before ReflectUntilMs turn back as its own (ReflectFlight).
    int64 ReflectUntilMs=0;
    // displace_resist (扎马步): until ResistUntilMs another body's forced displacement does not move this body.
    int64 ResistUntilMs=0;
    // Phase 2F 加速带: until BoostWardUntilMs the next BoostSlowWards slows other bodies land on this body are ignored.
    int32 BoostSlowWards=0;
    int64 BoostWardUntilMs=0;
    // Phase 2C wall pin: the latest pin's end (its push window held until then; never a Stun).
    int64 PinnedUntilMs=0;
    // A forced push (ForcedPush: no control) moves the body until here; observers see it pushed (LDObservation::Shoved).
    int64 ForcedPushUntilMs=0;
    // control_guard: from GuardFromMs until GuardUntilMs this body keeps GuardKeepBp of the hard controls other bodies land
    // on it (the next GuardLeft of them; every one while GuardLeft is negative).
    int64 GuardKeepBp=10000, GuardFromMs=0, GuardUntilMs=0;
    int32 GuardLeft=0;
    // lock_break: the locks other bodies started on this body before LockBrokenAtMs miss; no new lock until UnlockableUntilMs.
    int64 LockBrokenAtMs=0, UnlockableUntilMs=0;
    // D 丝滑档: the start of this body's last innate D dash; it breaks the locks above, and the basic swings other bodies started
    // at this body at or before it miss too.
    int64 DashLockBrokenAtMs=0;
    // The bodies whose contact refreshed this body's dash, until when they cannot again (DashTargetRefreshMs).
    TMap<FGuid,int64> DashRefreshedBy;
    // takedown_reset on an assist: when each skill may be refreshed by an assist again (AssistRefreshMs).
    TMap<FName,int64> AssistRefreshedAt;
    // flop: until FlopUntilMs the next direct hit or forced displacement from another body is void (FlopMomentumP2 back,
    // FlopStunMs on an attacker within FlopReachCm).
    int64 FlopUntilMs=0, FlopMomentumP2=0, FlopStunMs=0;
    double FlopReachCm=0;
    // 淫人王 step 2 (LDCombatDuel.cpp, FLDBrawlCombat): the innate parry's window (open until DuelParryUntilMs, judged once it
    // ends), its cooldown, the parry's own action lock (while the window stands and after it caught nothing, until
    // DuelActLockUntilMs), the innate D's guard and when this body may be staggered again.
    int64 DuelParryUntilMs=0, DuelParryReadyAtMs=0, DuelParryStartedAtMs=0;
    bool bDuelParryOpen=false;
    int64 DuelActLockUntilMs=0, DuelGuardUntilMs=0, DuelStaggerReadyAtMs=0;
    // The recovery of the last damaging Q/W/E release (DUEL.Whiff): no basic, skill or dash until DuelRecoverUntilMs unless a hit
    // of DuelRecoverExit ends it. Heavy (an E's): shown on the body and slowed (DuelRecoverSlowId). bDuelPunished: a rival's hit
    // in this opening was already logged. A stagger holds the body's walk until DuelStaggerUntilMs.
    int64 DuelRecoverUntilMs=0, DuelStaggerUntilMs=0;
    FLDCombatSourceRef DuelRecoverExit;
    FGuid DuelRecoverSlowId;
    bool bDuelRecoverHeavy=false, bDuelPunished=false;
    // stance_burst: the row and host of the release whose stance stands until StanceBurstUntilMs; the first voided blow spends it.
    TOptional<FLDPassiveEffectRef> StanceBurst;
    FLDCombatSourceRef StanceBurstHost;
    int64 StanceBurstUntilMs=0;
    // Phase 2E 回春 (heal first_ratio/window): the rest of the release's heal, granted at MendUntilMs unless a direct hit from
    // another contender lands first (BreakMend).
    int64 MendRestP2=0, MendUntilMs=0;
    FLDCombatSourceRef MendSource;
    FGuid MendEffectId;
    // Phase 2E 点名换人: the holders whose hit_refund marked this life, each until its instant.
    TArray<TPair<FGuid,int64>> RefreshMarks;
    // Phase 2E 顺势省劲 (quick_wit): the next release of a learned skill other than QuickWitFrom before QuickWitUntilMs costs
    // QuickWitBp less momentum.
    FName QuickWitFrom, QuickWitCard;
    int64 QuickWitBp=0, QuickWitUntilMs=0;
    // 连珠炮 (Review1-A): the open barrage's live aim. Its barrage, the direct request that fired it (this life's sequence)
    // and its last shot's instant; whether a ground barrage carpets SpacingCm a shot; and the latest aim its caster synced
    // for it (SubmitBarrageAim: the owner client's throttled pointer heading and ground point, an AI's live lead), until one
    // arrives the shots keep the release's own aim.
    struct FBarrageAim
    {
        FGuid BarrageId;
        uint64 DirectSequence=0;
        int64 UntilMs=0;
        bool bGround=false;
        double SpacingCm=0;
        bool bAimed=false;
        int64 AimedAtMs=0;
        FVector Direction=FVector::ZeroVector;
        FVector Point=FVector::ZeroVector;
    };
    FBarrageAim BarrageAim;
    // tally_double: the holder's basic punches since its last doubled skill release.
    int32 TallyHits=0;
    // card_fist_skill: the earliest time its next free cast may queue.
    int64 FistSkillReadyAtMs=0;
    // push_transfer: the push this body last took on from another (each body takes one release's push once).
    FGuid TransferredEffectId;
    // tab: damage recorded from another body's hit, settled by its next primary basic or at UntilMs.
    struct FTab { TSharedPtr<const FLDCombatHit> Withheld; FGuid Holder; int64 UntilMs=0; };
    TArray<FTab> Tabs;
    // blink_back: until UntilMs a press of Skill's key while it cools down dashes this body to the nearest creation or zone
    // that release left (TryBlinkBack).
    // WindowMs is the route's window; Knocked keeps every live body the release pushed (an anchor until UntilMs, after its slide).
    struct FBlinkBack { FName Skill; FGuid EffectId; int64 UntilMs=0; int64 WindowMs=0; TArray<FLDCombatBodyRef> Knocked; };
    TArray<FBlinkBack> BlinkBacks;
    // C-10 prototype (-LDProtoAgency only): the contender's agency meter of this life.
    FLDAgencyMeter Agency;
    // Disarm and Stun instances (LDCombatControl); each keeps its effect, source and half-open expiry.
    TArray<FLDCombatRoot> Disarms;
    TArray<FLDCombatRoot> Stuns;
    // The pending empowered-basic packages, at most one per source (spec §10.2).
    TArray<FLDCombatEmpower> Empowers;
    // Assist contributions other contenders made to this life (LDAssist); read once when the life locks its death.
    TArray<FLDAssistContribution> AssistContributions;
    // Positive hits this contender life took from other bodies within the recap window (LDDamageRecap); summed into the
    // death fact when the life locks its death.
    TArray<FLDDamageSample> DamageLog;
    // Hard controls and knockbacks other bodies landed on this contender life within the recap window (ST-03 timeline).
    TArray<FLDControlSample> ControlLog;
    TOptional<FLDCombatShield> Shield;
    // The single shield: every grant adds to Resources.ShieldP2 and Shield keeps the newest grant with the latest deadline
    // (StackToLatestExpiry); damage spends it as one pool. The serial advances whenever a grant starts a new shield after
    // the previous one ended, so terms bound to an ended shield (FShieldBranch::PoolSerial) never attach to the next.
    uint32 ShieldPoolSerial=0;
    bool ShieldLive(int64 NowMs) const { return Shield.IsSet() && Shield->ExpiresAtMs>NowMs && Resources.ShieldP2>0; }
    TOptional<FLDCombatTaunt> Taunt;       // contenders only
    TOptional<FLDCombatAction> Action;
    int64 LastCombatAtMs=0;
    int64 RegenThroughMs=0;
    // D21 (#79): this contender's foot stood inside a dorm at the last regeneration settle.
    // Sub-P2 remainders in 1e-6 P2; momentum's is signed (positive rising, negative falling, LDMomentum::Settle).
    int64 HpRegenMicroP2=0, MomentumMicroP2=0;
    // The last real combat event of this life for momentum (LastCombatAt without the spawn and rest starts); unset = idle.
    TOptional<int64> MomentumEngagedAtMs;
    // When the current fight began: the first combat event after more than MOMENTUM.IdleDelaySec without one (0 = none yet).
    int64 FightStartedAtMs=0;
    LDMomentum::FLedger MomentumLedger;
    // The combo step the last released basic of this life took (0 = none) and its AttackStart instant.
    uint8 ComboStep=0;
    int64 ComboStartMs=0;
    int32 MonsterAttackCount=0;
    bool bMonsterEnraged=false;
    // 厨子狂暴: the Boss's frenzy stage (LDMonsterRules::BossFrenzyStage), 0 for any other body.
    uint8 BossFrenzyStage=0;
    int64 MonsterGuardUntilMs=0;
    int64 MonsterRecoverUntilMs=0;
    int64 MonsterNextAttackAtMs=0;         // contenders keep their cadence on the persistent record
    int64 DashUntilMs=0;
    FLDCombatBodyRef LastAttackTarget;
    int64 LastAttackTargetAtMs=0;          // when the basic at LastAttackTarget started (CB-02: it pins a dash only while fresh)
    // Released action and last landed hit of this life for the visible action cue.
    FLDCombatCueFacts Cues;
    // P1-D, server-only: the entity that caused Cues.LastEventCue (a resisted control's or a nullified hit's source; invalid
    // when none or the world). Observation shows a resist only to observers who see that source too.
    FGuid LastEventSource;
    // Source of the last released action (the visible Cast cue's ability once its windup released).
    FLDCombatSourceRef ReleasedSource;
    uint64 ResetThroughEpoch=0;
    bool bPendingDeath=false;
    // #112 C2 mechanics (LDCombatMechanicsDirector.cpp): forced displacement windows (blocking every voluntary action).
    TArray<FLDCombatRoot> Knockbacks;
    // Increments on every knockback that lands; Navigation drops the body's current order when it changes.
    uint64 KnockbackSerial=0;
    // The amount the newest grant added to the stacked shield (S14 B2 raises only that grant).
    int64 LastShieldGrantP2=0;
    // Stat milestones (LDCombatMilestoneDirector.cpp): 挨揍来劲's next grant, 回本's
    // reclaimable HP and its deadline, 里程's distance toward the next dash cut (from the last sampled foot) and 掏兜's
    // stacks on one carrier with the instant of the last.
    int64 DamagedMomentumReadyAtMs=0;
    int64 ReclaimP2=0, ReclaimUntilMs=0;
    double MileageCm=0;
    FVector MileageFootCm=FVector::ZeroVector;
    bool bHasMileageFoot=false;
    FGuid PickpocketTarget;
    int32 PickpocketStacks=0;
    int64 PickpocketAtMs=0;
    // Phase 2E 掏兜: the basic action (its token) that laid the last stack; one primary basic lays at most one, whatever extra
    // strikes or copies of its hit land with it (LDMilestones::PickpocketCounts).
    uint64 PickpocketToken=0;
    FGuid WaveAfterExemptChainId;
    // #147 build v7 keywords (LDCombatKeywords): silence instances (shaped like disarm and stun), the one shared breach
    // and burn of this life and the damage-triggered shield's rest (B09: it starts only on a granted shield).
    TArray<FLDCombatRoot> Silences;
    FLDCombatSharedBreach SharedBreach;
    FLDCombatBurn Burn;
    int64 DamagedShieldReadyAtMs=0;
    TArray<FLDCombatSlow> AttackSlows;
    TSharedPtr<FLDCombatDashContact> DashContact;
    // Elements (LDCombatElements): the water, shock, chill or rot mark (fire is Burn) and a shatter (shock + chill): the next
    // skill hit on this life within ShatterUntilMs takes ShatterBp more (its own factor), then it ends.
    FLDCombatElementMark ElementMark;
    // COMBAT.ReactionLockSec: until this authority ms an element that would react with the held one is not applied.
    int64 ReactionLockedUntilMs=0;
    int64 ShatterBp=0, ShatterUntilMs=0;
    // Spec §8.3: the enemy ice ground state this body's foot stood on at the last ground advance, or the 路面结冰 hotspot
    // anywhere in the field (movement inertia and the knockback and dash scale read it); Y23's standing start on its own
    // ground state (0 = not standing on one).
    bool bOnEnemyIce=false;
    // 路面结冰: this field body moves on the hotspot's own ice terms (DAILY.IceAccelScale and DAILY.IceBrakeScale) instead
    // of an enemy's ice.
    bool bIceDay=false;
    // 越杀越大: contender kills of this life (to DAILY.GrowMaxStacks) and the size they add in percent.
    int32 DailyGrowStacks=0;
    uint8 DailyGrowPct=0;
    // 人传人: until this authority ms the body takes no passed element.
    int64 ContagionReadyAtMs=0;
    int64 TurfSinceMs=0;
    // 火地面多次触发: the recent ground ticks this body took, one per owner and kind (LDCombatElements::TakeGroundTouch).
    TArray<FLDGroundTouch> GroundTouches;
    // #198 B12: the voluntary dash in flight (ResolveDashCompletions arms DashComplete empowers when it completes).
    TOptional<FLDCombatVoluntaryDash> VoluntaryDash;
    // Card state of this life (LDCombatCards.cpp): the watched knockback, per-release budgets, K04's marks, A12's focus
    // (target, hits, last hit), Y03's once-per-life stand, Y22's idle start and D05's open second dash segment.
    TOptional<FLDCombatKnockbackImpact> PendingImpact;
    TArray<FLDCombatSetupMark> SetupMarks;
    TArray<FLDCombatEffectBudget> EffectBudgets;
    FLDCombatBodyRef FocusTarget;
    int32 FocusHits=0;
    int64 FocusUntilMs=0;
    bool bLastStandUsed=false;
    int64 LastStandUntilMs=0;
    int64 IdleSinceMs=0;
    // Issue #292 P5 cards: K05's next-skill bonus (its card and window), K18's recent releases (skill and
    // instant), Y24's open tally (marks and the last mark's instant) and K03's skill contributions on this contender life.
    FName ControlAmpCard;
    int64 ControlAmpBp=0, ControlAmpUntilMs=0;
    // chase_steal: the holder's layers on one target (kept while it stays near, until ChaseUntilMs after it leaves), and the
    // target a build card's copy marked for the holder's basics (until ChaseMarkUntilMs).
    FLDCombatBodyRef ChaseTarget;
    int32 ChaseStacks=0;
    int64 ChaseUntilMs=0;
    FLDCombatBodyRef ChaseMarkTarget;
    int64 ChaseMarkUntilMs=0;
    // element_handoff: the elements a host hit hands to the holder's next release of another skill (until HandoffUntilMs).
    FName HandoffFrom, HandoffCard;
    uint8 HandoffElements=0;
    int32 HandoffBurnStacks=0;
    int64 HandoffUntilMs=0;
    // One owner's damaging zones of one skill (key of owner and skill): the last pulse instant that struck this body.
    TMap<uint32,int64> ZonePulseAtMs;
    // One mark per push. Only an unblocked completion can open the weaker, damage-only follow-up.
    FGuid JuggleHolder;
    FGuid JuggleHolderBody;
    FName JuggleFrom, JuggleCard;
    int64 JuggleUntilMs=0, JuggleBonusBp=0, JuggleKnockMs=0;
    int64 JuggleLateBp=0, JuggleLateWindowMs=0;
    // 滞空托举: how much longer the marked push was stretched (its extend), so an airborne follow-up keeps what it delayed.
    int64 JuggleLiftMs=0;
    bool bJuggleLanded=false;
    double JuggleKnockCm=0;
    uint64 JuggleSerial=0;
    TArray<TPair<FName,int64>> RecentCasts;
    int32 TallyMarks=0;
    int64 TallyAtMs=0;
    TArray<FLDSkillContribution> SkillContributions;
    // Shield-layer burst terms (LDCombatBranchDirector.cpp).
    FLDCombatBranchState Branch;
    // A build card's bleed (cleansable, at most BleedMaxLayers on a body): its damage settles over its ticks.
    struct FStaggerBleed
    {
        int64 RemainingP2=0;
        int32 TicksLeft=0;
        int64 NextTickMs=0, IntervalMs=500;
        FLDCombatBodyRef SourceBody;
        FGuid SourceEntity;
        FGuid CreditOwner;
        FLDCombatSourceRef Source;
    };
    TArray<FStaggerBleed> StaggerBleeds;
    // #345 cross-axis synergy card states.
    int32 SpellbladeCharges=0;
    int64 SpellbladeUntilMs=0;
    ELDCombatElement SpellbladeElement=ELDCombatElement::None;
    // The most recent element a learned skill of this body released (card_ice_trail's dash trail).
    ELDCombatElement TrailElement=ELDCombatElement::None;
    int64 StillSinceMs=0;
    FVector LastStillFootCm=FVector::ZeroVector;
    bool bHasLastStillFoot=false;
    bool bEagleStanceActive=false;
    int64 EagleLingerUntilMs=0;
    bool bOnAnyIce=false;
    FVector LastIceSlideFootCm=FVector::ZeroVector;
    bool bTrackingIceSlide=false;
    double IceSlideAccumCm=0;
    int64 ScholarBasicUntilMs=0;
    int64 ScholarSkillUntilMs=0;
    // Auto-empower (LDCombatEmpowerDirector.cpp): the empowered actions of this life and what they paid, the momentum their
    // chains kept from this caster, the time the bar held the threshold (ArmedSinceMs while it does, else -1), a single-package
    // fist skill's pending empowered punch and the last empowered release (owner notice).
    int32 Empowerments=0;
    int64 EmpowerSpentP2=0;
    int64 EmpowerBlockedP2=0;
    int64 EmpowerArmedMs=0;
    int64 EmpowerArmedSinceMs=-1;
    bool bEmpowerPunchPending=false;
    ELDEmpowerProcessor LastEmpowerProcessor=ELDEmpowerProcessor::None;
    int64 LastEmpowerAtMs=0;
};

// 上头: a self_buff by_stat's package for Body, the stat it has the most projected points in (the earlier stat in
// ELDMilestoneStat order on a tie); null for a buff without packages.
LOCKDOWN_API const FLDDemoStatPackage* SelfBuffPackage(const FLDBodyCombatState& Body, const FLDDemoEffectDefinition& Buff);

// The match counts the grow cards read (spec §7.4), kept on the entity record across lives.
struct FLDCardGrowth
{
    // Y20: contender kills and assists credited; Y21: hard controls landed on this contender.
    int32 Kills=0, Assists=0, ControlsTaken=0;
    // K17: hits on contenders of each installed copy's host (by card serial).
    TMap<uint16,int32> SkillHits;
    // A13: primary basic hits on contenders.
    int32 BasicHits=0;
    // Phase 2E 连胜赌注: the layers the three grow cards read, in hundredths (each event adds CARDS.GrowthRateBonus more), and
    // the highest each ever held; a death loses CARDS.GrowthDeathLoss of them, never below CARDS.GrowthPeakKeep of the peak
    // (LDCombatSourceRules::GrowthAfterDeath). Y20 kills (assists at the card's share), A13 basic-hit progress, K17 host hits.
    int64 KillLayersC=0, KillPeakC=0, BasicProgressC=0, BasicPeakC=0;
    TMap<uint16,int64> SkillLayersC, SkillPeakC;
};

// Persistent cooldown identity; the entry slot is only its current binding.
struct FLDCombatTrack
{
    FGuid IssuedCooldownId;
    ELDCombatSourceKind Kind=ELDCombatSourceKind::None;
    FName DefinitionId;
    int64 ReadyAtMs=0;
    int64 LastDurationMs=0;
    // 分期: the part of LastDurationMs the release added for its momentum shortfall (after haste); 0 otherwise.
    int64 LastInstallmentMs=0;
    // Phase 2A: the slot's shortest reuse after its last release (release + SKILL.<Q|W|E>MinReuseSec; 0 = none). No cut,
    // refund or refresh (CutReadyAt, RefreshReadyAt) brings ReadyAtMs before it.
    int64 ReuseFloorAtMs=0;
    // Phase 2E 点名换人: before this instant the slot returns no fresh-target share again (hit_refund window).
    int64 FreshRefundReadyAtMs=0;
    FGuid LastEffectId;
    // A cooldown cut of AmountMs (LDCombatSourceRules::ReduceReadyAt with ReuseFloorAtMs).
    LOCKDOWN_API void CutReadyAt(int64 NowMs, int64 AmountMs);
    // "Ready now", or at ReuseFloorAtMs when that is later (LDCombatSourceRules::RefreshReadyAt).
    LOCKDOWN_API void RefreshReadyAt(int64 NowMs);
};

struct FLDCombatDirectEntry
{
    FLDCombatActionRequest Request;
    FLDCombatActionReceipt Receipt;
};

// Per-entity Combat record that outlives body lives; owns build projection, cooldown tracks,
// the persistent basic cadence and the Direct request window.
struct FLDCombatEntityRecord
{
    ELDVictimKind Kind=ELDVictimKind::Contender;
    FGuid Entity;
    FName MonsterId;          // Current camp species.
    TMap<uint32,FName> MonsterLives; // Immutable definitions for released effects of each earlier life.
    FName MonsterAtLife(uint32 Life) const
    {const FName* Found=MonsterLives.Find(Life);return Found?*Found:NAME_None;}
    FLDBuildProjectionInput Build;
    FLDExpectedBuildVersions Installed;
    FLDAttributeProjection Projection;
    TArray<FLDCombatTrack> Tracks;
    bool bUnlimitedSkills=false;
    uint64 SourceRevision=1;
    int64 NextAttackAtMs=0;
    uint64 DirectHighWater=0;
    uint64 CancelledThrough=0;
    TArray<FLDCombatDirectEntry> Recent;
    TArray<FLDCombatActionRequest> Pending;
    TArray<FPendingCombatIntent> PreInputQueue;
    uint64 NextToken=1;
    uint64 ReceiptRevision=0;
    uint64 ViewRevision=0;
    uint64 PublishedViewRevision=0;
    // Authority ms before which PublishOwnerViews does not rebuild an unchanged owner view only to find its time-driven
    // terms unchanged (ALDCombatDirector::OwnerViewPollMs).
    int64 NextOwnerViewPollMs=0;
    // #198 combat window (contenders): the authority ms of the last combat action (MarkBuildUnsafe); 0 = none yet. Kept
    // across lives; the window is GROWTH.BuildSafeWindowSec. #222: it no longer gates any build command; the owner view
    // publishes it only for the HUD's combat fold of the field summary.
    int64 LastBuildUnsafeAtMs=0;
    // Grow cards (spec §7.4): the match counts their growth reads, kept across lives (Y20 kills and assists,
    // Y21 controls taken) and K17's contender hits per installed copy (by serial).
    FLDCardGrowth CardGrowth;
    // Auto-empower: the host the contender chose (None until it chooses: a human's is the basic, an AI's its best-invested
    // entry) and the last host request sequence it judged (a repeat or older one changes nothing). Kept across lives.
    ELDCombatEntry EmpowerHost=ELDCombatEntry::None;
    uint64 EmpowerHostSequence=0;
    // Milestone notices of the match (owner view only, kept across lives): camp members that 游斗 sent home without their
    // HP, and emblems 掏兜 knocked loose, from this contender (Knocked) and off him (KnockedOff).
    uint32 LeashHeldCount=0;
    uint32 KnockedCount=0;
    uint32 KnockedOffCount=0;
    // Phase 2F notices: 画地为牢 held a carrier's read for this contender, 重装接盘 cut a push on him, a 加速带 pad sped him.
    uint32 ZoneChannelHoldCount=0;
    uint32 HeavyCarryCount=0;
    uint32 BoostCount=0;
    // 重装接盘: the wave (the final's emblem serial) whose first push it already cut (kept across lives: once per wave).
    uint64 HeavyCarryWave=0;
};

// One committed hit waiting for the Effects phase.
struct FLDCombatHit
{
    FGuid HitId;
    FGuid EffectId;
    uint64 Token=0;
    FLDCombatBodyRef Target;
    FLDCombatBodyRef SourceBody;
    FGuid SourceEntity;
    FGuid CreditOwner;
    FLDCombatSourceRef Source;
    ELDCombatHitClass HitClass=ELDCombatHitClass::None;
    int64 BaseP2=0, ADRatioBp=0, APRatioBp=0;
    // A tab's already evaluated damage share; shields and protection are still read when it settles.
    TOptional<int64> RecordedDamageP2;
    int64 SourceADP2=0, SourceAPP2=0;
    // Coefficient of the source's max HP and that max HP snapshotted at release.
    int64 MaxHPRatioBp=0, SourceMaxHPP2=0;
    // slide_on: the struck body slides this much further along a push or pull after it.
    double KnockbackSlideCm=0;
    // push_crash: a push stopped by a body stuns both for KnockbackBodyStunMs (the impact damage hits both). push_transfer: a body the push runs into takes KnockbackTransferBp of the push left;
    // push_rebound: a wall turns the push back along its normal at KnockbackReboundBp, KnockbackRebounds more times.
    int64 KnockbackBodyStunMs=0, KnockbackTransferBp=0, KnockbackReboundBp=0;
    int32 KnockbackRebounds=0;
    // 弹球机: the push already took the hotspot's rebound and transfer terms (its later legs keep what is left of them).
    bool bPinball=false;
    // body_rebound: the push already took its holder's rebound (its later legs keep what is left of it).
    bool bBodyRebound=false;
    // A rebound leg of such a push on the same body: no new link of its displacement chain (DiminishDisplacement).
    bool bReboundLeg=false;
    // A later leg of one push on the same body (a wall rebound, a pass through a body): its distance is what the first leg had
    // left, which already took the displacement chain, the passive keep and enemy ice, so none of them applies again.
    bool bKnockbackLeg=false;
    // Mechanics phase 2: the baseline wall rebound or body carry this push already is (it answers no further wall or body with
    // the baseline; a card's rebound or transfer still does).
    bool bBaselineLeg=false;
    // projectile_pierce on a pushing skill: the knocked body passes through KnockbackPierce more bodies it runs into, each
    // settled by the release's payload at KnockbackPierceBp.
    int32 KnockbackPierce=0;
    int64 KnockbackPierceBp=0;
    // demolish: struck bags end immediately; their blast and reached traps use this release's full payload.
    int64 DemolishBp=0;
    // tether: the first body the release strikes is tied to its caster (FLDCombatTether).
    int64 TetherMs=0;
    double TetherLengthCm=0, TetherBreakCm=0;
    int32 TetherCount=1;
    // bleed: the damage (base + the caster's AD share, snapshotted) the struck body bleeds over BleedTicks.
    int64 BleedBaseP2=0, BleedADRatioBp=0, BleedIntervalMs=0;
    int32 BleedTicks=0;
    // The body card that laid the bleed on a basic punch (its ledger trigger).
    FName BleedCard;
    // hp_damage: shares of the struck body's own max HP and current HP (LDSkillCraft::PercentHealthP2), at most
    // TargetHPCapP2 on a body that is not a contender.
    int64 TargetMaxHPRatioBp=0, TargetHPRatioBp=0, TargetHPCapP2=0;
    bool bCritical=false;
    // The share of the crit bonus a critical hit adds (手感火热 under BUILD.HotHandCritShare).
    int64 CritShareBp=10000;
    // 连珠炮: a follow-up shot of a barrage (a derived hit that still counts as one of its press's strikes).
    bool bBarrageShot=false;
    // 淫人王 step 2: a heavy move's hit (FLDCombatActiveTerms::bHeavyCommit), which staggers under DUEL.Stagger.
    bool bDuelHeavy=false;
    // stat_scale crit on the release: each native direct hit samples a crit at this chance (bp).
    int64 SkillCritChanceBp=0;
    int64 RootDurationMs=0;
    int64 SlowBp=0, SlowDurationMs=0;
    // A contender's primary basic: its combo step (1..3) and committed attack interval (momentum income per hit).
    uint8 ComboStep=0;
    int64 BasicIntervalMs=0;
    // The wall pin's upgrade (Phase 2C, LDCombatSourceRules::WallImpactOutcome): a push pinned on a wall stuns this long
    // instead (a true Stun). Only an upgrade source sets it: 拿你当球踢 (push_crash wall_stun), 王牌·E (SKILL.AceWallStunSec)
    // and the reworked 千斤重锤's third punch (UpgradeWallPin on its basic hit); every other push only pins.
    int64 KnockbackWallStunMs=0;
    void UpgradeWallPin(int64 StunMs) { KnockbackWallStunMs=FMath::Max(KnockbackWallStunMs,StunMs); }
    // stat_scale impact_damage: what the pushed body takes when the push is stopped (the knockback's BaseP2).
    int64 KnockbackImpactP2=0;
    // Spec §3.7: the damage factors this hit carries from its source (a release's locked factors, a basic's taken ones); the
    // target-side and card factors join them in ApplyHit (LDTactical::DamageFactorProduct).
    TArray<FLDDamageFactor> Factors;
    // Spec §3.8: the steps of the effect chain this hit is (0 for an action's own hit; a hit derived from another is one more).
    uint8 ChainDepth=0;
    // Spec §6.5: the chain this hit belongs to when it was derived from another; an action's own hits find theirs by EffectId.
    FGuid ChainId;
    // A rider of another hit (A11, K13): its own damage type, the parent's crit and factors, never a trigger or a hit count.
    bool bRider=false;
    // Lands with the struck body's first contact only: a piercing flight never repeats it on the bodies past the first
    // (CARDS.BasicScale*, one extra instance per landed basic).
    bool bPrimaryOnly=false;
    // A primary basic's extra strike (A06, A09): a basic hit for triggers, no combo advance.
    bool bExtraStrike=false;
    // An A09 strike converted from attack speed: an added hit of the same attack, never a new step of the attack-speed growth
    // (A12 focus stacks, A13 progress) that A09 converts again (that loop grows without bound on a body that never dies).
    bool bAttackSpeedStrike=false;
    int64 DisarmDurationMs=0;
    int64 StunDurationMs=0;
    // A reflection never crits, heals or triggers another reflection.
    bool bReflect=false;
    // On-hit effects (lifesteal) trigger at this coefficient; 0 = none. A primary basic is 10000; hits made by
    // reflections or added damage are always 0. SnapshotOnHit fills the terms.
    int64 OnHitScaleBp=0;
    bool bLifesteal=false;
    int64 LifestealRatioBp=0;
    // 揍人续命 (Phase 2E): LifestealRatioBp is a share of the puncher's own max HP, healed by a third primary punch; against a
    // body that is not a contender only LifestealMonsterBp of it.
    int64 LifestealMonsterBp=10000;
    // Added damage (dash contact damage): never an on-hit trigger.
    bool bAddedDamage=false;
    // #112 C2 (LDCombatMechanicsDirector.cpp).
    bool bPeriodic=false;            // a zone pulse or burn tick: no crit, no on-hit
    bool bFromShieldTrigger=false;   // a retort or burst hit: never a Q/W hit for passives
    bool bSilent=false;              // a zone's periodic slow refresh: no visible hit cue
    double KnockbackCm=0;
    int64 KnockbackMs=0;
    // 淫人王 step 2: the push this hit's source starts from before its cards grow it (FLDCombatActiveTerms::DuelPushBaseCm, a
    // third punch's DUEL.ThirdPush); ApplyKnockback caps the grown push at DUEL.PushCardCap of it. 0: no cap.
    double DuelPushBaseCm=0;
    // 补一脚 (Review1-D): the airborne follow-up's push takes over the marked push's slide; JuggleCarryLiftMs is the marked
    // push's 滞空托举 stretch (ApplyKnockback).
    bool bJuggleCarry=false;
    int64 JuggleCarryLiftMs=0;
    bool bKnockbackFromAnchor=false; // pushed away from KnockbackAnchorCm instead of the source body's foot
    FVector KnockbackAnchorCm=FVector::ZeroVector;
    // M20: the knockback pulls toward its origin instead and stops KnockbackStopCm (centre to centre) short of it.
    bool bKnockbackPull=false;
    double KnockbackStopCm=0;
    // Slingshot (a pull card on a skill that also pushes): after the pull the body is flung FlingCm along FlingHeading, the
    // way the pull carried it (on past the caster, or past the centre of a centre pull); set when the pull lands
    // (ApplyKnockback).
    double FlingCm=0;
    FVector FlingHeading=FVector::ZeroVector;
    // A knocked body is a flight of its skill (the three-noun rule 1). projectile_return: once the push ends, the body flies back
    // to KnockbackReturnCm (the caster's foot at the release). KnockbackFlownCm: what earlier legs of this push already flew.
    bool bKnockbackReturn=false;
    FVector KnockbackReturnCm=FVector::ZeroVector;
    double KnockbackFlownCm=0;
    // Reaction damage: its reaction, the element it consumed on this target (None: an Overload splash consumed nothing here)
    // and the credit owner of whoever applied that element, named only when exactly one applier held it (the death recap's
    // rule chain, LDDamageRecap). ReactionAssistSetters are every applier of that consumed element: the assist prompt
    // candidates once this hit commits (NotifyReactionAssists).
    ELDCombatReaction ReactionKind=ELDCombatReaction::None;
    ELDCombatElement ReactionConsumed=ELDCombatElement::None;
    FGuid ReactionSetter;
    TArray<FGuid> ReactionAssistSetters;
    // #147 build v7 keyword payload (docs/systems/COMBAT_AND_GROWTH.md).
    int64 SilenceDurationMs=0;
    int32 BreachStacks=0;            // shared breach stacks this hit applies
    int64 BreachMs=0;                // their shared breach lasts this long when positive (corrode); else COMBAT.BreachSec
    int32 BurnStacks=0;              // fire layers this hit applies (LDCombatElements batch: fire, water, electric)
    // #198 elements: wet and electric this hit applies; ElementLevel/ElementAPP2 are the applier snapshot every element of
    // the hit reads (fire damage, reaction damage, discharges). StampElementSnapshot fills them.
    // The hit's own (native) elements other than fire, one bit each (LDCombatElements::Bit); fire is BurnStacks.
    uint8 NativeElements=0;
    int32 ElementLevel=1;
    int64 ElementAPP2=0;
    // A learned skill's damage row at release (FLDElementApplier::SkillRowP2), set by BuildReleasePayload; 0 otherwise.
    int64 ElementRowP2=0;
    // Status or settle damage (early fire settle, discharge, reaction): never a skill hit for readers (AI spec §8).
    bool bStatusSettle=false;
    // The rot this hit applies when it differs from COMBAT.Rot* (S21 A1's cut and duration, N3 B1's longer rot); 0 = approved.
    int64 RotCutBp=0, RotMs=0;
    uint8 GroundKind=0;              // ELDGroundStateKind of the ground state this hit came from (ground ticks, methane)
    bool bBurnTick=false;            // a burn tick: no crit, no on-hit, never a Q/W hit for passives
    bool bDotTick=false;             // a bleed or rot tick: damage over time like a burn tick
    int64 AttackSlowBp=0, AttackSlowMs=0;
    // Delivery scaling is separate from the additive damage bonus pool (impact outer ring, for example).
    int64 DeliveryScaleBp=10000;
    // #198 F workshop package multiplier (FLDDamageEvaluationInput::PackageScaleBp).
    int64 PackageScaleBp=10000;
    // The exit a knockback of this hit belongs to (an active, A04's basic) for its wall stun and the final bowling.
    FLDCombatSourceRef KnockbackSource;
    // Native direct damage of an active (spec §8 主动直接伤害): its damage segment, its zone pulses and the hits copied
    // from its payload (projectile, cone wave, impact, dash contact). B17 and B18 read it; component-added hits never set it.
    // A derived host hit (a later return, pierce or echo of the same release EffectId) sets it and counts as native.
    bool bDirectAbilityDamage=false;
    bool bDashContactHit=false;
    // Cards: burn layers a card's fire adds to this hit (ApplyCardElement), credited to CardBurnSource; a card's other element
    // on this hit (one per element, the first card naming it), applied as that card's own application after the hit's native
    // element of the same kind.
    struct FCardElementEntry
    {
        ELDCombatElement Element=ELDCombatElement::None;
        FLDCombatSourceRef Source;
    };
    int32 CardBurnStacks=0;
    FLDCombatSourceRef CardBurnSource;
    TArray<FCardElementEntry> CardElements;
    const FCardElementEntry* FirstNonFireCardElement() const;
    // #345: monster damage scale and projectile flight distance terms.
    int64 MonsterMultiplierBp=0;
    double FlightDistanceCm=0;
    // 势大力沉: the flight damage a learned directional flight's contacts add (FLDCombatActiveTerms::KineticDamageBp); it joins
    // projectile_flight_amp's share under one key (LDSkillCraft::FlightDamageBp) on hits that flew.
    int64 KineticDamageBp=0;
    // The look of the skill flight this hit came from (LDSkillCraft::EFlightTier, 0 for any other hit): a supersonic one
    // confirms to its owner like a critical hit (FLDCombatCueFacts::bLastDealtSupersonic).
    uint8 FlightTier=0;
    double SourceDashDistanceCm=0;
    // stat_scale flight_speed: the bags this release leaves slide this much faster when kicked (cm/s, FLDCombatActiveTerms).
    double TravelSpeedBonusCmPerSec=0;
    // Rule B on the bags this release leaves, when kicked: stat_scale knockback grows the kick (bp, 10000 = x1), and
    // impact_magic's share strikes each body the slide runs into.
    int64 KickPushBp=10000;
    int64 ImpactMagicP2=0;
    // Auto-empower: the caster's serial of the empowered basic this hit belongs to (its cone hits too; 0 = none); a release's
    // hits read their cast ledger instead.
    int32 EmpowerSerial=0;
    // A settle derived from the release's payload by a carrier it left (a tether, link line, stored shield, tab, creation
    // burst): never a native direct hit, so it starts no derived settle, rider, refund or momentum of its own.
    bool bDerived=false;
    // Phase 2E action cards: the host release's delivery (ELDDemoTargetMode + 1; 0 none), the range of the flight a contact
    // came from, the centre and radius of the ground impact or self area that struck it (手感火热's sweet spot), and the share
    // of the caster's resistance its damage carries (铁头功's head-on doubles it).
    uint8 Delivery=0;
    double FlightRangeCm=0;
    FVector AreaCentreCm=FVector::ZeroVector;
    double AreaRadiusCm=0;
    int64 ResistShareP2=0;
    // A derived settle by one of the release's creations reaching a body (a tape, a link line, a creation burst): the skill
    // hit someone, so its hit_refund still pays (RefundReleaseCooldown).
    bool bCreationContact=false;
    // The body took it crossing a tape or a link line (its public LDObservation::Threaded hit flag).
    bool bThreaded=false;
    bool CarriesElement(ELDCombatElement Element) const
    {
        return (NativeElements & LDCombatElements::Bit(Element))!=0
            || CardElements.ContainsByPredicate([Element](const FCardElementEntry& Row) { return Row.Element==Element; });
    }
    TSharedPtr<FLDCombatCastLedger> CastLedger;
};

// "native direct hit": an ability hit of the host active's own release (its damage, zone pulses, impacts, traps, chain
// hops, S16's answer and derived host hits sharing the release EffectId). Basics, the innate dash, reactions, burn ticks,
// settles, reflections, riders and card-added hits are none. The caller checks hostility and damage.
inline bool IsNativeDirectHit(const FLDCombatHit& Hit)
{
    return Hit.HitClass==ELDCombatHitClass::Ability && Hit.bDirectAbilityDamage && Hit.Source.Kind==ELDCombatSourceKind::Learned
        && !Hit.bReflect && !Hit.bAddedDamage && !Hit.bBurnTick && !Hit.bStatusSettle && !Hit.bRider
        && !Hit.bFromShieldTrigger && !Hit.bDerived;
}

struct FLDCombatDashContact
{
    FGuid EffectId;
    FLDCombatBodyRef Body;
    FLDCombatSourceRef Source;
    int64 StartMs=0, EndMs=0, PaidMomentumP2=0;
    TArray<FLDCombatBodyRef> Struck;
    TOptional<FLDCombatHit> NativeHit;
    int32 NativeHitsRemaining=0;
    bool bRefunded=false;
    bool bCanDamage=false;
    // The dash direction; D06 phases through bodies (each passed one takes a basic strike) and D01 refreshes the dash once.
    FVector Direction=FVector::ZeroVector;
    bool bPhase=false, bReset=false;
    // Auto-empower: an empowered dash passes through bodies and settles at most EMPOWER.DashContactCap contacts.
    bool bEmpowered=false;
    // projectile_pierce on the dash's release (rule B): NativeHit is the release's payload, struck on each body the dash passes
    // (NativeHitsRemaining of them); TravelCm is the dash's length, so each hit knows how far the dash had flown
    // (projectile_flight_amp). bCrash (让子弹飞 without 糖葫芦): the dash crashes into the first body it meets with the payload
    // and stops there.
    double TravelCm=0;
    bool bCrash=false;
    // bulk_shove on the dash's skill at release: each body it touches is shoved (ShoveOnContact).
    FLDCombatShoveTerms Shove;
    // 碰碰车: an innate D dash released under the hotspot knocks each contender it touches DAILY.BumperPush along it.
    bool bBumper=false;
};

struct FLDCombatContactMotion
{
    TSharedPtr<const FLDNativeMotionBatch> Batch;
    TSharedPtr<FLDCombatDashContact> Dash;
};

// Spec §5 N4: a placed school bag (LDCombatBagDirector.cpp). It is no body: it blocks bodies through its blocker, stops
// the enemy flights that reach it and takes the raw amount of enemy flights, ground blasts, cones and release areas
// (RawBagDamageP2). At ExpiresAtMs or HpP2 0 it blows Payload over BlastRadiusCm.
struct FLDCombatBag
{
    FLDCombatHit Payload;
    FGuid ObservedKey;
    FVector CentreCm=FVector::ZeroVector;
    // BodyRadiusCm is its half thickness; a wall (bag length) also runs HalfLengthCm each way along Along (a planar unit
    // vector) from its centre. BagNearest gives the point of its body line nearest a point.
    double BodyRadiusCm=0, BlastRadiusCm=0;
    double HalfLengthCm=0;
    FVector Along=FVector(1,0,0);
    int64 HpP2=0;
    int64 ExpiresAtMs=0;
    // Presentation: its health at placement and when it was placed (the observed health and life shares).
    int64 MaxHpP2=0;
    int64 PlacedAtMs=0;
    uint64 CreatedSerial=0;
    TWeakObjectPtr<AActor> Blocker;
    // wall_bounce on its release: a slide that meets static geometry turns off it this many more times, and the knocked
    // bodies and flights that strike it are turned off its face (Rebound: the release's push_rebound terms).
    int32 SlideBounces=0, SlideBouncesLeft=0;
    bool bBouncy=false;
    int64 ReboundBp=0;
    int32 Rebounds=0;
    // A board (escort_bag): an enemy flight that strikes it turns back as its owner's (ReflectFlight), its owner's own flight
    // of another release turns off it too (staying the owner's), and a knocked body that runs into it is turned back for the
    // rest of its push.
    bool bReflect=false;
    // Mechanics phase 2: a wall rises until RiseUntilMs (no blocker yet: a warning shows where it will stand); then it stands
    // (bRisen) and shoulders every body on its footprint out to the nearer face. A risen wall stops flights (its owner's too),
    // blasts behind it and the bodies that walk or are pushed into it.
    int64 RiseUntilMs=0;
    bool bRisen=true;
    // A dash already struck it (once per dash, DashWallStrikeADRatioBp).
    TArray<FGuid> DashStruck;
    // Rule 2: its owner's own push slides the bag along SlideDir (SlideLeftCm still to go) at BagSlideCmPerSec, stopped by
    // the map's walls (never its see-through clutter); rule 3: it settles its release on each body it runs into (SlidePushed:
    // once per slide). It never passes through a body or another bag: it carries each one it runs into along for the slide
    // it has left (SlideCarried: once per slide), and stops against one that does not move on.
    double SlideLeftCm=0;
    FVector SlideDir=FVector::ZeroVector;
    TArray<FGuid> SlidePushed;
    TArray<FGuid> SlideCarried;
    bool bSlideSettles=false;
    // projectile_return: when the slide ends the bag slides once more to SlideHomeCm (the release point), settling again.
    FVector SlideHomeCm=FVector::ZeroVector;
    // How far this slide has carried it so far (projectile_flight_amp on the bodies it runs into).
    double SlideFlownCm=0;
    int64 MovedAtMs=0;
    // escort_bag: the bag follows FollowCm from its owner, FollowAngleDeg round from straight behind (the second copy's bag
    // 180: in front); it stops flights, not bodies, and leaves without a blast.
    bool bEscort=false;
    // link_line: a stake stands in place and ends every link line of its skill (LinkSegments).
    bool bStake=false;
    // ground_relocate: moved to its owner's dash end once already (never again).
    bool bRelocated=false;
    double FollowCm=0;
    double FollowAngleDeg=0;
    // The bodies it was placed on: they walk out of it (its blocker ignores them) until they stand clear of it.
    TArray<TWeakObjectPtr<ALDCharacter>> Ghosts;
};

// #198 F: what a delayed ground blast is: a ground impact's landing or a trap's detonation.
enum class ELDCombatGroundOrigin : uint8 { Impact, Trap };

// An S19 trap is armed from its placement until ExpiresAtMs (placement + its life); a legal enemy inside InnerRadiusCm
// triggers it (bTriggered) and it blows over RadiusCm at its own point FuseMs later (ReadyAtMs then), its package scaled by
// OuterRatioBp (its damage_ratio); an untriggered trap that reaches ExpiresAtMs ends without a blast. A ground impact strikes
// its whole RadiusCm alike (P1-C; its InnerRadiusCm only marks its landing preview).
struct FLDCombatGroundEffect
{
    FLDCombatHit Payload;
    FVector CentreCm=FVector::ZeroVector;
    double RadiusCm=0, InnerRadiusCm=0;
    int64 ReadyAtMs=0, ExpiresAtMs=0, OuterRatioBp=10000;
    bool bTrap=false;
    bool bTriggered=false;
    int64 FuseMs=0;
    ELDCombatGroundOrigin Origin=ELDCombatGroundOrigin::Impact;
    // Observers key a blast on this key.
    FGuid ObservedKey;
    // C17 (traps only): moved once already; CreatedSerial orders the owner's zones and traps by creation.
    bool bRelocated=false;
    uint64 CreatedSerial=0;
    // Mechanics phase 2 (traps): the spring launches whom it catches along LaunchDir (the placement drag, else the throw).
    FVector LaunchDir=FVector::ZeroVector;
};

// Released straight, non-homing projectile: first legal hostile body (after M14's extra bodies) or blocking terrain ends it.
struct FLDMonsterStrike
{
    FGuid Key;
    FLDMonsterArea Area;
    FLDCombatHit Payload;
    int64 AtMs=0;
    uint64 Token=0;
    bool bReleased=false;
};

struct FLDCombatProjectile
{
    TSet<TWeakObjectPtr<class ALDBreakableProp>> PropsStruck;
    // The combat effect this flight delivers.
    FGuid EffectId;
    // This flight's own identity, fixed when it is scheduled and distinct from every other flight; observers key on it.
    FGuid FlightId;
    uint64 Token=0;
    FLDCombatBodyRef SourceBody;
    FGuid SourceEntity;
    FGuid CreditOwner;
    FLDCombatSourceRef Source;
    int64 BaseP2=0, ADRatioBp=0, APRatioBp=0;
    int64 SourceADP2=0, SourceAPP2=0;
    int64 MaxHPRatioBp=0, SourceMaxHPP2=0;
    FVector OriginCm=FVector::ZeroVector;
    FVector Direction=FVector::ZeroVector;
    double SpeedCmPerSec=0, RangeCm=0, RadiusCm=0;
    double TravelledCm=0;
    int64 AdvancedThroughMs=0;
    int64 SlowBp=0, SlowDurationMs=0;
    // A pierce (an empowered punch): after a body the flight goes on for PierceRemaining more distinct bodies, each at
    // PierceScaleBp of the package with the same slow and controls. Struck holds the bodies this flight already hit.
    int32 PierceRemaining=0;
    // The pierces it left with: a returning flight (乒乓) gets them again for its way back.
    int32 PierceAtLaunch=0;
    int64 PierceScaleBp=0;
    TArray<FGuid> Struck;
    // The complete hit payload snapshotted at release; the contact copies it and names the struck body.
    FLDCombatHit Payload;
    // A crafted flight's landing: its release terms when they leave a zone, a bag or a trap where the flight stops
    // (LandProjectile at LandingCm), and its bounce from the first body it strikes.
    TSharedPtr<const FLDCombatActiveTerms> Landing;
    FVector LandingCm=FVector::ZeroVector;
    TOptional<FLDDemoEffectDefinition> Bounce;
    // A05's flying basic: the strikes and riders that land with its primary (A06, A09, A11), retargeted to the struck body.
    TArray<FLDCombatHit> Riders;
    // A08 on a flying third basic: its free Q is queued at the first contact, toward the body struck (bComboCast).
    bool bComboCast=false;
    FLDCombatAction ComboBasic;
    // Auto-empower: an empowered flying punch pierces to the end of its flight; the bodies past the first take added damage
    // (no on-hit, no combo step, no lifesteal).
    bool bEmpowerPunch=false;
    // projectile_return: at the end of its reach the flight turns back toward its caster once and strikes again in full.
    // It struck a body on either leg (catch_refund).
    bool bStruckAny=false;
    bool bReturn=false, bReturned=false;
    // Set only on a contender's directional skill at release; preserved on turns and reflections.
    bool bSkillProjectile=false;
    // 势大力沉: the first body this flight strikes is pushed this much farther (bp over x1). Its look is Payload.FlightTier.
    int64 KineticPushBp=0;
    // projectile_carry: the flight goes on through every body it strikes (each takes the full package) and pushes it, and
    // each own creation it touches, along to the end of its reach.
    bool bCarry=false;
    // wall_bounce: blocking geometry turns the flight WallBounces more times (mirrored on the wall).
    int32 WallBounces=0;
    // The times a reflector turned this flight (ReflectFlight, at most MaxFlightReflections).
    int32 Reflections=0;
    // The distance flown before the latest turn (a return, a wall bounce or a reflection): contacts count it as flown.
    double PriorTravelCm=0;
    // The own bags this flight already touched (rule 2: it flies through them, each answers once).
    TArray<FGuid> OwnBagsTouched;
    // The board (its ObservedKey) that turned this flight last: the flight passes it until it has flown clear of it, so a board
    // never turns the same flight again while it still touches its face (no reflection loop).
    FGuid LastBoardKey;
};

// A ground zone (EFFECT zone): Count pulses from StartMs+DelayMs every IntervalMs, and (#198) a slow check and a burn check
// every interval from its start while it lasts. Its owner's payload terms are snapshotted at release.
struct FLDCombatZone
{
    FGuid EffectId;
    // Two split footprints observe independently while retaining the original release ledger.
    FGuid ObservedKey;
    FLDCombatBodyRef SourceBody;
    FGuid SourceEntity;
    FGuid CreditOwner;
    FLDCombatSourceRef Source;
    // S3: its release's skill had a completed recipe (the observed area's gold rim, LDObservation schema 49).
    bool bRecipe=false;
    FVector CentreCm=FVector::ZeroVector;
    double RadiusCm=0;
    int64 StartMs=0, EndMs=0, DelayMs=0, IntervalMs=0;
    int32 Count=0, Pulsed=0;
    // zone_slow: every SlowIntervalMs each enemy inside is slowed by SlowBp for SlowDurationMs.
    bool bSlow=false;
    int64 SlowBp=0, SlowIntervalMs=0, SlowDurationMs=0, NextSlowAtMs=0;
    bool bDamage=false;
    int64 PulseSlowBp=0, PulseSlowMs=0;
    int64 BaseP2=0, ADRatioBp=0, APRatioBp=0;
    int64 SourceADP2=0, SourceAPP2=0;
    // The release's package multiplier, carried by every damage pulse (its locked factors ride on CastLedger).
    int64 PackageScaleBp=10000;
    // #147 zone_burn: BurnStacks layers (at the owner's level and AP snapshotted at release) on every enemy inside,
    // every BurnIntervalMs from the zone's start while it lasts. #198 S08: a damaging zone's burn beats with its pulses,
    // so every pulse carries PulseBurnStacks in the same hit (one element batch: its fire before a B18 water/electric).
    int32 BurnStacks=0;
    int64 BurnIntervalMs=0, NextBurnAtMs=0;
    int32 PulseBurnStacks=0;
    // #198: the owner's element snapshot (level, AP) at release; zone_wet makes every pulse apply wet.
    int32 ElementLevel=1;
    int64 ElementAPP2=0;
    bool bWet=false;
    TSharedPtr<FLDCombatCastLedger> CastLedger;
    // C17: moved once already (never again); CreatedSerial orders the owner's zones and traps by creation.
    bool bRelocated=false;
    uint64 CreatedSerial=0;
    // zone_attach: the zone rides the release's rider (CastLedger->AttachTo; its centre follows that body while it lives).
    bool bAttach=false;
    // 火墙 / 护城河 / 封街夜市 ("墙立着时"): a recipe zone laid with its release's wall stands round that wall (WallKey, the
    // nearest wall of the release, bound on the first step): it moves with a kicked or sliding wall and ends when it ends.
    bool bFollowsWall=false;
    FGuid WallKey;
};

// tape: a segment A-B until EndMs; an enemy whose foot crosses it is stunned StunMs and slowed SlowBp for SlowMs, once.
struct FLDCombatTape
{
    FGuid EffectId;
    FLDCombatBodyRef SourceBody;
    FGuid SourceEntity, CreditOwner;
    FLDCombatSourceRef Source;
    FVector A=FVector::ZeroVector, B=FVector::ZeroVector;
    int64 EndMs=0, StunMs=0, SlowBp=0, SlowMs=0;
    // When it was laid: its first COMBAT.WallRiseSec shows everyone the line being laid (Mechanics phase 2's warning).
    int64 LaidAtMs=0;
    // The release's ledger: the tape counts as one of its creations (creation_burst when it ends, link lines).
    TSharedPtr<FLDCombatCastLedger> CastLedger;
    TMap<FGuid,FVector> LastFoot;
    TArray<FGuid> Tripped;
};

// link_line: the live segment between an owner's two newest creations of one skill whose release carries the line; Key
// stays the same while both ends stand.
struct FLDCombatLinkSegment
{
    FGuid Key;
    FVector A=FVector::ZeroVector, B=FVector::ZeroVector;
    TSharedPtr<FLDCombatCastLedger> Ledger;
    FLDCombatBodyRef Owner;
    // When its stake stood (the line's laying warning runs from here).
    int64 SinceMs=0;
};

// tether: Target is tied to Caster until EndMs: past LengthCm both are dragged back, the lighter further (their
// displacement keep); it breaks past BreakCm, on the caster's hard control or on either death.
namespace LDCombatTetherRules
{
    inline constexpr int64 GuardMs=250;
    // Whether a card tie snaps this step: past its break length, or its caster controlled or knocked, once its guard is over.
    inline bool Snaps(int64 NowMs, int64 GuardUntilMs, double ApartCm, double BreakCm, bool bCasterHeld)
    { return NowMs>=GuardUntilMs && (ApartCm>BreakCm || bCasterHeld); }
}

struct FLDCombatTether
{
    FGuid EffectId;
    FLDCombatBodyRef Caster, Target;
    // A tie to one of the caster's own bags (its ObservedKey) instead of Target: past LengthCm the bag slides back toward
    // the caster (rule 2: settling on the bodies it runs into); the caster is not dragged.
    FGuid BagKey;
    int64 EndMs=0, NextPullMs=0;
    // leash_haste: when the caster's next hit on the target cuts cooldowns again.
    int64 NextHasteMs=0;
    double LengthCm=0, BreakCm=0;
    // 顺手牵羊: until this ms a fresh card tie ignores its break length and the caster's control/knock-back (the cast's own
    // lunge or the hit's shove used to snap it in the same step); a death or the end still lets go.
    int64 GuardUntilMs=0;
    // 连体婴: the hotspot's tie holds for its whole time (no break length, control or knockback ends it; a death, the rest
    // space or a suspended body does). It is a continuous rope (ReelTether), never the pulsed drags of a card's tie. Once it
    // lets go the same two are not tied again for RetieMs.
    bool bDaily=false;
    int64 RetieMs=0;
    // The release's ledger: a drag carries the source skill's push riders (SourcePayload).
    TSharedPtr<FLDCombatCastLedger> CastLedger;
};

// leap: Body arcs from From to To (feet) between StartMs and EndMs, over what stands between.
struct FLDCombatLeap
{
    FLDCombatBodyRef Body;
    FVector From=FVector::ZeroVector, To=FVector::ZeroVector;
    int64 StartMs=0, EndMs=0;
    // projectile_return on its release (rule B): once landed it arcs back to From in ReturnMs.
    int64 ReturnMs=0;
    // The leaping skill and release, and its bulk_shove at release: it shoves the bodies it lands on (ShoveOnContact); the
    // return arc keeps all three.
    FLDCombatSourceRef Source;
    FGuid EffectId;
    FLDCombatShoveTerms Shove;
};

// A build card's chain_bounce: after the first hit, every IntervalMs the nearest not yet struck legal enemy within RadiusCm of the last
// struck body takes the payload at RatioBp of the previous bounce's share, until Remaining runs out; with nobody else near
// the bolt bounces back to its living first target.
struct FLDCombatChain
{
    FLDCombatHit Payload;
    TArray<FGuid> Struck;
    FLDCombatBodyRef First;
    FLDCombatBodyRef Last;
    FVector LastFootCm=FVector::ZeroVector;
    int32 Remaining=0;
    int64 NextAtMs=0, IntervalMs=0, RatioBp=0, ScaleBp=10000;
    double RadiusCm=0;
};

UCLASS()
class LOCKDOWN_API ALDCombatDirector : public AActor
{
    GENERATED_BODY()
public:
    // Server safety budgets, not game rules (no match comes near them; peaks are a few dozen hits per step): one authority
    // step resolves at most TechHitsPerStep queued hits and the rest wait for the next step; past TechPendingHitsCap queued
    // hits the newest are dropped. Both log LD_CHAIN_GUARD (Step: Warning, Overflow: Error).
    static constexpr int32 TechHitsPerStep=4096;
    // A locked (unit) skill's release: the reach slack past its cast range and the cooldown a miss runs.
    static constexpr double LockSlackCm=150.;
    // A self release's bag stands this far behind its caster (opposite the aim).
    static constexpr double SelfBagBehindCm=150.;
    static constexpr int64 LockMissCooldownMs=1000;
    // 淫人王 step 2 (LDCombatDuel.cpp): everyone's innate parry, requested by a player (ServerDuelParry) or an opponent. False
    // with Reason when the ruleset has no parry or the body cannot parry now.
    bool StartDuelParry(const FLDCombatCaller& Caller, FString& Reason);
    // Cuts the caller's own skill windup short on purpose (an opponent's bluff; a player's S does the same): the skill's cancel
    // price is paid as for any other cancel. False when no own skill windup runs or the ruleset has no feint.
    bool FeintDuel(const FLDCombatCaller& Caller, FString& Reason);
    // The own skill windup running now (both 0 for none).
    void ReadDuelWindup(const FGuid& Entity, int64& OutFromMs, int64& OutUntilMs) const;
    // The parry and dash-guard answers to another body's hit (TryFlop calls it first): bVoided when the hit is caught.
    bool TryDuelAnswer(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error);
    // A stagger the landed hit makes (ApplyHit; DUEL.Stagger).
    bool ShouldDuelStagger(const FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs) const;
    // When this body's parry is ready again (0: no parry in this ruleset), its window and its action lock, for views and AI.
    int64 DuelParryReadyAt(const FGuid& Entity) const;
    // Until when this body can start no basic or skill after a whiff or a parry that caught nothing (0: none).
    int64 DuelActLockUntil(const FGuid& Entity) const;
    // Until when this body stands open after an E or a parry that caught nothing (0: it does not): what observers are shown.
    static int64 DuelOpenUntil(const FLDBodyCombatState& Body, int64 NowMs);
    // The longest reach among this body's learned Q/W/E and its basic (telemetry: is anybody able to do anything here).
    double DuelReachCm(const FGuid& Entity) const;
    // Whether a push, a pull or a knockback moves this body now (a ring-out's record tells it from walking out).
    bool IsForcedPushed(const FLDCombatBodyRef& Ref, int64 NowMs) const;
    // The share of its momentum cost a locked miss pays (rounded up); the receipt text reads it (CB-04).
    static constexpr int64 LockMissMomentumShareBp=5000;
    // A reflected flight: at most this many reflections, each keeping ReflectKeepBp of the payload.
    static constexpr int32 MaxFlightReflections=2;
    static constexpr int64 ReflectKeepBp=7000;
    // An assist refreshes the skill that took part (once per AssistRefreshMs for one skill) and returns AssistMomentumP2; a
    // kill refreshes every skill and fills the bar. One target refreshes a dash at most once per DashTargetRefreshMs.
    static constexpr int64 AssistMomentumP2=3000;
    static constexpr int64 AssistRefreshMs=6000;
    static constexpr int64 DashTargetRefreshMs=4000;
    // A sliding bag's speed; a tether drags at most every TetherPullMs.
    static constexpr double BagSlideCmPerSec=1200.;
    static constexpr int64 TetherPullMs=150;
    // A leap's arc peaks this high over the line between its feet.
    static constexpr double LeapApexCm=250.;
    // A body bleeds at most this many build card bleeds at once (the oldest gives way).
    static constexpr int32 BleedMaxLayers=20;
    static constexpr int32 TechPendingHitsCap=16384;
    ALDCombatDirector();
    virtual void Tick(float Delta) override;
    const FLDBodyCombatState* StateFor(const ALDCharacter* Body) const;
    // Every body Combat holds a resource state for, with that state (Vision's target gather walks these, not the actor list).
    template<typename FVisit> void ForEachBodyState(FVisit&& Visit) const
    {
        for (const auto& Pair : Bodies) { if (ALDCharacter* Body = Pair.Key.Get()) { if (!Visit(*Body, Pair.Value)) { return; } } }
    }
    bool SetUnlimitedSkills(const FGuid& Contender, bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail);
    static int32 ResetSkillTracks(TArray<FLDCombatTrack>& Tracks, int64 NowMs);
    bool SetTestDummyHealth(bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Detail);
    // Authority footpoint: capsule centre minus scaled half-height (same as Vision).
    static FVector FootOf(const ALDCharacter& Body);
    // A hit's public elements in the observation packing (LDObservation::MainElementOf), for presentation only.
    static uint8 PublicElementsOf(const FLDCombatHit& Hit);
    // Presentation of a flight's turn (a terrain bounce, a reflection, its return): a forced observation sample and the cue.
    void NoteFlightTurn(const struct FLDCombatProjectile& Flight, ELDMechanicFx Kind, const FVector& At, const FVector& Out, int64 NowMs);
    // D26 (#79): the current foot of every registered living contender body (no pending death), for the airdrop pickup.
    void ReadLivingContenderFeet(TArray<LDAirdrop::FCandidate>& Out) const;
    // The sole authority driver: advances native steps and runs every commit phase in order.
    bool AdvanceAuthority(const FLDMatchContext& Match,int64 ThroughMs,FString& Error);
    // Only the core's validated native-motion commit calls this; resolution remains in Effects.
    void CaptureSkillMotion(TSharedPtr<const FLDNativeMotionBatch> Batch);
    bool IsAggressiveEntry(const FLDCombatBodyRef& Body, ELDCombatEntry Entry) const;

    // ---- Commands shared by human RPCs, the opponent AI and registered camp members.
    bool ResolveControllerCaller(const AController& Controller, FLDCombatCaller& Out, FString& Error) const;
    bool ReadDirectRequestCursor(const FGuid& Entity, uint64& Through, FString& Error) const;
    // Receipt only; Queued intents are admitted in the next Actions phase. bQueuedStep: a shift-queued step Navigation
    // checked as unseen when it was queued; a newer Direct sequence judged since then does not expire it
    // (LDCombatSourceRules::DirectSequenceVerdict).
    FLDCombatActionReceipt SubmitAction(const FLDCombatCaller& Caller, const FLDCombatActionRequest& Request, bool bQueuedStep=false);
    // Navigation refused a fresh Direct request before Combat judged it (2026-11-07: a skill that cannot start keeps the
    // current order and the shift queue). Records the refusal in the receipt window without moving the high-water mark,
    // so a replay answers the same refusal, changed terms conflict, and older queued sequences stay runnable.
    bool RecordDirectRefusal(const FLDCombatCaller& Caller, const FLDCombatActionRequest& Request, ELDCombatReject Reject,
        FLDCombatActionReceipt& Out);
    FLDCombatActionReceipt CancelAction(const FLDCombatCaller& Caller, const FLDCombatCancelRequest& Request);
    // Auto-empower: the owner chooses its host (Basic, Q, W, E or D) by a per-contender increasing Sequence; a repeated or
    // older sequence changes nothing (true, already judged). Refused (false with Reason) while the experiment is off, for a
    // stale caller or for an entry that cannot host. The choice holds for the rest of the match.
    bool SubmitEmpowerHost(const FLDCombatCaller& Caller, uint64 Sequence, ELDCombatEntry Host, FString& Reason);
    // 连珠炮 (Review1-A): the caller's live aim for its open barrage (the owner client's throttled pointer, ServerBarrageAim; an
    // AI's lead on its target), the heading and ground point the barrage's next shots take (AimBarrageShot). Taken only for
    // the caller's current life, for the barrage its direct request DirectSequence fired, while that barrage still has shots
    // to fire, at most every BarrageAimMinIntervalMs; a planar unit heading or a finite ground point (either may be zero).
    // False when refused (nothing changes).
    bool SubmitBarrageAim(const FLDCombatCaller& Caller, uint32 Life, uint64 DirectSequence, const FVector& Direction,
        const FVector& Point);
    static constexpr int64 BarrageAimMinIntervalMs=30;
    // The match's EMPOWER terms while the experiment runs, else null.
    const FLDDemoEmpowerParameters* EmpowerTerms() const;
#if WITH_DEV_AUTOMATION_TESTS
    // Rule tests run the experiment over the approved (switched-off) terms.
    bool bEmpowerTestOverride=false;
#endif
    FLDCombatActionReceipt QueryActionReceipt(const FLDCombatCaller& Caller, uint64 DirectSequence) const;
    FLDCombatEntryView QueryAvailability(const FLDCombatCaller& Caller, ELDCombatEntry Entry) const;
    // The body stands in a dorm and has been out of combat for DORM.RegenDelaySec (the dorm rest that allows a swap).
    bool BuildOwnerView(const FLDCombatCaller& Caller, FLDCombatOwnerView& Out) const;
    // Spec §6.5: the chain ends Entity's owner receives (its recent ones) and every contender's 本局最离谱 row.
    void ReadOwnerChains(const FGuid& Entity, TArray<FLDChainEndView>& Out) const;
    void ReadResultHighlights(TArray<FLDResultHighlight>& Out) const;
    // The match closes: every open chain ends now (bookkeeping only, no gameplay effect) so the result counts the last ones.
    bool FinishOpenChains(int64 NowMs, FString& Error) { return AdvanceChains(NowMs,Error,true); }

    // ---- Navigation and camp bodies (server, inside the current Actions permit).
    bool ReadCombatBody(const FLDCombatBodyRef& Body, FLDCombatBodyRead& Out) const;
    FLDCombatActionReceipt StartNavAttack(const FLDCombatCaller& Caller, const FLDCombatRequestKey& Key,
        const FLDCombatBodyRef& Target, const FGuid& Observed, uint32 ObservationEpoch,
        const FLDGameplayWritePermit& Permit, class ALDBreakableProp* Breakable = nullptr, const FGuid& KickBag = FGuid());
    // A basic kick (KickBag orders): the owner's live bag (no escort board, no stake) whose body lies within ReachCm of
    // Point, and the point of a bag nearest From; false when it no longer stands.
    bool FindOwnBag(const FGuid& OwnerEntity, const FVector& Point, double ReachCm, FGuid& OutKey) const;
    bool OwnBagNearest(const FGuid& OwnerEntity, const FGuid& Key, const FVector& From, FVector& OutNearest) const;
    // zone_attach: whether the bag rides a body other than its owner (no longer its owner's to kick).
    static bool BagRidesOther(const FLDCombatBag& Bag);
    // A kick slides the bag COMBAT.BagKickCm away from the kicker (rule 3: it settles its release on the bodies it meets).
    bool KickOwnBag(FLDCombatBag& Bag, const FVector& KickerFoot, int64 NowMs, FString& Error);
    // Navigation's approach-and-cast orders (unit, ground-point and projectile Q/W, 2026-11-06 decisions): judges the
    // owner's Direct request now, inside the Actions permit, exactly as a queued Direct request would be judged.
    // OutOfRange and Busy (and Blocked sight to a unit) leave the request unrecorded (bFinal false) so the order keeps
    // closing in or waiting; every other outcome records, reports and returns it like an ordinary Direct receipt
    // (bFinal true). False only on an authority fault. bQueuedStep: the cast order came from the shift queue.
    bool StartNavCast(const FLDCombatCaller& Caller, const FLDCombatActionRequest& Request, const FLDGameplayWritePermit& Permit,
        FLDCombatActionReceipt& Out, bool& bFinal, FString& Error, bool bQueuedStep=false);
    // Cancels the unreleased basic attack of this navigation order; the committed cadence is kept. A swing at Keep
    // (a valid body: the taunter that replaced the order) is left to land, since the taunt still allows it.
    void CancelNavAttack(const FGuid& Entity, const FLDMoveIdentity& Move, const FLDCombatBodyRef& Keep=FLDCombatBodyRef());
    bool ShouldBufferPreInput(const FGuid& Entity, ELDCombatEntry Entry) const;
    // Phase 2E pre-input tails (LDCombatPreInput::HoldsForTail): this Q/W/E/D is stopped now only by a cooldown with at most
    // COMBAT.PreInputCooldownTailSec left and/or a hard control with at most COMBAT.PreInputControlTailSec left, so a press waits
    // in the pre-input queue and fires the moment it can (no refusal is told for it).
    bool PreInputTailHolds(const FGuid& Entity, ELDCombatEntry Entry) const;
    // CB-01: an accepted Direct press ends the owner's walk-to-cast order (it replaces the walk); a refused one keeps it.
    void SupersedeCastWalk(const FGuid& Entity, const FLDCombatActionReceipt& Receipt);
    bool HasBufferedDirectSequence(const FGuid& Entity, uint64 DirectSequence) const;
    void BufferPreInputIntent(const FGuid& Entity, FPendingCombatIntent&& Intent);
    void ClearPreInputQueue(const FGuid& Entity, ELDCombatReject DirectReason, ELDOrderFailure OrderFailure);
    // Answers one buffered press that will never fire: a Direct press stores and sends its Rejected receipt (Reason); a
    // spatial cast order is answered through Navigation with OrderFailure beside the same Reason.
    void DropBufferedIntent(FLDCombatEntityRecord& Record, const FGuid& Entity, const FPendingCombatIntent& Intent,
        ELDCombatReject Reason, ELDOrderFailure OrderFailure);
    bool FlushPreInputQueues(const FLDGameplayWritePermit& Permit, FString& Error);
    // A newer AttackUnit order of the same life aimed at the same observed target takes over the unreleased basic
    // of the order it replaces (re-clicking the chased target does not throw the committed swing away). The swing is
    // re-keyed to the newer order so that order's own end (Stop, a new order) still cancels it. True when adopted.
    bool AdoptNavAttack(const FGuid& Entity, const FLDMoveIdentity& From, const FLDMoveIdentity& To,
        const FGuid& Observed, uint32 ObservationEpoch);
    // Voluntary movement blocked by Root or Stun (LDCombatControl matrix); a taunt forces movement instead.
    bool IsMoveBlocked(const ALDCharacter& Body) const;
    // A skill winding up keeps the facing its release locked (its tells point where it will go); walking does not turn it.
    bool HoldsCastFacing(const ALDCharacter& Body) const;
    // Soft body collision: a rooted or stunned body, or one winding up a basic or a heavy move, is not moved apart from
    // another; a light skill's windup is (its caster walks on through it).
    bool HoldsGround(const ALDCharacter& Body) const;
    // The separation speed of two fully overlapping bodies: UNIT.BodySeparationSpeedRatio of the base move speed; 0 without content.
    double BodySeparationCapCmPerSec() const;
    // The control matrix for one registered body at the current authority time: Root/Disarm/Stun (LDCombatControl)
    // and a taunt's ban on abilities and displacement (LDControl::TauntBlocks).
    bool IsActionBlocked(const FLDBodyCombatState& Body, ELDCombatControlAction Action) const;
    // The same matrix at AtMs (a later moment of the controls already on the body).
    bool IsActionBlockedAt(const FLDBodyCombatState& Body, ELDCombatControlAction Action, int64 AtMs) const;
    // The controls alone, without a duel recovery's lock (a barrage's next shot and a repeat go on through their own release's).
    bool IsControlledAt(const FLDBodyCombatState& Body, ELDCombatControlAction Action, int64 AtMs) const;
    bool ReadMoveSpeed(const ALDCharacter& Body, float& OutCmPerSec) const;
    // Spec §8.3 ice inertia: the authoritative acceleration and braking scale of Body now (GROUND.IceAccelScale on an enemy's
    // ice, 1 elsewhere); the owner view carries the same value to the owning client's movement prediction.
    float ReadMoveAccelScale(const ALDCharacter& Body) const;
    float MoveAccelScaleOf(const FLDBodyCombatState& Body) const;
    // The braking deceleration scale (enemy ice: GROUND.IceAccelScale; ice day: DAILY.IceBrakeScale) and the ground friction
    // scale (ice day only: DAILY.IceBrakeScale, so a released body slides and a turn drifts); 1 elsewhere.
    float MoveBrakeScaleOf(const FLDBodyCombatState& Body) const;
    float MoveFrictionScaleOf(const FLDBodyCombatState& Body) const;
    void ReadMoveInertia(const ALDCharacter& Body, float& OutBrake, float& OutFriction) const;
    // The taunter's exact body while Victim is taunted now; false otherwise. Navigation forces its order from this.
    bool ReadTaunter(const FLDCombatBodyRef& Victim, FLDCombatBodyRef& OutTaunter) const;
    // Knockbacks that landed on this body life so far; Navigation drops the current order whenever it changes.
    uint64 ReadKnockbackSerial(const FLDCombatBodyRef& Body) const;
    // Public Root/Shield cues of a registered body at NowMs; protection is derived by the life domain.
    void AppendObservedStatuses(const ALDCharacter& Body, int64 NowMs, TArray<FLDObservedStatus>& Out) const;
    // Action cue of a registered body at NowMs (LDCombatCues); None after a lethal hit (LDCombatObservation.cpp).
    // Fails (with Error) when a visible cast has no approved source, so the publication fails rather than hiding it.
    bool AppendObservedAction(const ALDCharacter& Body, int64 NowMs, FLDObservedPublicFacts& InOut, FString& Error) const;
    // The approved native id of the Q/W ability the body's visible Cast cue shows at NowMs; zero when no Cast cue shows
    // or the cast is the innate dash. Fails only when a cast source has no approved definition.
    bool ObservedCastSource(const ALDCharacter& Body, int64 NowMs, uint8& OutAbility) const;
    // Every projectile still in flight after the last Effects advance, for the observation owner to sample.
    // Fails without output for a projectile whose source has no approved look.
    // Spec §14 public ground-state facts for the observation owner (every live state; its relay keeps the visible ones).
    bool ReadObservedGround(TArray<struct FLDObservedGroundFact>& Out, FString& Error) const;
    bool ReadObservedProjectiles(TArray<FLDObservedProjectileFact>& Out, FString& Error) const;
    // C-12: every learned unit skill in its windup aimed at Observer's body (never its own). The observation owner keeps
    // only the ones whose caster the observer's frame already shows.
    bool ReadIncomingLocks(const FGuid& Observer, TArray<FLDCombatIncomingLock>& Out, FString& Error) const;
    // A body life's cue facts with its winding-up action and dash filled in.
    static FLDCombatCueFacts CueFactsOf(const FLDBodyCombatState& Body);
    // Public Q/W/E facts of a build (#112 §10): each held active's native id in its slot. False when a held active has no
    // approved definition or a slot other than Q/W/E.
    static bool PublicActivesOf(const FLDBuildProjectionInput& Build, const FLDDemoContentSnapshot& Content,
        FLDObservedActivesView& Out);
    // #198 combat window of a contender: the absolute authority ms until which it counts as in combat (<= now: out of
    // combat); 0 when it has no combat action yet or no Combat record. #222: no build command reads it.
    int64 ReadBuildSafeAtMs(const FGuid& Contender) const;

    // ---- Growth compound commits.
    // The contender's learned ability is winding up and After changes its entry or the cards on it
    // (LDCombatSourceRules::TouchesSkill): Growth refuses that change until the release or cancel.
    bool BuildChangeTouchesWindup(const FGuid& Contender, const FLDBuildProjectionInput& After) const;
    FLDCombatPrepareResult PrepareBuildChange(const FLDCombatCaller& Caller, const FLDBuildProjectionInput& Input,
        const FLDExpectedBuildVersions& Expected) const;
    void ApplyBuildChange(FLDPreparedCombatProjection&& Prepared, const FLDGameplayWritePermit& Permit);
    // #198 §10 build blueprint ledger of this match (LDCombatBlueprintLedger.cpp): every installed build version of each
    // contender and the real facts credited to it. Read once by the core when the result is published.
    const FLDBuildLedger& GetBuildLedger() const { return BuildLedger; }
    // This match's committed damage credited to Contender per source, largest first (LDCombatBlueprintLedger.cpp). False for
    // an entity without a contender record; a contender that dealt none has an empty list.
    bool ReadResultCombat(const FGuid& Contender,struct FLDResultCombat& Out) const;
    bool DamageTotalsOf(const FGuid& Contender, TArray<FLDDamageLine>& Out) const;
    // 终局技能输出: Contender's effective damage to other contenders by Q/W/E slot (LDDamageRecap::SkillSlotOf), on the final field
    // and over the match, written into Seat; false like DamageTotalsOf (Seat untouched).
    bool SlotDamageOf(const FGuid& Contender, FLDSeatDamageView& Seat) const;
    // This match's trigger count of each of Contender's cards (training excluded), by card name; false like DamageTotalsOf.
    bool CardTriggersOf(const FGuid& Contender, TArray<FLDCardTriggerRow>& Out) const;

#if WITH_DEV_AUTOMATION_TESTS
    // ---- DEV test commands (LDDevTestProtocol.h), committed by ALDGrowthDirector inside the Transactions permit.
    // The contender's current Alive body to its committed HP maximum and a full momentum bar (the shield is untouched). False with Detail when
    // the permit, the contender record or a living body is missing; nothing changes then.
    bool DevRefillResources(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Detail);
    // The living body's momentum to Points whole points (0..MOMENTUM.Max); false with Detail outside that range or without a body.
    bool DevSetMomentum(const FGuid& Contender, int64 Points, const FLDGameplayWritePermit& Permit, FString& Detail);
    // DEV: one ownerless ground state of Kind (ELDGroundStateKind) at the contender's living foot.
    bool DevSpawnGround(const FGuid& Contender, uint8 Kind, const FLDGameplayWritePermit& Permit, FString& Detail);
    // DEV: the living body dies at the next boundary. Transactions only queues it; the next Effects phase zeroes HP and
    // takes the ordinary death lock (credited to nobody, no reward), so that boundary's DeathsAndRewards settles it.
    bool DevKill(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Detail);
    TSet<FGuid> DevKills;
    // Captures only (LDAimCaptureProbe, mechanics evidence): the real push of Victim by Holder along Direction through
    // ApplyKnockback (watched, blocked and answered as any push; TransferBp hands it on to a body run into), a hit from By on
    // the creations round At (HitBagsInCircle), and a flight of Shooter's at BoardOwner's first board.
    bool DevKnockback(ALDCharacter& Victim, ALDCharacter& Holder, const FVector& Direction, double Cm, int64 Ms, int64 TransferBp, FString& Error);
    // Element (ELDCombatElement, 0 none): the strike carries it, so it reacts with an elemented creation it reaches.
    bool DevStrikeCreations(ALDCharacter& By, const FVector& At, double RadiusCm, int64 DamageP2, FString& Error, uint8 Element=0);
    // AngleDeg: the flight comes in that far round from straight through the board's far side (a mirror, not head-on);
    // OutWay: the way it was launched along (the first of the tried ways with a clear line).
    bool DevLaunchFlightAtBoard(ALDCharacter& Shooter, ALDCharacter& BoardOwner, FString& Error, double AngleDeg=0., FVector* OutWay=nullptr);
    // Captures only: From's newest standing wall handed to To (its owner, credit and source body), so a single-player room
    // shows a wall another seat raised.
    bool DevHandWallTo(ALDCharacter& From, ALDCharacter& To, FString& Error);
    // Captures only: every creation of From (bags, walls, boards, stakes, traps and other ground effects, tapes, zones) handed
    // to To the same way; the number handed.
    int32 DevHandCreationsTo(ALDCharacter& From, ALDCharacter& To);
    // Captures only: every creation of the match ends now (bags, walls, boards, stakes, traps and other ground effects, tapes
    // and link lines, zones, flights in the air and the re-emitted ones waiting, ground states, blasts and creation cues), so
    // a capture cell starts on a clean field. The number of entries removed.
    int32 DevClearCreations();
    // Captures only: Owner's newest live creation of each kind. A board's centre and face line; a trap's centre, launch way and
    // whether it was set off; a wall's centre, line, half length and whether it stands risen.
    bool DevOwnBoard(const ALDCharacter& Holder, FVector& OutCentre, FVector& OutAlong) const;
    bool DevOwnTrap(const ALDCharacter& Holder, FVector& OutCentre, FVector& OutLaunch, bool& bOutTriggered) const;
    bool DevOwnWall(const ALDCharacter& Holder, FVector& OutCentre, FVector& OutAlong, double& OutHalfLengthCm, bool& bOutRisen) const;
    bool DevOwnTape(const ALDCharacter& Holder, FVector& OutA, FVector& OutB) const;
    // Captures only: the living body's HP to its maximum (a remote victim kept alive through a capture).
    bool DevTopUp(ALDCharacter& Body);
    // DEV: the living body's HP to Percent (1..100) of its maximum, at least 1 P2.
    bool DevSetHealthPercent(const FGuid& Contender, int64 Percent, const FLDGameplayWritePermit& Permit, FString& Detail);
    // DEV: Element (ELDCombatElement 1..5) on the living body from nobody. False when the body holds an element it would
    // react with: reaction damage settles only in the Effects phase, so a DEV command never starts one.
    bool DevApplyElement(const FGuid& Contender, uint8 Element, const FLDGameplayWritePermit& Permit, FString& Detail);
    // DEV, match-wide: every ground state ends now.
    bool DevClearGround(const FLDGameplayWritePermit& Permit, FString& Detail);
    // Every cooldown track of the contender (learned, held or forgotten, and the innate dash) ready at the permit
    // boundary; tracks keep their identity. False with Detail when the permit or the contender record is missing.
    bool DevResetCooldowns(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Detail);
    // Pure parts of the two commands. RefillPool returns whether HP or momentum changed; ResetTracks the number of tracks
    // that were cooling down at NowMs.
    static bool DevRefillPool(FLDBodyCombatState::FResources& Pool, int64 MomentumP2);
    // SetMomentum's pool part: false (nothing changed) when Points is outside 0..MaxP2/100; otherwise momentum becomes
    // Points whole points, and a change advances the revision once and clears the sub-P2 remainder. OutChanged says which.
    static bool DevSetMomentumPool(FLDBodyCombatState::FResources& Pool, int64& MicroP2, int64 Points, int64 MaxP2, bool& OutChanged);
    // The DEV test layer of the installed build (FLDBuildProjectionInput::DevBonuses): bClearAll empties it, otherwise
    // Stat's term becomes Amount in its unit (0 removes it). The installed build is reprojected and installed through
    // PrepareProjected/ApplyBuildChange (resource maxima keep their ratio, a living body keeps its temporary terms)
    // without a build revision, so Growth's in-flight requests stay valid; a dead contender changes only
    // the persistent build of its next life. NumericDomain with Detail when the projection refuses (a final value
    // outside its catalog bound), nothing changes then.
    ELDGrowthReason DevSetAttribute(const FGuid& Contender, bool bClearAll, ELDDemoBonusStat Stat, int64 Amount,
        const FLDGameplayWritePermit& Permit, FString& Detail);
    // Pure part: whether Bonuses changed. Terms stay sorted by stat.
    static bool DevApplyAttribute(TArray<FLDDemoStatBonus>& Bonuses, bool bClearAll, ELDDemoBonusStat Stat, int64 Amount);
    // DEV test reset to the match start, part 1 (pure, inside the reset composite): Growth's level-1 build (Q's default
    // delivery, no points or cards) without a DEV layer at its result build revision, through PrepareProjected like any
    // build change.
    FLDCombatPrepareResult DevPrepareReset(const FGuid& Contender, const FLDBuildProjectionInput& Build, uint64 ResultBuildRevision) const;
    // Part 2, right after ApplyBuildChange of part 1: every learned cooldown track is dropped (a later learn issues a
    // new one, as at the match start), the innate dash track is ready at NowMs, the build safe window has passed and a
    // living body's HP is full and its momentum at MOMENTUM.Start. Returns the number of dropped tracks.
    int32 DevFinishReset(const FGuid& Contender, int64 NowMs);
    // Pure part of DevFinishReset's tracks.
    static int32 DevDropTracks(TArray<FLDCombatTrack>& Tracks, int64 NowMs);
#endif

    // ---- Camps.
    bool CampPeerDied(const FLDCombatBodyRef& Peer,const FLDGameplayWritePermit& Permit,FString& Error);
    // A match event's recovery for a living contender body: MissingBp of its missing HP plus MaxBp of its maximum HP, and
    // MomentumP2 momentum (a camp clear, a final-field kill).
    bool CanUseRecoveryPack(const FLDCombatBodyRef& Body) const;
    bool RecoverContender(const FLDCombatBodyRef& Body,int64 MissingBp,int64 MaxBp,int64 MomentumP2,
        const FLDGameplayWritePermit& Permit,FString& Error,int64 FlatHealP2 = 0);
    // Capture, at the mint: a completed final spray shields its living sprayer with MaxBp of his max HP for DurationMs.
    bool GrantMintShield(const FLDCombatBodyRef& Body,int64 MaxBp,int64 DurationMs,const FLDGameplayWritePermit& Permit,FString& Error);
    // Capture, Phase 2F 加速带: a living contender stepping onto a final_boost_* pad moves SpeedBp faster for DurationMs and
    // ignores the next SlowWards slows other bodies land on him meanwhile (a fresh pad refreshes both).
    bool GrantChaseBoost(const FLDCombatBodyRef& Body,int64 SpeedBp,int64 DurationMs,int32 SlowWards,const FLDGameplayWritePermit& Permit,FString& Error);
    bool CancelCampWindup(const FLDCombatBodyRef& Body,const FLDGameplayWritePermit& Permit,FString& Error);
    FLDCampResetPrepareResult PrepareCampReset(const FLDCampResetInput& Input, const FLDGameplayWritePermit& Permit) const;
    void ApplyCampReset(FLDPreparedCampReset&& Prepared, const FLDGameplayWritePermit& Permit);

    // ---- Stat milestones (LDCombatMilestoneDirector.cpp).
    // The milestone tier (0-3) of a stat on a registered contender's current body; 0 for anyone else.
    int32 MilestoneTierOf(const FGuid& Contender, ELDMilestoneStat Stat) const;
    // 画地: the living, unprotected holders of the brains top tier with a zone of their own overlapping the circle, once each.
    void ReadZoneContests(const FVector2D& CentreCm, double RadiusCm, int64 NowMs, TArray<FGuid>& Out) const;
    // 画地 on the final turf: of Feet, the contenders standing inside a zone that overlaps the circle and belongs to another
    // contender holding the brains top tier (the zone's owner never holds himself).
    void ReadZoneHolds(const FVector2D& CentreCm, double RadiusCm, int64 NowMs, TConstArrayView<TPair<FGuid, FVector2D>> Feet,
        TArray<FGuid>& Out) const;
    // 画地为牢 终局联动 (Phase 2F): every live zone (holder, zone effect) of a living, unprotected brains top-tier holder that
    // overlaps the circle (a delivery gate).
    void ReadZoneClaims(const FVector2D& CentreCm, double RadiusCm, int64 NowMs, TArray<TPair<FGuid, FGuid>>& Out) const;
    // Phase 2F overheat: whether the contender's body is under hard control (root, stun, disarm, taunt, silence) or a push now.
    bool IsHardControlled(const FGuid& Contender, int64 NowMs) const;
    // 重装接盘 (体格 39, Phase 2F): the passive resistance (bp, into 1 / (1 + sum)) the body's first push of the final's current
    // wave takes while he carries its emblem; 0 once spent in that wave, without the tier or without an emblem.
    int64 HeavyCarryResistBp(const FLDBodyCombatState& Body) const;
    // Spends it on a push that moved the body (logged with the push before and after the cut): called once the push's
    // motion has been issued, and a push that left the body where it stood (a wall right behind it) keeps the cut.
    void SpendHeavyCarry(FLDBodyCombatState& Body, const ULDCharacterMovementComponent& Move, double PushBeforeCm, double PushAfterCm,
        int64 NowMs);
    void NoteZoneChannelHold(const FGuid& Holder);
    // 盾在人在: protects spray from interrupting controls and delivery from stuns, never from leaving the circle.
    bool HoldsChannelAgainstControl(const FGuid& Contender) const;
    // 游斗: the HP share a camp member that leashed away from these hostile sources regains on its way home (10000 = all of
    // it), and the sources holding the agility first tier that held it back (OutHolders).
    int64 LeashRegainBp(TConstArrayView<FLDCombatBodyRef> HostileSources, TArray<FGuid>* OutHolders=nullptr) const;
    // Owner notices: a camp member 游斗 held back reached home short of its HP; 掏兜 knocked Carrier's emblem loose for Source.
    void NoteLeashHeld(TConstArrayView<FGuid> Holders);
    void NoteEmblemKnocked(const FGuid& Source, const FGuid& Carrier);

    // ---- Field rewards.
    // Transactions: applies the approved airdrop healing, momentum and timed move-speed rewards to its living claimant.
    // False only on an authority fault; bOutApplied is false when the body is already gone or dying.
    bool ApplyRune(const FLDCombatBodyRef& Ref, ELDFieldPickupKind Kind, const FLDGameplayWritePermit& Permit, FString& Error);
    uint8 ActiveRunes(const FGuid& Entity, int64 NowMs) const;
    bool HasRuneSight(const FGuid& Entity) const;
    bool IsRuneHidden(const FLDCombatBodyRef& Target) const;
    bool ApplyAirdropReward(const FGuid& Contender, const FLDGameplayWritePermit& Permit, bool& bOutApplied,
        FLDAirdropRewardFact& Out, FString& Error);

    // ---- Shared combat primitives (#112 section 5).
    // The only path that commits a control or slow onto a body life: hard controls (Root, Stun, Disarm, Taunt) pass the
    // body's diminishing-returns chain, the instance is applied with its action interruptions, the spray interrupt and
    // the assist contribution are recorded. bApplied is false when nothing landed (an existing instance, a zero duration).
    bool CommitControl(FLDBodyCombatState& Victim, const FLDControlApplication& App, int64 NowMs, bool& bApplied, FString& Error);
    // Any active root, stun, disarm, taunt, knockback, silence or slow (#147 "被减速或被控制", control_damage_amp).
    bool IsImpaired(const FLDBodyCombatState& Body, int64 NowMs) const;
    // A Q/W/D activation of this source kind blocked now: Cast for every kind, Skill (silence) for learned actives.
    bool IsCastBlocked(const FLDBodyCombatState& Body, ELDCombatSourceKind Kind, bool bFollowUp=false) const;
    // Lifesteal terms of a source's held trigger effects for a hit triggering on-hit effects at ScaleBp.
    bool SnapshotOnHit(const FLDBodyCombatState& Source, int64 ScaleBp, FLDCombatHit& InOut, FString& Error) const;
    // #198 build safe window: Entity's latest combat action happened at NowMs (an accepted basic windup, a released
    // offensive skill, hostile positive damage dealt or taken, a hard control or knockback received). Contenders only.
    void MarkBuildUnsafe(const FGuid& Entity, int64 NowMs);
    // ---- #198 rest phases (Combat/LDCombatRest.cpp) ----
    // Whether SourceEntity may affect Target: a suspended target is out of reach, and bodies only interact inside the
    // same isolation group. Rest players cannot be hostile targets, but training targets can.
    bool IsIsolated(const FGuid& SourceEntity, const FLDBodyCombatState& Target) const;
    // Rest vision filter: whether Observer must not see Target (another rest group, or the frozen world). False for a
    // body Combat does not hold.
    bool IsHiddenFrom(const FGuid& Observer, const FLDCombatBodyRef& Target) const;
    // A rest life, or a camp member training in a mid rest, joins the shared rest group (bRest) or returns to the field
    // group. RespawnsAndWorld permit.
    bool SetRestIsolation(const FLDCombatBodyRef& Body, bool bRest, const FLDGameplayWritePermit& Permit, FString& Error);
    // 淫人王 plan v2: a brawl ring's own group (never the rest group); bodies of different rings neither reach nor see each
    // other (IsOutOfGroup, IsHiddenFrom). An invalid group joins the open field.
    bool SetIsolationGroup(const FLDCombatBodyRef& Body, const FGuid& Group, const FLDGameplayWritePermit& Permit, FString& Error);
    // #406 rest training: nobody in the rest group drops below this HP (1 HP), so a rest has no death and no reward.
    static constexpr int64 RestHPFloorP2=100;
    // Freezes or thaws a world body (camp member, Boss) for a rest; its HP stays as it is. RespawnsAndWorld permit.
    bool SetBodySuspended(const FLDCombatBodyRef& Body, bool bSuspended, const FLDGameplayWritePermit& Permit, FString& Error);
    // P4-B 脱战保护 (Combat/LDCombatLife.cpp): every contender body follows the core's park (ALDGameMode::IsContenderParked).
    // A parked body is suspended: out of every reach and target choice (IsIsolated), acting nothing, recovering nothing, still
    // in sight; its unreleased action ends. Thawing it restarts the out-of-combat clock at the boundary (no free heal);
    // cooldown tracks are absolute instants and keep running either way. RespawnsAndWorld permit.
    bool SyncParkedContenders(const FLDGameplayWritePermit& Permit, FString& Error);
    // Phase 2B 弹簧假人: makes a fresh camp body Owner's rest sandbag: in the rest group, full health whatever it takes, and
    // reached only by Owner's effects (IsIsolated).
    bool MarkRestDummy(const FLDCombatBodyRef& Body, const FGuid& Holder, const FLDGameplayWritePermit& Permit, FString& Error);
    // Phase boundary cleanup (approved §8): every in-flight effect is cancelled (CancelledByPhase, no damage, break or
    // death is invented) and every control, mark, burn, breach, shield and temporary term on every remaining body ends.
    // Returns the number of cancelled effects. RespawnsAndWorld permit.
    int32 CancelAllForPhase(const FLDGameplayWritePermit& Permit);
    // Phase refill (approved §8): every cooldown track of the contender (skills, dash, held tracks of forgotten actives)
    // and its basic cadence are ready at the boundary. New lives start at full HP by construction.
    bool ReadyAllForPhase(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error);
    // Retires a contender's living body for a phase boundary: its own unsettled effects end with it.
    void RetireBodyForPhase(const FLDCombatBodyRef& Body);
    // 淫人王: a ball ended. Everything Entity still has in the world ends without a hit (CancelEntityEffects, its ties, queued
    // repeats and duel watches), and its body, when one stands, drops its action and every status. RespawnsAndWorld.
    bool EndEntityEffects(const FGuid& Entity, const FLDGameplayWritePermit& Permit, FString& Error);
    // Publishes Entity's owner view again (a mode opened or closed its actions, ALDGameMode::ModeActionsOpen).
    void RefreshOwnerView(const FGuid& Entity) { MarkViewChanged(Entity); }
    // ---- #198 rest isolation (Combat/LDCombatRest.cpp) ----
    // Whether SourceEntity and Target are in different isolation groups (or either is suspended); vision uses this,
    // IsIsolated adds the rule that rest lives never affect one another.
    bool IsOutOfGroup(const FGuid& SourceEntity, const FLDBodyCombatState& Target) const;
    // The isolation group Entity acts in (its body's, or for a contender between lives the space it is in); false when it
    // is a suspended world body. Vision gives skill effects the permissions of their source's group (#198 R15).
    bool ActingGroup(const FGuid& Entity, FGuid& OutGroup) const;
    // Environmental damage (the final showdown's street closure, Combat/LDCombatEnvironment.cpp): straight
    // to HP, no resistance, shield, reduction, delay, reflection, trigger or reward; a lethal amount locks a normal
    // unowned death. Effects permit.
    bool ApplyEnvironmentDamage(const FLDCombatBodyRef& Body, int64 AmountP2, const FLDGameplayWritePermit& Permit, FString& Error);
    // ---- P4-D street props (Combat/LDCombatEnvironment.cpp), Effects: every ALDBreakableProp break is settled here with standard
    // elements and ground states only, ownerless (no credit, reward or momentum), never a hard control (a prop's water skips a
    // body it would freeze) and never a stun: a tactical hydrant wets every body within PROP.HydrantWetRadiusCm and lays a
    // standard water ground; a tactical vehicle or power box bursts shock and fire over PROP.OverloadRadiusCm (an overload's
    // breach) PROP.OverloadFuseMs after a stray break, at once after a forced one (a push through it, demolition); a tactical
    // soda cooler lays standard ice and pops one PROP.CoolerOrbMomentum momentum orb for the nearest field contender within the
    // recovery orb's pickup radius. A prop inside the clearance gate (ALDBreakableProp::IsTacticalHere) is pure debris.
    bool AdvanceProps(int64 NowMs, FString& Error);
    int64 NextPropDueMs(int64 NowMs) const;
    // P4-D push into a prop (the knockback watch's first real block, LDCombatCards.cpp): a fragile prop (HitsToBreak 1) shatters
    // and the body flies on PROP.PushThroughKeep of the push's remaining distance (bOutThrough: the block is no wall); a sturdy
    // one loses a hit (a forced break when it was its last) and the block stays a wall (pin, rebound, impact).
    bool PushIntoProp(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact, AActor* Blocker,
        const FVector& Direction, double RemainingCm, int64 NowMs, bool& bOutThrough, FString& Error);
    // ---- P6 (Combat/LDCombatPacing.cpp) ----
    // Whether the body took a hit after SinceMs (a locker channel breaks on damage).
    bool TookDamageSince(const FLDCombatBodyRef& Body, int64 SinceMs) const;
    // Spec §11.2 layoff affix: the one life-long attack bonus of the body's LayoffStacks (none at zero).
    void ApplyLayoffBonus(FLDBodyCombatState& Body) const;
    // Spec §11.2 fridge affix: keeps one ice of the member's own under its feet (Actions).
    bool EnsureAffixIce(const FLDCombatBodyRef& Member, int64 NowMs, FString& Error);
    // Spec §11.1 typhoon: every field contender is pushed PushCm along Direction (walls stop it) and every ground state
    // drifts as far. RespawnsAndWorld permit.
    // Every projectile in flight also turns TurnBp of the way toward the wind from where it is now (its remaining reach kept).
    bool ApplyTyphoon(const FVector2D& Direction, double PushCm, int64 TurnBp, const FLDGameplayWritePermit& Permit, FString& Error);
    // 串台: Pairs holds contender ids two by two; each pair whose both contenders have a living, unsuspended field body
    // outside the rest space trades places (the swap card's teleport, no damage or credit); broken pairs are skipped.
    // RespawnsAndWorld permit.
    bool ApplyDailySwap(TConstArrayView<FGuid> Pairs, const FLDGameplayWritePermit& Permit, FString& Error);
    // 连体婴: any two field contenders (living, unsuspended, out of spawn protection and the rest space, neither already tied)
    // whose feet stand within ReachCm are tied for DurationMs at LengthCm, closest pair first, one partner each; a pair that
    // let go less than RetieMs ago is skipped. No damage, credit or control. RespawnsAndWorld permit.
    bool FormDailyTethers(double ReachCm, double LengthCm, int64 DurationMs, int64 RetieMs, const FLDGameplayWritePermit& Permit, FString& Error);
    // The hotspot's end (its segment closed or another hotspot runs): every daily tie lets go and the re-tie waits are forgotten.
    void EndDailyTethers();
    // Every daily tie holding now, in a stable order.
    void ReadDailyTethers(TArray<FLDDailyTetherView>& Out) const;
    // 烫手山芋: the bomb on Contender goes off at this boundary's Effects: RatioBp of its max health, raw (it can kill,
    // nobody is credited).
    void QueueDailyBlast(const FGuid& Contender, int64 RatioBp) { PendingDailyBlasts.Add({Contender, RatioBp}); }
    // 弹球机: Push carries at least the hotspot's wall rebound (ReboundBp, Rebounds) and push transfer (TransferBp); a card's
    // stronger term of the same kind stays. Marks the push so its later legs never take the hotspot again.
    static void MergePinball(FLDCombatHit& Push, int64 ReboundBp, int32 Rebounds, int64 TransferBp);
    // Current and maximum HP of a living body; false when Combat does not hold it.
    bool ReadBodyHealth(const FLDCombatBodyRef& Body, int64& OutHpP2, int64& OutMaxHpP2) const;
    // Auto-empower: the empowerments a contender's current body paid and the momentum they cost (false without a body).
    bool ReadEmpowerLedger(const FGuid& ContenderId, int32& OutEmpowerments, int64& OutSpentP2) const;

private:
    friend class ALDGameMode;
    friend class FLDRestPhaseTest;
    friend class FLDRestCampTrainingTest;
    friend class FLDDevSceneToolsTest;
    friend class FLDGroundBossBodyTest;
    friend class FLDDemoCoreTest;
    friend class FLDReconnectProtectionTest;
    friend class FLDPartyParkTest;
    friend class FLDControlFeelElevationAimAndClipTest;
    friend bool LDTestRunDashOrderRetention(class FAutomationTestBase&);
    friend class FLDCaptureCombatInterruptTest;
    friend class FLDPlaytestLogHitVampTest;
    friend class FLDRewardSettlementTest;
    friend class FLDCombatOrderRulesTest;
    friend class FLDCombatRecoveryTest;
    friend class FLDDemoDevTestCommandsTest;
    friend class FLDDemoAssistSettlementTest;
    friend class FLDDemoGrowthBuildCommandsTest;
    friend struct FLDBuildPrimitivesAccess;
#if WITH_DEV_AUTOMATION_TESTS
    friend class FLDCombatCancelledRecoveryCueTest;
    friend struct FLDDemoVisionReactionAccess;
    friend struct FLDDemoVisionIceAccess;
#endif

    // ---- Body lifecycle (core-called, RespawnsAndWorld permit).
    bool PrepareContenderBody(ALDCharacter& Body,const FLDVictimKey& Victim,
        const FLDGameplayWritePermit& Permit,FLDBodyCombatState& Out,FString& Error) const;
    // #97: CampStage scales the monster's base values for this whole life (Development/LDCampGrowth.h); 0 = base. Cards are
    // the camp cards it carries, installed on its body at the stage's card level.
    bool PrepareCampMemberBody(ALDCharacter& Body,const FLDVictimKey& Victim,FName MonsterId,uint8 CampStage,ELDCampAffix Affix,bool bPeddler,
        const TArray<FLDCampCard>& Cards,const FLDGameplayWritePermit& Permit,FLDBodyCombatState& Out,FString& Error) const;
    bool InstallCombatBody(ALDCharacter& Body,FLDBodyCombatState&& Prepared,
        const FLDGameplayWritePermit& Permit,FLDCombatBodyRef& Out,FString& Error);
    void ReserveInitialBodyBatch(int32 Count) { Bodies.Reserve(Bodies.Num()+Count); }
    void RemoveRegisteredBody(const FLDCombatBodyRef& Ref);
    // Leave: cancel every unsettled effect owned by the entity; committed facts stay.
    void CancelEntityEffects(const FGuid& Entity);
    // Tapes and link lines forget the entity's last foot (a teleport or a departure is no crossing).
    void ForgetCrossingFoot(const FGuid& Entity);
    // #198: ends every control, mark, burn, breach, shield, taunt, empower, temporary term and the DR chain of one body.
    bool ClearBodyForPhase(FLDBodyCombatState& Body, ALDCharacter* Actor, int64 NowMs, FString& Error);

    // ---- Driver phases (LDCombatDriver.cpp).
    ALDGameMode* Core() const;
    // The same owner seen through its life slice (Framework/LDLifeAuthority.h), for files that need no other GameMode state.
    ILDLifeAuthority* Authority() const;
    const FLDDemoContentSnapshot* Catalog() const;
    // 淫人王 step 2: the catalog's combat switches (FLDBrawlCombat; all off outside a brawl).
    const FLDBrawlCombat& DuelRules() const;
    int64 NextDueMs(int64 NowMs) const;
    bool RunActions(const FLDGameplayWritePermit& Permit, FString& Error);
    bool RunEffects(const FLDGameplayWritePermit& Permit, FString& Error);
    bool RunDeaths(const FLDGameplayWritePermit& Permit, FString& Error);
    // The single second attempt of every reward refused as retryable at the previous boundary.
    bool RunRewardRetries(const FLDGameplayWritePermit& Permit, FString& Error);
    // Same-instant boundary of a capture completion that still owed a reward: retries, then Close.
    bool RunSettlementStep(const FLDMatchContext& Match, FString& Error);
    // One growth reward per locked death; a retryable refusal gets exactly one more attempt next boundary.
    bool CommitReward(const FLDCommittedDeath& Fact, bool bRetry, const FLDGameplayWritePermit& Permit, FString& Error);
    bool PublishOwnerViews(FString& Error);
    // How often an owner view whose revision and life are unchanged is rebuilt to catch its time-driven terms (the
    // observation publish period).
    static constexpr int64 OwnerViewPollMs=50;

    // ---- Actions (LDCombatActions.cpp).
    FLDCombatEntityRecord* FindRecord(const FGuid& Entity);
    const FLDCombatEntityRecord* FindRecord(const FGuid& Entity) const;
    FLDBodyCombatState* FindBody(const FLDCombatBodyRef& Ref, ALDCharacter** OutActor=nullptr);
    const FLDBodyCombatState* FindBody(const FLDCombatBodyRef& Ref, ALDCharacter** OutActor=nullptr) const;
    FLDBodyCombatState* FindEntityBody(const FGuid& Entity, ALDCharacter** OutActor=nullptr);
    const FLDBodyCombatState* FindEntityBody(const FGuid& Entity, ALDCharacter** OutActor=nullptr) const;
    bool ProcessDirect(FLDCombatEntityRecord& Record, const FLDCombatActionRequest& Request,
        const FLDGameplayWritePermit& Permit, FLDCombatActionReceipt& Receipt, FString& Error);
    // D 冲刺取消 (LDCombatPreInput::DashCancelsWindup): Entry is the innate D pressed while this contender's own Q/W/E windup
    // has not released yet.
    bool DashCancelsOwnWindup(const FLDBodyCombatState& Body, ELDCombatEntry Entry, int64 NowMs) const;
    // Ends that windup for the D now: unreleased, it pays no momentum; its skill waits COMBAT.DashCancelRecastSec instead of
    // its cooldown (a cooldown already running past that stays). A basic windup is just interrupted.
    void CancelWindupForDash(FLDCombatEntityRecord& Record, FLDBodyCombatState& Body, int64 NowMs);
    bool ReleaseDue(const FLDGameplayWritePermit& Permit, FString& Error);
    bool ReleaseBasic(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
        ELDCombatReject& Outcome, FString& Error);
    // The landing half of ReleaseBasic, once BasicReleaseGate passed: builds and queues the swing's hits on its committed
    // target and finishes the action.
    bool ReleaseMonsterSkill(ALDCharacter& Actor,FLDBodyCombatState& Body,const FLDCombatAction& Action,ELDCombatReject& Reject,FString& Error);
    bool AdvanceMonsterStrikes(int64 NowMs,FString& Error);
    bool LandBasic(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action, FString& Error);
    bool ReleaseAbility(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatAction& Action,
        ELDCombatReject& Reject, FString& Error, int64* OutLockMissCooldownMs=nullptr);
    // The one hit payload a hostile release snapshots for every target of it (damage terms, source AD/AP, controls,
    // keyword and element payload, amplification and the mods' package multiplier), before its delivery.
    bool BuildReleasePayload(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
        const FVector& ReleaseFoot, const FGuid& EffectId, uint64 Token,
        const TSharedPtr<FLDCombatCastLedger>& CastLedger, FLDCombatHit& Out, FString& Error) const;
    // The standard deliveries of a released payload that StartSkillDelivery did not take: a projectile, a unit hit (with
    // M01's cone and S10's chain), an S09 line or every body of the self area named at release.
    bool DeliverReleasePayload(const ALDCharacter& Actor, const FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms,
        const FLDCombatAction& Action, const FLDCombatHit& Template, const FLDCombatBodyRef& UnitTarget, const FVector& TargetFoot,
        const FVector& ReleaseFoot, const TArray<FLDCombatBodyRef>& AreaTargets, int64 NowMs, FString& Error);
    // Terminal Finished/Rejected receipt of a released Direct request (abilities and camp basics).
    void FinishDirectReceipt(const FGuid& Entity, const FLDCombatAction& Action, ELDCombatReject Reject,
        int64 MissCooldownMs=INDEX_NONE);
    bool ResolveUnitTarget(const FLDCombatEntityRecord& Record, const ALDCharacter& Actor, const FLDCombatTarget& Target,
        FLDCombatBodyRef& OutBody, FVector& OutFoot, ELDCombatReject& Reject) const;
    void StoreReceipt(FLDCombatEntityRecord& Record, const FLDCombatActionRequest& Request, FLDCombatActionReceipt Receipt);
    void SendReceipt(const FLDCombatEntityRecord& Record, const FLDCombatActionReceipt& Receipt) const;
    void FinishAction(FLDBodyCombatState& Body, ELDCombatReject Reason, bool bReleased);
    // An accepted action that ends without release (death, cancel, interruption, camp reset):
    // a Direct request also gets its terminal Rejected receipt; nothing is paid or refunded.
    void AbandonAction(FLDBodyCombatState& Body, ELDCombatReject Reason);
    void ClosePending(ELDCombatReject Reason);
    void ClosePending(FLDCombatEntityRecord& Record, ELDCombatReject Reason);
    // Close: queued intents and unreleased actions end with MatchClosed receipts; nothing is paid.
    void EndMatchActions();

    // ---- Effects (LDCombatEffects.cpp).
    bool ApplyHit(const FLDCombatHit& Hit, FString& Error);
    // Every queued hit of this Effects boundary in order (and what those queue), then the C01 windows that closed by NowMs:
    // a window settles only after every fact up to its boundary was committed (spec §13.3).
    bool ApplyPendingHits(int64 NowMs, FString& Error);
    bool AdvanceProjectiles(FString& Error);
    // A reflector (its stance or its bag) turns Flight at At: the flight becomes Reflector's (kills, assists and recap), keeps
    // ReflectKeepBp of its payload, can strike its first caster, pays its new owner no momentum and leaves no creation.
    // False when the flight was already reflected MaxFlightReflections times.
    // A board (Mirror: its face normal) turns it about its face instead of straight back. Its owner's own board turns its
    // owner's flight too, which stays the owner's whole (payload, credit, riders, landing, the bodies it already struck) and
    // still never strikes its owner; a stance (no Mirror) turns only another body's flight.
    bool ReflectFlight(FLDCombatProjectile& Flight, const FLDBodyCombatState& Reflector, const FVector& At, int64 NowMs,
        const FVector& Mirror=FVector::ZeroVector);
    // The share of another body's forced displacement Body keeps now: 0 inside its 扎马步 window (displace_resist, the only
    // whole immunity), else 1 / (1 + its passive resistance, PassivePushResistBp), never below COMBAT.PassivePushKeepFloor.
    int64 DisplacementKeepBp(const FLDBodyCombatState& Body, int64 NowMs) const;
    // Whether Foot stands in one of Body's own live creations: a zone, a trap's ring or a bag's blast (a board is none).
    bool StandsInOwnCreation(const FLDBodyCombatState& Body, const FVector& Foot, int64 NowMs) const;
    // The r2 card library (LDCombatLibraryDirector.cpp): tapes, tethers, leaps, sliding and escort bags, following zones and
    // fans every step; the release's ice and tape; flop; a stopped push's crash, transfer and rebound.
    bool AdvanceLibrary(int64 NowMs, FString& Error);
    bool ReleaseLibrary(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
        const FVector& OriginFoot, const FVector& TargetPoint, const FVector& Direction, const FGuid& EffectId, int64 NowMs,
        FString& Error, const FVector& LineAlong=FVector::ZeroVector);
    bool TryFlop(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error);
    // WallBag: the bag whose blocker stopped the push (a wall); a bouncy one turns it back off its face. RemainingCm: what the
    // push had still to go where it was stopped (the movement's block, the same distance a wall pin reads).
    bool AnswerPushBlock(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact, bool bBody,
        const ALDCharacter* Blocker, int64 NowMs, FString& Error, const FLDCombatBag* WallBag, double RemainingCm);
    bool StartTether(const FLDCombatHit& Hit, int64 NowMs);
    // D12: a board or a reflect stance turned a knocked body (StartDemoDash ended its watch): the push's pending answers watch
    // the turned leg (Out, Cm over Seconds from NowMs), so a wall or body it runs into next still settles them.
    void RewatchTurnedPush(FLDBodyCombatState& Body, class ULDCharacterMovementComponent& Move, const FVector& Out, double Cm,
        double Seconds, int64 NowMs);
    // 连体婴's rope: moves Actor Cm along Way at once (no push, control or cue), no further than legal push ground and the
    // arena fence allow, and continues its motion stream from there.
    bool ReelTether(ALDCharacter& Actor, const FLDCombatBodyRef& Ref, const FVector& Way, double Cm, int64 NowMs, FString& Error);
    bool StartLeap(FLDBodyCombatState& Body, ALDCharacter& Actor, const FVector& To, int64 DurationMs, int64 NowMs, FString& Error,
        int64 ReturnMs=0, const FLDCombatSourceRef& Source=FLDCombatSourceRef(), const FGuid& EffectId=FGuid(),
        const FLDCombatShoveTerms& Shove=FLDCombatShoveTerms());
    // Mechanics phase 2: the board stands where it was set, offset in front of its caster along Aim, its face along LineAlong
    // (a drag) or square to Aim; it no longer follows its owner.
    bool PlaceEscortBag(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoEffectDefinition& Escort,
        const FGuid& EffectId, int64 NowMs, FString& Error, const FVector& Aim=FVector::ZeroVector,
        const FVector& LineAlong=FVector::ZeroVector);
    // link_line: the release leaves its stake at Centre (one per skill; the newest replaces it).
    bool PlaceStake(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoEffectDefinition& Line,
        const FVector& Centre, const FGuid& EffectId, const TSharedPtr<FLDCombatCastLedger>& CastLedger, int64 NowMs, FString& Error);
    // projectile_return on a knocked body: it flies back to the caster's foot at the release (once).
    bool ReturnPush(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatHit& Push, double FlownCm, int64 NowMs, FString& Error);
    // projectile_flight_amp of Source's skill for a flight of FlownCm (0 without the card); OutKey names the card.
    bool FlightAmpBp(const FLDBodyCombatState& Holder, const FLDCombatSourceRef& Source, const FLDReleaseCardSnapshot* ReleaseCards,
        double FlownCm, int64& OutBp, FName& OutKey, FString& Error) const;
    // projectile_flight_amp on a knocked body its skill's flight stopped: it takes the amp's share of that skill's damage
    // package for the distance it flew (the impact damage itself is amplified through FLDCombatHit::FlightDistanceCm).
    bool QueueFlightCrash(const FLDCombatKnockbackImpact& Impact, const FLDCombatBodyRef& Target, double FlownCm, FString& Error);
    // ---- Source inheritance (LDCombatRouteDirector.cpp; docs/systems/COMBAT_AND_GROWTH.md#改道与派生结算).
    // A derived settle of Ledger's release payload on Target (from a carrier the release left): once per release, Kind and
    // body; at ScaleBp of its damage; pushes leave from FromCm. False when nothing was queued.
    bool QueueDerived(const TSharedPtr<FLDCombatCastLedger>& Ledger, ELDDemoEffectOp Kind, const FLDCombatBodyRef& Target,
        int64 ScaleBp, const FVector& FromCm);
    // A forced push that moves its victim without a control (a tether's drag, a slingshot's fling): flop, the
    // victim's displacement keep (unless bKept) and ice apply, and Push's riders (slide_on, crash, transfer, rebound, impact
    // damage, wall stun) answer its block.
    bool ForcedPush(ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Push, const FVector& Way, bool bKept,
        int64 NowMs, FString& Error);
    // The release's deferred self yields, ShareBp of each, to its caster (return/share_yield).
    bool GrantYieldShare(const TSharedPtr<FLDCombatCastLedger>& Ledger, int64 ShareBp, int64 NowMs, FString& Error);
    // A push of a carrier the release left, with the release's push riders (RoutePush leaves the distance to the caller).
    FLDCombatHit RoutePush(const FLDCombatCastLedger* Ledger, const FGuid& EffectId, const FLDCombatBodyRef& Target,
        const FLDCombatBodyRef& From, const FGuid& Credit, const FLDCombatSourceRef& Source, double PushCm, int64 PushMs) const;
    // shield_store: LayerId (AmountP2) holds a copy of Ledger's payload until break or expiry (BurstStoredShield).
    void StoreInShield(FLDBodyCombatState& Body, const FGuid& LayerId, const TSharedPtr<FLDCombatCastLedger>& Ledger);
    bool BurstStoredShield(FLDBodyCombatState& Body, const TSharedPtr<FLDCombatCastLedger>& Ledger, int64 StoredP2, bool bBroken,
        const FLDCombatSourceRef& Exit, FString& Error);
    // creation_burst: a bag or trap carrying Payload ended at Centre.
    bool CreationEnded(const FLDCombatHit& Payload, const FVector& Centre, FString& Error);
    // The routes of one hit (tab withholding before it resolves; share/return yields and zone_attach after it commits).
    void WithholdTab(FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 NowMs, int64 DamageP2);
    void SettleTabs(const FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 NowMs);
    bool OnRouteHit(const FLDCombatHit& Hit, FLDBodyCombatState& Target, bool bNativeDirect, int64 NowMs, FString& Error);
    // zone_attach every step; link_line crossings.
    bool AdvanceRoutes(int64 NowMs, FString& Error);
    // blink_back: Body's press of Source while it cools down; bBlinked when a window of it was open with a creation to reach.
    bool TryBlinkBack(FLDBodyCombatState& Body, ALDCharacter& Actor, const FLDCombatSourceRef& Source, int64 NowMs, bool& bBlinked,
        FString& Error);
    bool HasBlinkBack(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs) const;
    // blink_back: the window's end while the release still left a bag, trap or zone to return to; 0 otherwise.
    int64 BlinkUntilMs(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs) const;
    bool BlinkSpot(const FLDBodyCombatState& Body, const FGuid& EffectId, const FVector& Foot, FVector& OutSpot, double& OutStandOff) const;
    // blink_back: the release EffectId of SourceEntity left its anchor at AtMs (a bag, trap or zone landing, or a push on the live
    // Knocked body); the window reopens for its full length from then, and a knocked body stays an anchor while it lives.
    void NoteBlinkAnchor(const FGuid& SourceEntity, const FGuid& EffectId, int64 AtMs, const FLDBodyCombatState* Knocked=nullptr);
    // zone_attach: moves every attached zone under its rider before the zones settle this step.
    bool FollowAttachedCreations(int64 NowMs, FString& Error);
    void LinkSegments(TArray<FLDCombatLinkSegment>& Out) const;
    void DemolishInCircle(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs,
        int32* InOutUnvisitedGroundCount, const FVector& HalfLine=FVector::ZeroVector);
    // A crafted flight stopped at Flight.LandingCm: its zone, bag and trap are placed there for their owner.
    bool LandProjectile(const FLDCombatProjectile& Flight, int64 NowMs, FString& Error);
    // True while LandProjectile places a flight's creations (StartSkillDelivery and ReleaseMechanics place them at the
    // landing instead of deferring them).
    bool bLandingDelivery=false;
    // The root and slow cleanses of one released value set on its caster; true when slows (a temporary term) ended.
    bool ApplyCleanses(FLDBodyCombatState& Body, const FLDDemoAbilityValues& Values, int64 NowMs);
    void ExpireStatuses(int64 NowMs);
    // Ends taunts whose taunter died, left or is no longer observed by the victim (Actions, before any intent).
    bool RefreshTaunts(FString& Error);
    // Spray interruption (APP_SPEC 2.2): called once for every root, stun, taunt or knockback committed on a body,
    // inside the current Actions/Effects permit. A contender body's spray progress clears through the capture domain;
    // camp bodies and a world without an active spray reducer are untouched. Disarm, slow and damage never call it.
    bool InterruptSpray(const FLDBodyCombatState& Target, ELDControlKind Kind, FString& Error);
    // Effective speed of one body: its projection with the current temporary terms.
    bool EffectiveMoveSpeed(const FLDBodyCombatState& Body, double& OutCmPerSec) const;
    bool Regenerate(int64 NowMs, FString& Error);
    // Settles every living body through NowMs; out-of-combat recovery applies only to contenders.
    // Momentum (contenders) settles with the same interval when Momentum is given (the match's MOMENTUM.* terms).
    bool RegenerateBodies(const LDTactical::FOutOfCombatRecovery& Recovery, int64 NowMs, FString& Error,
        const FLDDemoMomentumParameters* Momentum = nullptr);

    bool LockDeath(ALDCharacter& Actor, FLDBodyCombatState& Body, const FLDCombatHit& Hit, FString& Error);
    // Every live body other than the source within RadiusCm (planar foot distance) of Anchor with clear sight from it,
    // excluding protected contenders and Excluded; sorted by entity. Shared by every area delivery. HalfLine (a wall's blast):
    // the anchor is the line Anchor +- HalfLine, each body measured from and seen from its nearest point on it.
    bool CollectAreaTargets(const FVector& Anchor, double RadiusCm, const FLDBodyCombatState* Excluded,
        const FGuid& SourceEntity, TArray<FLDCombatBodyRef>& Out, FString& Error, const FVector& HalfLine=FVector::ZeroVector) const;
    // The point of the line Anchor +- HalfLine (planar, at the anchor's height) nearest Point.
    static FVector NearestOnLine(const FVector& Anchor, const FVector& HalfLine, const FVector& Point);
    // The same point kept inside the sight bounds: the part of a wall's line past the world's edge reaches nothing, so an
    // area anchored on it reaches from the last point of the line still inside (the anchor's side).
    FVector ReachableOnLine(const FVector& Anchor, const FVector& HalfLine, const FVector& Point) const;
    // The single assist contribution entry (LDAssist): CreditOwner, another contender, just hurt this contender life with
    // positive damage (shield-absorbed part included) or applied any control or debuff to it. Every damage, control and
    // debuff path calls it once per committed contact; camp bodies and unowned or self contacts are ignored.
    // Returns whether a contribution was recorded or refreshed.
    bool RecordAssistContribution(FLDBodyCombatState& Victim, const FGuid& CreditOwner, int64 NowMs);
    // The lone resolver of the card effects a body holds: every installed card copy's effects of Op
    // (FLDAttributeProjection::InstalledCards by serial, catalog order of each card's effects), fixed amounts grown for the
    // holder's level (LDSkillGrowth::GrowEffect). False with Error when a listed card or its growth is missing.
    // The charges a learned skill of this body holds (LDCombatSourceRules::SkillCharges with its Y12 copies).
    // A crafted skill always holds one charge: its build cards (a bag's count) and passives never add charges, so an install
    // during the cooldown cannot open an extra release.
    bool SkillChargesOf(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoAbilityValues& Values, int32& Out,
        FString& Error) const;
    // The charges of Source's track as Terms compiled it: a Q/W/E's SkillChargesOf (the innate D's one) plus D05's dash charges.
    bool ActiveChargesOf(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms, int32& Out,
        FString& Error) const;
    bool CollectPassiveEffects(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, TArray<FLDPassiveEffectRef>& Out,
        FString& Error) const;
    // Momentum change of a contender body (a gain, a spend or a steal), clamped to the bar and booked under Kind; marks
    // the owner view. Camp members hold no momentum (CampMomentumPolicy) and ignore it. Returns the applied change.
    int64 GrantMomentum(FLDBodyCombatState& Body, int64 AmountP2, ELDMomentumBook Kind=ELDMomentumBook::Other);
    // A card's or a payload's momentum grant caused by one release (Ledger; null outside a release grants in full): it
    // takes only what is left of the release's refund cap and books what the bar took against it.
    int64 GrantCastRefund(FLDBodyCombatState& Body, FLDCombatCastLedger* Ledger, int64 AmountP2, ELDMomentumBook Kind);
    // The bar over [FromMs, NowMs) of a contender body (LDMomentum::Settle with its brains rate), booked as combat/idle.
    bool SettleMomentum(FLDBodyCombatState& Body, const FLDDemoMomentumParameters& Momentum, int64 FromMs, int64 NowMs,
        int64& InOutP2, FString& Error);
    // Momentum income of one committed hostile hit of Source: a primary basic by its interval, a release's first native
    // direct hit on each body MOMENTUM.SkillHit.
    bool OnMomentumHit(FLDBodyCombatState& Source, const FLDCombatHit& Hit, const FLDBodyCombatState& Victim,
        bool bNativeDirect, FString& Error);
    // One LD_MOMENTUM line of a contender life's momentum books (at the end of the life; a rest starts a new life).
    void LogMomentumLedger(const FLDBodyCombatState& Body) const;
    // ---- Auto-empower (LDCombatEmpowerDirector.cpp, docs/systems/COMBAT_AND_GROWTH.md "自动强化实验").
    // The host Record's next empowered action takes: its choice, else -LDEmpowerHost, else the basic for a human and the
    // best-invested entry for an AI contender (LDAutoEmpower::AutoHost).
    ELDCombatEntry EmpowerHostOf(const FLDCombatEntityRecord& Record) const;
    // An AI contender's automatic host for Record's build (LDAutoEmpower::HostScore over its entries).
    ELDCombatEntry AutoHostOf(const FLDCombatEntityRecord& Record) const;
    // The processor of Entry on Record now (its learned active's release terms for Q/W/E).
    ELDEmpowerProcessor EmpowerProcessorOf(const FLDCombatEntityRecord& Record, ELDCombatEntry Entry) const;
    // Admission: whether an own action of Entry starting now is empowered: the host's, on a bar holding the threshold, and
    // for a basic or D aimed at a contender (a basic's Target; D any enemy contender within sight radius), or at a camp
    // member while no enemy contender is within sight radius. Returns the processor, None when it is not.
    ELDEmpowerProcessor AdmitEmpower(const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record, ELDCombatEntry Entry,
        const FLDCombatBodyRef* Target, int64 NowMs) const;
    // Whether an enemy contender (or, bCamp, a camp member) stands within sight radius of Body.
    bool EmpowerFoeNear(const FLDBodyCombatState& Body, bool bCamp) const;
    // The processor's changes to an empowered release's terms (strike and ward shapes, guard windows, fist-skill charges and
    // the element layer).
    bool ApplyEmpowerTerms(const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record, const FLDDemoAbilityDefinition* Ability,
        ELDEmpowerProcessor Processor, FLDCombatActiveTerms& Terms, FString& Error) const;
    // The release of an empowered action: bApplied pays EMPOWER.Cost (unless prepaid) and counts it; otherwise the bar fell
    // below the cost since the admission and the action released normally (outcome short). Logs LD_EMPOWER; returns the serial
    // of an applied one (0 otherwise).
    int32 PayEmpower(FLDBodyCombatState& Body, const FLDCombatAction& Action, bool bApplied, int64 NowMs);
    // Marks the current chain as an empowered action's (rule E1).
    void MarkEmpoweredChain();
    // A guard shield's burst over its radius from Body (its break or its natural end), part of empowered action Serial.
    bool EmpowerShieldBurst(FLDBodyCombatState& Body, const FLDDemoEffectDefinition& Burst, const FLDCombatSourceRef& Exit,
        int32 Serial, FString& Error);
    // The empowered action serial of Body's standing shield (0 = an ordinary shield).
    static int32 EmpowerSerialOfShield(const FLDBodyCombatState& Body);
    // After an empowered ability's effects: a guard shield's burst, a move's quake, a single-package fist skill's punch.
    bool EmpowerAfterRelease(FLDBodyCombatState& Body, ELDEmpowerProcessor Processor, const FLDCombatSourceRef& Exit,
        const FGuid& EffectId, const TSharedPtr<FLDCombatCastLedger>& Ledger, int64 NowMs, FString& Error);
    // The ground state an empowered strike leaves (FLDEmpowerShape): under the caster or where its line ends, owned by the
    // caster at the release snapshot.
    bool EmpowerGround(const FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms, const FLDCombatHit& Template,
        const FVector& ReleaseFoot, const FVector& Direction, int64 NowMs, FString& Error);
    // The empowered punch: a third step that pushes its target and strikes the cone ahead (OutCone); a flying punch (A05)
    // strikes no cone, its flight pierces instead.
    bool EmpowerPunch(const ALDCharacter& Actor, FLDBodyCombatState& Body, FLDCombatHit& Primary, TArray<FLDCombatHit>& OutCone,
        bool bFlying, FString& Error);
    // Books the time Body's bar holds the threshold up to NowMs.
    void TrackEmpowerArmed(FLDBodyCombatState& Body, int64 NowMs) const;
    // The public ready mark (FLDObservedUnitView::EmpowerReady): the host's processor while the bar holds the threshold and the
    // host can act now; None otherwise.
    ELDEmpowerProcessor EmpowerReadyOf(const FLDBodyCombatState& Body, int64 NowMs) const;
    static bool IsEmpoweredHit(const FLDCombatHit& Hit);
    // While a hit of an empowered action resolves: its caster (GrantMomentum gives it nothing).
    FGuid EmpowerHitCaster;
    // While a hit a player's own action dealt resolves (not a tick, pulse, settle or ground state): a reaction it sets off
    // keeps MOMENTUM.Reaction under the experiment.
    bool bOwnHitScope=false;
    // Cast range of an active for this body now: the authored range and its share of the extra basic-attack range.
    bool CastRangeCm(const FLDBodyCombatState& Body, const FLDDemoTargetDefinition& Target, double& OutCm, FString& Error) const;
    // Hooks of one landing primary basic before it is queued (LDCombatCards.cpp): A04's push on the third step, A06's double
    // and A09's extra strikes, A11's rider, A12's focus and the factors it takes.
    bool OnBasicLanded(FLDBodyCombatState& Body, FLDCombatHit& Primary, TArray<FLDCombatHit>& OutExtra, FString& Error);
    // One card's element on Hit (A16-A19, K19-K24, D12). Fire adds burn layers credited to Card; the others name Card in the
    // hit's CardElements for ApplyElements.
    bool ApplyCardElement(FLDCombatHit& Hit, ELDDemoElement Element, int32 FireStacks, const FLDCombatSourceRef& Card, FString& Error) const;
    // Voluntary dashes that ended by NowMs; one that completed with a real displacement arms every held DashComplete
    // empower_basic (D03, values snapshotted now).
    bool ResolveDashCompletions(int64 NowMs, FString& Error);
    // A pending empowered-basic package of Effect from Body now (base + AD/AP shares).
    bool MakeEmpower(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDDemoEffectDefinition& Effect,
        const FGuid& EffectId, int64 NowMs, FLDCombatEmpower& Out, FString& Error) const;
    // Recomputes the effective projection from BuildProjection when the active temporary terms changed.
    bool RefreshTemporary(FLDBodyCombatState& Body, ALDCharacter* Actor, int64 NowMs, FString& Error);
    // Ends lapsed slows and timed bonuses of every body and refreshes their effective projections.
    bool RefreshAllTemporary(int64 NowMs, FString& Error);
    // Installs a new build/monster projection on a body and reapplies its temporary terms.
    bool InstallBodyProjection(FLDBodyCombatState& Body, ALDCharacter* Actor, const FLDAttributeProjection& Projection,
        int64 NowMs, FString& Error);

    // ---- #112 C2 mechanics (LDCombatMechanicsDirector.cpp).
    // A one-time heal of Body (lifesteal, K15, charms); regeneration never passes here. Live rot cuts it first; Y14
    // turns the overflow into a shield. True when HP changed; OutApplied (optional) is healed.
    bool HealBody(FLDBodyCombatState& Body, int64 AmountP2, const FLDCombatSourceRef& HealSource=FLDCombatSourceRef(),
        int64* OutApplied=nullptr, const FGuid& RootEffectId=FGuid(), FString* OutError=nullptr);
    // The single shield entry: live rot cuts the amount, then it applies StackToLatestExpiry; a granted shield
    // records the grant's amount (LastShieldGrantP2). TotalCapP2 caps the whole shield after the grant (存粮), applied after the rot
    // cut and a live received share.
    bool GrantShieldTo(FLDBodyCombatState& Body, int64 AmountP2, int64 DurationMs, const FGuid& EffectId,
        const FGuid& SourceEntity, int64 NowMs, FString& Error, const FLDCombatSourceRef& GrantSource=FLDCombatSourceRef(),
        int64 TotalCapP2=MAX_int64);
    // ---- Stat milestone rules on body records (LDCombatMilestoneDirector.cpp).
    static bool HasMilestone(const FLDBodyCombatState& Body, ELDMilestoneStat Stat, int32 Tier);
    // 存粮: the overflow of a heal tops up the holder's shield while it is under its share of max HP; the shield then lasts
    // until broken.
    bool StockpileOverflow(FLDBodyCombatState& Body, int64 OverflowP2, int64 NowMs, FString& Error);
    // 千层: a grant to a holder keeps the total under the cap and never expires; returns the amount allowed and sets
    // the duration that never lapses.
    int64 LayeredShieldGrant(const FLDBodyCombatState& Body, int64 AmountP2, int64 NowMs, int64& InOutDurationMs) const;
    // 挨揍来劲: a hostile hit that dealt damage grants the holder momentum, at most once per interval.
    void DamagedMomentum(FLDBodyCombatState& Body, int64 DamageP2, bool bHostile, int64 NowMs);
    // 回本: health a release paid becomes reclaimable for a while; damage the holder deals heals it back one to one.
    void NoteHealthPaid(FLDBodyCombatState& Body, int64 PaidP2, int64 NowMs);
    bool ReclaimOnDamage(FLDBodyCombatState& Source, int64 DealtP2, int64 NowMs, FString& Error);
    // 补刀: a holder's basic attack on a monster below its share of max HP always crits.
    bool FinisherCrit(const FLDBodyCombatState& Source, const FLDCombatBodyRef& Target) const;
    // 分期: a holder short of a skill's momentum pays what the bar holds; the shortfall is extra cooldown.
    bool InstallmentApplies(const FLDBodyCombatState& Body, bool bInnate, bool bOtherPayment, int64 CostP2) const;
    // 分期's extra cooldown for InstallmentMs of shortfall: hasted like the skill's own cooldown, cut by the free-skill day
    // (bFreeSkillDay) and by the rest like it.
    bool InstallmentCooldownMs(const FLDDemoContentSnapshot& Content, const FLDBodyCombatState& Body, int64 InstallmentMs,
        bool bFreeSkillDay, int64& Out, FString& Error) const;
    // 掏兜: a holder's third-step basic hit on an emblem carrier adds a stack; a full stack knocks the emblem down.
    void NotePickpocket(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 NowMs);
    // Reclaimable HP lapse, dash mileage and pickpocket windows (Effects, with the synergy states).
    bool AdvanceMilestones(int64 NowMs, FString& Error);
    // The milestone state of a life ends (phase boundaries) or of tiers it no longer holds (a build change).
    static void ClearMilestoneState(FLDBodyCombatState& Body);
    void DropLostMilestones(FLDBodyCombatState& Body, const FLDMilestoneTiers& Before, int64 NowMs);
    // The owner's milestone read (存粮's layer, 千层's cap, 盾在人在's need, 掏兜's live stacks) for its HUD.
    void ReadOwnerMilestones(const FLDBodyCombatState& Body, int64 NowMs, FLDCombatOwnerView& Out) const;
    // The forced displacement of one committed knockback (control kind Knockback): server root motion along the ground
    // that stops at the last legal position, every voluntary action blocked while it lasts, the unreleased action
    // abandoned and the current order dropped (KnockbackSerial).
    bool ApplyKnockback(ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bApplied,
        FString& Error);
    // Zones due at NowMs (Effects, before the hits).
    bool AdvanceMechanics(int64 NowMs, FString& Error);
    // S20 zone_haste: the zone owner and its current-match teammates (same isolation group) hold the zone's
    // move speed while their foot stands inside it; leaving, dying or the zone ending drops it.
    bool ExpireMechanics(FLDBodyCombatState& Body, int64 NowMs);
    int64 NextMechanicsDueMs(int64 NowMs) const;
    // Status cue of the #112 records: knockback, for every observer.
    void AppendMechanicsStatuses(const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out) const;
    // 连体婴: the daily rope Body holds now (and the contender at its other end), or null.
    const FLDCombatTether* DailyTetherOf(const FLDBodyCombatState& Body, FGuid* OutPartner=nullptr) const;
    // The first trigger effect Op the body holds (CollectPassiveEffects), unset when none; false with Error on a resolver
    // failure.
    bool FindTrigger(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, TOptional<FLDPassiveEffectRef>& Out,
        FString& Error) const;
    // The registered actor of one body state, or null.
    ALDCharacter* ActorOf(const FLDBodyCombatState& Body) const;
    // ---- #147 build v7 keywords (LDCombatKeywordsDirector.cpp).
    bool KeywordTerms(FLDKeywordTerms& Out, FString& Error) const;
    // The level a body's G(L) reads: a contender's build level; camp bodies use level 1.
    void ApplyArcaneRune(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
        int64 NowMs, FLDCombatActiveTerms& Terms) const;
    int32 GrowthLevelOf(const FLDBodyCombatState& Body) const;
    // Shared breach of one committed hit on Target: the hit's own stacks and its living source's held breach triggers
    // (basic_stacks on a primary basic, A14). Fire (hit layers, card layers) is an element (ApplyElements).
    bool ApplyKeywordStacks(FLDBodyCombatState& Target, const FLDCombatHit& Hit, FLDBodyCombatState* Source, int64 NowMs, FString& Error);
    // Burn ticks due by now: every layer on its own timer, one damage hit per applier, source and tick instant.
    bool AdvanceBurns(int64 NowMs, FString& Error);
    // The damage-triggered shield of Body after it took hostile positive damage (Y07: the rest starts only on a granted shield).
    bool OnDamaged(FLDBodyCombatState& Body, int64 NowMs, FString& Error);
    // Statuses of the keyword records (silence, breach x stacks, burn x stacks) for every observer.
    void AppendKeywordStatuses(const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out) const;
    // ---- #198 elements, reactions and the element actives (LDCombatElementsDirector.cpp).
    bool ElementTerms(FLDElementTerms& Out, FString& Error) const;
    bool GroundTerms(FLDGroundTerms& Out, FString& Error) const;
    // The applier snapshot of a hit's elements (fire damage, reaction damage, shock strikes, rot ticks): Source's level and AP.
    bool StampElementSnapshot(const FLDBodyCombatState& Source, FLDCombatHit& InOut, FString& Error) const;
    ELDCombatElement ElementOfBody(const FLDBodyCombatState& Body, int64 NowMs) const;
    // The element batch of one committed hit on a controllable Target: fire (the hit's layers and its living source's held
    // burn triggers), then water, shock, chill and rot, each applying, refreshing or reacting with the element held.
    // OutCard: which card element of the hit took effect (none when the hit carried none, or the reaction lock dropped it).
    struct FLDAppliedCardElement { bool bApplied=false; bool bFire=false; FLDCombatSourceRef Source; };
    bool ApplyElements(FLDBodyCombatState& Target, const FLDCombatHit& Hit, FLDBodyCombatState* Source, int64 NowMs, FString& Error,
        FLDAppliedCardElement* OutCard=nullptr);
    // Whether the last ApplyElement took effect (false when the target was dying or the reaction lock dropped it).
    bool bElementApplied=false;
    // One element on Target: installs or refreshes it, or reacts with a different one held (spec §8.2 table), and converts
    // the ground states under Target's foot (spec §8.3).
    bool ApplyElement(FLDBodyCombatState& Target, ELDCombatElement Kind, const FLDElementApplier& Applier, int32 FireStacks,
        const FGuid& HitId, int64 NowMs, FString& Error, const FLDElementExtras& Extras=FLDElementExtras());
    // Ends Body's mark now, with the slows it holds.
    void ClearMark(FLDBodyCombatState& Body);
    // A shocked Target took a direct hit: every COMBAT.ShockEveryNthHit-th (every hit while overcharged) strikes ShockRatio x R
    // on it and on its applier's other enemies within ShockSplashRadius (status damage, never counted again).
    bool CountShock(FLDBodyCombatState& Target, const FVector& TargetFoot, int64 NowMs, FString& Error);
    // One shock strike of Applier on Holder at Foot and on Applier's other enemies around it (status damage, never counted).
    bool StrikeShock(const FLDBodyCombatState& Holder, const FLDElementApplier& Applier, const FVector& Foot, int64 NowMs,
        FString& Error);
    // A build card's bounces after the first struck body.
    bool StartChain(const FLDCombatHit& Payload, const FLDCombatBodyRef& First, const FVector& FirstFoot,
        const FLDDemoEffectDefinition& Bounce, int64 NowMs, FString& Error);
    // Fog pulses, chain bounces, S16 ends, rot ticks and lapsed marks due by now.
    bool AdvanceElements(int64 NowMs, FString& Error);
    // ---- Spec §8.3 ground states (LDCombatGroundDirector.cpp).
    // A new ground state of Kind owned by Owner at Centre (circle; a band when HalfLengthCm > 0, a sector when AngleDegrees > 0):
    // the caps evict the oldest first, and one skill source keeps one live instance (Y12 copies add one each).
    bool SpawnGround(ELDGroundStateKind Kind, const FLDElementApplier& Owner, const FVector& Centre, int64 NowMs, FString& Error,
        double RadiusCm=0, int64 LifeMs=0, const FVector2D& Heading=FVector2D(1,0), double HalfLengthCm=0,
        double AngleDegrees=0, int64 VulnerableBp=0, int64 AttackSlowBp=0);
    // Incoming landed at Foot (an element hit's target foot or an element area's landing point): every ground state containing
    // it converts (spec §8.3 "再加元素"), credited to Applier.
    bool ConvertGroundAt(const FVector& Foot, ELDCombatElement Incoming, const FLDElementApplier& Applier, int64 NowMs,
        FString& Error);
    // Ground ticks due by now (standing effects on enemies inside), lapsed states, ice contact and Y23's standing growth.
    bool AdvanceGround(int64 NowMs, FString& Error);
    int64 NextGroundDueMs(int64 NowMs) const;
    // The end of a ground state life of LifeMs from NowMs; under 环卫罢工 none ends by its own life (MAX_int64: the rest
    // clears the field, and the caps still evict the oldest).
    bool GroundLifeEndMs(int64 NowMs, int64 LifeMs, int64& OutMs, FString& Error) const;
    // 人传人: each contender holding an element passes a copy to every other field contender within DAILY.ContagionRadius
    // that is ready to take one (DAILY.ContagionCooldown) and does not hold it already; it lands like that element's hit.
    bool AdvanceContagion(int64 NowMs, FString& Error);
    // The owner's ground-state factors on a hit of its own on Target (N1 A1's ice vulnerability, Y23's standing growth).
    void GroundFactors(const FLDBodyCombatState& Source, const FLDBodyCombatState& Target, TArray<FLDDamageFactor>& Out) const;
    // D11: Owner's newest live ground state, zone or trap not yet moved moves to Foot (once each).
    bool RelocateNewestGround(const FLDBodyCombatState& Owner, const FVector& Foot, int64 NowMs, FString& Error);

    // One fog pulse now: wet on every element-free enemy of its owner inside it.
    bool PulseFog(const FLDCombatFog& Fog, int64 NowMs, FString& Error);
    int64 NextElementsDueMs(int64 NowMs) const;
    // The single report of a completed reaction (AI spec §8); later connectors read ReactionFacts of this Effects step.
    void OnReactionCompleted(const FLDCombatReactionFact& Fact);
    // A committed reaction hit (positive damage or an applied control on its target) consumed an element its
    // ReactionAssistSetters had applied: each contender setter other than the trigger and the target is offered the assist
    // prompt once per reaction (ALDGameMode::SendReactionAssist gates it by the setter's sight), and ReactionAssists records
    // what was sent.
    bool NotifyReactionAssists(const FLDCombatHit& Hit, FString& Error);
    // Wet, shocked, chilled and rotten cues for every observer.
    void AppendElementStatuses(const FLDBodyCombatState& Body, int64 NowMs, TArray<FLDObservedStatus>& Out) const;
    // The release-time zone of a #112 active (EFFECT zone). FanOrigin: the foot a ground point's fan opens from (its accepting
    // foot); null opens it from OriginFoot.
    bool ReleaseMechanics(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
        const FVector& OriginFoot, const FVector& TargetPoint, const FVector& ReleaseDirection, const FGuid& EffectId, uint64 Token,
        TSharedPtr<FLDCombatCastLedger> CastLedger, FString& Error, const FVector* FanOrigin=nullptr);
    // Hit extras of a #112 value set (knockback, attack slow).
    void FillMechanicsTemplate(const FLDDemoAbilityValues& Values, const FVector& OriginFoot, FLDCombatHit& Template) const;
    bool AdvanceSkillContent(int64 NowMs, FString& Error);
    // N4 bags (LDCombatBagDirector.cpp).
    // bStake: a link_line stake (FLDCombatBag::bStake), kept apart from the skill's other bags. Along: the planar line a wall
    // (a bag with length) lies along. GrowScale and WallCap: its release's 越杀越大 and wall cap (GrownBagOf).
    bool PlaceBag(FLDBodyCombatState& Body, const FLDCombatHit& Payload, const FLDDemoEffectDefinition& Effect,
        const FVector& Centre, int64 NowMs, FString& Error, bool bStake=false, const FVector& Along=FVector(1,0,0),
        double GrowScale=1., const FLDDemoRational& WallCap=FLDDemoRational());
public:
    // P1-C 越杀越大 on a skill's bags and walls, as on its impact (FLDReleaseGeometry::GrowScale): Bag's body, blast and run
    // grown by GrowScale; a wall past WallCap of whole length (SKILL.WallLengthCap, FLDCombatActiveTerms::WallLengthCap; zero:
    // none) then has its run shortened to it as LDCombatSourceRules::CapWallLength does, its body and blast keeping their
    // growth. The bag PlaceBag raises and the owner's entry view (FLDCombatEntryView::WallLengthCm) both read this one.
    struct FGrownBag
    {
        double BodyCm=0.;
        double BlastCm=0.;
        double HalfLengthCm=0.;
        double WholeLengthCm() const { return HalfLengthCm>0. ? 2.*(HalfLengthCm+BodyCm) : 0.; }
    };
    static FGrownBag GrownBagOf(const FLDDemoEffectDefinition& Bag, double GrowScale, const FLDDemoRational& WallCap);
private:
    bool AdvanceBags(int64 NowMs, FString& Error);
    bool ExplodeBag(const FLDCombatBag& Bag, int64 NowMs, FString& Error);
    void RemoveBag(int32 Index);
    void RemoveBags(TFunctionRef<bool(const FLDCombatBag&)> Which);
    void DamageBag(FLDCombatBag& Bag, const FLDCombatHit& Hit, int64 NowMs);
    // #345 stagger bleeds.
    bool AdvanceStaggerBleeds(int64 NowMs, FString& Error);
    bool AdvanceSynergyStates(int64 NowMs, FString& Error);
    bool IsEagleStanceActive(const FLDBodyCombatState& Body, int64 NowMs) const;
    // Max HP above the character's own base and level growth. Damage that scales with max HP reads this, shields read
    // the whole maximum.
    int64 BonusMaxHpP2Of(const FLDBodyCombatState& Body) const;
    // The hulking presence growth of an area. AppliedAreaBp is the multiplier the release's own reshapes already put
    // into the radius: both add into one multiplier, neither compounds.
    double HulkingAreaScaleOf(const FLDBodyCombatState& Body, int64 AppliedAreaBp = 10000) const;
    // P1-C 单一权威几何: the radii Terms hit with when Body releases them (LDCombatSourceRules::ReleaseGeometryOf with
    // HulkingAreaScaleOf on the self area and 越杀越大 on every radius). The release, the owner's entry view, the landing
    // preview and the public cast look all read this one.
    FLDReleaseGeometry ReleaseGeometryOf(const FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms) const;
    // The public look of Source released by Body with Record's build at NowMs (its composed terms, the build cards on it and
    // the caster's threat terms; the radii from ReleaseGeometryOf). False without content or the source's terms.
    bool PublicCastLook(const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source,
        int64 NowMs, FLDObservedCastView& Out) const;
    // The sum of Body's passive push resistances (bp): 大块头有威慑's knockback_cut per hp_step of bonus max HP.
    int64 PassivePushResistBp(const FLDBodyCombatState& Body) const;
    // The 加速带 boost itself (GrantChaseBoost after its permit): the timed move speed and the slow wards.
    bool ApplyChaseBoost(FLDBodyCombatState& Body, ALDCharacter& Actor, int64 SpeedBp, int64 DurationMs, int32 SlowWards, int64 NowMs,
        FString& Error);
    // Enemy bags an area reaches and sees from its anchor (the world sight bodies need, CollectAreaTargets) take its raw amount.
    // HalfLine: a wall's blast reaches from its whole line (CollectAreaTargets).
    bool HitBagsInCircle(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs, FString& Error,
        int32* InOutUnvisitedGroundCount = nullptr, const FVector& HalfLine = FVector::ZeroVector);
    // Whether the world lets an area at Anchor reach Point (false: blocked or out of sight range); a fault fails.
    bool AreaSees(const FVector& Anchor, const FVector& Point, bool& bSees, FString& Error) const;
    // The first live bag a flight of RadiusCm meets on From -> To (its fraction in OutFraction), or INDEX_NONE: an enemy bag,
    // or a bouncy bag, a standing wall or a board of another of its owner's releases (EffectId: the flight's release). bCarried:
    // a carrying flight pushes every wall and bag along instead (bouncy ones too), so only a board (escort, reflecting) counts.
    // PassBag: the board that turned the flight last, passed while the flight still touches it.
    int32 FirstBagOnSegment(const FGuid& Source, const FVector& From, const FVector& To, double RadiusCm, double& OutFraction,
        const FGuid& EffectId=FGuid(), bool bCarried=false, const FGuid& PassBag=FGuid()) const;
    bool BagIsEnemyOf(const FLDCombatBag& Bag, const FGuid& Source) const;
    // Mechanics phase 2: whether a standing wall (risen, any owner's; Except aside) lies across From -> To, so a blast or area at
    // From never reaches To behind it.
    bool WallShields(const FVector& From, const FVector& To, const FLDCombatBag* Except=nullptr) const;
    // The first standing enemy wall of Source within ReachCm of From -> To (INDEX_NONE: none).
    int32 EnemyWallNear(const FGuid& Source, const FVector& From, const FVector& To, double ReachCm) const;
    // A wall's rise: once RiseUntilMs passes it stands, and the bodies on its footprint are shouldered out to the nearer face.
    void RaiseWall(FLDCombatBag& Wall, int64 NowMs);
    // Rule 2 (docs/systems/COMBAT_AND_GROWTH.md#自己的命中与自己的摆件): another release of the owner reaching its own bag moves
    // it (a push or pull slides it, and the bag settles its own release on each body it runs into) or sets it off (a damaging
    // hit knocks it out). From is where the hit comes from.
    bool IsOwnCreationHit(const FLDCombatHit& Payload, const FGuid& CreationOwner, const FGuid& CreationEffect) const;
    void TouchOwnBag(FLDCombatBag& Bag, const FLDCombatHit& Hit, const FVector& From, int64 NowMs);
    // A release whose native hit reaches its owner's bag before any body gives the bag its first-contact riders: a tether
    // ties the bag, a swap trades the caster's place with it.
    bool OwnBagRiders(FLDCombatBag& Bag, const FLDCombatHit& Hit, int64 NowMs, FString& Error);
    // Re-fits a bag's blocker to where it stands now (its centre, Along and length); called after any bag moves.
    static void ShapeBagBlocker(const FLDCombatBag& Bag);
    // Lets every body the bag's blocker now stands on walk out of it, after it lands, slides or rides.
    void GhostBodiesInBag(FLDCombatBag& Bag);
    // Lets go of the bodies a bag stood on once they stand clear of it (bAll: every one, the bag is leaving).
    static void ReleaseBagGhosts(FLDCombatBag& Bag, bool bAll);
    // The point of a bag's body line (its centre for a block) nearest Point, and the gap from Point to its surface.
    static FVector BagNearest(const FLDCombatBag& Bag, const FVector& Point);
    static double BagGap2D(const FLDCombatBag& Bag, const FVector& Point);
    // The closest approach between a bag's body line and the segment From -> To: the fraction along the segment and the gap.
    static double BagGapToSegment(const FLDCombatBag& Bag, const FVector& From, const FVector& To, double& OutFraction);
    // The planar normal of a bag's face that a mover at Point heading Way strikes (away from the bag).
    static FVector BagFaceNormal(const FLDCombatBag& Bag, const FVector& Point, const FVector& Way);
    // Rule 2 for traps: another damaging or pushing release of the owner reaching its own armed trap sets it off.
    bool TouchOwnTraps(const FVector& Centre, double RadiusCm, const FLDCombatHit& Payload, int64 NowMs, FString& Error,
        const FVector& HalfLine=FVector::ZeroVector);
    // A flight passing its owner's bags on From -> To touches each once (TouchOwnBag, OwnBagRiders), without stopping.
    bool TouchOwnBagsOnSegment(FLDCombatProjectile& Flight, const FVector& From, const FVector& To, int64 NowMs, FString& Error);
    static int64 RawBagDamageP2(const FLDCombatHit& Hit);
    bool ResolveDashContacts(int64 NowMs, FString& Error);
    // 让子弹飞 on a dash without 糖葫芦: the dash that crashed into a body stops there and completes now.
    void StopCrashDash(FLDBodyCombatState& Body, FLDCombatDashContact& Dash, int64 NowMs);
    bool OnDashContact(FLDBodyCombatState& Body, FLDCombatDashContact& Dash, ELDVictimKind TargetKind, int64 NowMs, FString& Error,
        const FGuid& TargetEntity=FGuid());
    TSet<FGuid> WaveAfterExemptedChains;
    bool StartSkillDelivery(FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action,
        FLDCombatHit& Payload, int64 NowMs, bool& bHandled, FString& Error);
    // projectile_fan on a ground release: the landings round From at Point's distance, spread over the fan's angle as wide as
    // the throw is long against RangeCm (LDGroundFan, shared with the HUD's held preview), the aimed one first (one landing
    // without a fan). OutYawDeg: each landing's turn from the aim.
    static void GroundFanSpots(const FVector& From, const FVector& Point, const FLDDemoEffectDefinition* Fan, double RangeCm,
        TArray<FVector>& Out, TArray<double>* OutYawDeg=nullptr);
    // The fanned landings after the aimed one land as a ground skill does (LDGroundLanding from Caster's foot, or from Origin when
    // given: the foot the aim was taken from): short of a wall or off the walk, and dropped (with their yaw) when nothing lands;
    // without a registered map they stand on the ground under them. False only on an error.
    bool LandFanSpots(const ALDCharacter& Caster, TArray<FVector>& Spots, TArray<double>* Yaws, FString& Error, const FVector* Origin=nullptr) const;

    // ---- Cards (LDCombatCards.cpp).
    // The installed card copies of Op that sit on Exit (FLDPassiveEffectRef::Targets; bExitDashes: Exit's release dashes).
    bool CardsOn(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, const FLDCombatSourceRef& Exit,
        TArray<FLDPassiveEffectRef>& Out, FString& Error, bool bExitDashes=false) const;
    // The installed copies of Op that act for Exit: a passive (body) copy acts for every source of its holder, a build
    // card's copy only for the skill it sits on.
    bool HostedOn(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, const FLDCombatSourceRef& Exit,
        TArray<FLDPassiveEffectRef>& Out, FString& Error) const;
    // The summed numbers of the copies of Op the body holds (every copy, any target); 0 without one.
    bool SumCards(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, int64 FLDDemoEffectDefinition::* Field, int64& Out,
        FString& Error) const;
    // Compiles one learned active's (or the innate D's) terms with the cards installed on it.
    bool CompileActive(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source, FLDCombatActiveTerms& InOut,
        FString& Error, const FLDProjectedAttributes* ScaleFinal=nullptr) const;
    // The damage factors a release of Source locks now (K09/K12 skill_damage_factor, K16 idle on Track, K17 growth).
    bool ReleaseFactors(const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source,
        const FLDCombatTrack* Track, int64 NowMs, TArray<FLDDamageFactor>& Out, FString& Error) const;
    // The factors a hit takes at resolution: its own, Y22's charge of its source, the target's vulnerability, K04's mark,
    // and Y27 on a reaction. OutTaken lists the K04 marks it consumed.
    bool HitFactors(FLDBodyCombatState* Source, FLDBodyCombatState& Target, const FLDCombatHit& Hit, int64 NowMs,
        TArray<FLDDamageFactor>& Out, TArray<FLDCombatSetupMark>& OutTaken, FString& Error);
    // K06: queue the repeats of a release that compiled AutoRecasts; RunAutoRecasts releases the due ones (Actions).
    bool ScheduleAutoRecasts(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
        const FLDCombatAction& Action, const TSharedPtr<FLDCombatPress>& Press, int64 NowMs, FString& Error);
    bool RunAutoRecasts(int64 NowMs, FString& Error);
    // A committed card-relevant hit on Target from Source (LDCombatCards.cpp): skill-hit triggers (K01/K02/K04/K17, Y16, A03),
    // basic triggers (A01/A02), heals (Y17/Y10/K15), Y01's reflection, Y22's reset, Y25's aura and Y03's stand.
    bool OnCardHit(const FLDCombatHit& Hit, FLDBodyCombatState& Target, FLDBodyCombatState* Source, const FLDDamageEvaluation& Damage,
        int64 NowMs, FString& Error);
    // A completed reaction: Y04 momentum, Y05's next element and K25's cut.
    bool OnCardReaction(const FLDCombatReactionFact& Fact, int64 NowMs, FString& Error);
    // A contender kill or assist credited to Entity: Y02's refresh, Y20's growth and K03's host refresh (a host whose native hit
    // reached Victim within WindowMs, the fatal one included).
    bool OnCardTakedown(const FGuid& Entity, bool bKill, const FLDBodyCombatState& Victim, int64 WindowMs, int64 NowMs, FString& Error);
    // Y21: a hard control actually landed on Victim; K05: one from a host skill arms its holder's next-skill bonus.
    bool OnHardControl(FLDBodyCombatState& Victim, const FLDControlApplication& App, int64 NowMs, FString& Error);
    // Issue #292 P5 cards: D04/D09 on a perfect dodge of Body; Y06 on a broken shield of Holder; Y29 a share of the burn damage
    // Source dealt as its shield; Y24's tally of a hit of Source on Target.
    bool OnShieldBrokenCards(FLDBodyCombatState& Holder, int64 NowMs, FString& Error, int32 EmpowerSerial=0);
    // Phase 2E action cards (LDCombatCards2E.cpp).
    // A host native hit's terms before it resolves: 手感火热's certain crit in its sweet spot (the release's first struck body
    // only), 铁头功's doubled share on a body in its windup, dash or swing (its combo reset), 吨位碾压's extra push and slow on a
    // body below the holder's health share, 一群人一起挨's surge per extra enemy contender of the release, and 脑子转得快's arming.
    bool ApplyActionCardTerms(FLDCombatHit& Hit, FLDBodyCombatState& Target, FLDBodyCombatState& Source, int64 NowMs, FString& Error);
    // 碰瓷 / 打回去 街头当身: a stance answering another contender's non-derived third primary punch (void, its combo reset, the
    // puncher slowed CARDS.StanceCounterSlow) or dash contact. bVoided when it answered.
    bool TryStanceCounter(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs, bool& bVoided, FString& Error);
    // 回春: another contender's direct hit on Body breaks its pending rest; SettleMends grants the rests that waited out.
    void BreakMend(FLDBodyCombatState& Body, const FLDCombatHit& Hit, int64 NowMs);
    bool SettleMends(int64 NowMs, FString& Error);
    // 护身: binds the host's guard_rebound to the shield Body's release (EffectId) just joined.
    bool BindGuardRebound(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FGuid& EffectId, FString& Error);
    // 护身: the bound shield broken by another contender pushes Holder's enemies off; one that lapses unbroken refunds its host.
    bool GuardReboundBurst(FLDBodyCombatState& Holder, const FLDDemoEffectDefinition& Rebound, const FLDCombatSourceRef& Host,
        FName Card, int64 NowMs, FString& Error);
    void GuardReboundRefund(FLDBodyCombatState& Holder, const FLDDemoEffectDefinition& Rebound, const FLDCombatSourceRef& Host,
        FName Card, int64 NowMs);
    // ---- Recipe-only effects (LDCombatRecipes.cpp).
    // Returns RatioBp of the Host skill's remaining cooldown to Holder; the slot's shortest reuse still holds.
    void RefundHostCooldown(FLDBodyCombatState& Holder, const FLDCombatSourceRef& Host, int64 RatioBp, FName Card, int64 NowMs,
        const TCHAR* Reason);
    // leash_haste: Source's direct hit on a body it has tied cuts its other skills.
    bool OnLeashedHit(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 NowMs, FString& Error);
    // catch_refund: a returned Flight that struck someone ended At; its thrower standing there catches it (once per release).
    bool CatchReturnedFlight(const FLDCombatProjectile& Flight, const FVector& At, int64 NowMs, FString& Error);
    // tab_heal: a settling tab heals its holder for a share of its recorded damage.
    bool HealSettledTab(const FLDCombatHit& Settle, FString& Error);
    // juggle_refund: another skill landed the follow-up of From's juggle.
    bool RefundJuggle(FLDBodyCombatState& Source, FName From, int64 NowMs, FString& Error);
    // stance_burst: armed by the release that opened the stance, spent by the first blow it voids.
    bool ArmStanceBurst(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs, FString& Error);
    bool BurstStance(FLDBodyCombatState& Body, int64 NowMs, FString& Error);
    // burst_again: a creation_burst sticks to Carrier and bursts around it later, once per release.
    bool QueueSecondBurst(const FLDCombatHit& Payload, const FLDCombatBodyRef& Carrier, FString& Error);
    bool SettleSecondBursts(int64 NowMs, FString& Error);
    // body_rebound: Push (Holder's, on Victim) turns back off walls.
    bool TakeBodyRebound(const FLDBodyCombatState& Holder, const FLDBodyCombatState& Victim, FLDCombatHit& Push, FString& Error) const;
    // ice_dash: what an innate dash started now from Body's own ice cuts from its cooldown (0 elsewhere).
    bool IceDashCutBp(const FLDBodyCombatState& Body, int64& OutBp, FString& Error) const;
    // 连珠炮: queues the follow-up shots of a release that compiled a barrage (ScheduleAutoRecasts) and opens its live aim.
    bool ScheduleBarrage(FLDBodyCombatState& Body, const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action,
        const TSharedPtr<FLDCombatPress>& Press, int64 NowMs, FString& Error);
    // 连珠炮 (Review1-A): a follow-up Shot of Body's barrage fired now aims where its caster last aimed for that barrage
    // (BarrageAim): a flight along the latest heading, a throw at the latest ground point (its carpet step kept along it).
    void AimBarrageShot(const FLDBodyCombatState& Body, const ALDCharacter& Actor, FLDCombatAction& Shot) const;
    // 脑子转得快: the momentum cut Body's release of Source takes now (consumed by the release; 0 none).
    int64 QuickWitCutBp(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, int64 NowMs) const;
    // Review1-A: the momentum Body's release of Source with these compiled terms costs now, the one entry the admission
    // (ProcessDirect), the release (ReleaseAbility) and the owner read model (its price, its MomentumShort) share, so the AI
    // frame (LDOpponentFrame::ReadOwnCombat) and policy read the same price: 0 for the innate dash or a K12 health payment,
    // the quick-wit cut taken off (never on a free repeat, bAutoRecast). 分期, the split dash and 技能不要钱 stay with each gate.
    int64 EffectiveMomentumCostP2(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
        int64 NowMs, bool bAutoRecast=false) const;
    // 连胜赌注: Entity's death loses its grow cards' layers (never below their kept peak share) and reprojects.
    bool DecayCardGrowth(const FGuid& Entity, int64 NowMs, FString& Error);
    // An action card's look on Body for every viewer that sees it (ALDGameMode::ShowBodyHitFx).
    void ShowCardFx(const FLDBodyCombatState& Body, ELDObservedBodyHitFx Kind);
    // 反伤 presentation: a committed thorns reflection (Reflect, bReflect) that took DamageP2 from its attacker is shown on the
    // attacker's body to every viewer that sees it (ELDMechanicFx::ThornReturn; the thorn holder's player as the one who did
    // it). The count and the last one stay for the rule tests. Never a rule.
    struct FThornReturnNote
    {
        FLDCombatBodyRef Attacker;
        FLDCombatBodyRef Holder;
        uint8 Strength=0;
    };
    void NoteThornReturn(const FLDCombatHit& Reflect, const FLDBodyCombatState& Attacker, const ALDCharacter& AttackerActor, int64 DamageP2);
    uint32 ThornReturnsShown=0;
    FThornReturnNote LastThornReturn;
    bool OnDamageDealtCards(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 ActualDamageP2, int64 NowMs, FString& Error);
    bool OnTallyHit(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 NowMs, FString& Error);
    // D07: a dash (the innate D or a learned skill's) ramming Target deals the card's damage and pushes it away.
    bool DashRamHit(FLDBodyCombatState& Body, const FLDCombatDashContact& Dash, const FLDCombatBodyRef& Target, FString& Error);
    // A08: a landed third basic step queues a free Q release toward its target at the card's share.
    bool QueueComboCast(FLDBodyCombatState& Body, const FLDCombatAction& Basic, const FLDCombatHit& Primary, int64 NowMs, FString& Error);
    // The grow cards' match growth as projection terms (Y19, Y20, Y21): the counters times the grow cards Projection holds,
    // sorted by stat. A projection without grow cards gives none.
    bool CardGrowthTerms(const FLDAttributeProjection& Projection, const FLDCardGrowth& Counters, TArray<FLDDemoStatBonus>& Out,
        FString& Error) const;
    // The grow cards' match growth of Entity as projection terms (Y19, Y20, Y21); reprojects a living body when it changed.
    bool RefreshCardGrowth(const FGuid& Entity, int64 NowMs, FString& Error);
    // Installs Growth as Entity's CardGrowth term: the record reprojects and a living body converts its HP maximum.
    bool InstallCardGrowth(const FGuid& Entity, TArray<FLDDemoStatBonus>&& Growth, int64 NowMs, FString& Error);
    // Y03: Body below its threshold starts its once-per-life stand; while it lasts every hostile hit deals one point.
    bool LastStandActive(FLDBodyCombatState& Body, int64 NowMs, FString& Error);
    // Y14: the overflow of a heal becomes a shield (capped, never weaker than the current one).
    bool OverhealShield(FLDBodyCombatState& Body, int64 OverflowP2, int64 NowMs, FString& Error);
    // D06: one basic hit of Body on Target outside the combo (no step, no empowered package), with its own crit sample.
    bool MakeBasicStrike(const FLDBodyCombatState& Body, const FLDCombatBodyRef& Target, FLDCombatHit& Out, FString& Error);
    // Chain guard (spec §3.8): whether Hit may derive another effect (its depth below CHAIN.MaxDepth); logs LD_CHAIN_GUARD.
    bool ChainAllows(const FLDCombatHit& Hit, const TCHAR* What) const;
    // Hit riders (LDCombatBranchDirector.cpp): the release copies its build cards' riders onto the cast ledger, every native
    // direct hit applies them.
    bool ArmBranchRelease(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source, const FLDCombatActiveTerms& Terms,
        const TSharedPtr<FLDCombatCastLedger>& CastLedger, FString& Error);
    bool ApplyBranchRiders(const FLDCombatHit& Hit, FLDBodyCombatState& Source, FLDBodyCombatState& Target, int64 NowMs,
        FString& Error);
    // hit_refund: the release's first hit on someone (a native one, or one of its creations': a tape, link line or creation
    // burst) returns its share of the skill's remaining cooldown, once per release.
    // Phase 2E 点名换人: Target (the struck body, may be null) is marked; an unmarked contender returns the fresh share.
    void RefundReleaseCooldown(const FLDCombatHit& Hit, FLDBodyCombatState& Source, FLDBodyCombatState* Target, int64 NowMs);
    // Shield bursts of a committed hit on Target: when this hit broke its shield (bShieldBroken), every empowered or stored
    // term bound to that shield bursts once, by its own terms.
    bool OnBranchHitTaken(const FLDCombatHit& Hit, FLDBodyCombatState& Target, int64 DamageP2, bool bShieldBroken,
        int64 NowMs, FString& Error);
    // Due empowered dash-end quakes land; a lapsed shield's empowered terms burst (bBurstOnLapse) and leave the life's terms.
    bool AdvanceBranches(int64 NowMs, FString& Error);
    int64 NextBranchDueMs(int64 NowMs) const;
    void ClearBranchState(FLDBodyCombatState& Body);
    // K01/D02: a hit of the host skill (or the hosted dash's contact) cuts the other learned skills' remaining cooldowns, once
    // per release EffectId and copy.
    bool HasteOtherActives(FLDBodyCombatState& Holder, const FLDCombatSourceRef& Host, const FGuid& EffectId, int64 NowMs,
        const FLDReleaseCardSnapshot* ReleaseCards, FString& Error);
    // K02/K04/K17 and K01 on one hit of a host skill (A03 counts a third basic step as one hit of every skill).
    bool OnHostDirectHit(FLDBodyCombatState& Holder, const FLDCombatHit& Hit, const FLDCombatSourceRef& Host, int64 NowMs,
        FString& Error);
    // Arms the knockback watch of a push (its wall stun, the library push answers, a bouncy wall).
    bool WatchKnockbackImpact(ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Hit,
        const FVector& Direction, int64 NowMs, FString& Error);
    // Knockback watches and D05/K06 schedules due by NowMs (Effects).
    bool AdvanceCards(int64 NowMs, FString& Error);
    // Phase 2C 重推钉墙壁咚: a wall stopped Impact's push with RemainingCm still to go (LDCombatSourceRules::WallImpactOutcome):
    // a pin queues the impact damage, holds the push window and shows the Surface's sparks; an upgrade queues a true Stun.
    bool PinOnWall(FLDBodyCombatState& Body, const ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact, double RemainingCm,
        ELDWallSurface Surface, int64 NowMs, FString& Error, bool* bOutPinned=nullptr);
    // chase_steal terms of a holder's copies (layer shares add, the largest layer cap, radius, grace and mark window).
    struct FChaseTerms { int64 MoveBp=0, ResistBp=0, GraceMs=0, WindowMs=0; int32 MaxStacks=0; double RadiusCm=0; bool bBody=false; };
    bool ChaseTermsOf(const FLDAttributeProjection& Projection, FChaseTerms& Out, FString& Error) const;
    // card_heavy_mallet with card_hands_first: the share (bp) each keeps of its conversion; 10000 unless both are installed.
    bool MalletHandsShareBp(const FLDAttributeProjection& Projection, int64& OutBp, FString& Error) const;
    // 千斤重锤 (Phase 2E): the third punch's damage and push bonus (LDCombatSourceRules::MalletBonusBp) and its wall-pin upgrade
    // (wall_stun, a true Stun); OutKey names the card (None without one).
    bool MalletThirdTerms(const FLDAttributeProjection& Projection, int64& OutBonusBp, int64& OutWallStunMs, FName& OutKey,
        FString& Error) const;
    // The chase layers Holder keeps on Target now (0 when none), the move share they take and the resistance they ignore.
    int32 ChaseStacksOn(const FLDBodyCombatState& Holder, const FLDBodyCombatState& Target, int64 NowMs) const;
    // The strongest chase slow any holder keeps on Target (basis points, below a whole stop).
    bool ChaseSlowOn(const FLDBodyCombatState& Target, int64 NowMs, int64& OutBp, FString& Error) const;
    // Ends Holder's chase layers and refreshes both bodies' temporary terms.
    bool EndChase(FLDBodyCombatState& Holder, int64 NowMs, FString& Error);
    // bulk_shove: Holder's move of Source (a dash contact, a leap landing) shoves Target away and adds the bonus max HP share
    // as damage (none on a 非攻击 skill), by the terms its release took (ShoveTermsOf). Nothing without the card.
    bool ShoveOnContact(FLDBodyCombatState& Holder, const FLDCombatShoveTerms& Shove, const FLDCombatSourceRef& Source,
        const FGuid& EffectId, const FLDCombatBodyRef& Target, int64 NowMs, FString& Error);
    // The bulk_shove terms Holder's release of Source takes now.
    bool ShoveTermsOf(const FLDBodyCombatState& Holder, const FLDCombatSourceRef& Source, FLDCombatShoveTerms& Out, FString& Error) const;
    bool EmitZonePulse(const FLDCombatZone& Zone, FString& Error);
    int64 NextCardsDueMs(int64 NowMs) const;

    // ---- Sources (LDCombatSources.cpp).
    bool ProjectBuild(const FLDBuildProjectionInput& Build, FLDAttributeProjection& Out, FString& Error) const;
    // PrepareBuildChange after its caller, version and shape checks: projection, timing, bindings and the one
    // resource-maximum conversion of a living body. Input is the complete build to install, DEV layer included.
    FLDCombatPrepareResult PrepareProjected(const ALDGameMode& Mode, const FLDDemoContentSnapshot& Content,
        const FLDCombatEntityRecord& Record, const FGuid& Contender, const FLDBuildProjectionInput& Input,
        const FLDExpectedBuildVersions& Expected) const;
    const FLDCombatTrack* TrackFor(const FLDCombatEntityRecord& Record, ELDCombatEntry Entry) const;
    FLDCombatTrack* TrackFor(FLDCombatEntityRecord& Record, ELDCombatEntry Entry);
    // C-10 prototype: triggers the agency meters due at NowMs (V-Cut ends the controls holding the body).
    void AdvanceAgency(int64 NowMs);
public:
    // C-10 prototype: whether this contender is in its agency guard now (always false without -LDProtoAgency).
    bool IsProtoAgencyGuarded(const FGuid& Entity) const;
    // ST-01: the observer's own LDObservation flags now (prototype guard, control immunity, push steadiness; Phase 2E card looks;
    // the reflect window).
    uint16 OwnObservedFlags(const FGuid& Entity) const;
    // ST-01: ControlImmune / PushSteady while this body's budget immunity or push steadiness lasts, Shoved while a forced push
    // moves it, ReflectWindow while its reflect_stance window is open (NowMs < ReflectUntilMs).
    static uint16 ControlWindowFlags(const FLDBodyCombatState& Body, int64 NowMs);
    // Phase 2E: the MendAura / ChaseRing card looks this body wears now (LDCombatSourceRules::CardAuraFlags; Actor's push
    // still moving it).
    static uint8 CardAuraFlagsOf(const FLDBodyCombatState& Body, const ALDCharacter* Actor, int64 NowMs);
private:
    bool ResolveEntry(const FLDCombatEntityRecord& Record, ELDCombatEntry Entry, FLDCombatSourceRef& OutSource,
        const FLDDemoAbilityDefinition*& OutAbility) const;
    // The executable active of a resolved entry: a learned active's values grown for its owner's level (#198), or the
    // innate dash, compiled with the record's installed cards (LDCombatCards.cpp); false without one.
    bool ActiveOf(const FLDCombatEntityRecord& Record, const FLDCombatSourceRef& Source, const FLDDemoAbilityDefinition* Ability,
        FLDCombatActiveTerms& Out, const FLDRunUpSample* LockedRunUp=nullptr) const;
    // D19 innate dash terms of the approved character.
    bool InnateDashFor(FLDInnateDashTerms& Out, FString& Error) const;
    static constexpr int64 RestCooldownReductionBp=8000;
    static bool IsRestContender(const FLDBodyCombatState& Body);
    bool AbilityCooldownMs(const FLDDemoContentSnapshot& Content, const FLDBodyCombatState& Body, bool bInnate,
        int64 BaseMs, int64& Out, FString& Error) const;
    FLDCombatEntryView EntryView(const FLDCombatEntityRecord& Record, const FLDBodyCombatState* Body,
        ELDCombatEntry Entry, int64 NowMs) const;
    void MarkViewChanged(const FGuid& Entity);

    // ---- #198 §10 build blueprint ledger (LDCombatBlueprintLedger.cpp). Each fact is recorded once where Combat commits it.
    // Private training (a rest life and its own dummy, §16.3) is no match fact and records nothing.
    // The ledger version of Contender's installed build now; INDEX_NONE for an entity without a contender record.
    int32 LedgerVersion(const FGuid& Contender);
    // Death recap and per-source damage totals (LDCombatBlueprintLedger.cpp): one committed positive hit on another body.
    // Private training records nothing, like the ledger.
    void RecapHitCommitted(const FLDCombatHit& Hit, FLDBodyCombatState& Victim, const FLDDamageEvaluation& Damage, int64 NowMs);
    // ST-03 death recap timeline: a hard control or knockback another body landed on a contender life (CommitControl).
    void RecapControlCommitted(FLDBodyCombatState& Victim, const FLDControlApplication& App, int64 DurationMs, int64 NowMs);
    // Right after ApplyBuildChange installed the contender's new build; Previous is the build it replaced.
    void LedgerBuildInstalled(const FGuid& Contender, const FLDBuildProjectionInput& Previous);
    // A contender body released an effect (a landed basic swing or an ability release): its hits belong to this version.
    // Counted is the release fact it adds one to (BasicAttacks or AbilityCasts), Count for none (the innate dash).
    void LedgerEffectReleased(const FLDBodyCombatState& Body, const FGuid& EffectId, ELDBlueprintFact Counted);
    // One committed hit on Victim: damage dealt once to the credited contender (the version that created the effect),
    // damage taken, own shield absorption, HP lost and what the victim's own cuts (S16 stance) took off,
    // to the victim contender's current version.
    void LedgerHitCommitted(const FLDCombatHit& Hit, const FLDBodyCombatState& Victim, const FLDDamageEvaluation& Damage);
    // HP a one-time heal actually restored to a contender body, and a shield granted to it.
    void LedgerHealed(const FLDBodyCombatState& Body, int64 HealedP2);
    void LedgerShieldGranted(const FLDBodyCombatState& Body, int64 AmountP2,const FLDCombatSourceRef& Source={});
    // HP natural regeneration actually restored.
    void LedgerRegenerated(const FLDBodyCombatState& Body, int64 RestoredP2);
    // One proc of an installed card of Holder that committed a real result (a hit, heal, shield, momentum, status, cut or
    // change of an outcome); never a passive stat term, a candidate or a refused proc. Host names the skill it rode when the
    // owner's HUD should mark that slot (an encore's repeat). Also the owner's trigger receipt (FLDCombatCueFacts::CardTriggers).
    void LedgerCardTriggered(const FLDBodyCombatState& Holder, FName Card, FName Host=NAME_None);
    // A real combat event of Body at NowMs: refreshes the momentum engagement and opens a new fight after an idle gap.
    void MarkEngaged(FLDBodyCombatState& Body, int64 NowMs) const;
    // #305: Y22 and K16 count idle time only inside the current fight plus CARDS.IdleCarrySec carried in from before it; the
    // earliest instant their idle may count from.
    int64 IdleCountFloorMs(const FLDBodyCombatState& Body, int64 NowMs) const;
    // The owner view's growth card counts (FLDCombatCardStackView); Body is the living body (none: only K17's match hits).
    bool OwnerCardStacks(const FLDCombatEntityRecord& Record, const FLDBodyCombatState* Body, const FLDAttributeProjection& Projection,
        int64 NowMs, TArray<FLDCombatCardStackView>& Out) const;
    // One own combat action request of Entity that Combat refused for a gameplay gate (busy, cooldown, attack cadence,
    // momentum, control, target, direction, range or sight); protocol, staleness and phase refusals are not counted.
    void LedgerActionRefused(const FGuid& Entity, ELDCombatReject Reason);

    TMap<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState> Bodies;
    TMap<FGuid,FLDCombatEntityRecord> Records;
    TArray<FLDCombatHit> PendingHits;
    TArray<FLDCombatProjectile> Projectiles;
    // 淫人王 step 2: the learned Q/W/E releases of contenders whose outcome is judged at JudgeAtMs (struck, parried, dashed or
    // missed): the cast telemetry and the whiff recovery (DUEL.Whiff).
    struct FDuelCastWatch
    {
        // Held until the judgement: a flight's ledger is otherwise freed as soon as its hit lands.
        TSharedPtr<FLDCombatCastLedger> Ledger;
        FLDCombatBodyRef Caster;
        FName Active;
        int32 Slot=INDEX_NONE;
        uint8 Mode=0;
        int64 ReleasedAtMs=0, JudgeAtMs=0;
        // The recovery the release started, whether it only laid something, and a strike of another ledger of the same skill.
        int64 RecoverMs=0;
        bool bLaid=false, bStruck=false;
        // The rival's distance at the release (-1: nobody).
        double GapCm=-1.;
    };
    TArray<FDuelCastWatch> DuelCasts;
    void WatchDuelCast(const FLDBodyCombatState& Body, const TSharedPtr<FLDCombatCastLedger>& Ledger, ELDCombatEntry Entry,
        FName Active, ELDDemoTargetMode Mode, int64 NowMs, int64 ResolveMs, int64 RecoverMs, bool bLaid, double GapCm);
    // The distance to the nearest other living contender (-1: none).
    double DuelGapCm(const FLDBodyCombatState& Body, const ALDCharacter& Actor) const;
    // The recovery a damaging Q/W/E release starts, its slow, and the strike that ends it (LDCombatDuel::RecoverMs).
    void StartDuelRecovery(FLDBodyCombatState& Body, const FLDCombatSourceRef& Exit, ELDCombatEntry Entry, int64 PassMs, bool bLaid,
        int64 NowMs);
    void SlowDuelRecovery(FLDBodyCombatState& Body, int64 UntilMs, int64 NowMs);
    void EndDuelRecoverySlow(FLDBodyCombatState& Body);
    void NoteDuelStrike(FLDBodyCombatState& Caster, const FLDCombatHit& Hit, int64 NowMs);
    // DUEL.Feint: what cancelling the own skill windup Cut costs (momentum and a short recast); Via names the cancel in the log.
    void PayDuelFeint(FLDCombatEntityRecord& Record, FLDBodyCombatState& Body, const FLDCombatAction& Cut, int64 NowMs, const TCHAR* Via);
    // Judges the casts and parry windows due by NowMs (Advance).
    bool AdvanceDuel(int64 NowMs, FString& Error);
    TArray<FLDCombatZone> Zones;
    TArray<FLDCombatContactMotion> ContactMotion;
    TArray<FLDCombatBag> Bags;
    TArray<FLDCombatTape> Tapes;
    TArray<FLDCombatTether> Tethers;
    // 连体婴: a pair (lower contender id first) that let go, and until when (authority ms) it cannot be tied again.
    struct FDailyRetie { FGuid A, B; int64 UntilMs=0; };
    TArray<FDailyRetie> DailyReties;
    // FormDailyTethers' pairing at NowMs, without the permit (the rule fixture's entry).
    void PairDailyTethers(double ReachCm, double LengthCm, int64 DurationMs, int64 RetieMs, int64 NowMs);
    TArray<TPair<FGuid, int64>> PendingDailyBlasts;
    // P4-D street props (LDCombatEnvironment.cpp): the break serial last settled per prop, the vehicle bursts waiting for their
    // fuse, the cooler orbs on the ground (each of the match generation it fell in) and the ground states props laid (by
    // CreatedSerial: their water never freezes a body).
    struct FLDPropFuse { TWeakObjectPtr<class ALDBreakableProp> Prop; uint32 Serial=0; uint32 Match=0; FVector FootCm=FVector::ZeroVector; int64 DueMs=0; FGuid Credit; };
    struct FLDPropOrb { TWeakObjectPtr<class ALDBreakableProp> Prop; uint32 Serial=0; uint32 Match=0; FVector FootCm=FVector::ZeroVector; int64 ExpiresAtMs=0; };
    TMap<TWeakObjectPtr<class ALDBreakableProp>, uint32> PropSeen;
    TArray<FLDPropFuse> PropFuses;
    TArray<FLDPropOrb> PropOrbs;
    TSet<uint64> PropGroundSerials;
    bool SettlePropBreak(class ALDBreakableProp& Prop, bool bForced, int64 NowMs, FString& Error);
    bool BurstPropOverload(const FVector& FootCm, const FGuid& Credit, int64 NowMs, FString& Error);
    // One prop element on Body (ownerless); a water that would freeze the body (a hard control) is skipped.
    bool ApplyPropElement(FLDBodyCombatState& Body, ELDCombatElement Kind, int32 FireStacks, const FGuid& Credit, int64 NowMs, FString& Error);
    // Whether a ground state was laid by a street prop (its water never freezes a body).
    bool IsPropGround(const FLDGroundState& Ground) const;
    // link_line: every body's foot at the previous step (a crossing is judged between the two).
    TMap<FGuid,FVector> LinkFeet;
    // Slingshot: a pulled body waiting for its fling (AdvanceRoutes).
    struct FLDCombatFling { FLDCombatBodyRef Body; FLDCombatHit Push; int64 AtMs=0; };
    TArray<FLDCombatFling> Flings;
    // burst_again: bodies carrying a second burst (SettleSecondBursts).
    struct FLDCombatSecondBurst
    {
        FLDCombatBodyRef Carrier, Holder;
        TSharedPtr<FLDCombatCastLedger> Ledger;
        FLDPassiveEffectRef Row;
        int64 AtMs=0;
    };
    TArray<FLDCombatSecondBurst> SecondBursts;
    TArray<FLDCombatLeap> Leaps;
    TArray<FLDCombatGroundEffect> GroundEffects;
    struct FLDCombatShardBurst
    {
        FGuid Id;
        FGuid OwnerEntity;
        FVector FootCm=FVector::ZeroVector;
        double RadiusCm=260;
        // A wall's blast: half its line from FootCm (zero for a point).
        FVector HalfLine=FVector::ZeroVector;
        int64 ExpiresAtMs=0;
        // A bag or a trap going off (the CreationBurst look), with its release's elements.
        bool bCreation=false;
        uint8 Elements=0;
    };
    TArray<FLDCombatShardBurst> ShardBursts;
    // What just happened to an own creation (LDObservation::ECreationCue), by the observed key of its record, shown for
    // LDObservation::RecentHitWindowMs; FromCm where a move or a chain bounce came from.
    struct FLDCombatCreationCue { uint8 Cue=0; int64 AtMs=0; FVector FromCm=FVector::ZeroVector; };
    TMap<FGuid,FLDCombatCreationCue> CreationCues;
    void CueCreation(const FGuid& Key, uint8 Cue, const FVector& FromCm, int64 NowMs);
    // A body event without a hit (LDObservation::EBodyEvent) on the body's public cue. Source: the entity whose control,
    // push or hit it answers (server-only, LastEventSource; invalid for none).
    void CueBody(FLDBodyCombatState& Body, uint8 Event, int64 NowMs, const FGuid& Source = FGuid());
    // A bag's or a trap's blast, shown for a moment at its point (a wall's along its line, HalfLine); a cue its record just
    // had (a chain bounce) carries on to it.
    void BurstCreation(const FGuid& CreationKey, const FLDCombatHit& Payload, const FVector& At, double RadiusCm, int64 NowMs,
        const FVector& HalfLine=FVector::ZeroVector);
    TArray<FLDMonsterStrike> MonsterStrikes;
    // Creation order of zones and traps.
    uint64 NextAreaSerial=0;
    // K06 repeats waiting for their instant.
    TArray<FLDCombatAutoRecast> AutoRecasts;
    // Spec §6.5 chains (LDCombatChains.cpp): the open chains by ChainId, the release effects that map to them, each owner's
    // ended chains and highlights, and the chain current while an action releases or a hit of it resolves.
    struct FChainTrack
    {
        FGuid Owner;
        TArray<FName> Steps;
        int64 DamageP2=0;
        int64 LastStepMs=0;
        TArray<FGuid> Effects;
        // Auto-empower: an empowered action opened it; nothing in it gives its owner momentum (EMPOWER rule E1).
        bool bEmpowered=false;
    };
    struct FChainOwner
    {
        uint32 NextSerial=1;
        TArray<FLDChainEndView> Recent;
        TArray<int32> Logged;
        FLDResultHighlight Best;
    };
    TMap<FGuid,FChainTrack> OpenChains;
    TMap<FGuid,FGuid> EffectChains;
    TMap<FGuid,FChainOwner> ChainOwners;
    FGuid CurrentChain;
    // BUILD.SustainScale already cut the heal whose overflow becomes a shield (HealBody), so that shield takes no second cut.
    bool bSustainApplied=false;
    // The chain the last successful ReleaseAbility belonged to, so a card step recorded after it (K06, A08) joins it.
    FGuid LastReleaseChain;
    // A contender's action (EffectId) opens a chain or continues Inherit while it is open; none for camp members and dummies.
    FGuid OpenChain(const FLDBodyCombatState& Body, const FGuid& EffectId, const FGuid& Inherit, int64 NowMs);
    FGuid ChainOfHit(const FLDCombatHit& Hit) const;
    // One step of the current chain when Entity owns it.
    void ChainStep(const FGuid& Entity, FName Kind, int64 NowMs);
    // Damage of a committed hit: its chain's total and its owner's strongest hit on a contender.
    void ChainDamage(const FLDCombatHit& Hit, const FLDBodyCombatState& Victim, int64 DamageP2);
    // Ends every chain CHAIN.EndSec past its last step (every open chain with bAll): the counted ones reach their owner and
    // the longest the log.
    bool AdvanceChains(int64 NowMs, FString& Error, bool bAll=false);
    // #198 elements: fogs (one per owner) and the reactions completed in the current Effects step.
    TArray<FLDCombatFog> Fogs;
    TArray<FLDCombatChain> Chains;
    // Spec §8.3 live ground states (at most GROUND.MaxTotal) and the next public identity.
    TArray<FLDGroundState> GroundStates;
    uint32 NextGroundId=0;
    TArray<FLDCombatReactionFact> ReactionFacts;
    // The reaction assist prompts sent in the current Effects step: the reaction (its hits' EffectId), the setter and the
    // prompt as sent; one per reaction and setter.
    struct FReactionAssistSent
    {
        FGuid ReactionId;
        FGuid Setter;
        FLDReactionAssistView View;
    };
    TArray<FReactionAssistSent> ReactionAssists;
    TArray<FLDCommittedDeath> PendingDeaths;
    // Committed positive contacts against camp members, delivered to the camp owner within the same Effects.
    TArray<FLDCombatHostileContact> PendingContacts;
    TArray<FLDCommittedDeath> RetryRewards;
    FRandomStream CritRandom;
    // Batch 01 prototype switches of this process (LDProto::Settings); all off by default.
    FLDProtoSettings Proto;
    bool bAdvancing=false;
    FLDBuildLedger BuildLedger;
    // Per contender: the match total of committed damage credited to it, one row per source.
    TMap<FGuid,TArray<FLDDamageLine>> DamageTotals;
    // Per contender: its effective damage to other contenders by Q/W/E slot, on the final field and over the match.
    TMap<FGuid,LDDamageRecap::FSlotDamage> SkillSlotTotals;
    struct FReportCounters
    {
        int64 HitToPlayersP2=0,ReactionToPlayersP2=0;
        int64 RecoveryPackP2=0,Reactions=0,PeakReactionP2=0;
        TMap<FName,int64> CardShields;
    };
    TMap<FGuid,FReportCounters> ReportCounters;
    TMap<FGuid,int64> BoundaryReactionDamage;
    // Per contender: how often each card triggered in this match (training excluded).
    TMap<FGuid,TMap<FName,int32>> CardTriggerCounts;
    // Per contender: the owner's recent card trigger receipts (at most CardTriggerCueMax, none older than CardTriggerCueMs).
    static constexpr int64 CardTriggerCueMs=2000;
    static constexpr int32 CardTriggerCueMax=8;
    TMap<FGuid,TArray<FLDCardTriggerCue>> CardTriggerCues;
    uint32 CardTriggerCueSerial=0;
};
