#include "AI/LDOpponentPolicy.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Combat/LDMomentum.h"
#include "Combat/LDCombatElements.h"
#include "Containers/StaticArray.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDBreakoutPresets.h"
#include "Framework/LDPacingTypes.h"
#include "Vision/LDVisionDirector.h"
#include "World/LDBrawlArena.h"
#include "World/LDFieldEscort.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

// Unity builds merge translation units: every file-scope helper lives in this module-unique namespace.
namespace LDOpponentPolicy::Detail
{
using EBody = ELDOpponentBodyKind;
using EMode = ELDOpponentMode;
using EReason = ELDOpponentReason;

double ToDouble(const FLDDemoRational& Value)
{
    return Value.ToDouble();
}

// Value / Max >= Bp / 10000, exact for catalog-bounded P2 resources.
bool RatioAtLeast(int64 Value, int64 Max, int64 Bp)
{
    if (Max <= 0) { return false; }
    if (Value > MAX_int64 / 10000 || Bp > MAX_int64 / Max)
    {
        return double(Value) * 10000. >= double(Bp) * double(Max);
    }
    return Value * 10000 >= Bp * Max;
}

int64 SaturatingAdd(int64 A, int64 B)
{
    return B > 0 && A > MAX_int64 - B ? MAX_int64 : A + B;
}

template <typename TDefinition>
int32 CatalogIndex(const TArray<TDefinition>& Definitions, const FString& Id)
{
    return Definitions.IndexOfByPredicate([&Id](const TDefinition& Definition)
    { return Definition.Id.Equals(Id, ESearchCase::CaseSensitive); });
}

void ClassifyEffect(const FLDDemoEffectDefinition& Effect, bool bSelfTarget, FLDOpponentUsage& Usage)
{
    switch (Effect.GetOp())
    {
    case ELDDemoEffectOp::Damage:
    case ELDDemoEffectOp::Slow:
    case ELDDemoEffectOp::Knockback:
    case ELDDemoEffectOp::ZoneSlow:
    case ELDDemoEffectOp::ZoneDamage:
    // #147 build v7 keywords on enemies.
    case ELDDemoEffectOp::Breach:
    case ELDDemoEffectOp::Burn:
    case ELDDemoEffectOp::ZoneBurn:
    case ELDDemoEffectOp::GroundImpact:
    case ELDDemoEffectOp::ContactTrap:
    // #198 elements and the element actives' riders on enemies.
    case ELDDemoEffectOp::Wet:
    case ELDDemoEffectOp::Electrify:
    case ELDDemoEffectOp::ZoneWet:
    case ELDDemoEffectOp::Rot:
    case ELDDemoEffectOp::Chill:
    case ELDDemoEffectOp::Bag:
        Usage.bEngage |= !bSelfTarget;
        break;
    case ELDDemoEffectOp::Stun:
        Usage.bEngage |= !bSelfTarget;
        break;
    case ELDDemoEffectOp::TriggeredShield:
        Usage.bSelfProtect = true;
        break;
    case ELDDemoEffectOp::Shield:
    case ELDDemoEffectOp::DispelSlow:
        Usage.bSelfProtect |= bSelfTarget;
        break;
    case ELDDemoEffectOp::Dash:
        Usage.bMobility = true;
        break;
    // Survival, basic-attack, stat, cooldown, momentum and release riders add no structural usage of their own.
    case ELDDemoEffectOp::Zone:
    default:
        break;
    }
}

// The typed target and effects of one bound active source.
struct FSourceShape
{
    ELDDemoTargetMode Mode = ELDDemoTargetMode::Self;
    double RangeCm = 0;
    bool bDamage = false;
    bool bRoot = false;
    // Hard controls that also interrupt a spray (APP_SPEC 2.2); a self taunt reaches contenders within its radius.
    // bStun: a stun or (#147 D10) a silence.
    bool bStun = false;
    bool bTaunt = false;
    double TauntRadiusCm = 0;
    bool bShield = false;
    bool bDispelRoot = false;
    bool bDash = false;
    // A knockback also resets a sprayer's progress (APP_SPEC 2.2); a slow keeps a fleeing rival in reach.
    bool bKnockback = false;
    bool bSlow = false;
    // The skill's element (ELDCombatElement numbering; spec §13 reaction choice).
    uint8 Element = 0;
    // #147: a self cast that hits bodies around the caster (SelfArea), a ground zone, and an empowered next basic.
    double AreaRadiusCm = 0;
    double ZoneRadiusCm = 0;
    bool bEmpowerBasic = false;
    // A crafted skill (EffectiveActive): its shield and heal land on the caster at the release whatever the delivery.
    bool bCrafted = false;
    bool bHeal = false;
    // Phase 2E: 回春's split heal (its rest breaks under a rival's hit: cast it out of reach) and 铁头功's head-on (released at a
    // rival caught in its windup).
    bool bSplitHeal = false;
    bool bHeadOn = false;
    // A pull, and one toward the centre of the area it lands with (it gathers bodies for an area).
    bool bPull = false;
    bool bPullCentre = false;
    // Creations: a lingering zone, a bag (an obstacle that blocks a way) and a contact trap (set on an approach path).
    bool bZone = false;
    bool bObstacle = false;
    bool bTrap = false;
    // Timed answers: a counter (flop, reflect stance, a brace against displacement) is spent as a rival closes in or a
    // telegraph is about to land; an escape (a lock break) when the body must protect itself.
    bool bCounter = false;
    bool bEscape = false;
    // Movement mechanics: a swap trades places with the body it hits; a tether leashes it to the caster; a dash back carries
    // the caster away from where it aimed after the release.
    bool bSwap = false;
    bool bTether = false;
    bool bRetreat = false;
    // A dash card turned backward (it dashes against the aim).
    bool bDashAway = false;
    // Lead aim of a directional flight: the windup before it leaves the hand and its flight speed (cm/s). A ground throw
    // leads by its windup and the delay before its impact or zone lands (DelayMs).
    int64 WindupMs = 0;
    double FlightSpeedCmPerSec = 0;
    int64 DelayMs = 0;
    // Phase 2F: the push and pull distances, the wall stun a push carries (拿你当球踢, 王牌·E, 千斤重锤: a pin becomes a true
    // stun) and a sealing tape (a creation that closes a way like a bag).
    double KnockbackCm = 0;
    double PullCm = 0;
    int64 WallStunMs = 0;
    bool bTape = false;
    // The 打断底牌 class: a stun, or a push of a body (a crafted skill's pull or swap too) (Phase 2F).
    bool Interrupts() const { return bStun || bKnockback || (bCrafted && (bPull || bSwap)); }
    // A creation that holds a way (a contact trap, a bag, a tape, or a slowing zone) laid at a ground point (Phase 2F ambush).
    bool Ambushes() const { return Mode == ELDDemoTargetMode::GroundPoint && (bTrap || bObstacle || bTape || (bZone && bSlow)); }
};

void ReadEffects(const TArray<FLDDemoEffectDefinition>& Effects, FSourceShape& Out)
{
    for (const auto& Effect : Effects)
    {
        switch (Effect.GetOp())
        {
        case ELDDemoEffectOp::Damage:
        case ELDDemoEffectOp::ZoneDamage:
        case ELDDemoEffectOp::Burn:
        case ELDDemoEffectOp::ZoneBurn: Out.bDamage = true; break;
        case ELDDemoEffectOp::SelfArea: Out.AreaRadiusCm = FMath::Max(Out.AreaRadiusCm, ToDouble(Effect.RadiusCm)); break;
        case ELDDemoEffectOp::Zone:
            Out.bZone = true;
            Out.ZoneRadiusCm = FMath::Max(Out.ZoneRadiusCm, ToDouble(Effect.RadiusCm));
            break;
        // A crafted area's slow keeps a rival in reach like a hit's slow (fixed skills keep their approved use).
        case ELDDemoEffectOp::ZoneSlow: Out.bSlow |= Out.bCrafted; break;
        case ELDDemoEffectOp::GroundImpact: Out.ZoneRadiusCm = FMath::Max(Out.ZoneRadiusCm, ToDouble(Effect.RadiusCm)); break;
        case ELDDemoEffectOp::ContactTrap:
            Out.bTrap = true;
            Out.ZoneRadiusCm = FMath::Max(Out.ZoneRadiusCm, ToDouble(Effect.RadiusCm));
            break;
        // N4: a bag blocks a way.
        case ELDDemoEffectOp::Bag:
            Out.bObstacle = true;
            Out.ZoneRadiusCm = FMath::Max(Out.ZoneRadiusCm, ToDouble(Effect.RadiusCm));
            break;
        case ELDDemoEffectOp::Heal:
            Out.bHeal = true;
            Out.bSplitHeal |= Effect.RatioBp > 0 && Effect.DurationMs > 0;
            break;
        case ELDDemoEffectOp::Pull:
            Out.bPull = true;
            Out.bPullCentre |= Effect.bCenterOnly;
            Out.PullCm = FMath::Max(Out.PullCm, ToDouble(Effect.DistanceCm));
            break;
        case ELDDemoEffectOp::EmpowerBasic: Out.bEmpowerBasic = true; break;
        case ELDDemoEffectOp::Flop:
        case ELDDemoEffectOp::ReflectStance:
        case ELDDemoEffectOp::DisplaceResist: Out.bCounter = true; break;
        case ELDDemoEffectOp::LockBreak: Out.bEscape = true; break;
        case ELDDemoEffectOp::Swap: Out.bSwap = true; break;
        case ELDDemoEffectOp::Tether: Out.bTether = true; break;
        case ELDDemoEffectOp::DashBack: Out.bRetreat = true; break;
        case ELDDemoEffectOp::Cleanse: Out.bDispelRoot = true; break;
        case ELDDemoEffectOp::Stun: Out.bStun = true; break;
        case ELDDemoEffectOp::Shield: Out.bShield = true; break;
        case ELDDemoEffectOp::Knockback:
            Out.bKnockback = true;
            Out.KnockbackCm = FMath::Max(Out.KnockbackCm, ToDouble(Effect.DistanceCm));
            Out.WallStunMs = FMath::Max(Out.WallStunMs, Effect.ExtraDurationMs);
            break;
        case ELDDemoEffectOp::PushCrash: Out.WallStunMs = FMath::Max(Out.WallStunMs, Effect.SecondaryDurationMs); break;
        case ELDDemoEffectOp::Tape: Out.bTape = true; break;
        case ELDDemoEffectOp::Slow: Out.bSlow = true; break;
        case ELDDemoEffectOp::Dash:
            Out.bDash = true;
            Out.bDashAway |= Effect.bReverse;
            Out.RangeCm = FMath::Max(Out.RangeCm, ToDouble(Effect.DistanceCm));
            break;
        default: break;
        }
    }
}

// A ground throw's landing delay: the longest delay of its ground impacts and zones (0 when they land at the release).
int64 GroundDelayMs(const TArray<FLDDemoEffectDefinition>& Effects)
{
    int64 Out = 0;
    for (const FLDDemoEffectDefinition& Effect : Effects)
    {
        const ELDDemoEffectOp Op = Effect.GetOp();
        if (Op == ELDDemoEffectOp::GroundImpact || Op == ELDDemoEffectOp::Zone) { Out = FMath::Max<int64>(Out, Effect.DelayMs); }
    }
    return Out;
}

// The typed target and effects of the active bound to a source, read from its learned branch variant when it has one
// (a branch may change the target, element and effects, e.g. S11 3B1 adds the dash's contact damage), and for a crafted
// skill from its composed terms (EffectiveActive), so its build cards decide its control, area and element.
bool ResolveSource(const FLDOpponentSource& Source, const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog,
    FSourceShape& Out)
{
    Out = {};
    FString Error;
    if (Source.Slot == ELDOpponentSourceSlot::Dash)
    {
        // The innate dash: its reach is the authority's current read (D20 boosts included), never a local recomputation.
        Out.Mode = ELDDemoTargetMode::DirectionDash;
        Out.bDash = true;
        Out.RangeCm = double(Source.RangeCm);
        return Source.RangeCm > 0;
    }
    const FLDOpponentActive* Learned = Self.Actives.FindByPredicate([&Source](const FLDOpponentActive& Active)
        { return Active.Slot == uint8(Source.Slot) && Active.DefinitionId == Source.DefinitionId; });
    if (Learned)
    {
        FLDOpponentActiveTerms Terms;
        if (!LDOpponentPolicy::EffectiveActive(Self, *Learned, Catalog, Terms, Error)) { return false; }
        Out.Mode = Terms.Target.Mode;
        Out.RangeCm = ToDouble(Terms.Target.RangeCm);
        Out.Element = uint8(Terms.Element);
        Out.bCrafted = Terms.bCrafted;
        ReadEffects(Terms.Values.Effects, Out);
        // Modifier cards stay out of the composed values: read the own build cards on this skill.
        for (const FLDOpponentCard& Owned : Self.Cards)
        {
            if (!Owned.IsInstalled() || Owned.TargetKind != ELDCardTargetKind::Skill || Owned.TargetActive != Learned->DefinitionId) { continue; }
            const FLDDemoCardDefinition* Held = Catalog.Get().FindCard(Owned.DefinitionId);
            Out.bHeadOn |= Held && Held->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
                { return Effect.GetOp() == ELDDemoEffectOp::HeadOn; });
        }
        if (Out.Mode == ELDDemoTargetMode::DirectionProjectile)
        {
            Out.RangeCm = Source.RangeCm > 0 ? Source.RangeCm
                : LDCombatSourceRules::FlightRangeCm(Out.Mode, Terms.Values, ToDouble(Terms.Target.RangeCm));
            Out.WindupMs = Terms.WindupMs;
            Out.FlightSpeedCmPerSec = LDCombatSourceRules::FlightSpeedCmPerSec(Terms.Target, Terms.Values);
        }
        else if (Out.Mode == ELDDemoTargetMode::GroundPoint)
        {
            Out.WindupMs = Terms.WindupMs;
            Out.DelayMs = GroundDelayMs(Terms.Values.Effects);
        }
        return true;
    }
    const FLDDemoAbilityDefinition* Ability = nullptr;
    if (!Catalog.FindAbility(Source.DefinitionId, Ability, Error) || !Ability) { return false; }
    // A source the own build does not list as learned: the active's rank-1 definition.
    Out.Mode = Ability->Target.Mode;
    Out.RangeCm = ToDouble(Ability->Target.RangeCm);
    Out.Element = uint8(Ability->Element);
    ReadEffects(Ability->Values.Effects, Out);
    if (Out.Mode == ELDDemoTargetMode::DirectionProjectile)
    {
        Out.RangeCm = Source.RangeCm > 0 ? Source.RangeCm
            : LDCombatSourceRules::FlightRangeCm(Out.Mode, Ability->Values, ToDouble(Ability->Target.RangeCm));
        Out.WindupMs = Ability->WindupMs;
        Out.FlightSpeedCmPerSec = LDCombatSourceRules::FlightSpeedCmPerSec(Ability->Target, Ability->Values);
    }
    else if (Out.Mode == ELDDemoTargetMode::GroundPoint)
    {
        Out.WindupMs = Ability->WindupMs;
        Out.DelayMs = GroundDelayMs(Ability->Values.Effects);
    }
    return true;
}

struct FActivationNeed
{
    bool bProtect = false;
    bool bCleanseRoot = false;
    bool bAllowDamage = true;
    // The target is a rival spraying inside the turf: a hard control (root, stun, taunt, knockback) or a move off the turf
    // drops his spray back to its floor.
    bool bInterrupt = false;
    const FLDOpponentUnit* Target = nullptr;
    TOptional<FVector> DashDirection;
    // The target may be chased with any ready dash whose own reach lands inside attack range (ChaseDirection).
    bool bChase = false;
    // Phase 2F IsHighValueChannel: the target reads at a gate (the final's or the F3 dock, a circle of ChannelRadiusCm round
    // ChannelCentreCm): only a stun, or a push, pull or swap ForecastPush lands outside that circle, breaks it (D0), and the
    // 打断底牌 is spent on it.
    bool bChannel = false;
    FVector ChannelCentreCm = FVector::ZeroVector;
    double ChannelRadiusCm = 0;
    // 淫人王 step 2, the duel brain: the E (the heavy 王牌) is held for an opening, and the dash is kept for answers.
    bool bDuelHold = false;
    bool bDuelKeepDash = false;
    // The lock-on damage skills wait for the rival's parry to be spent (莽子, DuelHoldsLock).
    bool bDuelHoldLock = false;
    // Only this slot is asked for (a bluff).
    TOptional<ELDOpponentSourceSlot> OnlySlot;
};

struct FContext
{
    FContext(const FLDOpponentDecisionFrame& InFrame, const FLDDemoContentSnapshot& InCatalog, FLDOpponentPolicyState& InState)
        : Frame(InFrame), Self(InFrame.Self), Catalog(InCatalog), AI(InCatalog.Get().Parameters.AI), State(InState),
          Now(InFrame.Public.NowMs) {}

    const FLDOpponentDecisionFrame& Frame;
    const FLDOpponentSelf& Self;
    const FLDDemoContentSnapshot& Catalog;
    const FLDDemoAIParameters& AI;
    FLDOpponentPolicyState& State;
    const int64 Now;
    const FLDOpponentPOI* Capture = nullptr;
    double CaptureRadiusCm = 0;
    double AirdropRadiusCm = 0;
    double RecoveryRadiusCm = 0;
    double ObjectiveReachCm = 0;
    // #305: a body this close to a locker anchor stands well inside its pickup radius (EXPLORE.LockerRadiusCm / 2).
    double LockerStandCm = 0;
    double LeaderRadiusCm = 0;
    // The final turf's public centre (the capture place outside the final); CaptureRadiusCm is its radius.
    FVector TurfCentreCm = FVector::ZeroVector;
    // D26: the visible Boss and the band in which it acquires a contender (its aggro radius plus its reach).
    const FLDOpponentUnit* Boss = nullptr;
    double BossBandCm = 0;
    // Review1-C: the Boss's own attack range (a Boss this near is upon the body).
    double BossReachCm = 0;
    double AttackRangeCm = 0;
    double AcquireRadiusCm = 0;
    double VisionRadiusCm = 0;
    bool bInsideCircle = false;
    TArray<const FLDOpponentUnit*> Enemies;
    TArray<const FLDOpponentUnit*> Threats;
    // Phase 2F: the 打断底牌 kept while a rival carries the prize (set by TurfBody / EscortBody), whether a cast was held back
    // for it this decision, and the telemetry notes of this decision.
    mutable TOptional<ELDOpponentSourceSlot> Reserved;
    mutable bool bReserveHeld = false;
    mutable TArray<FLDOpponentFinalNote> Notes;
    // The slot PickActivation last released at a reading carrier as an interrupt (IsHighValueChannel), for the ChannelBreak note.
    mutable TOptional<ELDOpponentSourceSlot> ChannelBreakSlot;
    // 威胁档案: the own output on a contender (OwnRivalPerMs), evaluated once per decision.
    mutable TOptional<double> OwnRivalPerMsMemo;
    // The errands ChooseErrand weighed this decision (FLDOpponentTrace::Errands).
    mutable TArray<TPair<uint8, double>, TInlineAllocator<10>> ErrandTrace;

    bool Initialize()
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_Initialize);
        const auto& Content = Catalog.Get();
        for (const auto& POI : Frame.POIs)
        {
            if (POI.Kind == ELDOpponentPOIKind::Capture && !Capture) { Capture = &POI; }
        }
        // The final reads its turf from the public view; elsewhere the capture place and the content radius stand for it.
        const bool bTurf = Frame.Public.TurfRadiusCm > 0;
        CaptureRadiusCm = bTurf ? Frame.Public.TurfRadiusCm : ToDouble(Content.Parameters.CaptureRadiusCm);
        AirdropRadiusCm = ToDouble(Content.Parameters.AirdropPickupRadiusCm);
        RecoveryRadiusCm = ToDouble(Content.Parameters.CampClearOrbRadiusCm);
        ObjectiveReachCm = ToDouble(Content.Parameters.AI.ObjectiveReachCm);
        LockerStandCm = ToDouble(Content.Parameters.Explore.LockerRadiusCm) / 2.;
        LeaderRadiusCm = ToDouble(Content.Parameters.LeaderCircleRadiusCm);
        const FLDDemoMonsterDefinition* BossBody = Content.Monsters.FindByPredicate(
            [&Content](const FLDDemoMonsterDefinition& M) { return M.Tier == ELDDemoCampTier::Boss && M.Id == Content.Boss.Id; });
        BossBandCm = BossBody ? ToDouble(Content.Boss.AggroRadiusCm) + ToDouble(BossBody->AttackRangeCm) : 0.;
        BossReachCm = BossBody ? ToDouble(BossBody->AttackRangeCm) : 0.;
        AttackRangeCm = ToDouble(Self.Attributes.AttackRangeCm);
        VisionRadiusCm = ToDouble(Content.Parameters.VisionRadiusCm);
        if (Content.Formulas.AttackMoveAcquireRadius != ELDDemoFormula::MinVisionTwiceAttackRange
            || !(AttackRangeCm > 0) || !(VisionRadiusCm > 0) || !(CaptureRadiusCm > 0) || !(AirdropRadiusCm > 0) || !(ObjectiveReachCm > 0) || !(LockerStandCm > 0) || !(LeaderRadiusCm > 0) || !(BossBandCm > 0) || !Capture)
        {
            return false;
        }
        AcquireRadiusCm = FMath::Min(VisionRadiusCm, 2. * AttackRangeCm);
        TurfCentreCm = bTurf ? Frame.Public.TurfCentreCm : Capture->FootCm;
        bInsideCircle = FVector::Dist2D(Self.FootCm, TurfCentreCm) <= CaptureRadiusCm;
        for (const auto& Unit : Frame.Units)
        {
            if (Unit.Kind == ELDOpponentUnitKind::Contender && Unit.ContenderId != Self.ContenderId)
            {
                Enemies.Add(&Unit);
                Threats.Add(&Unit);
            }
            else if (Unit.Kind == ELDOpponentUnitKind::CampMember && Unit.MonsterId.Equals(Catalog.Get().Boss.Id, ESearchCase::CaseSensitive))
            {
                // D26: the Boss turns on anyone near it, so a seen Boss is always a threat; only a healthy AI fights it.
                Boss = &Unit;
                Threats.Add(&Unit);
            }
            else if (Unit.Kind == ELDOpponentUnitKind::CampMember && !Unit.bReturning && !State.VisitPOI.IsNone()
                && State.VisitEngagedAtMs != 0)
            {
                if (const FLDOpponentPOI* Camp = CampOf(Unit); Camp && Camp->Id == State.VisitPOI) { Threats.Add(&Unit); }
            }
        }
        return true;
    }

    // A healthy body (at least AI.HighCampEntryHPBp of its HP) contests a seen Boss instead of stepping away from it.
    bool BossFightReady() const
    {
        return Boss && Boss->HpP2.IsSet() && Boss->HpP2.GetValue() > 0 && RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.HighCampEntryHPBp);
    }

    // Members are associated with the nearest public camp of their own creature; no hidden camp table.
    // A unit's camp within one decision: the frame's places and units are fixed for the context's life, and SelectCamp
    // asks for every camp member once per candidate camp.
    mutable TMap<const FLDOpponentUnit*, const FLDOpponentPOI*> CampOfMemo;
    const FLDOpponentPOI* CampOf(const FLDOpponentUnit& Unit) const
    {
        if (const FLDOpponentPOI* const* Known = CampOfMemo.Find(&Unit)) { return *Known; }
        const FLDOpponentPOI* Found = FindCampOf(Unit);
        CampOfMemo.Add(&Unit, Found);
        return Found;
    }
    // Each camp's members in frame order, indexed once per decision (SelectCamp reads every candidate camp's members).
    mutable TMap<const FLDOpponentPOI*, TArray<const FLDOpponentUnit*>> CampMembersMemo;
    mutable bool bCampMembersIndexed = false;
    const TArray<const FLDOpponentUnit*>& MembersOf(const FLDOpponentPOI& Camp) const
    {
        if (!bCampMembersIndexed)
        {
            for (const auto& Unit : Frame.Units)
            {
                if (Unit.Kind != ELDOpponentUnitKind::CampMember) { continue; }
                if (const FLDOpponentPOI* Own = CampOf(Unit)) { CampMembersMemo.FindOrAdd(Own).Add(&Unit); }
            }
            bCampMembersIndexed = true;
        }
        static const TArray<const FLDOpponentUnit*> None;
        const TArray<const FLDOpponentUnit*>* Members = CampMembersMemo.Find(&Camp);
        return Members ? *Members : None;
    }
    // A tier's species estimates (SelectCampWith) under one reserve rule, correction and stage; the input reads the fixed self.
    struct FTierCostKey
    {
        ELDDemoCampTier Tier = ELDDemoCampTier::Low;
        bool bBehind = false;
        int64 CorrectionBp = 0;
        uint8 Stage = 0;
        bool operator==(const FTierCostKey& Other) const
        {
            return Tier == Other.Tier && bBehind == Other.bBehind && CorrectionBp == Other.CorrectionBp && Stage == Other.Stage;
        }
        friend uint32 GetTypeHash(const FTierCostKey& Key)
        {
            return HashCombineFast(HashCombineFast(GetTypeHash(uint8(Key.Tier)), GetTypeHash(Key.bBehind)),
                HashCombineFast(GetTypeHash(Key.CorrectionBp), GetTypeHash(Key.Stage)));
        }
    };
    struct FTierCost
    {
        bool bOk = true;
        int64 ClearMs = 0;
    };
    mutable TMap<FTierCostKey, FTierCost> TierCostMemo;
    const FLDOpponentPOI* FindCampOf(const FLDOpponentUnit& Unit) const
    {
        const FLDOpponentPOI* Best = nullptr;
        double BestDistance = 0;
        for (const auto& POI : Frame.POIs)
        {
            if (POI.Kind != ELDOpponentPOIKind::Camp) { continue; }
            const FLDDemoMonsterDefinition *Known=nullptr,*Seen=nullptr;
            FString LookupError;
            if(!Catalog.FindMonster(POI.MonsterId,Known,LookupError) || !Catalog.FindMonster(Unit.MonsterId,Seen,LookupError)
                || Known->Tier!=Seen->Tier){continue;}
            const double Distance = FVector::Dist2D(POI.FootCm, Unit.FootCm);
            if (!Best || Distance < BestDistance || (Distance == BestDistance && POI.Id.Compare(Best->Id) < 0))
            {
                Best = &POI;
                BestDistance = Distance;
            }
        }
        return Best;
    }

    const FLDOpponentPOI* FindPOI(FName Id) const
    {
        return Frame.POIs.FindByPredicate([Id](const FLDOpponentPOI& POI) { return POI.Id == Id; });
    }

    double Distance(const FVector& Point) const { return FVector::Dist2D(Self.FootCm, Point); }
    // D26: the public point of the current airdrop when its walk is not suppressed by failure memory, or nullptr. Review1-D:
    // like the arena's outmatch rule, a visible rival nearer to the drop whose pool is above AI.ArenaOutmatchMaxHPRatio of the
    // own takes it from a weak body, which keeps to its own errands instead of walking into that fight.
    const FLDOpponentPOI* AirdropTarget() const
    {
        const FLDOpponentPOI* Drop = Frame.Public.AirdropPOI.IsNone() ? nullptr : FindPOI(Frame.Public.AirdropPOI);
        if (!Drop || Drop->Kind != ELDOpponentPOIKind::Airdrop || !CanAttempt(PathKey(Drop->Id))) { return nullptr; }
        const double Own = Distance(Drop->FootCm);
        for (const FLDOpponentUnit* Enemy : Enemies)
        {
            if (Enemy->MaxHpP2.IsSet() && FVector::Dist2D(Enemy->FootCm, Drop->FootCm) < Own
                && double(Enemy->MaxHpP2.GetValue()) * 10000. > double(Self.MaxHpP2) * double(AI.ArenaOutmatchMaxHPBp)) { return nullptr; }
        }
        return Drop;
    }
    // B01 T04-03: the nearest camp-clear recovery orb in sight within the objective reach, for a body short of health or of
    // its resting momentum by AI.OrbDetourMissingRatio, when its walk is not suppressed; nullptr otherwise.
    const FLDOpponentPOI* RecoveryOrbTarget(bool bLimitToObjectiveReach = true) const
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_RecoveryOrbTarget);
        if (Self.HpP2 >= Self.MaxHpP2 && Self.MomentumP2 >= Self.MaxMomentumP2) { return nullptr; }
        // A healthy body leaves its errand only for an orb worth the walk (AI.OrbDetourMissingRatio); a retreat takes any.
        // Idle momentum drifts back to MOMENTUM.Start, so only the shortfall below that resting bar is worth a walk.
        if (bLimitToObjectiveReach)
        {
            const bool bHpShort = !RatioAtLeast(Self.HpP2, Self.MaxHpP2, 10000 - AI.OrbDetourMissingBp);
            const int64 RestP2 = FMath::Min(Catalog.Get().Parameters.Momentum.StartP2, Self.MaxMomentumP2);
            const bool bMomentumShort = Self.MaxMomentumP2 > 0
                && (RestP2 - Self.MomentumP2) * 10000 >= AI.OrbDetourMissingBp * Self.MaxMomentumP2;
            if (!bHpShort && !bMomentumShort) { return nullptr; }
        }
        const FLDOpponentPOI* Best = nullptr;
        for (const auto& POI : Frame.POIs)
        {
            if (POI.Kind != ELDOpponentPOIKind::RecoveryOrb
                || (bLimitToObjectiveReach && Distance(POI.FootCm) > ObjectiveReachCm) || !CanAttempt(PathKey(POI.Id))) { continue; }
            if (!Best || Distance(POI.FootCm) < Distance(Best->FootCm)) { Best = &POI; }
        }
        return Best;
    }
    // P6 spec §10.3 / Phase 2B: the public place of a live mid-field objective row (a mini_flag_* point, or the flagpole for
    // the arena) while it is announced or open, within the approved reach, for a body at the approved entry health, when its
    // walk is not suppressed; nullptr otherwise. F1's two flags: the nearer one, a flag a rival already sprays or contests
    // counting a reach farther (the two flags split the field); OutView names the row taken. The F3 escort has no fixed
    // place (EscortErrand).
    const FLDOpponentPOI* ObjectiveTarget(const FLDObjectiveView** OutView = nullptr) const
    {
        if (OutView) { *OutView = nullptr; }
        if (!RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.ObjectiveEntryHPBp)) { return nullptr; }
        const FLDOpponentPOI* Best = nullptr;
        const FLDObjectiveView* BestView = nullptr;
        double BestCost = MAX_dbl;
        for (const FLDObjectiveView& Goal : Frame.Public.Objectives)
        {
            if (Goal.Phase != ELDObjectivePhase::Announced && Goal.Phase != ELDObjectivePhase::Open) { continue; }
            const FLDOpponentPOI* Place = Goal.Kind == ELDObjectiveKind::Arena ? Capture
                : Goal.Kind == ELDObjectiveKind::MiniFlag && !Goal.AnchorId.IsNone() ? FindPOI(Goal.AnchorId) : nullptr;
            if (Place && Goal.Kind == ELDObjectiveKind::MiniFlag && Place->Kind != ELDOpponentPOIKind::MiniFlag) { Place = nullptr; }
            // The announced arena is a timed trip, not a local pickup; ChooseErrand checks arrival at the rail.
            if (!Place || (Goal.Kind != ELDObjectiveKind::Arena && Distance(Place->FootCm) > ObjectiveReachCm)
                || !CanAttempt(PathKey(Place->Id))) { continue; }
            const bool bTaken = Goal.Kind == ELDObjectiveKind::MiniFlag
                && (Goal.bContested || (Goal.Sprayer.IsValid() && Goal.Sprayer != Self.ContenderId));
            const double Cost = Goal.Kind == ELDObjectiveKind::Arena ? -1. : Distance(Place->FootCm) + (bTaken ? ObjectiveReachCm : 0.);
            if (!Best || Cost < BestCost)
            {
                Best = Place;
                BestView = &Goal;
                BestCost = Cost;
            }
        }
        if (OutView) { *OutView = BestView; }
        return Best;
    }
    // Phase 2B F2 冷区肥柜: the public cold-zone locker for a body at the objective entry health (anywhere on the map: it is
    // weighed against the arena by its rate), when its walk is not suppressed; nullptr otherwise.
    const FLDOpponentPOI* ColdLockerTarget() const
    {
        if (!RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.ObjectiveEntryHPBp)) { return nullptr; }
        return Frame.POIs.FindByPredicate([this](const FLDOpponentPOI& POI)
            { return POI.Kind == ELDOpponentPOIKind::Locker && POI.bColdLocker && CanAttempt(PathKey(POI.Id)); });
    }
    // Phase 2B F3: the open escort row, nullptr when none runs.
    const FLDObjectiveView* OpenEscort() const
    {
        return Frame.Public.Objectives.FindByPredicate([](const FLDObjectiveView& Goal)
            { return Goal.Kind == ELDObjectiveKind::Escort && Goal.Phase == ELDObjectivePhase::Open; });
    }
    // #305 spec §11.3: the nearest seen, unopened locker within the objective reach for a body at the objective entry
    // health, when its walk is not suppressed; nullptr otherwise.
    const FLDOpponentPOI* LockerTarget() const
    {
        if (!RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.ObjectiveEntryHPBp)) { return nullptr; }
        const FLDOpponentPOI* Best = nullptr;
        for (const auto& POI : Frame.POIs)
        {
            // A live walk to the locker keeps it: a path round a ramp can lead out of the straight-line reach first, and
            // dropping it there flips the body between the locker and its next goal at every decision.
            const bool bWalking = Frame.Order.IsLive() && Frame.Order.Kind == ELDOpponentOrderKind::MoveGround && Frame.Order.POI == POI.Id;
            if (POI.Kind != ELDOpponentPOIKind::Locker || POI.bColdLocker || (!bWalking && Distance(POI.FootCm) > ObjectiveReachCm)
                || !CanAttempt(PathKey(POI.Id))) { continue; }
            if (!Best || Distance(POI.FootCm) < Distance(Best->FootCm)) { Best = &POI; }
        }
        return Best;
    }
    // #305 spec §11.3: the visible second-hand dealer within the objective reach for a body at the objective entry health.
    const FLDOpponentUnit* DealerTarget() const
    {
        if (!RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.ObjectiveEntryHPBp)) { return nullptr; }
        return Frame.Units.FindByPredicate([this](const FLDOpponentUnit& Unit)
            { return Unit.bPeddler && Unit.HpP2.IsSet() && Unit.HpP2.GetValue() > 0 && Distance(Unit.FootCm) <= ObjectiveReachCm; });
    }
    // D27: the public place nearest the centre of another contender's 上热搜 circle, inside that circle, when its walk
    // is not suppressed; a seen leader is then engaged by the ordinary engage branch. Only for a body at the notice's
    // minimum level with high-camp entry health.
    const FLDOpponentPOI* LeaderHuntTarget() const
    {
        if (!Frame.Public.Leader.IsValid() || Frame.Public.Leader == Self.ContenderId
            || Self.Level < Catalog.Get().Parameters.LeaderMinLevel || !RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.HighCampEntryHPBp)
            // A leader too far above this body's level is left alone (its level is public with the notice).
            || int64(Frame.Public.LeaderLevel) > int64(Self.Level) + AI.LeaderHuntMaxLevelGap)
        {
            return nullptr;
        }
        const FVector& Centre = Frame.Public.LeaderCircleCentreCm;
        // An arrival without the leader in sight is remembered in the visit memory, so neither that place nor any other
        // place reached recently is ordered again while the next one is walked to (no turnback, no repeated orders).
        if (Frame.Order.Kind == ELDOpponentOrderKind::MoveGround && Frame.Order.Status == ELDOpponentOrderStatus::Completed)
        {
            const FLDOpponentPOI* Reached = Frame.POIs.FindByPredicate([this](const FLDOpponentPOI& P) { return P.Id == Frame.Order.POI; });
            if (Reached && FVector::Dist2D(Reached->FootCm, Centre) <= LeaderRadiusCm) { RecordVisit(Reached->Id); }
        }
        const FLDOpponentPOI* Best = nullptr;
        for (const auto& POI : Frame.POIs)
        {
            if (RecentlyVisited(POI.Id) || !CanAttempt(PathKey(POI.Id))
                || FVector::Dist2D(POI.FootCm, Centre) > LeaderRadiusCm) { continue; }
            const double Distance = FVector::Dist2D(POI.FootCm, Centre);
            if (!Best || Distance < FVector::Dist2D(Best->FootCm, Centre)
                || (Distance == FVector::Dist2D(Best->FootCm, Centre) && POI.Id.Compare(Best->Id) < 0)) { Best = &POI; }
        }
        return Best;
    }
    bool Rooted() const { return Self.MoveBlockedUntilMs > Now; }
    bool NeedProtection() const { return !Threats.IsEmpty() && !RatioAtLeast(Self.HpP2, Self.MaxHpP2, AI.ResumeFarmHPBp); }

    uint64 Print(ELDOpponentFailure Category) const { return LDOpponentPolicy::Fingerprint(Category, Self); }
    bool CanAttempt(const FLDOpponentRetryKey& Key) const { return State.Failures.CanAttempt(Key, Print(Key.Category), Now); }
    // #160: refused walks from this standing point hold every new walk, whatever its goal.
    bool CanWalk() const { return CanAttempt(WalkKey()); }
    static FLDOpponentRetryKey WalkKey() { FLDOpponentRetryKey Key; Key.Category = ELDOpponentFailure::Walk; return Key; }
    bool Suppressed(const FLDOpponentRetryKey& Key) const { return State.Failures.IsSuppressed(Key, Print(Key.Category)); }
    static FLDOpponentRetryKey PathKey(FName POI) { FLDOpponentRetryKey Key; Key.Category = ELDOpponentFailure::Path; Key.POI = POI; return Key; }
    static FLDOpponentRetryKey EngagementKey(FName POI, const FGuid& Target)
    {
        FLDOpponentRetryKey Key;
        Key.Category = ELDOpponentFailure::Engagement;
        Key.POI = POI;
        Key.Target = Target;
        return Key;
    }

    int64 VisitedAt(FName POI) const
    {
        const auto* Visit = State.Visits.FindByPredicate([POI](const FLDOpponentVisit& V) { return V.POI == POI; });
        return Visit ? Visit->VisitedAtMs : 0;
    }

    void RecordVisit(FName POI) const
    {
        if (auto* Visit = State.Visits.FindByPredicate([POI](const FLDOpponentVisit& V) { return V.POI == POI; }))
        {
            Visit->VisitedAtMs = Now;
            return;
        }
        // Bounded by the static public POI set of the approved map.
        if (State.Visits.Num() < Frame.POIs.Num()) { State.Visits.Add(FLDOpponentVisit{POI, Now}); }
    }

    bool RecentlyVisited(FName POI) const
    {
        const int64 At = VisitedAt(POI);
        return At != 0 && Now - At < AI.ExploreRevisitIntervalMs;
    }
};

void ForgetTarget(FLDOpponentPolicyState& State)
{
    State.TargetHandle.Invalidate();
    State.TargetEpoch = 0;
    State.TargetEngagedAtMs = 0;
}

// A contender engagement keeps its own target and budget when a camp visit ends.
void EndVisit(FLDOpponentPolicyState& State, bool bForgetTarget = true)
{
    State.VisitPOI = NAME_None;
    State.VisitEngagedAtMs = 0;
    if (bForgetTarget) { ForgetTarget(State); }
}

void ForgetBody(FLDOpponentPolicyState& State)
{
    EndVisit(State);
    State.ExplorePOI = NAME_None;
    State.RetreatPOI = NAME_None;
    State.bEscapingBoss = false;
    State.bRecovering = false;
    State.bRecoverFarm = false;
    State.PickupPOI = NAME_None;
    State.StepUntilMs = 0;
    State.bStepOut = false;
    State.FinalHoldSinceMs = -1;
    // The dossiers outlive the body; only the health sample belongs to it.
    State.ThreatHpP2 = -1;
    State.ThreatHpAtMs = -1;
}

// 威胁档案: the chance to win a straight fight against Unit (defined with the errand values below).
double ThreatWin(const FContext& C, const FLDOpponentUnit& Unit);
// False when a DEV A/B seat plays without Tactic (FLDOpponentSelf::TacticsOff).
bool Smart(const FContext& C, uint32 Tactic) { return (C.Self.TacticsOff & Tactic) == 0; }
// 战斗个性: the thresholds this seat plays by (Balanced with the tactic off).
LDOpponentPolicy::FLDOpponentPersonaTerms Persona(const FContext& C)
{
    return LDOpponentPolicy::PersonaTerms(Smart(C, LDOpponentTactic::Persona) ? C.Self.Persona : ELDOpponentPersona::Balanced);
}

bool UnitBefore(const FContext& C, const FLDOpponentUnit& A, const FLDOpponentUnit& B)
{
    const bool bAHp = A.HpP2.IsSet(), bBHp = B.HpP2.IsSet();
    if (bAHp != bBHp) { return bAHp; }
    if (bAHp && A.HpP2.GetValue() != B.HpP2.GetValue()) { return A.HpP2.GetValue() < B.HpP2.GetValue(); }
    const double DA = C.Distance(A.FootCm), DB = C.Distance(B.FootCm);
    if (DA != DB) { return DA < DB; }
    return A.Handle < B.Handle;
}

bool IsCurrentTarget(const FContext& C, const FLDOpponentUnit& Unit)
{
    return C.State.TargetHandle.IsValid() && Unit.Handle == C.State.TargetHandle && Unit.Epoch == C.State.TargetEpoch;
}

void Engage(const FContext& C, const FLDOpponentUnit& Unit)
{
    if (!IsCurrentTarget(C, Unit))
    {
        C.State.TargetHandle = Unit.Handle;
        C.State.TargetEpoch = Unit.Epoch;
        C.State.TargetEngagedAtMs = C.Now;
    }
}

FLDOpponentBodyIntent MoveTo(const FContext& C, const FLDOpponentPOI& POI)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_MoveTo);
    FLDOpponentBodyIntent Body;
    Body.POI = POI.Id;
    Body.Key = FContext::PathKey(POI.Id);
    const auto& Order = C.Frame.Order;
    Body.Kind = Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == POI.Id ? EBody::Keep
        : EBody::MoveGround;
    // A body whose walks are refused where it stands keeps what it has instead of trying the next place at once (#160).
    if (Body.Kind != EBody::Keep && !C.CanWalk()) { Body.Kind = Order.IsLive() ? EBody::Keep : EBody::None; }
    return Body;
}

bool HandleSuppressed(const FContext& C, const FLDOpponentUnit& Unit)
{
    return C.Suppressed(FContext::EngagementKey(NAME_None, Unit.Handle));
}

FLDOpponentBodyIntent Halt(const FContext& C)
{
    FLDOpponentBodyIntent Body;
    Body.Kind = C.Frame.Order.IsLive() ? EBody::Stop : EBody::None;
    return Body;
}

// A pickup point (a D26 drop, a #305 locker): near its middle the body stops; inside its pickup radius it lets a live
// walk to the point finish but never orders a new one, and stops any walk elsewhere. A crowded or kept-clear point ends
// every walk where the body already stands, and re-ordering it there loops a request at every decision.
FLDOpponentBodyIntent ApproachPickup(const FContext& C, const FLDOpponentPOI& Drop, double RadiusCm)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_ApproachPickup);
    const double Distance = C.Distance(Drop.FootCm);
    if (Distance * 2. <= RadiusCm) { return Halt(C); }
    const auto& Order = C.Frame.Order;
    // A walk to this point that already completed got as near as navigation gets (a point off the navmesh, or kept
    // clear): ordering it again completes at once, every decision. Only a body pushed well away walks back.
    const bool bArrivedShort = Order.Kind == ELDOpponentOrderKind::MoveGround && Order.Status == ELDOpponentOrderStatus::Completed
        && Order.POI == Drop.Id && Distance <= RadiusCm * 2.;
    if (Distance > RadiusCm && !bArrivedShort) { return MoveTo(C, Drop); }
    // Whether walking is held or not, only a live walk to this drop is kept.
    if (!(Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == Drop.Id)) { return Halt(C); }
    FLDOpponentBodyIntent Keep;
    Keep.Kind = EBody::Keep;
    Keep.POI = Drop.Id;
    Keep.Key = FContext::PathKey(Drop.Id);
    return Keep;
}

// An orb placed off the navmesh ends its walk short of the claim radius, so it is never claimed from there and the
// body would halt beside it for the rest of the field. Its walk is suppressed and true returned so another goal is chosen.
bool DropUnreachableOrb(const FContext& C, const FLDOpponentPOI& Orb)
{
    const auto& Order = C.Frame.Order;
    if (Order.Kind != ELDOpponentOrderKind::MoveGround || Order.Status != ELDOpponentOrderStatus::Completed
        || Order.POI != Orb.Id || C.Distance(Orb.FootCm) <= C.RecoveryRadiusCm) { return false; }
    C.State.Failures.Suppress(FContext::PathKey(Orb.Id), C.Print(ELDOpponentFailure::Path));
    return true;
}

// Keeps any live order without sending anything new.
FLDOpponentBodyIntent Hold(const FContext& C)
{
    FLDOpponentBodyIntent Body;
    Body.Kind = C.Frame.Order.IsLive() ? EBody::Keep : EBody::None;
    return Body;
}

// A refused attack on this handle waits out its backoff instead of re-sending every decision. Meanwhile the
// body keeps its current order: stopping would only end useful motion toward the same fight.
FLDOpponentBodyIntent AttackBody(const FContext& C, const FLDOpponentUnit& Unit)
{
    FLDOpponentBodyIntent Body;
    Body.Handle = Unit.Handle;
    Body.Epoch = Unit.Epoch;
    Body.Key = FContext::EngagementKey(NAME_None, Unit.Handle);
    const auto& Order = C.Frame.Order;
    if (Order.IsLive() && Order.Kind == ELDOpponentOrderKind::AttackUnit && Order.Handle == Unit.Handle
        && Order.Epoch == Unit.Epoch)
    {
        Body.Kind = EBody::Keep;
        return Body;
    }
    // A target already in reach is struck where the body stands; only a chase needs the body's walking (#160).
    const bool bInReach = C.Distance(Unit.FootCm) <= C.AttackRangeCm;
    if (!C.CanAttempt(Body.Key) || (!bInReach && !C.CanWalk())) { return Hold(C); }
    Body.Kind = EBody::AttackUnit;
    return Body;
}

// Chase (D19): a ready dash of reach Reach closes on a target that keeps more than half that reach beyond attack range
// but is no further than one reach beyond it, so the landing is inside attack range.
TOptional<FVector> ChaseDirection(const FContext& C, const FLDOpponentUnit& Target, double Reach)
{
    if (!(Reach > 0)) { return {}; }
    const double Gap = C.Distance(Target.FootCm);
    if (Gap <= C.AttackRangeCm + .5 * Reach || Gap > C.AttackRangeCm + Reach) { return {}; }
    const FVector Toward = (Target.FootCm - C.Self.FootCm).GetSafeNormal2D();
    return Toward.IsNearlyZero() ? TOptional<FVector>() : TOptional<FVector>(Toward);
}

// 淫人王 step 2, predictable_route (钉哥): with the rival holding the ring's middle it aims at his foot, never ahead of him.
bool DuelAimsFlat(const FContext& C, const FLDOpponentUnit& Target)
{
    const FLDOpponentDuel& Duel = C.Self.Duel;
    return Duel.bOn && Duel.Flaw == ELDOpponentDuelFlaw::PredictableRoute && Duel.RingRadiusCm > 0
        && FVector::Dist2D(Target.FootCm, Duel.RingCentreCm) <= LDOpponentPolicy::DuelMiddleCm;
}

// 淫人王: a skill's own movement never carries a duelist out of the ring once the rails are down (before that they hold it).
// A ground point is pulled in to stay inside; false when a dash card would end past the edge.
bool DuelStaysIn(const FContext& C, const FSourceShape& Shape, FLDOpponentBodyIntent& Body)
{
    const FLDOpponentDuel& Duel = C.Self.Duel;
    if (!Duel.bOn || !Duel.bRailsDown || !(Duel.RingRadiusCm > 0)) { return true; }
    const double Inside = FMath::Max(Duel.RingRadiusCm - 60., 0.);
    if (Body.TargetMode == ELDDemoTargetMode::GroundPoint)
    {
        const FVector Out = Body.Point - Duel.RingCentreCm;
        if (Out.Size2D() > Inside)
        {
            const FVector Way = Out.GetSafeNormal2D();
            Body.Point = FVector(Duel.RingCentreCm.X + Way.X * Inside, Duel.RingCentreCm.Y + Way.Y * Inside, Body.Point.Z);
        }
        return true;
    }
    if (!Shape.bDash || Body.Direction.IsNearlyZero()) { return true; }
    const double Reach = FMath::Min(Shape.RangeCm > 0 ? Shape.RangeCm : 300., 400.);
    const FVector End = C.Self.FootCm + Body.Direction.GetSafeNormal2D() * (Shape.bDashAway ? -Reach : Reach);
    return FVector::Dist2D(End, Duel.RingCentreCm) <= Inside;
}

// Lead aim: a directional flight goes toward where its target will be when the flight reaches it (the velocity its own
// sightings of the target show, LDOpponentPolicy::SightedVelocity); every other shape, a still or newly seen target, at its foot.
FVector AimAt(const FContext& C, const FSourceShape& Shape, const FLDOpponentUnit& Target)
{
    const FVector Foot = (Target.FootCm - C.Self.FootCm).GetSafeNormal2D();
    if (Shape.Mode != ELDDemoTargetMode::DirectionProjectile) { return Foot; }
    const FVector Velocity = LDOpponentPolicy::SightedVelocity(C.State, Target);
    if (Velocity.IsNearlyZero() || DuelAimsFlat(C, Target)) { return Foot; }
    // 淫人王 step 2: a brawl's directional flights all leave at DUEL.ProjectileSpeed (LDCombatDuel::ShapeRelease).
    const FLDBrawlCombat& Duel = C.Catalog.Get().Combat;
    const double FlightSpeed = Duel.bProjectile ? Duel.ProjectileSpeedCmPerSec : Shape.FlightSpeedCmPerSec;
    const FVector Led = (LDOpponentPolicy::LeadPoint(C.Self.FootCm, Target.FootCm, Velocity, Shape.WindupMs, FlightSpeed)
        - C.Self.FootCm).GetSafeNormal2D();
    return Led.IsNearlyZero() ? Foot : Led;
}

// B01 M-12: the own Q/W/E source the auto-empower host is while the experiment runs (none for the basic, D or off).
TOptional<ELDOpponentSourceSlot> EmpowerHostSlot(const FLDOpponentSelf& Self)
{
    if (Self.EmpowerThresholdP2 <= 0) { return {}; }
    switch (Self.EmpowerHost)
    {
    case ELDCombatEntry::Q: return ELDOpponentSourceSlot::Q;
    case ELDCombatEntry::W: return ELDOpponentSourceSlot::W;
    case ELDCombatEntry::E: return ELDOpponentSourceSlot::E;
    default: return {};
    }
}

// The ground point a cast of Shape takes against Target, inside its range from the own foot. Like AimAt, a moving target is
// led: its foot plus its sighted velocity times the throw's windup and landing delay (LeadPoint, no flight), the point
// clamped to the range:
//   a bag (obstacle) blocks a way instead of landing on a body: between the own body and the target while the AI protects
//   itself (a chaser), otherwise just beyond the target on its way away from the AI (its escape line);
//   a contact trap goes on the approach path, halfway between the two bodies;
//   an area or impact lands on the mean foot of the target and the bodies of its kind within the area around it.
FVector GroundAim(const FContext& C, const FSourceShape& Shape, const FLDOpponentUnit& Target, bool bProtect)
{
    const FVector From = C.Self.FootCm;
    const FVector Velocity = LDOpponentPolicy::SightedVelocity(C.State, Target);
    // 淫人王 step 2: a brawl's ground impacts land at least DUEL.GroundDelaySec after their release.
    const FLDBrawlCombat& Duel = C.Catalog.Get().Combat;
    const int64 DelayMs = Duel.bGroundDelay ? FMath::Max<int64>(Shape.DelayMs, Duel.GroundDelayMs) : Shape.DelayMs;
    const FVector Lead = Velocity.IsNearlyZero() || DuelAimsFlat(C, Target) ? FVector::ZeroVector
        : LDOpponentPolicy::LeadPoint(From, Target.FootCm, Velocity, Shape.WindupMs + DelayMs, 0.) - Target.FootCm;
    const FVector Foot = Target.FootCm + Lead;
    const auto Clamp = [&](const FVector& Point)
    {
        const FVector Offset = Point - From;
        const FVector Way = Offset.GetSafeNormal2D();
        return Offset.Size2D() <= Shape.RangeCm || Way.IsNearlyZero() ? Point : From + Way * Shape.RangeCm;
    };
    // A fixed skill keeps its approved aim: centred on the target's public foot (led).
    if (!Shape.bCrafted) { return Clamp(Foot); }
    const FVector Toward = (Foot - From).GetSafeNormal2D();
    const double Gap = FVector::Dist2D(From, Foot);
    if (!Toward.IsNearlyZero() && Shape.bObstacle)
    {
        return Clamp(bProtect ? From + Toward * (.5 * Gap) : Foot + Toward * FMath::Max(Shape.ZoneRadiusCm, 1.));
    }
    if (!Toward.IsNearlyZero() && Shape.bTrap) { return Clamp(From + Toward * (.5 * Gap)); }
    FVector Sum = Target.FootCm;
    int32 Count = 1;
    for (const FLDOpponentUnit& Unit : C.Frame.Units)
    {
        if (Unit.Handle == Target.Handle || Unit.Kind != Target.Kind
            || FVector::Dist2D(Unit.FootCm, Target.FootCm) > Shape.ZoneRadiusCm) { continue; }
        Sum += Unit.FootCm;
        ++Count;
    }
    const FVector Mean = Sum / double(Count);
    // The mean only when the target itself is still inside the area there.
    const FVector Centre = FVector::Dist2D(Mean, Target.FootCm) <= Shape.ZoneRadiusCm && (Mean - From).Size2D() <= Shape.RangeCm
        ? Mean : Target.FootCm;
    return Clamp(Centre + Lead);
}

// A visible enemy telegraph about to land on the own foot: a burst a shield answers.
bool IncomingBurst(const FContext& C)
{
    constexpr int64 BurstLeadMs = 1000;
    return C.Frame.Warnings.ContainsByPredicate([&C](const FLDOpponentWarning& Warning)
        { return Warning.RemainingMs <= BurstLeadMs && LDOpponentPolicy::WarningCovers(Warning, C.Self.FootCm); });
}

// §6.3 fixed order: self-protection, mobility, control, damage; basic attacks stay with the order. With OutCloseInCm, a
// ready damaging cast the target stands just beyond (inside basic-attack reach, outside the cast's) reports the gap to step
// in to instead of being skipped.
FLDGroundState GroundShape(const FLDObservedGroundState& View);

// Whether Foot stands inside a public ground in sight: an enemy one (bEnemy) or one no enemy owns.
bool InGround(const FContext& C, const FVector& Foot, bool bEnemy)
{
    return C.Frame.Grounds.ContainsByPredicate([&](const FLDOpponentGround& Ground)
        { return Ground.bEnemy == bEnemy && LDCombatElements::GroundContains(GroundShape(Ground.View), Foot); });
}

// Phase 2F: the 打断底牌 is released for any use once the own health falls below AI.ReserveReleaseHPRatio, or against a target
// whose visible health is at most AI.ReserveExecuteHPRatio of its maximum (a kill is worth more than the read).
bool ReserveReleased(const FContext& C, const FLDOpponentUnit* Target)
{
    if (!RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, C.AI.ReserveReleaseHPBp)) { return true; }
    return Target && Target->HpP2.IsSet() && Target->MaxHpP2.IsSet() && Target->MaxHpP2.GetValue() > 0
        && !RatioAtLeast(Target->HpP2.GetValue(), Target->MaxHpP2.GetValue(), C.AI.ReserveExecuteHPBp + 1);
}

// Phase 2F IsHighValueChannel's break test (D0): a stun breaks the read (盾在人在 is the target's hidden build, so it is
// tried); a push, a pull or a swap only when it lands the target outside the gate (ForecastPush: the target's resistance
// unknown, so the rules' floor; a static wall behind him stops it and only an upgraded push turns that wall into a stun).
bool ChannelBreaks(const FContext& C, const FSourceShape& Shape, const FActivationNeed& Need)
{
    if (!Need.Target) { return false; }
    if (Shape.bStun) { return true; }
    const FVector Foot = Need.Target->FootCm;
    const FLDDemoContentParameters& P = C.Catalog.Get().Parameters;
    if (Shape.bKnockback && Shape.KnockbackCm > 0)
    {
        const FVector Away = (Foot - C.Self.FootCm).GetSafeNormal2D();
        if (!Away.IsNearlyZero() && LDOpponentPolicy::ForecastPush(P.Grammar, Foot, Away, Shape.KnockbackCm, {}, Need.Target->WallBehindCm,
            Shape.WallStunMs, Need.ChannelCentreCm, Need.ChannelRadiusCm).Breaks()) { return true; }
    }
    if (Shape.bCrafted && Shape.bPull && !Shape.bPullCentre && Shape.PullCm > 0)
    {
        // A pull stops short of the caster (two bodies' radii).
        const FVector Toward = (C.Self.FootCm - Foot).GetSafeNormal2D();
        const double Room = FMath::Max(0., C.Distance(Foot) - 2. * ToDouble(P.CollisionRadiusCm));
        if (!Toward.IsNearlyZero() && LDOpponentPolicy::ForecastPush(P.Grammar, Foot, Toward, FMath::Min(Shape.PullCm, Room), {}, {}, 0,
            Need.ChannelCentreCm, Need.ChannelRadiusCm).Breaks()) { return true; }
    }
    // A swap puts him where the caster stands.
    return Shape.bCrafted && Shape.bSwap && FVector::Dist2D(C.Self.FootCm, Need.ChannelCentreCm) > Need.ChannelRadiusCm;
}

TOptional<FLDOpponentBodyIntent> PickActivation(const FContext& C, const FActivationNeed& Need, double* OutCloseInCm = nullptr)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_PickActivation);
    if (C.Self.bChanneling) { return {}; }
    ELDOpponentSourceSlot Fixed[] = {
        ELDOpponentSourceSlot::Q, ELDOpponentSourceSlot::W, ELDOpponentSourceSlot::E, ELDOpponentSourceSlot::Dash};
    // B01 M-12: below the empower threshold a ready host skill is kept for the empowered cast for up to EmpowerHoldMaxMs
    // (only self-protection may use it meanwhile); at the threshold it goes first. Out of combat the bar settles below the
    // threshold, so a hold without that limit would never end a lull.
    const TOptional<ELDOpponentSourceSlot> Host = EmpowerHostSlot(C.Self);
    const bool bHostArmed = Host.IsSet() && C.Self.MomentumP2 >= C.Self.EmpowerThresholdP2;
    const FLDOpponentSource* HostSource = Host.IsSet()
        ? C.Self.Sources.FindByPredicate([&Host](const FLDOpponentSource& S) { return S.Slot == Host.GetValue(); }) : nullptr;
    if (!HostSource || !HostSource->bReady || bHostArmed) { C.State.EmpowerHoldSinceMs = -1; }
    else if (C.State.EmpowerHoldSinceMs < 0) { C.State.EmpowerHoldSinceMs = C.Now; }
    const bool bHostKept = C.State.EmpowerHoldSinceMs >= 0 && C.Now - C.State.EmpowerHoldSinceMs < LDOpponentPolicy::EmpowerHoldMaxMs;
    if (bHostArmed)
    {
        int32 At = 0;
        while (At < UE_ARRAY_COUNT(Fixed) && Fixed[At] != Host.GetValue()) { ++At; }
        for (int32 Index = FMath::Min<int32>(At, UE_ARRAY_COUNT(Fixed) - 1); Index > 0; --Index) { Swap(Fixed[Index], Fixed[Index - 1]); }
    }
    // Spec §13 element and reaction choice: among damaging skills, one whose element reacts with the element the target
    // visibly holds goes first, then one that lays an element on a clean target; otherwise the fixed order.
    TArray<ELDOpponentSourceSlot, TInlineAllocator<4>> Ordered(Fixed, UE_ARRAY_COUNT(Fixed));
    // The area skills that wait this decision for a ready centre pull (it goes first and gathers the bodies they then hit).
    TArray<ELDOpponentSourceSlot, TInlineAllocator<4>> AreaWaits;
    if (Need.Target)
    {
        const auto Score = [&C, &Need](ELDOpponentSourceSlot Slot)
        {
            const auto* Source = C.Self.Sources.FindByPredicate([Slot](const FLDOpponentSource& S) { return S.Slot == Slot; });
            FSourceShape Shape;
            if (!Source || !ResolveSource(*Source, C.Self, C.Catalog, Shape) || Shape.Element == 0) { return 0; }
            const ELDCombatElement Held = static_cast<ELDCombatElement>(Need.Target->HeldElement);
            if (LDCombatElements::ReactionOf(Held, static_cast<ELDCombatElement>(Shape.Element)) != ELDCombatReaction::None) { return 2; }
            return Held == ELDCombatElement::None ? 1 : 0;
        };
        Ordered.StableSort([&Score](ELDOpponentSourceSlot A, ELDOpponentSourceSlot B) { return Score(A) > Score(B); });
        // A pull toward the centre goes before the own area skill when both are up: it gathers the bodies the area then hits.
        const auto Usable = [&C](ELDOpponentSourceSlot Slot, FSourceShape& Shape)
        {
            const auto* Source = C.Self.Sources.FindByPredicate([Slot](const FLDOpponentSource& S) { return S.Slot == Slot; });
            return Source && Source->bReady && Source->MomentumCostP2 <= C.Self.MomentumP2 && ResolveSource(*Source, C.Self, C.Catalog, Shape);
        };
        for (const ELDOpponentSourceSlot Puller : Fixed)
        {
            FSourceShape Pull;
            FLDOpponentRetryKey PullKey;
            PullKey.Category = ELDOpponentFailure::Activation;
            PullKey.Slot = uint8(Puller);
            if (!Usable(Puller, Pull) || !Pull.bCrafted || !Pull.bPullCentre || !Pull.bDamage || C.Distance(Need.Target->FootCm) > Pull.RangeCm
                || !C.CanAttempt(PullKey)) { continue; }
            for (const ELDOpponentSourceSlot Other : Fixed)
            {
                FSourceShape Area;
                if (Other != Puller && Usable(Other, Area) && Area.bDamage && (Area.ZoneRadiusCm > 0 || Area.AreaRadiusCm > 0))
                { AreaWaits.Add(Other); }
            }
            if (!AreaWaits.IsEmpty())
            {
                Ordered.Remove(Puller);
                Ordered.Insert(Puller, 0);
            }
            break;
        }
    }
    if (bHostArmed)
    {
        Ordered.Remove(Host.GetValue());
        Ordered.Insert(Host.GetValue(), 0);
    }
    // blink_back: a protecting body with a rival contender within attack reach presses an open window's key again and dashes
    // back to what that release left. The press is aimed like the cast (the authority turns it into the blink).
    if (Need.bProtect && Need.Target && Need.Target->Kind == ELDOpponentUnitKind::Contender
        && C.Distance(Need.Target->FootCm) <= C.AttackRangeCm)
    {
        for (const ELDOpponentSourceSlot Slot : Fixed)
        {
            const auto* Source = C.Self.Sources.FindByPredicate([Slot](const FLDOpponentSource& S) { return S.Slot == Slot; });
            FSourceShape Shape;
            if (!Source || !Source->bBlinkBack || !ResolveSource(*Source, C.Self, C.Catalog, Shape)) { continue; }
            FLDOpponentBodyIntent Body;
            Body.Kind = EBody::Activate;
            Body.Source = Slot;
            Body.TargetMode = Shape.Mode;
            Body.Key.Category = ELDOpponentFailure::Activation;
            Body.Key.Slot = uint8(Slot);
            Body.Key.Target = Need.Target->Handle;
            const FVector Toward = (Need.Target->FootCm - C.Self.FootCm).GetSafeNormal2D();
            if (Shape.Mode == ELDDemoTargetMode::Unit) { Body.Handle = Need.Target->Handle; Body.Epoch = Need.Target->Epoch; }
            else if (Shape.Mode == ELDDemoTargetMode::GroundPoint) { Body.Point = Need.Target->FootCm; }
            else if (Shape.Mode != ELDDemoTargetMode::Self)
            {
                if (Toward.IsNearlyZero()) { continue; }
                Body.Direction = Toward;
            }
            if (C.CanAttempt(Body.Key)) { return Body; }
        }
    }
    for (int32 Tier = 0; Tier < 5; ++Tier)
    {
        for (const ELDOpponentSourceSlot Slot : (Tier == 3 ? TConstArrayView<ELDOpponentSourceSlot>(Ordered) : TConstArrayView<ELDOpponentSourceSlot>(Fixed)))
        {
            const auto* Source = C.Self.Sources.FindByPredicate([Slot](const FLDOpponentSource& S) { return S.Slot == Slot; });
            FSourceShape Shape;
            if (!Source || !Source->bReady || !ResolveSource(*Source, C.Self, C.Catalog, Shape)) { continue; }
            // A release the bar cannot pay now is never asked for (a crafted skill's build cards raise its cost).
            if (Source->MomentumCostP2 > C.Self.MomentumP2) { continue; }
            if (Tier != 0 && bHostKept && Slot == Host.GetValue()) { continue; }
            if (Need.bDuelKeepDash && Slot == ELDOpponentSourceSlot::Dash) { continue; }
            if (Need.OnlySlot.IsSet() && Slot != Need.OnlySlot.GetValue()) { continue; }
            if (Need.bDuelHold && Tier != 0 && Slot == ELDOpponentSourceSlot::E) { continue; }
            if (Need.bDuelHoldLock && Tier != 0 && Shape.Mode == ELDDemoTargetMode::Unit && Shape.bDamage) { continue; }
            // 技能不要钱: a low body stops paying health for Q/W/E.
            if (C.Frame.Public.HasDaily(ELDDailyModifier::FreeSkills) && Slot != ELDOpponentSourceSlot::Dash
                && !RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, LDOpponentPolicy::FreeSkillStopHPBp)) { continue; }
            if ((Tier == 2 || Tier == 3) && AreaWaits.Contains(Slot)) { continue; }
            FLDOpponentRetryKey Key;
            Key.Category = ELDOpponentFailure::Activation;
            Key.Slot = uint8(Slot);
            const bool bTargetInRange = Need.Target && C.Distance(Need.Target->FootCm) <= Shape.RangeCm;
            FLDOpponentBodyIntent Body;
            Body.Kind = EBody::Activate;
            Body.Source = Slot;
            Body.TargetMode = Shape.Mode;
            bool bUse = false;
            switch (Tier)
            {
            case 0:
            {
                bUse = Shape.Mode == ELDDemoTargetMode::Self
                    && ((Shape.bShield && Need.bProtect) || (Shape.bDispelRoot && Need.bCleanseRoot));
                // A crafted shield or heal lands on the caster at the release, whatever the delivery: it is spent on
                // defence (low health under threat; a shield also against a telegraph about to land), never just because
                // it is ready. A delivery that needs a target is released at the threat it protects against.
                // A crafted counter answers a rival contender closing in or a telegraph about to land; an escape and a cleanse
                // answer the same need as a shield.
                const bool bCounterNow = Shape.bCounter && Need.Target && Need.Target->Kind == ELDOpponentUnitKind::Contender
                    && (IncomingBurst(C) || C.Distance(Need.Target->FootCm) <= C.AttackRangeCm);
                const bool bEscapeNow = Shape.bEscape && Need.bProtect && Need.Target && C.Distance(Need.Target->FootCm) <= C.AttackRangeCm;
                // A dash back hits the rival closing in and carries the caster away from him; a swap out of an enemy ground
                // leaves the rival standing in it.
                const bool bContender = Need.Target && Need.Target->Kind == ELDOpponentUnitKind::Contender;
                const bool bRetreatNow = Shape.bRetreat && Need.bProtect && bContender && C.Distance(Need.Target->FootCm) <= C.AttackRangeCm;
                const bool bSwapOut = Shape.bSwap && bContender && InGround(C, C.Self.FootCm, true) && !InGround(C, Need.Target->FootCm, true);
                // Phase 2E: a split heal waits until no rival contender stands in basic reach (its hit would break the rest);
                // a head-on skill meets a rival whose telegraph is about to land (it doubles on a body in its windup).
                const bool bMendBlocked = Shape.bSplitHeal && bContender && C.Distance(Need.Target->FootCm) <= C.AttackRangeCm;
                const bool bHeadOnNow = Shape.bHeadOn && Need.bAllowDamage && bContender && bTargetInRange && IncomingBurst(C);
                if (!bUse && Shape.bCrafted && (((Shape.bShield || (Shape.bHeal && !bMendBlocked)) && Need.bProtect) || (Shape.bShield && IncomingBurst(C))
                    || bCounterNow || bEscapeNow || bRetreatNow || bSwapOut || bHeadOnNow || (Shape.bDispelRoot && Need.bCleanseRoot)))
                {
                    if (Shape.Mode == ELDDemoTargetMode::Self)
                    {
                        bUse = true;
                        // A defensive self dash carries the caster away from the threat: a backward card aims at it.
                        if (Shape.bDash && Need.Target)
                        {
                            const FVector Toward = (Need.Target->FootCm - C.Self.FootCm).GetSafeNormal2D();
                            Body.Direction = Shape.bDashAway ? Toward : -Toward;
                        }
                    }
                    else if (bTargetInRange && Shape.Mode == ELDDemoTargetMode::Unit)
                    {
                        bUse = true;
                        Body.Handle = Need.Target->Handle;
                        Body.Epoch = Need.Target->Epoch;
                        Key.Target = Need.Target->Handle;
                    }
                    else if (bTargetInRange && Shape.Mode == ELDDemoTargetMode::DirectionProjectile)
                    {
                        Body.Direction = AimAt(C, Shape, *Need.Target);
                        bUse = !Body.Direction.IsNearlyZero();
                        Key.Target = Need.Target->Handle;
                    }
                    else if (bTargetInRange && Shape.Mode == ELDDemoTargetMode::GroundPoint)
                    {
                        bUse = true;
                        Body.Point = GroundAim(C, Shape, *Need.Target, true);
                        Key.Target = Need.Target->Handle;
                    }
                }
                // A crafted bag blocks the way between the own body and a chaser while the AI protects itself.
                if (!bUse && Shape.bCrafted && Shape.bObstacle && Need.bProtect && bTargetInRange && Shape.Mode == ELDDemoTargetMode::GroundPoint)
                {
                    bUse = true;
                    Body.Point = GroundAim(C, Shape, *Need.Target, true);
                    Key.Target = Need.Target->Handle;
                }
                break;
            }
            case 1:
                // 冲刺预留 (OPPONENT_AI.md): fighting a rival contender, the innate dash is kept for his telegraphs (the playtests
                // saw 44% of the warnings on an AI land while its dash was cooling down from a chase). It goes in only for a kill
                // within reach (his visible health at most DashChaseExecuteBp), a reading carrier or a sprayer; a dash direction
                // the caller asks for (a retreat, an urgent trip) is never held back.
                if (Smart(C, LDOpponentTactic::DashReserve) && Slot == ELDOpponentSourceSlot::Dash && !Need.DashDirection.IsSet() && Need.Target
                    // An armed auto-empower D host is an attack of its own (it passes through and slows), not a chase.
                    && !(C.Self.EmpowerHost == ELDCombatEntry::Dash && C.Self.EmpowerThresholdP2 > 0
                        && C.Self.MomentumP2 >= C.Self.EmpowerThresholdP2)
                    && Need.Target->Kind == ELDOpponentUnitKind::Contender && !Need.bChannel && !Need.bInterrupt
                    && !(Need.Target->HpP2.IsSet() && Need.Target->MaxHpP2.IsSet() && Need.Target->MaxHpP2.GetValue() > 0
                        && !RatioAtLeast(Need.Target->HpP2.GetValue(), Need.Target->MaxHpP2.GetValue(), LDOpponentPolicy::DashChaseExecuteBp + 1)))
                {
                    break;
                }
                if (Shape.Mode == ELDDemoTargetMode::DirectionDash && Shape.bDash)
                {
                    TOptional<FVector> Direction = Need.DashDirection.IsSet() ? Need.DashDirection
                        : Need.bChase && Need.Target ? ChaseDirection(C, *Need.Target, Shape.RangeCm) : TOptional<FVector>();
                    // B01 M-12: an armed D host is released through a rival contender within its reach (an empowered move
                    // passes through bodies and slows them where it lands).
                    if (!Direction.IsSet() && Slot == ELDOpponentSourceSlot::Dash && C.Self.EmpowerHost == ELDCombatEntry::Dash
                        && C.Self.EmpowerThresholdP2 > 0 && C.Self.MomentumP2 >= C.Self.EmpowerThresholdP2 && Need.bAllowDamage
                        && Need.Target && Need.Target->Kind == ELDOpponentUnitKind::Contender
                        && C.Distance(Need.Target->FootCm) <= Shape.RangeCm)
                    {
                        const FVector Toward = (Need.Target->FootCm - C.Self.FootCm).GetSafeNormal2D();
                        if (!Toward.IsNearlyZero()) { Direction = Toward; }
                    }
                    if (!Direction.IsSet() && Need.bAllowDamage && bTargetInRange && Shape.bDamage)
                    {
                        const FVector Toward=(Need.Target->FootCm-C.Self.FootCm).GetSafeNormal2D();
                        if (!Toward.IsNearlyZero()) { Direction=Toward; }
                    }
                    bUse = Direction.IsSet();
                    if (bUse) { Body.Direction = Direction.GetValue(); }
                }
                break;
            case 2:
                // A self taunt is a hard control: it interrupts a rival spraying on the turf and, in a fight with a rival
                // contender inside its radius, forces that rival onto the caster like any other control.
                if (Shape.Mode == ELDDemoTargetMode::Self && Shape.bTaunt && Need.Target
                    && (Need.bInterrupt || (Need.bAllowDamage && Need.Target->Kind == ELDOpponentUnitKind::Contender))
                    && C.Distance(Need.Target->FootCm) <= Shape.TauntRadiusCm
                    // A reader drawn onto a caster outside his gate walks out of it (only that breaks his read).
                    && (!Need.bChannel || FVector::Dist2D(C.Self.FootCm, Need.ChannelCentreCm) > Need.ChannelRadiusCm))
                {
                    bUse = true;
                    Key.Target = Need.Target->Handle;
                    break;
                }
                [[fallthrough]];
            case 3:
            {
                // Control goes first: a root; a stun or knockback on a rival spraying on the turf (both drop his spray to its
                // floor); a stun or slow on a rival contender that stands beyond basic-attack reach (it keeps a fleeing body in
                // the fight). From outside the turf a crafted pull or swap takes a sprayer off it; a crafted swap also puts a
                // rival into the caster's own ground; a tether keeps a fleeing rival in reach like a slow.
                const bool bRival = Need.bAllowDamage && Need.Target && Need.Target->Kind == ELDOpponentUnitKind::Contender;
                const bool bControl = Need.bChannel ? ChannelBreaks(C, Shape, Need) : Shape.bRoot
                    || (Need.bInterrupt && (Shape.bStun || Shape.bKnockback
                        || ((Shape.bPull || Shape.bSwap) && Shape.bCrafted && !C.bInsideCircle)))
                    || (bRival && (Shape.bStun || Shape.bSlow || (Shape.bTether && Shape.bCrafted)) && C.Distance(Need.Target->FootCm) > C.AttackRangeCm)
                    // 先控后打 (OPPONENT_AI.md): a stun opens the trade inside basic reach too, so the damage that follows lands free.
                    || (bRival && Smart(C, LDOpponentTactic::StunFirst) && Shape.bStun)
                    || (bRival && Shape.bSwap && Shape.bCrafted && InGround(C, C.Self.FootCm, false) && !InGround(C, Need.Target->FootCm, false));
                if ((Tier == 2 ? bControl : Shape.bDamage && Need.bAllowDamage) && bTargetInRange)
                {
                    if (Shape.Mode == ELDDemoTargetMode::Unit)
                    {
                        bUse = true;
                        Body.Handle = Need.Target->Handle;
                        Body.Epoch = Need.Target->Epoch;
                        Key.Target = Need.Target->Handle;
                    }
                    else if (Shape.Mode == ELDDemoTargetMode::DirectionProjectile || Shape.Mode == ELDDemoTargetMode::DirectionCone
                        || Shape.Mode == ELDDemoTargetMode::DirectionLine)
                    {
                        const FVector Direction = AimAt(C, Shape, *Need.Target);
                        bUse = !Direction.IsNearlyZero();
                        Body.Direction = Direction;
                        Key.Target = Need.Target->Handle;
                    }
                    else if (Shape.Mode == ELDDemoTargetMode::GroundPoint && Shape.ZoneRadiusCm > 0)
                    {
                        // #147: a ground zone is centred on the target's public foot; an area takes the
                        // bodies around it too, a bag the target's escape line, a trap its approach path (GroundAim).
                        bUse = true;
                        Body.Point = GroundAim(C, Shape, *Need.Target, Need.bProtect);
                        Key.Target = Need.Target->Handle;
                    }
                }
                // B01: a cast shorter than basic-attack reach was never used by a body fighting at that reach.
                if (Tier == 3 && OutCloseInCm && *OutCloseInCm <= 0 && Shape.bDamage && Need.bAllowDamage && Need.Target
                    && !bTargetInRange && Shape.RangeCm >= LDOpponentPolicy::CloseInMinRangeCm
                    && C.Distance(Need.Target->FootCm) <= C.AttackRangeCm + LDOpponentPolicy::CloseInSlackCm
                    && (Shape.Mode == ELDDemoTargetMode::Unit || Shape.Mode == ELDDemoTargetMode::DirectionProjectile
                        || Shape.Mode == ELDDemoTargetMode::DirectionCone || Shape.Mode == ELDDemoTargetMode::DirectionLine
                        || (Shape.Mode == ELDDemoTargetMode::GroundPoint && Shape.ZoneRadiusCm > 0))
                    && C.CanAttempt(Key))
                {
                    *OutCloseInCm = Shape.RangeCm - LDOpponentPolicy::CloseInMarginCm;
                }
                if (Tier == 3 && Need.bAllowDamage && Need.Target && Shape.Mode == ELDDemoTargetMode::Self)
                {
                    // #147: a self area needs the target inside its radius; an empowered basic without its own movement
                    // needs the target inside attack range.
                    const double Gap = C.Distance(Need.Target->FootCm);
                    if ((Shape.bDamage && Shape.AreaRadiusCm > 0 && Gap <= Shape.AreaRadiusCm)
                        || (Shape.bEmpowerBasic && !Shape.bDash && Gap <= C.AttackRangeCm))
                    {
                        bUse = true;
                        Key.Target = Need.Target->Handle;
                    }
                }
                break;
            }
            case 4:
                // A self shield or brace also covers an ordinary trade: once nothing better is ready, it goes up when a
                // rival contender stands within attack range (Tier 0 keeps the low-health protection first).
                bUse = Need.bAllowDamage && Need.Target && Need.Target->Kind == ELDOpponentUnitKind::Contender
                    && Shape.Mode == ELDDemoTargetMode::Self && Shape.bShield && !Shape.bCrafted
                    && C.Distance(Need.Target->FootCm) <= C.AttackRangeCm;
                break;
            default:
                break;
            }
            if (bUse && DuelStaysIn(C, Shape, Body) && C.CanAttempt(Key))
            {
                // Phase 2F: the 打断底牌 stays in hand for the carrier's read while a rival carries the prize.
                if (!Need.bChannel && C.Reserved.IsSet() && Slot == C.Reserved.GetValue() && !ReserveReleased(C, Need.Target))
                {
                    C.bReserveHeld = true;
                    continue;
                }
                Body.Key = Key;
                if (Need.bChannel && Tier == 2) { C.ChannelBreakSlot = Slot; }
                return Body;
            }
        }
    }
    return {};
}

// The way out of Warning for a dash of ReachCm from Foot: the first candidate that leaves the outline within the reach (plus
// a body's clearance) without passing a visible body on the way, the plain way out (sideways from a line or cone, outward
// from a disc) first, then ever wider turns from it; with KeepIn (Review1-C: a carrier reading in its dock) only a way whose
// full dash ends inside that circle. Unset when none does.
TOptional<FVector> DodgeWay(const FContext& C, const FLDOpponentWarning& Warning, const FVector& Away, double ReachCm,
    const FLDObjectiveView* KeepIn = nullptr)
{
    const FVector Foot(C.Self.FootCm.X, C.Self.FootCm.Y, 0);
    static constexpr double Turns[] = {0., 45., -45., 90., -90., 135., -135., 180.};
    for (const double Turn : Turns)
    {
        const FVector Way = Away.RotateAngleAxis(Turn, FVector::UpVector).GetSafeNormal2D();
        if (KeepIn && FVector::Dist2D(Foot + Way * ReachCm, KeepIn->CentreCm) > double(KeepIn->RadiusCm)) { continue; }
        double ExitCm = -1;
        for (double Along = LDOpponentPolicy::GroundPathSampleCm; Along <= ReachCm; Along += LDOpponentPolicy::GroundPathSampleCm)
        {
            if (!LDOpponentPolicy::WarningCovers(Warning, Foot + Way * Along)) { ExitCm = Along; break; }
        }
        if (ExitCm < 0 || ExitCm + LDOpponentPolicy::DodgeClearanceCm > ReachCm) { continue; }
        // Bodies stop a dash: none may stand within the clearance of the way out before it clears the outline.
        const FVector End = Foot + Way * (ExitCm + LDOpponentPolicy::DodgeClearanceCm);
        const bool bBlocked = C.Frame.Units.ContainsByPredicate([&](const FLDOpponentUnit& Unit)
        {
            const FVector At(Unit.FootCm.X, Unit.FootCm.Y, 0);
            return FMath::PointDistToSegment(At, Foot, End) < LDOpponentPolicy::DodgeClearanceCm;
        });
        if (!bBlocked) { return Way; }
    }
    return {};
}

// Issue #287 spec §13: a visible enemy warning about to land on the own foot is dashed out of with the ready D, at
// AI.DodgeChance (one stable roll per warning); without bRoll (DEV evaluation's WarningReactMs) every such warning is. KeepIn
// (Review1-C): only a dash that stays inside that circle, else no dodge. With D cooling down (or none), the body walks out
// of a warning on its foot instead (WalkOutIntent) when it can leave the outline before the warning lands.
TOptional<FLDOpponentBodyIntent> WalkOutIntent(const FContext& C, bool bRoll, const FLDObjectiveView* KeepIn);

TOptional<FLDOpponentBodyIntent> DodgeIntent(const FContext& C, bool bRoll = true, const FLDObjectiveView* KeepIn = nullptr)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_DodgeIntent);
    const FLDOpponentSource* Dash = C.Self.Sources.FindByPredicate([](const FLDOpponentSource& S) { return S.Slot == ELDOpponentSourceSlot::Dash; });
    if (!Dash || !Dash->bReady) { return WalkOutIntent(C, bRoll, KeepIn); }
    // 走位优先 (OPPONENT_AI.md): a warning the body can walk out of before it lands is walked out of, and the dash is kept for
    // the one it cannot (the playtests saw the dash cooling down under 44% of the warnings that landed on an AI).
    if (Smart(C, LDOpponentTactic::WalkFirst))
    {
        if (TOptional<FLDOpponentBodyIntent> Walk = WalkOutIntent(C, bRoll, KeepIn)) { return Walk; }
    }
    for (const FLDOpponentWarning& Warning : C.Frame.Warnings)
    {
        FVector Away;
        if (Warning.RemainingMs > LDOpponentPolicy::DodgeLeadMs || !LDOpponentPolicy::WarningCovers(Warning, C.Self.FootCm, &Away)) { continue; }
        const uint32 Roll = HashCombine(GetTypeHash(Warning.Handle), GetTypeHash(C.Self.ContenderId)) % 10000;
        if (bRoll && int64(Roll) >= C.Catalog.Get().Parameters.AI.DodgeChanceBp) { continue; }
        FLDOpponentBodyIntent Body;
        Body.Kind = EBody::Activate;
        Body.Source = ELDOpponentSourceSlot::Dash;
        Body.TargetMode = ELDDemoTargetMode::DirectionDash;
        // B01: an outward dash into the rival standing at the edge stops on its body inside the outline.
        const TOptional<FVector> Way = DodgeWay(C, Warning, Away, double(Dash->RangeCm), KeepIn);
        if (KeepIn && !Way.IsSet()) { continue; }
        Body.Direction = Way.Get(Away);
        Body.Key.Category = ELDOpponentFailure::Activation;
        Body.Key.Slot = uint8(ELDOpponentSourceSlot::Dash);
        if (C.CanAttempt(Body.Key)) { return Body; }
    }
    return {};
}

// The authoritative footprint of a public ground record (the same containment Combat uses).
FLDGroundState GroundShape(const FLDObservedGroundState& View)
{
    FLDGroundState Shape;
    Shape.CentreCm = View.CentreCm;
    Shape.RadiusCm = View.RadiusCm;
    Shape.Heading = FVector2D(FRotator(0, View.Heading * 360. / 256., 0).Vector());
    Shape.HalfLengthCm = View.Shape == ELDObservedGroundShape::Band ? View.ExtentCm : 0;
    Shape.AngleDegrees = View.Shape == ELDObservedGroundShape::Sector ? View.ExtentCm : 0;
    return Shape;
}

// Issue #287 spec §13: the AI never stays in an enemy's ground state; walks are planned around them (GroundWeightedCm in
// the controller's route choice); knocked or pushed into one it dashes out away from its centre with the ready D (a warning
// dodge comes first).
TOptional<FLDOpponentBodyIntent> LeaveGroundIntent(const FContext& C)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_LeaveGroundIntent);
    const FLDOpponentSource* Dash = C.Self.Sources.FindByPredicate([](const FLDOpponentSource& S) { return S.Slot == ELDOpponentSourceSlot::Dash; });
    if (!Dash || !Dash->bReady) { return {}; }
    for (const FLDOpponentGround& Ground : C.Frame.Grounds)
    {
        if (!Ground.bEnemy) { continue; }
        if (!LDCombatElements::GroundContains(GroundShape(Ground.View), C.Self.FootCm)) { continue; }
        FVector Away = (C.Self.FootCm - Ground.View.CentreCm).GetSafeNormal2D();
        if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
        FLDOpponentBodyIntent Body;
        Body.Kind = EBody::Activate;
        Body.Source = ELDOpponentSourceSlot::Dash;
        Body.TargetMode = ELDDemoTargetMode::DirectionDash;
        Body.Direction = Away;
        Body.Key.Category = ELDOpponentFailure::Activation;
        Body.Key.Slot = uint8(ELDOpponentSourceSlot::Dash);
        if (C.CanAttempt(Body.Key)) { return Body; }
    }
    return {};
}

// The public spray of a contender on the final turf (running or frozen by a zone), or null.
const FLDSprayView* SprayOf(const FContext& C, const FGuid& Contender)
{
    return Contender.IsValid() ? C.Frame.Public.Sprays.FindByPredicate([&Contender](const FLDSprayView& Row)
        { return Row.Contender == Contender; }) : nullptr;
}

// A public spray's progress at NowMs: running from SinceMs, or frozen at KeptMs.
int64 SprayProgressMs(const FLDSprayView& Row, int64 NowMs)
{
    return Row.bRunning ? FMath::Max<int64>(0, NowMs - Row.SinceMs) : Row.KeptMs;
}

// A rival spraying inside the final turf: a visible contender (matched by its authorized ContenderId) standing in the
// circle with a public spray.
bool IsSprayer(const FContext& C, const FLDOpponentUnit& Unit)
{
    return C.Frame.Public.TurfRadiusCm > 0 && Unit.Kind == ELDOpponentUnitKind::Contender
        && FVector::Dist2D(Unit.FootCm, C.TurfCentreCm) <= C.CaptureRadiusCm && SprayOf(C, Unit.ContenderId) != nullptr;
}

// Phase 2F IsHighValueChannel: a visible rival contender who carries the final's emblem or the F3 box (public carrier) and
// stands in its gate or dock reads there (or starts to at once). IsSprayer only knew the turf's sprayers, so before this a
// delivery read was never treated as an interrupt target. OutCentre / OutRadius: the circle the read needs.
bool IsHighValueChannel(const FContext& C, const FLDOpponentUnit& Unit, FVector* OutCentre = nullptr, double* OutRadius = nullptr)
{
    if (Unit.Kind != ELDOpponentUnitKind::Contender || !Unit.ContenderId.IsValid() || Unit.ContenderId == C.Self.ContenderId) { return false; }
    const auto Inside = [&](const FVector& Centre, double Radius)
    {
        if (FVector::Dist2D(Unit.FootCm, Centre) > Radius) { return false; }
        if (OutCentre) { *OutCentre = Centre; }
        if (OutRadius) { *OutRadius = Radius; }
        return true;
    };
    for (const FLDEmblemView& Emblem : C.Frame.Public.Emblems)
    {
        if (Emblem.Carrier != Unit.ContenderId) { continue; }
        for (const FLDDeliveryGateView& Gate : C.Frame.Public.Gates) { if (Inside(Gate.CentreCm, Gate.RadiusCm)) { return true; } }
    }
    for (const FLDObjectiveView& Row : C.Frame.Public.Objectives)
    {
        if (Row.Kind == ELDObjectiveKind::Escort && Row.Phase == ELDObjectivePhase::Open && Row.Carrier == Unit.ContenderId
            && Inside(Row.CentreCm, Row.RadiusCm)) { return true; }
    }
    return false;
}

// The public serial of the prize a carrier holds (the final's emblem, or the F3 box with bit 62 set), 0 for none.
uint64 PrizeKeyOf(const FContext& C, const FGuid& Carrier)
{
    for (const FLDEmblemView& Emblem : C.Frame.Public.Emblems) { if (Emblem.Carrier == Carrier) { return Emblem.Serial; } }
    for (const FLDObjectiveView& Row : C.Frame.Public.Objectives)
    {
        if (Row.Kind == ELDObjectiveKind::Escort && Row.Carrier == Carrier) { return (uint64(1) << 62) | Row.Serial; }
    }
    return 0;
}

// Phase 2F telemetry: a note of this decision; with bOnce only the first of its kind for the current prize.
void Note(const FContext& C, FLDOpponentFinalNote Row, bool bOnce = false)
{
    const uint32 Bit = 1u << uint32(Row.Event);
    if (bOnce && (C.State.NotedMask & Bit)) { return; }
    C.State.NotedMask |= Bit;
    Row.bEscort = (Row.Serial >> 62) & 1;
    Row.Serial &= ~(uint64(1) << 62);
    C.Notes.Add(Row);
}

// Combat footwork: a ranged build, whose attacking Q/W/E damage skills are mostly flights or ground throws
// (DirectionProjectile, GroundPoint); a 非攻击 slot does not count.
bool RangedMain(const FContext& C)
{
    int32 Ranged = 0, Other = 0;
    for (const FLDOpponentSource& Source : C.Self.Sources)
    {
        if (Source.Slot == ELDOpponentSourceSlot::Dash) { continue; }
        const FLDOpponentActive* Held = C.Self.Actives.FindByPredicate([&Source](const FLDOpponentActive& Active)
            { return Active.Slot == uint8(Source.Slot); });
        FSourceShape Shape;
        if ((Held && Held->bNonAttack) || !ResolveSource(Source, C.Self, C.Catalog, Shape) || !Shape.bDamage) { continue; }
        ++(Shape.Mode == ELDDemoTargetMode::DirectionProjectile || Shape.Mode == ELDDemoTargetMode::GroundPoint ? Ranged : Other);
    }
    return Ranged > Other;
}

// A footwork step may end at Point: no visible warning covers it, no enemy ground holds it, and it stays inside every circle
// the body stands in now (the final turf, a delivery gate, an open objective such as the arena or the F3 dock).
bool FootworkClear(const FContext& C, const FVector& Point)
{
    const FVector& Foot = C.Self.FootCm;
    if (C.Frame.Warnings.ContainsByPredicate([&Point](const FLDOpponentWarning& Warning) { return LDOpponentPolicy::WarningCovers(Warning, Point); })
        || InGround(C, Point, true)) { return false; }
    const auto Leaves = [&Foot, &Point](const FVector& Centre, double Radius)
    { return FVector::Dist2D(Foot, Centre) <= Radius && FVector::Dist2D(Point, Centre) > Radius; };
    const FLDOpponentPublicMatch& Public = C.Frame.Public;
    if (Public.TurfRadiusCm > 0 && Leaves(Public.TurfCentreCm, Public.TurfRadiusCm)) { return false; }
    for (const FLDDeliveryGateView& Gate : Public.Gates) { if (Leaves(Gate.CentreCm, double(Gate.RadiusCm))) { return false; } }
    for (const FLDObjectiveView& Row : Public.Objectives)
    {
        if (Row.Phase == ELDObjectivePhase::Open && Row.ContainsFoot(Foot) && !Row.ContainsFoot(Point)) { return false; }
    }
    return true;
}

// Review 0.17.0 走位 (the playtest's AIs stood still between their keys): in a gap between actions (nothing cast now, the own
// basic swing landed, its windup past the swing start BasicReadyAtMs implies, and the next swing at least a decision away)
// a body fighting a rival contender steps instead of standing. A ranged build (RangedMain) with the rival within basic reach
// backs off diagonally, FootworkKiteTurnDeg off the straight retreat; any other circles the rival by an arc of at most
// FootworkArcMaxDeg (a melee body at its basic reach less CloseInMarginCm, so the next swing needs no approach; a ranged one
// at its distance), out of the line the rival faces it on. The step is the walk the gap allows (at most the basic reach).
// The side is a stable draw of the match, the own id, the rival and the swing; the other side when the first ends on a
// warning, an enemy ground or out of a circle the body stands in (FootworkClear). A step under way is kept.
TOptional<FLDOpponentBodyIntent> FootworkStep(const FContext& C, const FLDOpponentUnit& Target)
{
    if (Target.Kind != ELDOpponentUnitKind::Contender || C.Rooted() || C.Self.bChanneling || !C.Capture) { return {}; }
    const int64 GapMs = C.Self.BasicReadyAtMs - C.Now;
    if (GapMs < FMath::Max<int64>(C.AI.DecisionIntervalMs, 1)) { return {}; }
    const FLDDemoContentParameters& P = C.Catalog.Get().Parameters;
    FLDBasicTimingInput Timing;
    Timing.BaseAttackSpeed = P.AttackSpeed.Base;
    Timing.CurrentAttackSpeed = C.Self.Attributes.AttackSpeed;
    Timing.BaseWindupMs = P.BasicAttackWindupMs;
    const auto Basic = LDTactical::EvaluateBasicTiming(Timing, C.Catalog);
    if (!Basic.IsSuccess() || C.Now < C.Self.BasicReadyAtMs - Basic.Value->IntervalMs + Basic.Value->WindupMs) { return {}; }
    const auto& Order = C.Frame.Order;
    if (Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI.IsNone() && !C.State.bStepOut
        && C.State.StepUntilMs > C.Now) { return Hold(C); }
    const double Speed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
    const FVector Away = (C.Self.FootCm - Target.FootCm).GetSafeNormal2D();
    if (!(Speed > 0) || Away.IsNearlyZero()) { return {}; }
    const double Gap = C.Distance(Target.FootCm);
    const double WalkCm = FMath::Min(Speed * double(GapMs) / 1000., C.AttackRangeCm);
    const bool bRanged = RangedMain(C);
    const bool bKite = bRanged && Gap <= C.AttackRangeCm;
    const double BodyCm = 2. * ToDouble(P.CollisionRadiusCm);
    const double Radius = FMath::Max(BodyCm, bRanged ? Gap : FMath::Min(Gap, C.AttackRangeCm - LDOpponentPolicy::CloseInMarginCm));
    const double ArcDeg = FMath::Min(LDOpponentPolicy::FootworkArcMaxDeg, FMath::RadiansToDegrees(WalkCm / Radius));
    const uint32 Draw = HashCombine(HashCombine(GetTypeHash(C.Frame.Generation), GetTypeHash(C.Self.ContenderId)),
        HashCombine(GetTypeHash(Target.Handle), GetTypeHash(C.Self.BasicReadyAtMs)));
    const double First = (Draw & 1u) ? 1. : -1.;
    const FLDOpponentRetryKey Key = FContext::PathKey(TEXT("footwork"));
    if (!C.CanWalk() || !C.CanAttempt(Key)) { return {}; }
    for (const double Side : {First, -First})
    {
        FVector End = bKite ? C.Self.FootCm + Away.RotateAngleAxis(Side * LDOpponentPolicy::FootworkKiteTurnDeg, FVector::UpVector) * WalkCm
            : Target.FootCm + Away.RotateAngleAxis(Side * ArcDeg, FVector::UpVector) * Radius;
        End.Z = C.Self.FootCm.Z;
        if (!FootworkClear(C, End)) { continue; }
        FLDOpponentBodyIntent Step;
        Step.Kind = EBody::MoveGround;
        Step.Point = End;
        Step.Surface = C.Capture->SurfaceId;
        Step.Key = Key;
        C.State.StepUntilMs = C.Self.BasicReadyAtMs;
        C.State.bStepOut = false;
        return Step;
    }
    return {};
}

FLDOpponentBodyIntent EngageBody(const FContext& C, const FLDOpponentUnit& Target, bool bAllowDamage = true)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_EngageBody);
    Engage(C, Target);
    FActivationNeed Need;
    Need.bProtect = C.NeedProtection();
    Need.bAllowDamage = bAllowDamage;
    Need.bInterrupt = IsSprayer(C, Target);
    Need.bChannel = IsHighValueChannel(C, Target, &Need.ChannelCentreCm, &Need.ChannelRadiusCm);
    Need.Target = &Target;
    // Only a visible rival contender is chased with a dash (innate or a learned dash active); camp members never are.
    Need.bChase = Target.Kind == ELDOpponentUnitKind::Contender && !Need.bProtect && bAllowDamage && !C.Rooted();
    double CloseInCm = 0;
    C.ChannelBreakSlot.Reset();
    if (auto Activation = PickActivation(C, Need, &CloseInCm))
    {
        if (C.ChannelBreakSlot.IsSet())
        {
            FLDOpponentFinalNote Row;
            Row.Event = ELDOpponentFinalEvent::ChannelBreak;
            Row.Serial = PrizeKeyOf(C, Target.ContenderId);
            Row.Carrier = Target.ContenderId;
            Row.Slot = C.ChannelBreakSlot.GetValue();
            Row.PointCm = Target.FootCm;
            Note(C, Row);
        }
        return Activation.GetValue();
    }
    // B01: a ready cast just out of reach is stepped into on the ground (the next decision casts it).
    if (CloseInCm > 0 && C.Capture && !C.Rooted())
    {
        const auto& Order = C.Frame.Order;
        if (Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI.IsNone()) { return Hold(C); }
        const FVector Away = (C.Self.FootCm - Target.FootCm).GetSafeNormal2D();
        const FLDOpponentRetryKey Key = FContext::PathKey(TEXT("close_in"));
        if (!Away.IsNearlyZero() && C.CanWalk() && C.CanAttempt(Key))
        {
            FLDOpponentBodyIntent Step;
            Step.Kind = EBody::MoveGround;
            Step.Point = Target.FootCm + Away * CloseInCm;
            Step.Surface = C.Capture->SurfaceId;
            Step.Key = Key;
            return Step;
        }
    }
    if (bAllowDamage)
    {
        if (const TOptional<FLDOpponentBodyIntent> Step = FootworkStep(C, Target)) { return Step.GetValue(); }
    }
    return AttackBody(C, Target);
}

const FLDOpponentUnit* CircleTarget(const FContext& C)
{
    // Every rival spraying inside the turf races the own spray, so the one closest to completing it is fought first, then
    // the current target, then the best other rival in the circle. All are matched through the authorized ContenderId of a
    // visible unit, never turned into a target from the public id alone.
    const FLDOpponentUnit* Current = nullptr;
    const FLDOpponentUnit* Best = nullptr;
    const FLDOpponentUnit* Leading = nullptr;
    int64 LeadingMs = -1;
    for (const auto* Unit : C.Enemies)
    {
        if (Unit->bProtected || HandleSuppressed(C, *Unit) || FVector::Dist2D(Unit->FootCm, C.TurfCentreCm) > C.CaptureRadiusCm) { continue; }
        if (const FLDSprayView* Row = SprayOf(C, Unit->ContenderId); Row && SprayProgressMs(*Row, C.Now) > LeadingMs)
        {
            Leading = Unit;
            LeadingMs = SprayProgressMs(*Row, C.Now);
        }
        if (IsCurrentTarget(C, *Unit)) { Current = Unit; }
        if (!Best || UnitBefore(C, *Unit, *Best)) { Best = Unit; }
    }
    return Leading ? Leading : Current ? Current : Best;
}

// Turf Rush (App Spec §2.2): a walk to a ground point of the final streets (the turf, the gate, the emblem or a carrier's
// marker). A live walk to about the same point is kept rather than re-sent.
FLDOpponentBodyIntent WalkToTurfPoint(const FContext& C, const FVector& Point)
{
    const auto& Order = C.Frame.Order;
    if (Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI.IsNone()
        && FVector::Dist2D(C.State.TurfWalkCm, Point) < 150.) { return Hold(C); }
    const FLDOpponentRetryKey Key = FContext::PathKey(TEXT("final_point"));
    if (!C.CanWalk() || !C.CanAttempt(Key)) { return Hold(C); }
    FLDOpponentBodyIntent Body;
    Body.Kind = EBody::MoveGround;
    Body.Point = Point;
    Body.Surface = C.Capture->SurfaceId;
    Body.Key = Key;
    C.State.TurfWalkCm = Point;
    return Body;
}

// The turf: walk in, then spray by standing well inside it and fight only rivals inside the circle; a rival outside it is
// never chased out of the circle. A rival's spray about to complete (bUrgent) spends mobility on the trip in.
FLDOpponentBodyIntent CircleBody(const FContext& C, bool bUrgent)
{
    FActivationNeed Need;
    Need.bProtect = C.NeedProtection();
    if (C.bInsideCircle)
    {
        if (const auto* Target = CircleTarget(C)) { return EngageBody(C, *Target); }
        ForgetTarget(C.State);
        if (auto Activation = PickActivation(C, Need)) { return Activation.GetValue(); }
        return FVector::Dist2D(C.Self.FootCm, C.TurfCentreCm) > C.CaptureRadiusCm * .5 ? WalkToTurfPoint(C, C.TurfCentreCm) : Halt(C);
    }
    ForgetTarget(C.State);
    Need.bCleanseRoot = bUrgent && C.Rooted();
    // The landing and the path are revalidated by the world and the shared motion boundary.
    const FVector Toward = (C.TurfCentreCm - C.Self.FootCm).GetSafeNormal2D();
    if (bUrgent && !Toward.IsNearlyZero()) { Need.DashDirection = Toward; }
    // On the way in, a ready control within reach of a visible rival spraying inside drops his spray (a pull or swap takes
    // him off the turf); the walk is never turned into a chase.
    for (const FLDOpponentUnit* Enemy : C.Enemies)
    {
        if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || !IsSprayer(C, *Enemy)) { continue; }
        FActivationNeed Interrupt = Need;
        Interrupt.Target = Enemy;
        Interrupt.bInterrupt = true;
        Interrupt.bAllowDamage = false;
        if (auto Activation = PickActivation(C, Interrupt)) { return Activation.GetValue(); }
        break;
    }
    if (auto Activation = PickActivation(C, Need)) { return Activation.GetValue(); }
    return WalkToTurfPoint(C, C.TurfCentreCm);
}

// Whether the body, walking from where it stands, reaches Point before the public instant DeadlineMs (the straight line
// is the walk's lower bound, so an unreachable point is never chased; control still holding the body counts).
bool ReachesBefore(const FContext& C, const FVector& Point, int64 DeadlineMs)
{
    FLDCaptureUrgencyInput Input;
    Input.NowMs = C.Now;
    Input.DueAtMs = DeadlineMs;
    Input.PathCm = FVector::Dist2D(C.Self.FootCm, Point);
    Input.MoveSpeedCmPerSec = C.Self.Attributes.MoveSpeedCmPerSec;
    Input.MoveBlockedUntilMs = C.Self.MoveBlockedUntilMs;
    return !LDOpponentPolicy::IsCaptureDefenseUrgent(Input);
}

// Outside the turf, a rival's running spray completes before the body could walk in and react (AI.CaptureReactionBudget).
bool SprayUrgent(const FContext& C)
{
    const FLDOpponentPublicMatch& Public = C.Frame.Public;
    if (C.bInsideCircle || Public.TurfState != ELDCircleState::Spraying || Public.SprayMs <= 0) { return false; }
    int64 DueMs = MAX_int64;
    for (const FLDSprayView& Row : Public.Sprays)
    {
        if (Row.bRunning && Row.Contender != C.Self.ContenderId) { DueMs = FMath::Min(DueMs, SaturatingAdd(Row.SinceMs, Public.SprayMs)); }
    }
    if (DueMs == MAX_int64) { return false; }
    FLDCaptureUrgencyInput Input;
    Input.NowMs = C.Now;
    Input.DueAtMs = DueMs;
    Input.PathCm = C.Frame.CapturePathCm;
    Input.MoveSpeedCmPerSec = C.Self.Attributes.MoveSpeedCmPerSec;
    Input.MoveBlockedUntilMs = C.Self.MoveBlockedUntilMs;
    Input.ReactionBudgetMs = C.AI.CaptureReactionBudgetMs;
    return LDOpponentPolicy::IsCaptureDefenseUrgent(Input);
}

// ---- Phase 2F 终局 AI (OPPONENT_AI.md「终局」): the final's emblem and the F3 box share one chase rule set, read only from the
// public rows (marker, sonar ping, read, expiry), the public static routes and pads, and the own sight. ----

// One prize as its public row tells it: its key (the emblem serial, or the box's with bit 62 set), its carrier and public
// marker (or where it lies), its expiry, its gate's read (running until DeliverDueAtMs, or held), its sonar ping, the gate
// and its read time, the own walk to the gate when the world answered and the final's routes to it.
struct FPrize
{
    uint64 Key = 0;
    FGuid Carrier;
    FVector MarkerCm = FVector::ZeroVector;
    int64 ExpireAtMs = 0;
    int64 DeliverDueAtMs = 0;
    bool bHeld = false;
    FLDCarrierPingView Ping;
    FVector GateCm = FVector::ZeroVector;
    double GateRadiusCm = 0;
    int64 ReadMs = 0;
    TOptional<double> OwnGatePathCm;
    const FLDOpponentRoute* Routes = nullptr;
    bool Reading() const { return Carrier.IsValid() && (bHeld || DeliverDueAtMs > 0); }
};

FPrize FinalPrize(const FContext& C, const FLDEmblemView& Emblem, const FLDDeliveryGateView& Gate)
{
    FPrize Out;
    Out.Key = Emblem.Serial;
    Out.Carrier = Emblem.Carrier;
    Out.MarkerCm = Emblem.PositionCm;
    Out.ExpireAtMs = Emblem.ExpireAtMs;
    Out.DeliverDueAtMs = Emblem.DeliverDueAtMs;
    Out.bHeld = Emblem.bDeliverHeld;
    Out.Ping = Emblem.Ping;
    Out.GateCm = Gate.CentreCm;
    Out.GateRadiusCm = Gate.RadiusCm;
    Out.ReadMs = C.Frame.Public.DeliverMs;
    Out.OwnGatePathCm = C.Frame.GatePathCm;
    const FLDOpponentRoute* Routes = C.Frame.Public.FinalRoutes.IsEmpty() ? nullptr : &C.Frame.Public.FinalRoutes[0];
    Out.Routes = Routes && Routes->Main.Num() >= 2 ? Routes : nullptr;
    return Out;
}

FPrize EscortPrize(const FLDObjectiveView& Box)
{
    FPrize Out;
    Out.Key = (uint64(1) << 62) | Box.Serial;
    Out.Carrier = Box.Carrier;
    Out.MarkerCm = Box.BoxCm;
    Out.ExpireAtMs = Box.BoxExpireAtMs;
    Out.DeliverDueAtMs = Box.DeliverDueAtMs;
    Out.bHeld = Box.bDeliverHeld;
    Out.Ping = Box.Ping;
    Out.GateCm = Box.CentreCm;
    Out.GateRadiusCm = Box.RadiusCm;
    Out.ReadMs = Box.SprayNeedMs;
    return Out;
}

// A new prize (or none) starts the per-prize memory over: its notes, its routes, its ambushes and the carrier's stall watch.
void SyncPrize(const FContext& C, uint64 Key)
{
    FLDOpponentPolicyState& S = C.State;
    if (S.PrizeKey == Key) { return; }
    S.PrizeKey = Key;
    S.NotedMask = 0;
    S.CarryRoute = S.ChaseRoute = S.AmbushMask = 0;
    S.CarryBestCm = -1;
    S.CarrySideBestCm = -1;
    S.CarryProgressAtMs = C.Now;
    S.bStallGuard = false;
}

FLDOpponentFinalNote PrizeNote(const FPrize& Prize, ELDOpponentFinalEvent Event)
{
    FLDOpponentFinalNote Row;
    Row.Event = Event;
    Row.Serial = Prize.Key;
    Row.Carrier = Prize.Carrier;
    return Row;
}

// The ms a walk of Cm takes at the own speed, control still holding the body counted (MAX without a speed).
double TravelMs(const FContext& C, double Cm)
{
    const double Speed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
    if (!(Speed > 0)) { return MAX_dbl; }
    return FMath::Max(0., Cm) / Speed * 1000. + double(FMath::Max<int64>(0, C.Self.MoveBlockedUntilMs - C.Now));
}

// A rival's walk is timed at the public base move speed (his build is hidden).
double RivalSpeedCmPerSec(const FContext& C) { return ToDouble(C.Catalog.Get().Parameters.MoveSpeedCmPerSec.Base); }

// Review 0.17.0 走出预警: with D cooling down (or none), a visible enemy warning on the own foot (its AI.DodgeChance roll passed
// like the dash's; bRoll false skips it) is walked out of by the shortest way that leaves its outline (sampled every
// GroundPathSampleCm, plus a body's collision radius) when that walk at the own speed (control still holding the body
// counted) ends before the warning lands: the plain way out first (sideways from a line or cone, outward from a disc), then
// ever wider turns from it, the first of the shortest winning. Never onto an enemy ground; with KeepIn only a way that ends
// inside that circle. A walk out under way is kept.
TOptional<FLDOpponentBodyIntent> WalkOutIntent(const FContext& C, bool bRoll, const FLDObjectiveView* KeepIn)
{
    if (C.Rooted() || C.Self.bChanneling || !C.Capture) { return {}; }
    const double Speed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
    if (!(Speed > 0)) { return {}; }
    const auto& Order = C.Frame.Order;
    const bool bStepping = Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI.IsNone() && C.State.bStepOut
        && C.State.StepUntilMs > C.Now;
    const double ClearCm = ToDouble(C.Catalog.Get().Parameters.CollisionRadiusCm);
    const FVector Foot(C.Self.FootCm.X, C.Self.FootCm.Y, 0);
    // A final carrier standing in its gate (reading there) keeps to it, as KeepIn keeps a dock read.
    const FLDDeliveryGateView* ReadGate = nullptr;
    if (C.Frame.Public.Emblems.ContainsByPredicate([&C](const FLDEmblemView& Row) { return Row.Carrier == C.Self.ContenderId; }))
    {
        ReadGate = C.Frame.Public.Gates.FindByPredicate([&C](const FLDDeliveryGateView& Gate) { return C.Distance(Gate.CentreCm) <= Gate.RadiusCm; });
    }
    static constexpr double Turns[] = {0., 45., -45., 90., -90., 135., -135., 180.};
    for (const FLDOpponentWarning& Warning : C.Frame.Warnings)
    {
        FVector Away;
        if (Warning.RemainingMs <= 0 || !LDOpponentPolicy::WarningCovers(Warning, C.Self.FootCm, &Away)) { continue; }
        const uint32 Roll = HashCombine(GetTypeHash(Warning.Handle), GetTypeHash(C.Self.ContenderId)) % 10000;
        if (bRoll && int64(Roll) >= C.AI.DodgeChanceBp) { continue; }
        if (bStepping) { return Hold(C); }
        const double ReachCm = Speed * double(Warning.RemainingMs) / 1000.;
        double BestCm = MAX_dbl;
        FVector BestWay = FVector::ZeroVector;
        for (const double Turn : Turns)
        {
            const FVector Way = Away.RotateAngleAxis(Turn, FVector::UpVector).GetSafeNormal2D();
            double ExitCm = -1;
            for (double Along = LDOpponentPolicy::GroundPathSampleCm; Along <= ReachCm; Along += LDOpponentPolicy::GroundPathSampleCm)
            {
                if (!LDOpponentPolicy::WarningCovers(Warning, Foot + Way * Along)) { ExitCm = Along; break; }
            }
            const double WalkCm = ExitCm + ClearCm;
            if (ExitCm < 0 || WalkCm >= BestCm || TravelMs(C, WalkCm) > double(Warning.RemainingMs)) { continue; }
            const FVector End = C.Self.FootCm + Way * WalkCm;
            if ((KeepIn && FVector::Dist2D(End, KeepIn->CentreCm) > double(KeepIn->RadiusCm))
                || (ReadGate && FVector::Dist2D(End, ReadGate->CentreCm) > double(ReadGate->RadiusCm)) || InGround(C, End, true)) { continue; }
            BestCm = WalkCm;
            BestWay = Way;
        }
        const FLDOpponentRetryKey Key = FContext::PathKey(TEXT("walk_out"));
        if (BestWay.IsNearlyZero() || !C.CanWalk() || !C.CanAttempt(Key)) { continue; }
        FLDOpponentBodyIntent Body;
        Body.Kind = EBody::MoveGround;
        Body.Point = C.Self.FootCm + BestWay * BestCm;
        Body.Surface = C.Capture->SurfaceId;
        Body.Key = Key;
        C.State.StepUntilMs = C.Now + Warning.RemainingMs;
        C.State.bStepOut = true;
        return Body;
    }
    return {};
}

// The ms the prize still has: its life, and the final's end when it is known.
int64 PrizeLeftMs(const FContext& C, const FPrize& Prize)
{
    const int64 Left = Prize.ExpireAtMs - C.Now;
    const bool bFinal = !((Prize.Key >> 62) & 1);
    return bFinal && C.Frame.Public.ShowdownEndsAtMs > 0 ? FMath::Min(Left, C.Frame.Public.ShowdownEndsAtMs - C.Now) : Left;
}

// 死章止损: the walk to the gate (WalkMs) and AI.DeadEmblemMarginSec do not fit in the prize's life, or the walk, the full read
// and the margin do not fit before the final ends. The read need not fit in the life: a prize's life stands still while its
// carrier reads at the gate (FLDTurfRush pushes ExpireAtMs on through the read). OutNeedMs / OutLeftMs: the deadline that
// gives the prize up (the life when neither does).
bool PrizeDead(const FContext& C, const FPrize& Prize, double WalkMs, int64& OutNeedMs, int64& OutLeftMs)
{
    const int64 LifeMs = Prize.ExpireAtMs - C.Now;
    const bool bFinal = !((Prize.Key >> 62) & 1);
    const int64 EndMs = bFinal && C.Frame.Public.ShowdownEndsAtMs > 0 ? C.Frame.Public.ShowdownEndsAtMs - C.Now : MAX_int64;
    if (WalkMs >= double(MAX_int64 / 4))
    {
        OutNeedMs = MAX_int64 / 4;
        OutLeftMs = FMath::Min(LifeMs, EndMs);
        return true;
    }
    const int64 ReachMs = int64(WalkMs) + C.AI.DeadEmblemMarginMs;
    const int64 DoneMs = ReachMs + Prize.ReadMs;
    if (ReachMs <= LifeMs && DoneMs > EndMs)
    {
        OutNeedMs = DoneMs;
        OutLeftMs = EndMs;
        return true;
    }
    OutNeedMs = ReachMs;
    OutLeftMs = LifeMs;
    return ReachMs > LifeMs;
}

// The own 打断底牌 (Q, W, E order): the first skill that stuns, else the first that pushes (or, crafted, pulls or swaps).
TOptional<ELDOpponentSourceSlot> InterruptCard(const FContext& C)
{
    TOptional<ELDOpponentSourceSlot> Push;
    for (const ELDOpponentSourceSlot Slot : {ELDOpponentSourceSlot::Q, ELDOpponentSourceSlot::W, ELDOpponentSourceSlot::E})
    {
        const FLDOpponentSource* Source = C.Self.Sources.FindByPredicate([Slot](const FLDOpponentSource& S) { return S.Slot == Slot; });
        FSourceShape Shape;
        if (!Source || !ResolveSource(*Source, C.Self, C.Catalog, Shape) || !Shape.Interrupts()) { continue; }
        if (Shape.bStun) { return Slot; }
        if (!Push.IsSet()) { Push = Slot; }
    }
    return Push;
}

// While a rival carries the final's emblem or the F3 box, the 打断底牌 is kept for his read (PickActivation).
void ArmReserve(const FContext& C)
{
    const auto Rival = [&C](const FGuid& Carrier) { return Carrier.IsValid() && Carrier != C.Self.ContenderId; };
    const bool bFinal = C.Frame.Public.Emblems.ContainsByPredicate([&](const FLDEmblemView& Row) { return Rival(Row.Carrier); });
    const bool bEscort = C.Frame.Public.Objectives.ContainsByPredicate([&](const FLDObjectiveView& Row)
        { return Row.Kind == ELDObjectiveKind::Escort && Row.Phase == ELDObjectivePhase::Open && Rival(Row.Carrier); });
    C.Reserved = bFinal || bEscort ? InterruptCard(C) : TOptional<ELDOpponentSourceSlot>();
}

// The visible rival bodies on the main route's own stretch ahead of FromAlongCm: within AI.RouteBlockRadiusCm of the main
// route, beyond FromAlongCm along it and not on the side route as well (the shared street blocks both). Protected bodies
// count only with bProtected.
int32 BodiesOnMain(const FContext& C, const FLDOpponentRoute& Routes, double FromAlongCm, bool bProtected)
{
    const double Reach = ToDouble(C.AI.RouteBlockRadiusCm);
    int32 Count = 0;
    for (const FLDOpponentUnit* Enemy : C.Enemies)
    {
        if (Enemy->bProtected && !bProtected) { continue; }
        double Off = 0.;
        const double Along = LDFieldEscort::ProjectAlongCm(Routes.Main, Enemy->FootCm, &Off);
        if (Off > Reach || Along <= FromAlongCm) { continue; }
        if (Routes.Side.Num() >= 2 && LDFieldEscort::DistanceToPolylineCm(Enemy->FootCm, Routes.Side) <= Reach) { continue; }
        ++Count;
    }
    return Count;
}

// Where the side route leaves the main one (its point, and that point's walked length along the main route); false
// without a side route.
bool RouteFork(const FContext& C, const FLDOpponentRoute& Routes, FVector& OutPointCm, double& OutMainAlongCm)
{
    double Fork = 0.;
    if (Routes.Side.Num() < 2 || !LDFieldEscort::ForkAlongCm(Routes.Side, Routes.Main, ToDouble(C.AI.RouteBlockRadiusCm), Fork)) { return false; }
    OutPointCm = LDFieldEscort::PointAlong(Routes.Side, Fork);
    OutMainAlongCm = LDFieldEscort::ProjectAlongCm(Routes.Main, OutPointCm);
    return true;
}

// The next point to walk to along Line toward Gate: a 加速带 pad on the way before the next corner, else the first corner
// beyond the own place by AI.RouteBlockRadiusCm, else the gate.
FVector RoutePoint(const FContext& C, TConstArrayView<FVector> Line, const FVector& Gate, double GateRadiusCm)
{
    const double Reach = ToDouble(C.AI.RouteBlockRadiusCm);
    const double Total = LDFieldEscort::Length2DCm(Line);
    const double Own = LDFieldEscort::ProjectAlongCm(Line, C.Self.FootCm);
    FVector Next = Gate;
    double NextAlong = Total;
    double Walked = 0.;
    for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
    {
        Walked += FVector::Dist2D(Line[Index], Line[Index + 1]);
        if (Walked > Own + Reach && Walked < Total - GateRadiusCm)
        {
            Next = Line[Index + 1];
            NextAlong = Walked;
            break;
        }
    }
    const FVector* Pad = nullptr;
    double PadAlong = NextAlong;
    for (const FVector& Each : C.Frame.Public.BoostPadsCm)
    {
        double Off = 0.;
        const double Along = LDFieldEscort::ProjectAlongCm(Line, Each, &Off);
        if (Off > Reach || Along <= Own || Along > PadAlong || C.Distance(Each) <= C.Frame.Public.BoostRadiusCm * .5) { continue; }
        Pad = &Each;
        PadAlong = Along;
    }
    return Pad ? *Pad : Next;
}

// The carrier's walk to the gate: the stall guard first (no progress for AI.CarryStallGuardSec while farther than
// CHASE.OverheatGateDistanceCm, or overheated already: straight for the gate; progress along the side route counts), then the
// route: with AI.RouteBlockCount visible rivals on the main route ahead, anywhere before the narrow bridge's point of no return
// (at most AI.RouteSwitchBacktrackCm past the fork), the side route (turning in the AI.PulseTurnWindowSec right after a sonar
// pulse, or at once when the fork comes before the next pulse), its 加速带 on the way.
FLDOpponentBodyIntent CarryWalk(const FContext& C, const FPrize& Prize)
{
    const FLDDemoChaseParameters& Chase = C.Catalog.Get().Parameters.Chase;
    FLDOpponentPolicyState& S = C.State;
    const double PathCm = Prize.OwnGatePathCm.Get(C.Distance(Prize.GateCm));
    const double GateDistanceCm = ToDouble(Chase.OverheatGateDistanceCm);
    const double ProgressCm = ToDouble(Chase.OverheatProgressCm);
    // Review1-B 切北坡: on the side route's corridor, the walk left along it is progress as well (its first steps lengthen
    // the walk to the gate), mirroring the public overheat rule (FLDCarrierHeat::Step).
    double SideLeftCm = -1.;
    if (Prize.Routes && Prize.Routes->Side.Num() >= 2)
    {
        double Off = 0.;
        const double Along = LDFieldEscort::ProjectAlongCm(Prize.Routes->Side, C.Self.FootCm, &Off);
        if (Off <= ToDouble(Chase.RouteSeparationCm)) { SideLeftCm = FMath::Max(0., LDFieldEscort::Length2DCm(Prize.Routes->Side) - Along); }
    }
    if (PathCm <= GateDistanceCm || S.CarryBestCm < 0 || PathCm <= S.CarryBestCm - ProgressCm)
    {
        S.CarryBestCm = S.CarryBestCm < 0 ? PathCm : FMath::Min(S.CarryBestCm, PathCm);
        S.CarrySideBestCm = SideLeftCm;
        S.CarryProgressAtMs = C.Now;
    }
    else if (SideLeftCm >= 0 && S.CarrySideBestCm >= 0 && SideLeftCm <= S.CarrySideBestCm - ProgressCm)
    {
        S.CarrySideBestCm = SideLeftCm;
        S.CarryProgressAtMs = C.Now;
    }
    else { S.CarrySideBestCm = SideLeftCm < 0 ? -1. : S.CarrySideBestCm < 0 ? SideLeftCm : S.CarrySideBestCm; }
    const int64 StalledMs = C.Now - S.CarryProgressAtMs;
    if (Prize.Ping.bOverheated || (PathCm > GateDistanceCm && StalledMs >= C.AI.CarryStallGuardMs))
    {
        if (!S.bStallGuard)
        {
            FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::StallGuard);
            Row.EtaMs = StalledMs;
            Row.Count = Prize.Ping.bOverheated ? 1 : 0;
            Note(C, Row);
        }
        S.bStallGuard = true;
        S.CarryRoute = 0;
        return WalkToTurfPoint(C, Prize.GateCm);
    }
    S.bStallGuard = false;
    const FLDOpponentRoute* Routes = Prize.Routes;
    if (!Routes) { return WalkToTurfPoint(C, Prize.GateCm); }
    const double OwnMain = LDFieldEscort::ProjectAlongCm(Routes->Main, C.Self.FootCm);
    FVector Fork;
    double ForkMain = 0.;
    if (S.CarryRoute == 0 && RouteFork(C, *Routes, Fork, ForkMain) && OwnMain <= ForkMain + ToDouble(C.AI.RouteSwitchBacktrackCm))
    {
        const int32 Blockers = BodiesOnMain(C, *Routes, OwnMain, false);
        const bool bWindow = Prize.Ping.bLive || C.Now - Prize.Ping.PulseAtMs <= C.AI.PulseTurnWindowMs;
        const bool bForkFirst = TravelMs(C, C.Distance(Fork)) <= double(Prize.Ping.NextPulseAtMs - C.Now);
        if (Blockers >= C.AI.RouteBlockCount && (bWindow || bForkFirst))
        {
            S.CarryRoute = 1;
            FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::Detour);
            Row.Route = 1;
            Row.Count = Blockers;
            Row.PointCm = Fork;
            Row.EtaMs = C.Now - Prize.Ping.PulseAtMs;
            Note(C, Row);
        }
    }
    const TArray<FVector>& Line = S.CarryRoute == 1 && Routes->Side.Num() >= 2 ? Routes->Side : Routes->Main;
    // The main route is the shortest walk: only an authored pad on it is a reason to leave the plain walk to the gate.
    const FVector Point = RoutePoint(C, Line, Prize.GateCm, Prize.GateRadiusCm);
    return WalkToTurfPoint(C, &Line == &Routes->Main && !C.Frame.Public.BoostPadsCm.Contains(Point) ? Prize.GateCm : Point);
}

// Anyone else heading for the gate goes by the side route once AI.BridgeBrawlCount bodies brawl on the main route's own
// stretch ahead (two bodies already block the 2 m bridge), while at most AI.RouteSwitchBacktrackCm past the fork.
FLDOpponentBodyIntent GateWalk(const FContext& C, const FPrize& Prize)
{
    const FLDOpponentRoute* Routes = Prize.Routes;
    if (!Routes || Routes->Side.Num() < 2) { return WalkToTurfPoint(C, Prize.GateCm); }
    FLDOpponentPolicyState& S = C.State;
    const double OwnMain = LDFieldEscort::ProjectAlongCm(Routes->Main, C.Self.FootCm);
    FVector Fork;
    double ForkMain = 0.;
    if (S.ChaseRoute == 0 && RouteFork(C, *Routes, Fork, ForkMain) && OwnMain <= ForkMain + ToDouble(C.AI.RouteSwitchBacktrackCm))
    {
        const int32 Brawl = BodiesOnMain(C, *Routes, OwnMain, true);
        if (Brawl >= C.AI.BridgeBrawlCount)
        {
            S.ChaseRoute = 1;
            FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::Detour);
            Row.Route = 1;
            Row.Cause = 1;
            Row.Count = Brawl;
            Row.PointCm = Fork;
            Note(C, Row);
        }
    }
    return S.ChaseRoute == 1 ? WalkToTurfPoint(C, RoutePoint(C, Routes->Side, Prize.GateCm, Prize.GateRadiusCm))
        : WalkToTurfPoint(C, Prize.GateCm);
}

// The carrier's estimated place on a route: his marker's walked length along it, plus the public base speed times the
// marker's age (his last pulse; nothing while he shows live). OutLine: the route nearer his marker.
double CarrierAlongCm(const FContext& C, const FPrize& Prize, const TArray<FVector>*& OutLine)
{
    const FLDOpponentRoute& Routes = *Prize.Routes;
    double MainOff = 0., SideOff = MAX_dbl;
    const double MainAlong = LDFieldEscort::ProjectAlongCm(Routes.Main, Prize.MarkerCm, &MainOff);
    const double SideAlong = Routes.Side.Num() >= 2 ? LDFieldEscort::ProjectAlongCm(Routes.Side, Prize.MarkerCm, &SideOff) : 0.;
    OutLine = SideOff < MainOff ? &Routes.Side : &Routes.Main;
    const double AgeMs = Prize.Ping.bLive ? 0. : double(FMath::Max<int64>(0, C.Now - Prize.Ping.PulseAtMs));
    return (SideOff < MainOff ? SideAlong : MainAlong) + RivalSpeedCmPerSec(C) * AgeMs / 1000.;
}

// 设伏 (a creation build): with a ready creation (a contact trap, a bag, a tape or a slowing zone, never the 打断底牌) the body
// lays it on the choke the carrier must still pass, when it gets there first: the routes' fork while he has not reached it,
// otherwise the gate mouth (AI.AmbushGateOffsetCm before the gate's edge) of the route he is on. One creation per choke per
// prize; out of cast range the body walks to the choke.
bool AmbushBody(const FContext& C, const FPrize& Prize, FLDOpponentBodyIntent& Out)
{
    const FLDOpponentRoute& Routes = *Prize.Routes;
    TOptional<ELDOpponentSourceSlot> Tool;
    FSourceShape ToolShape;
    for (const ELDOpponentSourceSlot Slot : {ELDOpponentSourceSlot::Q, ELDOpponentSourceSlot::W, ELDOpponentSourceSlot::E})
    {
        const FLDOpponentSource* Source = C.Self.Sources.FindByPredicate([Slot](const FLDOpponentSource& S) { return S.Slot == Slot; });
        FSourceShape Shape;
        FLDOpponentRetryKey Key;
        Key.Category = ELDOpponentFailure::Activation;
        Key.Slot = uint8(Slot);
        if (!Source || !Source->bReady || Source->MomentumCostP2 > C.Self.MomentumP2 || (C.Reserved.IsSet() && C.Reserved.GetValue() == Slot)
            || !ResolveSource(*Source, C.Self, C.Catalog, Shape) || !Shape.Ambushes() || !C.CanAttempt(Key)) { continue; }
        Tool = Slot;
        ToolShape = Shape;
        break;
    }
    if (!Tool.IsSet()) { return false; }
    const TArray<FVector>* Line = nullptr;
    const double Est = CarrierAlongCm(C, Prize, Line);
    const double Offset = Prize.GateRadiusCm + ToDouble(C.AI.AmbushGateOffsetCm);
    FVector Fork;
    double ForkMain = 0.;
    uint8 Cause = 0;
    FVector Choke;
    double ChokeAlong = 0.;
    if (Line == &Routes.Main && RouteFork(C, Routes, Fork, ForkMain) && Est < ForkMain)
    {
        Choke = Fork;
        ChokeAlong = ForkMain;
    }
    else
    {
        Cause = Line == &Routes.Main ? 1 : 2;
        ChokeAlong = FMath::Max(0., LDFieldEscort::Length2DCm(*Line) - Offset);
        Choke = LDFieldEscort::PointAlong(*Line, ChokeAlong);
    }
    if ((C.State.AmbushMask & (1u << Cause)) != 0 || ChokeAlong <= Est) { return false; }
    const double Speed = RivalSpeedCmPerSec(C);
    const double HisMs = Speed > 0 ? (ChokeAlong - Est) / Speed * 1000. : MAX_dbl;
    if (TravelMs(C, C.Distance(Choke)) + double(C.AI.ChannelEtaMarginMs) > HisMs) { return false; }
    if (C.Distance(Choke) <= ToolShape.RangeCm)
    {
        Out = FLDOpponentBodyIntent();
        Out.Kind = EBody::Activate;
        Out.Source = Tool.GetValue();
        Out.TargetMode = ToolShape.Mode;
        Out.Point = Choke;
        Out.Key.Category = ELDOpponentFailure::Activation;
        Out.Key.Slot = uint8(Tool.GetValue());
        C.State.AmbushMask |= 1u << Cause;
        FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::Ambush);
        Row.Slot = Tool.GetValue();
        Row.Cause = Cause;
        Row.PointCm = Choke;
        Row.EtaMs = int64(HisMs);
        Note(C, Row);
        return true;
    }
    Out = WalkToTurfPoint(C, Choke);
    return true;
}

// 持章者必经路线拦截: the first point on the carrier's route, AI.InterceptLeadCm and more ahead of his estimated place and
// short of the gate's mouth, that the own walk reaches before him (AI.ChannelEtaMarginSec to spare). False when none.
bool InterceptBody(const FContext& C, const FPrize& Prize, FLDOpponentBodyIntent& Out)
{
    const TArray<FVector>* Line = nullptr;
    const double Est = CarrierAlongCm(C, Prize, Line);
    const double Speed = RivalSpeedCmPerSec(C);
    const double End = LDFieldEscort::Length2DCm(*Line) - Prize.GateRadiusCm;
    const double Step = FMath::Max(ToDouble(C.AI.RouteBlockRadiusCm), 50.);
    if (!(Speed > 0)) { return false; }
    for (double Aim = Est + ToDouble(C.AI.InterceptLeadCm); Aim < End; Aim += Step)
    {
        const FVector Point = LDFieldEscort::PointAlong(*Line, Aim);
        const double HisMs = (Aim - Est) / Speed * 1000.;
        if (TravelMs(C, C.Distance(Point)) + double(C.AI.ChannelEtaMarginMs) > HisMs) { continue; }
        FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::RouteIntercept);
        Row.PointCm = Point;
        Row.Route = Line == &Prize.Routes->Main ? 0 : 1;
        Row.EtaMs = int64(HisMs);
        Note(C, Row, true);
        Out = WalkToTurfPoint(C, Point);
        return true;
    }
    return false;
}

// The own distance to the final's bridge: the main route's own stretch, from the fork (the route's start without a side
// route) to the gate mouth (AI.AmbushGateOffsetCm before the gate's edge), sampled every BridgeSampleCm.
double BridgeDistanceCm(const FContext& C, const FLDOpponentRoute& Routes, double GateRadiusCm)
{
    constexpr double BridgeSampleCm = 50.;
    FVector Fork;
    double ForkMain = 0.;
    const double From = RouteFork(C, Routes, Fork, ForkMain) ? ForkMain : 0.;
    const double To = FMath::Max(From, LDFieldEscort::Length2DCm(Routes.Main) - GateRadiusCm - ToDouble(C.AI.AmbushGateOffsetCm));
    double Best = MAX_dbl;
    for (double Along = From; ; Along += BridgeSampleCm)
    {
        const double At = FMath::Min(Along, To);
        Best = FMath::Min(Best, C.Distance(LDFieldEscort::PointAlong(Routes.Main, At)));
        if (At >= To) { break; }
    }
    return Best;
}

// Review 0.17.0 终点拦截: a carrier running for the gate (not yet reading) out of the own basic reach is not trailed over the
// bridge by a body nearer the gate's edge, or a 加速带 pad, than the bridge (BridgeDistanceCm). It cuts him off at the gate
// when its walk there, or over a pad and on to the gate at the pad's chaser boost (CHASE.BoostSec of
// CHASE.BoostChaserSpeedRatio), plus AI.ChannelEtaMarginSec ends before his walk to the gate and his read there (standing in
// the gate holds the read, D0): his walk is the rest of his route from his seen foot (else his estimated place,
// CarrierAlongCm) at the public base speed. The pad when that walk is no slower than the plain one (OutPadCm), else the gate.
// 0 none, 1 the gate, 2 the pad (final routes only).
int32 GateCutOff(const FContext& C, const FPrize& Prize, const FLDOpponentUnit* Seen, FVector& OutPadCm)
{
    if (!Prize.Routes || (Seen && C.Distance(Seen->FootCm) <= C.AttackRangeCm)) { return 0; }
    const FLDOpponentRoute& Routes = *Prize.Routes;
    const FLDDemoChaseParameters& Chase = C.Catalog.Get().Parameters.Chase;
    const double BridgeCm = BridgeDistanceCm(C, Routes, Prize.GateRadiusCm);
    bool bNearer = C.Distance(Prize.GateCm) - Prize.GateRadiusCm < BridgeCm;
    for (const FVector& Pad : C.Frame.Public.BoostPadsCm) { bNearer |= C.Distance(Pad) < BridgeCm; }
    if (!bNearer) { return 0; }
    const double RivalSpeed = RivalSpeedCmPerSec(C);
    const double Speed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
    if (!(RivalSpeed > 0) || !(Speed > 0)) { return 0; }
    double HisLeftCm = 0.;
    if (Seen)
    {
        double MainOff = 0., SideOff = MAX_dbl;
        const double MainAlong = LDFieldEscort::ProjectAlongCm(Routes.Main, Seen->FootCm, &MainOff);
        const double SideAlong = Routes.Side.Num() >= 2 ? LDFieldEscort::ProjectAlongCm(Routes.Side, Seen->FootCm, &SideOff) : 0.;
        HisLeftCm = SideOff < MainOff ? LDFieldEscort::Length2DCm(Routes.Side) - SideAlong : LDFieldEscort::Length2DCm(Routes.Main) - MainAlong;
    }
    else
    {
        const TArray<FVector>* Line = nullptr;
        const double Est = CarrierAlongCm(C, Prize, Line);
        HisLeftCm = LDFieldEscort::Length2DCm(*Line) - Est;
    }
    const double HisMs = FMath::Max(0., HisLeftCm - Prize.GateRadiusCm) / RivalSpeed * 1000. + double(FMath::Max<int64>(0, Prize.ReadMs));
    const double MarginMs = double(C.AI.ChannelEtaMarginMs);
    const double DirectMs = TravelMs(C, Prize.OwnGatePathCm.Get(C.Distance(Prize.GateCm)) - Prize.GateRadiusCm);
    const double Fast = Speed * (1. + double(Chase.BoostChaserSpeedBp) / 10000.);
    const double BoostCm = Fast * double(Chase.BoostMs) / 1000.;
    double PadMs = MAX_dbl;
    for (const FVector& Pad : C.Frame.Public.BoostPadsCm)
    {
        // A pad the body stands on has given its boost.
        if (C.Distance(Pad) <= C.Frame.Public.BoostRadiusCm * .5) { continue; }
        const double RestCm = FMath::Max(0., FVector::Dist2D(Pad, Prize.GateCm) - Prize.GateRadiusCm);
        const double OnMs = RestCm <= BoostCm ? RestCm / Fast * 1000. : double(Chase.BoostMs) + (RestCm - BoostCm) / Speed * 1000.;
        const double Ms = TravelMs(C, C.Distance(Pad)) + OnMs;
        if (Ms < PadMs)
        {
            PadMs = Ms;
            OutPadCm = Pad;
        }
    }
    if (PadMs <= DirectMs && PadMs + MarginMs <= HisMs) { return 2; }
    return DirectMs + MarginMs <= HisMs ? 1 : 0;
}

// A rival carries the prize. In order: his read at the gate (IsHighValueChannel) is rushed when the own walk into the gate
// plus AI.ChannelEtaMarginSec beats what is left of it (a held read always), the 打断底牌 then spent on him; a read out of
// reach is given up; a seen carrier is fought (the 打断底牌 kept) unless the body, nearer the gate or a pad than the bridge, cuts him off at the gate
// or over a pad (GateCutOff); a prize that cannot reach the gate in time is given up
// (死章止损); a creation build lays its ambush (final routes only); a carrier nearer the gate is awaited there (by the side
// route past a bridge brawl); otherwise he is intercepted ahead on his route, or cut off at his marker. StandCm: how deep in
// the gate the body waits; GateRival: a rival standing at the gate to fight. False when the prize is given up.
bool RivalCarrierBody(const FContext& C, const FPrize& Prize, double StandCm, TFunctionRef<const FLDOpponentUnit*()> GateRival,
    FLDOpponentBodyIntent& Out, EReason& OutReason)
{
    const FVector& Foot = C.Self.FootCm;
    const FLDOpponentUnit* Seen = nullptr;
    for (const FLDOpponentUnit* Enemy : C.Enemies)
    {
        if (Enemy->ContenderId == Prize.Carrier && !Enemy->bProtected && !HandleSuppressed(C, *Enemy)) { Seen = Enemy; break; }
    }
    const double OwnGateCm = Prize.OwnGatePathCm.Get(C.Distance(Prize.GateCm));
    OutReason = EReason::ChaseCarrier;
    if (Prize.Reading())
    {
        const int64 RemainMs = Prize.bHeld ? MAX_int64 : FMath::Max<int64>(0, Prize.DeliverDueAtMs - C.Now);
        const bool bInGate = C.Distance(Prize.GateCm) <= Prize.GateRadiusCm;
        const double EtaMs = bInGate ? 0. : TravelMs(C, OwnGateCm - Prize.GateRadiusCm);
        FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::ChannelRush);
        Row.EtaMs = EtaMs >= double(MAX_int64 / 2) ? -1 : int64(EtaMs);
        Row.RemainMs = Prize.bHeld ? -1 : RemainMs;
        if (bInGate || EtaMs + double(C.AI.ChannelEtaMarginMs) <= double(RemainMs))
        {
            Note(C, Row, true);
            if (Seen) { Out = EngageBody(C, *Seen); return true; }
            ForgetTarget(C.State);
            // Standing in the gate holds his read (D0): wait there for him to show.
            if (bInGate) { Out = Halt(C); return true; }
            FActivationNeed Need;
            Need.bAllowDamage = false;
            const FVector Toward = (Prize.GateCm - Foot).GetSafeNormal2D();
            if (!Toward.IsNearlyZero()) { Need.DashDirection = Toward; }
            if (auto Dash = PickActivation(C, Need)) { Out = Dash.GetValue(); return true; }
            Out = WalkToTurfPoint(C, Prize.GateCm);
            return true;
        }
        Row.Event = ELDOpponentFinalEvent::ChannelLate;
        Note(C, Row, true);
        // Out of time: only a carrier already in reach is still worth a try; otherwise the next wave is played for.
        if (Seen && C.Distance(Seen->FootCm) <= C.AcquireRadiusCm) { Out = EngageBody(C, *Seen); return true; }
        ForgetTarget(C.State);
        return false;
    }
    // Review 0.17.0: nearer the gate or a pad than the bridge, a carrier out of reach is cut off there rather than trailed.
    FVector PadCm = FVector::ZeroVector;
    const int32 CutOff = GateCutOff(C, Prize, Seen, PadCm);
    if (Seen && CutOff == 0) { Out = EngageBody(C, *Seen); return true; }
    ForgetTarget(C.State);
    // 死章止损 for him: his walk at the public base speed (along his route when the routes are known).
    const double Speed = RivalSpeedCmPerSec(C);
    double HisGateCm = FVector::Dist2D(Prize.MarkerCm, Prize.GateCm);
    if (Prize.Routes)
    {
        const TArray<FVector>* Line = nullptr;
        const double Est = CarrierAlongCm(C, Prize, Line);
        HisGateCm = FMath::Max(0., LDFieldEscort::Length2DCm(*Line) - Est);
    }
    int64 NeedMs = 0, LeftMs = 0;
    if (Speed > 0 && PrizeDead(C, Prize, HisGateCm / Speed * 1000., NeedMs, LeftMs))
    {
        FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::DeadEmblem);
        Row.EtaMs = NeedMs;
        Row.RemainMs = LeftMs;
        Row.Cause = 1;
        Note(C, Row, true);
        return false;
    }
    if (Prize.Routes && AmbushBody(C, Prize, Out)) { OutReason = EReason::AmbushGate; return true; }
    if (CutOff == 2)
    {
        OutReason = EReason::AmbushGate;
        Out = WalkToTurfPoint(C, PadCm);
        return true;
    }
    if (CutOff == 1 || FVector::Dist2D(Prize.MarkerCm, Prize.GateCm) < OwnGateCm)
    {
        // He gets there first, or the body cutting him off does; his read is what can still be held (standing in) or broken.
        OutReason = EReason::AmbushGate;
        if (C.Distance(Prize.GateCm) > StandCm) { Out = GateWalk(C, Prize); return true; }
        const FLDOpponentUnit* Rival = GateRival();
        Out = Rival ? EngageBody(C, *Rival) : Halt(C);
        return true;
    }
    if (Prize.Routes && InterceptBody(C, Prize, Out)) { return true; }
    Out = WalkToTurfPoint(C, Prize.MarkerCm);
    return true;
}

// 终局重整 (OPPONENT_AI.md「终局」): the playtests' AIs walked back into the turf one at a time and died 7.5 times each in the
// final (every death pays its killer SHOWDOWN.KillPoints). With no rival spray about to complete (bUrgent), a visible rival in
// or at the turf whom this body would lose to alone (ThreatWin below FinalEnterWinBp) and who fights no one else is not
// walked into: a body outside waits FinalHoldOutsideCm beyond the edge on the side away from him, at most FinalHoldMaxMs once
// it is healthy again (at AI.ResumeFarmHPRatio), and joins as soon as a third body takes him on; a body inside below that
// health steps out to the same place. A rival in the own attack range is fought. False when the turf is played as before.
bool FinalRegroupBody(const FContext& C, bool bUrgent, FLDOpponentBodyIntent& Out)
{
    auto& State = C.State;
    const bool bHealthy = RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, C.AI.ResumeFarmHPBp);
    if (bUrgent || (C.bInsideCircle && bHealthy)) { State.FinalHoldSinceMs = -1; return false; }
    const FLDOpponentUnit* Danger = nullptr;
    for (const FLDOpponentUnit* Enemy : C.Enemies)
    {
        if (Enemy->bProtected || FVector::Dist2D(Enemy->FootCm, C.TurfCentreCm) > C.CaptureRadiusCm + C.AttackRangeCm
            || ThreatWin(C, *Enemy) * 10000. >= double(LDOpponentPolicy::FinalEnterWinBp)) { continue; }
        const bool bBusy = C.Enemies.ContainsByPredicate([Enemy, &C](const FLDOpponentUnit* Other)
            { return Other != Enemy && !Other->bProtected && FVector::Dist2D(Other->FootCm, Enemy->FootCm) <= C.AcquireRadiusCm; });
        if (bBusy) { continue; }
        if (!Danger || C.Distance(Enemy->FootCm) < C.Distance(Danger->FootCm)) { Danger = Enemy; }
    }
    if (!Danger) { State.FinalHoldSinceMs = -1; return false; }
    if (!C.bInsideCircle && bHealthy)
    {
        if (State.FinalHoldSinceMs < 0) { State.FinalHoldSinceMs = C.Now; }
        if (C.Now - State.FinalHoldSinceMs > LDOpponentPolicy::FinalHoldMaxMs) { return false; }
    }
    if (C.Distance(Danger->FootCm) <= C.AttackRangeCm) { Out = EngageBody(C, *Danger); return true; }
    ForgetTarget(State);
    FVector Out2D = (C.Self.FootCm - C.TurfCentreCm).GetSafeNormal2D();
    const FVector Away = (C.Self.FootCm - Danger->FootCm).GetSafeNormal2D();
    FVector Dir = (Out2D + Away).GetSafeNormal2D();
    if (Dir.IsNearlyZero()) { Dir = !Out2D.IsNearlyZero() ? Out2D : Away; }
    if (Dir.IsNearlyZero()) { return false; }
    FVector Point = C.TurfCentreCm + Dir * (C.CaptureRadiusCm + LDOpponentPolicy::FinalHoldOutsideCm);
    Point.Z = C.Self.FootCm.Z;
    FActivationNeed Need;
    Need.bProtect = C.NeedProtection();
    Need.bCleanseRoot = C.Rooted();
    Need.bAllowDamage = false;
    Need.Target = Danger;
    if (C.bInsideCircle)
    {
        const FVector Toward = (Point - C.Self.FootCm).GetSafeNormal2D();
        if (!Toward.IsNearlyZero()) { Need.DashDirection = Toward; }
    }
    if (auto Activation = PickActivation(C, Need)) { Out = Activation.GetValue(); return true; }
    Out = C.Distance(Point) <= LDOpponentPolicy::FinalHoldOutsideCm * .5 ? Halt(C) : WalkToTurfPoint(C, Point);
    return true;
}

// Turf Rush (App Spec §2.2), read only from the public view and the own sight; distances to the turf and the gate are the
// own complete paths when the world answered. In order: the carrier walks the emblem to the gate (CarryWalk: its stall
// guard, the side route past a blocked bridge, the 加速带) and reads there, hitting only what is in attack range, or gives a
// dead emblem up for the turf; the emblem on the ground is taken while the body still reaches it before it expires; a rival
// carrier is played as RivalCarrierBody says; with no emblem to play for the body sprays in the turf, or waits by it while it
// is closed or not open yet. False without a published turf and gate.
bool TurfBody(const FContext& C, FLDOpponentBodyIntent& Out, EReason& OutReason)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_TurfBody);
    const FLDOpponentPublicMatch& Public = C.Frame.Public;
    if (!(Public.TurfRadiusCm > 0) || Public.Gates.IsEmpty() || !C.Capture) { return false; }
    const FVector& Foot = C.Self.FootCm;
    const FLDDeliveryGateView& Gate = Public.Gates[0];
    const FLDEmblemView* Emblem = Public.Emblems.IsEmpty() ? nullptr : &Public.Emblems[0];
    const FPrize Prize = Emblem ? FinalPrize(C, *Emblem, Gate) : FPrize();
    SyncPrize(C, Emblem && Emblem->Carrier.IsValid() ? Prize.Key : 0);
    // Rivals seen standing at the gate (an ambush, or a carrier's company) are fought by a body that holds the gate.
    const auto GateRival = [&C, &Gate]() -> const FLDOpponentUnit*
    {
        for (const FLDOpponentUnit* Enemy : C.Enemies)
        {
            if (!Enemy->bProtected && !HandleSuppressed(C, *Enemy) && C.Distance(Enemy->FootCm) <= C.AttackRangeCm
                && FVector::Dist2D(Enemy->FootCm, Gate.CentreCm) <= Gate.RadiusCm + C.AttackRangeCm) { return Enemy; }
        }
        return nullptr;
    };
    if (Emblem && Emblem->Carrier == C.Self.ContenderId)
    {
        OutReason = EReason::CarryEmblem;
        // A rival standing in the gate holds the delivery read: a carrier inside the gate clears it first.
        if (FVector::Dist2D(Foot, Gate.CentreCm) <= Gate.RadiusCm)
        {
            const FLDOpponentUnit* Squatter = nullptr;
            for (const FLDOpponentUnit* Enemy : C.Enemies)
            {
                if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || FVector::Dist2D(Enemy->FootCm, Gate.CentreCm) > Gate.RadiusCm) { continue; }
                if (!Squatter || C.Distance(Enemy->FootCm) < C.Distance(Squatter->FootCm)) { Squatter = Enemy; }
            }
            if (Squatter) { Out = EngageBody(C, *Squatter); return true; }
        }
        ForgetTarget(C.State);
        // 死章止损: an emblem that cannot be read at the gate before it expires (or the final ends) is given up for the
        // turf, where the next wave's spray starts.
        int64 NeedMs = 0, LeftMs = 0;
        // In the gate the read is already the best chance left.
        if (FVector::Dist2D(Foot, Gate.CentreCm) > Gate.RadiusCm
            && PrizeDead(C, Prize, TravelMs(C, Prize.OwnGatePathCm.Get(C.Distance(Gate.CentreCm)) - Gate.RadiusCm), NeedMs, LeftMs))
        {
            FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::DeadEmblem);
            Row.EtaMs = NeedMs;
            Row.RemainMs = LeftMs;
            Note(C, Row, true);
            OutReason = EReason::ContestCapture;
            Out = CircleBody(C, false);
            return true;
        }
        if (FVector::Dist2D(Foot, Gate.CentreCm) > Gate.RadiusCm * .5) { Out = CarryWalk(C, Prize); return true; }
        // Channelling: leaving the gate breaks it, so only what already stands in attack range is hit.
        if (const FLDOpponentUnit* Rival = GateRival()) { Out = AttackBody(C, *Rival); return true; }
        Out = Halt(C);
        return true;
    }
    if (Emblem && !Emblem->Carrier.IsValid() && ReachesBefore(C, Emblem->PositionCm, Emblem->ExpireAtMs))
    {
        OutReason = EReason::TakeEmblem;
        ForgetTarget(C.State);
        Out = WalkToTurfPoint(C, Emblem->PositionCm);
        return true;
    }
    if (Emblem && Emblem->Carrier.IsValid() && RivalCarrierBody(C, Prize, Gate.RadiusCm, GateRival, Out, OutReason)) { return true; }
    OutReason = EReason::ContestCapture;
    const bool bUrgent = SprayUrgent(C);
    if (Smart(C, LDOpponentTactic::FinalRegroup) && FinalRegroupBody(C, bUrgent, Out)) { return true; }
    Out = CircleBody(C, bUrgent);
    return true;
}

bool ReachedPOI(const FContext& C, FName POI)
{
    const auto& Order = C.Frame.Order;
    return Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == POI && Order.Status == ELDOpponentOrderStatus::Completed;
}

// Whether the own carried F3 box (or a rival's) can still reach its dock in time (EscortBody's 死章止损, also checked when
// the errand is chosen).
bool EscortDead(const FContext& C, const FLDObjectiveView& Box)
{
    const FPrize Prize = EscortPrize(Box);
    const bool bOwn = Box.Carrier == C.Self.ContenderId;
    // In the dock the read is already the best chance left.
    if (bOwn && C.Distance(Box.CentreCm) <= Box.RadiusCm) { return false; }
    const double Speed = bOwn ? ToDouble(C.Self.Attributes.MoveSpeedCmPerSec) : RivalSpeedCmPerSec(C);
    const double Cm = bOwn ? C.Distance(Box.CentreCm) : FVector::Dist2D(Box.BoxCm, Box.CentreCm);
    int64 NeedMs = 0, LeftMs = 0;
    return Box.Carrier.IsValid() && Speed > 0 && PrizeDead(C, Prize, FMath::Max(0., Cm - Box.RadiusCm) / Speed * 1000., NeedMs, LeftMs);
}

// Phase 2B F3 (APP_SPEC §2.1): the black box, read from its public row and the own sight under the final's rules. The carrier
// walks it into the green-lit dock and reads there, first clearing a rival standing in the dock (who holds the read) and
// otherwise hitting only what already stands in reach; its walk keeps the stall guard (Phase 2F) and a box that can no
// longer make it is given up; a loose box is taken while the body still reaches it before it expires; a rival carrier is
// played as RivalCarrierBody says (without the final's routes). False when the body has nothing to play for.
bool EscortBody(const FContext& C, const FLDObjectiveView& Box, FLDOpponentBodyIntent& Out, EReason& OutReason)
{
    if (!C.Capture || !(Box.RadiusCm > 0.f)) { return false; }
    const FVector& Foot = C.Self.FootCm;
    const FVector Dock = Box.CentreCm;
    const double Radius = Box.RadiusCm;
    const FPrize Prize = EscortPrize(Box);
    SyncPrize(C, Box.Carrier.IsValid() ? Prize.Key : 0);
    const auto DockRival = [&C, &Dock, Radius](double Reach) -> const FLDOpponentUnit*
    {
        const FLDOpponentUnit* Best = nullptr;
        for (const FLDOpponentUnit* Enemy : C.Enemies)
        {
            if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || FVector::Dist2D(Enemy->FootCm, Dock) > Radius + Reach) { continue; }
            if (!Best || C.Distance(Enemy->FootCm) < C.Distance(Best->FootCm)) { Best = Enemy; }
        }
        return Best;
    };
    if (Box.Carrier == C.Self.ContenderId)
    {
        OutReason = EReason::CarryEmblem;
        if (FVector::Dist2D(Foot, Dock) <= Radius)
        {
            // A rival standing in the dock holds the read: clear him first.
            if (const FLDOpponentUnit* Squatter = DockRival(0.)) { Out = EngageBody(C, *Squatter); return true; }
        }
        ForgetTarget(C.State);
        if (FVector::Dist2D(Foot, Dock) > Radius && EscortDead(C, Box))
        {
            FLDOpponentFinalNote Row = PrizeNote(Prize, ELDOpponentFinalEvent::DeadEmblem);
            Row.RemainMs = PrizeLeftMs(C, Prize);
            Note(C, Row, true);
            return false;
        }
        if (FVector::Dist2D(Foot, Dock) > Radius * .5) { Out = CarryWalk(C, Prize); return true; }
        // Reading: leaving the dock breaks it, so only what already stands in attack range is hit.
        const FLDOpponentUnit* Rival = DockRival(C.AttackRangeCm);
        Out = Rival && C.Distance(Rival->FootCm) <= C.AttackRangeCm ? AttackBody(C, *Rival) : Halt(C);
        return true;
    }
    if (!Box.Carrier.IsValid())
    {
        if (!ReachesBefore(C, Box.BoxCm, Box.BoxExpireAtMs)) { return false; }
        OutReason = EReason::TakeEmblem;
        ForgetTarget(C.State);
        Out = WalkToTurfPoint(C, Box.BoxCm);
        return true;
    }
    return RivalCarrierBody(C, Prize, Radius * .5, [&]() { return DockRival(C.AttackRangeCm); }, Out, OutReason);
}

// The decision's telemetry notes, with one ReserveHeld note per prize when a cast was held back for the 打断底牌.
void FlushFinalNotes(const FContext& C, TArray<FLDOpponentFinalNote>& Out)
{
    if (C.bReserveHeld && C.Reserved.IsSet())
    {
        FLDOpponentFinalNote Row;
        Row.Event = ELDOpponentFinalEvent::ReserveHeld;
        Row.Slot = C.Reserved.GetValue();
        for (const FLDEmblemView& Emblem : C.Frame.Public.Emblems)
        {
            if (Emblem.Carrier.IsValid() && Emblem.Carrier != C.Self.ContenderId) { Row.Serial = Emblem.Serial; Row.Carrier = Emblem.Carrier; }
        }
        for (const FLDObjectiveView& Box : C.Frame.Public.Objectives)
        {
            if (Box.Kind == ELDObjectiveKind::Escort && Box.Carrier.IsValid() && Box.Carrier != C.Self.ContenderId)
            {
                Row.Serial = (uint64(1) << 62) | Box.Serial;
                Row.Carrier = Box.Carrier;
            }
        }
        Note(C, Row, true);
    }
    Out = MoveTemp(C.Notes);
}

const FLDOpponentPOI* PickRetreat(const FContext& C)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_PickRetreat);
    FVector Centroid = FVector::ZeroVector;
    for (const auto* Threat : C.Threats) { Centroid += Threat->FootCm; }
    Centroid /= double(C.Threats.Num());
    const FVector Away = (C.Self.FootCm - Centroid).GetSafeNormal2D();
    const auto LeadsAway = [&C, &Away](const FLDOpponentPOI& POI)
    {
        return Away.IsNearlyZero() || FVector::DotProduct((POI.FootCm - C.Self.FootCm).GetSafeNormal2D(), Away) >= 0;
    };
    // Public ground only: never the circle, the abandoned camp, a camp with visible members or the place this body has
    // just reached.
    const auto Usable = [&C](const FLDOpponentPOI& POI)
    {
        if (POI.Kind == ELDOpponentPOIKind::Capture || POI.Kind == ELDOpponentPOIKind::RecoveryOrb || POI.Kind == ELDOpponentPOIKind::PointOrb
            || POI.Id == C.State.VisitPOI
            || C.Suppressed(FContext::PathKey(POI.Id)) || ReachedPOI(C, POI.Id)) { return false; }
        for (const auto& Unit : C.Frame.Units)
        {
            if (Unit.Kind == ELDOpponentUnitKind::CampMember && C.CampOf(Unit) == &POI) { return false; }
        }
        return true;
    };
    // An escape commits to its place while that still leads away; re-ranking near-equal places on every decision
    // would turn it into circling around the pursuer.
    if (const FLDOpponentPOI* Kept = C.State.RetreatPOI.IsNone() ? nullptr : C.FindPOI(C.State.RetreatPOI);
        Kept && Usable(*Kept) && LeadsAway(*Kept))
    {
        return Kept;
    }
    struct FRank
    {
        bool bAway = false;
        bool bBeyondSight = false;
        double Lead = 0;
        double SelfDistance = 0;
    };
    // Leading away first, then ending beyond the nearest threat's sight, then the widest lead over that threat,
    // then nearest, then stable id.
    const auto Before = [](const FRank& A, const FLDOpponentPOI& APOI, const FRank& B, const FLDOpponentPOI& BPOI)
    {
        if (A.bAway != B.bAway) { return A.bAway; }
        if (A.bBeyondSight != B.bBeyondSight) { return A.bBeyondSight; }
        if (A.Lead != B.Lead) { return A.Lead > B.Lead; }
        if (A.SelfDistance != B.SelfDistance) { return A.SelfDistance < B.SelfDistance; }
        return APOI.Id.Compare(BPOI.Id) < 0;
    };
    const FLDOpponentPOI* Best = nullptr;
    FRank BestRank;
    for (const auto& POI : C.Frame.POIs)
    {
        if (!Usable(POI)) { continue; }
        double ThreatDistance = TNumericLimits<double>::Max();
        bool bBeyondSight = true;
        for (const auto* Threat : C.Threats)
        {
            const double Distance = FVector::Dist2D(POI.FootCm, Threat->FootCm);
            ThreatDistance = FMath::Min(ThreatDistance, Distance);
            const double Radius = C.VisionRadiusCm * LDObservation::HeightRadiusScale(C.Catalog.Get().Parameters.VisionRange,
                Threat->SightGroundZ.Get(Threat->FootCm.Z),POI.SightGroundZ.Get(POI.FootCm.Z));
            bBeyondSight &= Distance > Radius;
        }
        FRank Rank;
        Rank.bAway = LeadsAway(POI);
        Rank.bBeyondSight = bBeyondSight;
        Rank.SelfDistance = C.Distance(POI.FootCm);
        Rank.Lead = ThreatDistance - Rank.SelfDistance;
        if (!Best || Before(Rank, POI, BestRank, *Best))
        {
            Best = &POI;
            BestRank = Rank;
        }
    }
    C.State.RetreatPOI = Best ? Best->Id : NAME_None;
    return Best;
}

FLDOpponentBodyIntent DisengageBody(const FContext& C)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_DisengageBody);
    ForgetTarget(C.State);
    const FLDOpponentPOI* Retreat = PickRetreat(C);
    const FLDOpponentUnit* Nearest = nullptr;
    for (const auto* Threat : C.Threats)
    {
        if (!Nearest || C.Distance(Threat->FootCm) < C.Distance(Nearest->FootCm)) { Nearest = Threat; }
    }
    FActivationNeed Need;
    Need.bProtect = true;
    Need.bCleanseRoot = C.Rooted();
    Need.bAllowDamage = false;
    Need.Target = Nearest;
    if (Retreat)
    {
        const FVector Direction = (Retreat->FootCm - C.Self.FootCm).GetSafeNormal2D();
        if (!Direction.IsNearlyZero()) { Need.DashDirection = Direction; }
    }
    if (auto Activation = PickActivation(C, Need)) { return Activation.GetValue(); }
    if (!Retreat) { return Halt(C); }
    if (!C.CanAttempt(FContext::PathKey(Retreat->Id))) { return Halt(C); }
    return MoveTo(C, *Retreat);
}

// Review1-C 围猎: a rival worth opening on whatever the health bars say: the trending leader (上热搜), one already fighting a
// third contender (another visible contender within the acquisition radius of it) or one at most AI.OpenWeakTargetHPRatio of
// its health. Review1-D: only for a body not itself at a disadvantage (at least AI.ResumeFarmHPRatio of its own health, and the
// rival's visible pool at most AI.ArenaOutmatchMaxHPRatio of its own, the arena's outmatch rule), so a weak body still avoids
// a stronger rival.
bool SoftTarget(const FContext& C, const FLDOpponentUnit& Unit)
{
    if (Unit.Kind != ELDOpponentUnitKind::Contender) { return false; }
    if (!RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, C.AI.ResumeFarmHPBp) || !Unit.MaxHpP2.IsSet()
        || double(Unit.MaxHpP2.GetValue()) * 10000. > double(C.Self.MaxHpP2) * double(C.AI.ArenaOutmatchMaxHPBp)) { return false; }
    if (C.Frame.Public.Leader.IsValid() && Unit.ContenderId == C.Frame.Public.Leader) { return true; }
    if (Unit.HpP2.IsSet() && Unit.MaxHpP2.IsSet() && Unit.MaxHpP2.GetValue() > 0
        && !RatioAtLeast(Unit.HpP2.GetValue(), Unit.MaxHpP2.GetValue(), C.AI.OpenWeakTargetHPBp + 1)) { return true; }
    for (const FLDOpponentUnit* Other : C.Enemies)
    {
        if (Other != &Unit && !Other->bProtected && FVector::Dist2D(Other->FootCm, Unit.FootCm) <= C.AcquireRadiusCm) { return true; }
    }
    return false;
}

// A new fight is opened only from at least AI.ResumeFarmHPBp of the own HP and against a rival whose visible health does not
// exceed the own (a SoftTarget needs only the own health); a rival whose health is not authorized is judged by the own health
// alone.
bool WorthOpening(const FContext& C, const FLDOpponentUnit& Unit)
{
    if (!RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, C.AI.ResumeFarmHPBp)) { return false; }
    // 威胁档案: whatever the bars say, a rival this body has been seen to lose to is not opened on.
    if (Smart(C, LDOpponentTactic::Dossier) && ThreatWin(C, Unit) * 10000. < double(Persona(C).OpenWinBp)) { return false; }
    return !Unit.HpP2.IsSet() || Unit.HpP2.GetValue() <= C.Self.HpP2 || SoftTarget(C, Unit);
}

// A visible rival inside ReachCm (the acquisition radius by default) that is stronger on both visible health bars (more
// health now and a larger pool, which grows with level) and no SoftTarget; nullptr otherwise.
const FLDOpponentUnit* StrongerRival(const FContext& C, double ReachCm = -1.)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_StrongerRival);
    const double Reach = ReachCm < 0 ? C.AcquireRadiusCm : ReachCm;
    const FLDOpponentUnit* Best = nullptr;
    for (const auto* Unit : C.Enemies)
    {
        if (C.Distance(Unit->FootCm) > Reach) { continue; }
        const bool bBars = Unit->HpP2.IsSet() && Unit->MaxHpP2.IsSet() && Unit->HpP2.GetValue() > C.Self.HpP2
            && Unit->MaxHpP2.GetValue() > C.Self.MaxHpP2 && !SoftTarget(C, *Unit);
        // 威胁档案: a rival the dossier says this body clearly loses to is stronger whatever the bars say.
        const bool bDossier = Smart(C, LDOpponentTactic::Dossier) && ThreatWin(C, *Unit) * 10000. < double(Persona(C).AvoidWinBp);
        if (!bBars && !bDossier) { continue; }
        if (!Best || C.Distance(Unit->FootCm) < C.Distance(Best->FootCm)) { Best = Unit; }
    }
    return Best;
}

// Review1-C: the camp member the visit fights is visible below AI.CampFinishHPRatio of its health, so a rival seen at the
// edge of sight does not end the visit (and send the member home to heal); only one in attack range does.
bool FinishingCamp(const FContext& C)
{
    if (C.State.VisitEngagedAtMs == 0 || !C.State.TargetHandle.IsValid()) { return false; }
    for (const FLDOpponentUnit& Unit : C.Frame.Units)
    {
        if (Unit.Handle != C.State.TargetHandle || Unit.Kind != ELDOpponentUnitKind::CampMember || Unit.bReturning) { continue; }
        return Unit.HpP2.IsSet() && Unit.MaxHpP2.IsSet() && Unit.MaxHpP2.GetValue() > 0
            && !RatioAtLeast(Unit.HpP2.GetValue(), Unit.MaxHpP2.GetValue(), C.AI.CampFinishHPBp);
    }
    return false;
}

// 残血收尾 (OPPONENT_AI.md): the visit's target is its camp's last visible member still standing and is nearly down
// (FinishingCamp), no rival contender or Boss is in sight and the own health is at least FinishCampMinHPBp: worth finishing
// rather than walking away from at the retreat line.
bool FinishingLastMember(const FContext& C)
{
    if (!Smart(C, LDOpponentTactic::FinishLast) || !C.Enemies.IsEmpty() || C.Boss || !FinishingCamp(C)
        || !RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, LDOpponentPolicy::FinishCampMinHPBp)) { return false; }
    const FLDOpponentPOI* Camp = C.State.VisitPOI.IsNone() ? nullptr : C.FindPOI(C.State.VisitPOI);
    if (!Camp) { return false; }
    for (const FLDOpponentUnit* Member : C.MembersOf(*Camp))
    {
        if (!Member->bReturning && Member->Handle != C.State.TargetHandle) { return false; }
    }
    return true;
}

// The current engage target while its engagement budget lasts; a spent budget suppresses it for this visibility interval.
const FLDOpponentUnit* ContinuedTarget(const FContext& C)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_ContinuedTarget);
    for (const auto* Unit : C.Enemies)
    {
        if (!IsCurrentTarget(C, *Unit) || Unit->bProtected || HandleSuppressed(C, *Unit)) { continue; }
        if (C.Now - C.State.TargetEngagedAtMs <= C.AI.EngagementBudgetMs) { return Unit; }
        // Budget spent on this visibility interval: stop chasing without inventing a stronger target.
        C.State.Failures.Suppress(FContext::EngagementKey(NAME_None, Unit->Handle), C.Print(ELDOpponentFailure::Engagement));
        ForgetTarget(C.State);
        break;
    }
    return nullptr;
}

const TArray<const FLDOpponentUnit*>& CampMembers(const FContext& C, const FLDOpponentPOI& Camp)
{
    return C.MembersOf(Camp);
}

// OutRate (optional): the chosen camp's XP per ms of walk and clear; 0 when none is chosen.
double PointXP(const FContext& C);

// bBehind (Review1-C): the Low and Mid reserve drop to AI.BehindCampReserveHPRatio (SelectCamp's fallback for a body far
// below the median level when no camp is feasible under the ordinary reserves). RouteTo (playtest 0.17.0): only a camp whose
// leash circle the straight walk to RouteTo crosses, rated by the walk it adds to that trip instead of the walk to it.
const FLDOpponentPOI* SelectCampWith(const FContext& C, double* OutRate, bool bBehind, const FVector* RouteTo = nullptr)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_SelectCamp);
    if (OutRate) { *OutRate = 0; }
    const auto& Self = C.Self;
    // The opening pick is part of the starting build; growth means a level gained.
    const bool bGrowth = Self.Level > 1;
    const bool bHighEntry = bGrowth && RatioAtLeast(Self.HpP2, Self.MaxHpP2, C.AI.HighCampEntryHPBp);
    // The Mid tier sits between, at half the High entry HP; Review1-C: its cost estimate alone (EstimateSpeciesCost) decides
    // whether a body that has not levelled yet can take it.
    const bool bMidEntry = RatioAtLeast(Self.HpP2, Self.MaxHpP2, C.AI.HighCampEntryHPBp / 2);
    FLDCampCostInput Input;
    Input.CurrentHpP2 = Self.HpP2;
    Input.MaxHpP2 = Self.MaxHpP2;
    Input.Attributes = Self.Attributes;
    Input.BasicReadyInMs = FMath::Max<int64>(0, Self.BasicReadyAtMs - C.Now);
    Input.EngagementBudgetMs = C.AI.EngagementBudgetMs;
    // Per creature: feasible under the reserve, the slowest clear of its tier's species and its own camp's XP reward.
    struct FCampValue
    {
        bool bOk = false;
        int64 ClearMs = 0;
        int64 RewardXP = 0;
        double LeashCm = 0;
    };
    TMap<FString, FCampValue> Feasible;
    // The species estimates of one tier: every species of that tier, from the same input, stage, correction and reserve,
    // so each camp of the tier reads the same pass (feasible under the reserve, the slowest clear) instead of repeating it;
    // kept for the decision (FContext::TierCostMemo), as later camp picks read the same self.
    using FTierCost = FContext::FTierCost;
    const double MoveSpeed = ToDouble(Self.Attributes.MoveSpeedCmPerSec);
    // #198 outer §5: the first clear of a publicly marked camp also pays its tier's attribute points, valued like any point.
    const auto& Params = C.Catalog.Get().Parameters;
    const double Point = PointXP(C);
    const auto MarkXP = [&C, &Params, Point](const FLDOpponentPOI& POI)
    {
        if (!C.Frame.Public.MarkedCamps.Contains(POI.Id)) { return 0.; }
        const int64 Points = POI.Tier == ELDDemoCampTier::High ? Params.CampMarkHighPoints
            : POI.Tier == ELDDemoCampTier::Elite ? Params.CampMarkElitePoints : 0;
        return double(Points) * Point;
    };
    // D3 / Phase 2D 先清先结: the own commission's camps still open add their reward: the Elite camp its XP and points, each
    // High camp the High XP and points (either one completes the commission).
    const auto CommissionXP = [&C, &Self, &Params, Point](const FLDOpponentPOI& POI)
    {
        const FLDCommissionView& Own = Self.Commission;
        if (!Own.IsOpen() || C.Frame.Public.FieldNowMs >= Own.EndsAtT) { return 0.; }
        for (const auto& Camp : Own.Camps)
        {
            if (Camp.CampId != POI.Id || Camp.bDone || Camp.bVoid) { continue; }
            return Camp.bElite ? double(Own.EliteRewardXP) + double(Params.CommissionElitePoints) * Point
                : double(Own.MidRewardXP) + double(Params.CommissionMidPoints) * Point;
        }
        return 0.;
    };
    // XP-equivalent per ms of the walk there plus the estimated clear; a zero speed ranks by the clear alone. On a trip to
    // RouteTo the walk is the detour: there, then on to RouteTo, less the straight walk.
    const auto Rate = [&C, MoveSpeed, &MarkXP, &CommissionXP, RouteTo](const FLDOpponentPOI& POI, const FCampValue& Value)
    {
        const double WalkCm = RouteTo ? FMath::Max(0., C.Distance(POI.FootCm) + FVector::Dist2D(POI.FootCm, *RouteTo) - C.Distance(*RouteTo))
            : C.Distance(POI.FootCm);
        const double WalkMs = MoveSpeed > 0 ? WalkCm / MoveSpeed * 1000. : 0.;
        return (double(Value.RewardXP) + MarkXP(POI) + CommissionXP(POI)) / FMath::Max(1., WalkMs + double(Value.ClearMs));
    };
    const FLDOpponentPOI* Best = nullptr;
    double BestRate = 0;
    bool bBestVisible = false;
    for (const auto& POI : C.Frame.POIs)
    {
        // #97: the Upper, Elite and Ancient tiers take the High tier's entry and reserve rules, with their own (higher) cost
        // estimates.
        const bool bEntry = POI.Tier == ELDDemoCampTier::Low || (POI.Tier == ELDDemoCampTier::Mid ? bMidEntry : bHighEntry);
        if (POI.Kind != ELDOpponentPOIKind::Camp || !bEntry
            || !C.CanAttempt(FContext::PathKey(POI.Id)) || C.Suppressed(FContext::EngagementKey(POI.Id, FGuid()))
            || C.RecentlyVisited(POI.Id)) { continue; }
        if (!Feasible.Contains(POI.MonsterId))
        {
            const FLDDemoMonsterDefinition* Monster = nullptr;
            FString Error;
            bool bOk = false;
            FCampValue Value;
            // #97: a living camp spawned no later than now, so the current public stage bounds its growth from above.
            FLDDemoMonsterDefinition Grown;
            if (C.Catalog.FindMonster(POI.MonsterId, Monster, Error) && Monster
                && LDCampGrowth::ScaleBody(C.Catalog.Get().Parameters, *Monster,
                    LDCampGrowth::Stage(C.Catalog.Get().Parameters, C.Frame.Public.FieldNowMs), Grown, Error))
            {
                const uint8 Stage=LDCampGrowth::Stage(C.Catalog.Get().Parameters,C.Frame.Public.FieldNowMs);
                const int64 CorrectionBp=LDOpponentPolicy::OutputCorrectionBp(C.State);
                const FContext::FTierCostKey TierKey{Monster->Tier,bBehind,CorrectionBp,Stage};
                const FTierCost* Tier=C.TierCostMemo.Find(TierKey);
                if(!Tier)
                {
                    FTierCost Cost;
                    for(const auto& Possible:C.Catalog.Get().Monsters)
                    {
                        if(Possible.Tier!=Monster->Tier){continue;}
                        const auto Estimate=LDOpponentPolicy::EstimateSpeciesCost(Input,Self,Possible,Stage,
                            CorrectionBp,C.Catalog);
                        const int64 Low=bBehind?FMath::Min(C.AI.LowCampReserveHPBp,C.AI.BehindCampReserveHPBp):C.AI.LowCampReserveHPBp;
                        const int64 Mid=bBehind?FMath::Min((C.AI.LowCampReserveHPBp+C.AI.HighCampReserveHPBp)/2,C.AI.BehindCampReserveHPBp)
                            :(C.AI.LowCampReserveHPBp+C.AI.HighCampReserveHPBp)/2;
                        const int64 Reserve=Monster->Tier==ELDDemoCampTier::Low?Low
                            :Monster->Tier==ELDDemoCampTier::Mid?Mid:C.AI.HighCampReserveHPBp;
                        Cost.bOk &= Estimate.Status==ELDCampCostStatus::Ok && RatioAtLeast(Estimate.RemainingHpP2,Self.MaxHpP2,Reserve);
                        Cost.ClearMs=FMath::Max(Cost.ClearMs,Estimate.ClearMs);
                    }
                    Tier=&C.TierCostMemo.Add(TierKey,Cost);
                }
                bOk=Tier->bOk;
                Value.ClearMs=Tier->ClearMs;
                int64 PerMember=0;
                bOk &= LDCampGrowth::RewardXP(C.Catalog.Get().Parameters,*Monster,Stage,PerMember);
                Value.RewardXP=PerMember*Monster->CountPerCamp;
                Value.LeashCm=ToDouble(Monster->LeashRadiusCm);
            }
            Value.bOk=bOk;
            Feasible.Add(POI.MonsterId, Value);
        }
        const FCampValue& Value = Feasible.FindChecked(POI.MonsterId);
        if (!Value.bOk) { continue; }
        if (RouteTo && FMath::PointDistToSegment(FVector(POI.FootCm.X, POI.FootCm.Y, 0.), FVector(Self.FootCm.X, Self.FootCm.Y, 0.),
            FVector(RouteTo->X, RouteTo->Y, 0.)) > Value.LeashCm)
        { continue; }
        double PoiRate = Rate(POI, Value);
        // 危险记忆: a camp next to where a rival the own body would lose to was seen a moment ago pays a share of its rate.
        if (Smart(C, LDOpponentTactic::DangerMemory))
        {
            for (const FLDOpponentDossier& Row : C.State.Dossiers)
            {
                if (Row.LastSeenMs < 0 || Row.LastSeenMs == C.Now || C.Now - Row.LastSeenMs > LDOpponentPolicy::DangerRecallMs
                    || FVector::Dist2D(Row.LastSeenCm, POI.FootCm) > LDOpponentPolicy::DangerCampRadiusCm) { continue; }
                FLDOpponentUnit Ghost;
                Ghost.Kind = ELDOpponentUnitKind::Contender;
                Ghost.ContenderId = Row.Contender;
                Ghost.FootCm = Row.LastSeenCm;
                if (Row.LastSeenMaxHpP2 > 0) { Ghost.MaxHpP2 = Row.LastSeenMaxHpP2; }
                if (Row.LastSeenHpP2 >= 0) { Ghost.HpP2 = Row.LastSeenHpP2; }
                if (ThreatWin(C, Ghost) * 10000. < double(Persona(C).AvoidWinBp))
                {
                    PoiRate *= double(LDOpponentPolicy::DangerCampRateBp) / 10000.;
                    break;
                }
            }
        }
        bool bVisible = false;
        for (const auto* Member : CampMembers(C, POI)) { bVisible |= !Member->bReturning; }
        // The most XP-equivalent per ms (a marker's points included), then visible attackable members, then the least
        // recently visited, nearest, stable id.
        bool bBetter = !Best;
        if (Best)
        {
            const int64 Visited = C.VisitedAt(POI.Id), BestVisited = C.VisitedAt(Best->Id);
            const double Distance = C.Distance(POI.FootCm), BestDistance = C.Distance(Best->FootCm);
            bBetter = PoiRate != BestRate ? PoiRate > BestRate
                : bVisible != bBestVisible ? bVisible
                : Visited != BestVisited ? Visited < BestVisited
                : Distance != BestDistance ? Distance < BestDistance
                : POI.Id.Compare(Best->Id) < 0;
        }
        if (bBetter)
        {
            Best = &POI;
            BestRate = PoiRate;
            bBestVisible = bVisible;
        }
    }
    if (OutRate && Best) { *OutRate = BestRate; }
    return Best;
}

// The camp to farm (SelectCampWith); Review1-C: with no ordinary camp feasible, a body REWARD.CatchupXPMinLevelGap or more
// levels below the median lowers its Low/Mid reserve to AI.BehindCampReserveHPRatio instead of standing idle.
const FLDOpponentPOI* SelectCampOrBehind(const FContext& C, double* OutRate, const FVector* RouteTo)
{
    if (const FLDOpponentPOI* Camp = SelectCampWith(C, OutRate, false, RouteTo)) { return Camp; }
    const int64 Gap = C.Catalog.Get().Parameters.CatchupXPMinLevelGap;
    return Gap > 0 && C.Self.LevelsBehind >= Gap ? SelectCampWith(C, OutRate, true, RouteTo) : nullptr;
}

const FLDOpponentPOI* SelectCamp(const FContext& C, double* OutRate = nullptr)
{
    return SelectCampOrBehind(C, OutRate, nullptr);
}

// Playtest 0.17.0: the camp on the way to RouteTo (SelectCampWith's RouteTo: its leash circle on the straight walk, rated
// by the walk it adds), with SelectCamp's fallback for a body far behind.
const FLDOpponentPOI* WaysideCamp(const FContext& C, const FVector& RouteTo, double& OutRate)
{
    return SelectCampOrBehind(C, &OutRate, &RouteTo);
}

const FLDOpponentUnit* PickCampTarget(const FContext& C, const TArray<const FLDOpponentUnit*>& Members, bool& bAbandon)
{
    bAbandon = false;
    const FLDOpponentUnit* Best = nullptr;
    for (const auto* Member : Members)
    {
        // A member lost under this build is not re-picked while its visibility interval lasts.
        if (HandleSuppressed(C, *Member)) { continue; }
        const bool bReachable = !Member->bReturning || C.Distance(Member->FootCm) <= C.AttackRangeCm;
        if (IsCurrentTarget(C, *Member))
        {
            if (bReachable) { return Member; }
            // A returning target outside current reach ends the visit; no chase toward its home.
            bAbandon = true;
            return nullptr;
        }
        if (bReachable && (!Best || UnitBefore(C, *Member, *Best))) { Best = Member; }
    }
    return Best;
}

bool FarmBody(const FContext& C, FLDOpponentBodyIntent& Out)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_FarmBody);
    auto& State = C.State;
    const FLDOpponentPOI* Camp = State.VisitPOI.IsNone() ? nullptr : C.FindPOI(State.VisitPOI);
    if (Camp && State.VisitEngagedAtMs != 0 && C.Now - State.VisitEngagedAtMs > C.AI.EngagementBudgetMs)
    {
        State.Failures.Suppress(FContext::EngagementKey(Camp->Id, FGuid()), C.Print(ELDOpponentFailure::Engagement));
        C.RecordVisit(Camp->Id);
        EndVisit(State);
        Camp = nullptr;
    }
    if (Camp && C.Suppressed(FContext::PathKey(Camp->Id)))
    {
        EndVisit(State);
        Camp = nullptr;
    }
    for (int32 Attempt = 0; Attempt < 2; ++Attempt)
    {
        if (!Camp)
        {
            Camp = SelectCamp(C);
            if (!Camp) { return false; }
            EndVisit(State);
            State.VisitPOI = Camp->Id;
        }
        bool bAbandon = false;
        if (const FLDOpponentUnit* Target = PickCampTarget(C, CampMembers(C, *Camp), bAbandon))
        {
            if (State.VisitEngagedAtMs == 0) { State.VisitEngagedAtMs = C.Now; }
            Out = EngageBody(C, *Target);
            return true;
        }
        const auto& Order = C.Frame.Order;
        const bool bArrived = Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == Camp->Id
            && Order.Status == ELDOpponentOrderStatus::Completed;
        if (!bAbandon && !bArrived)
        {
            ForgetTarget(State);
            Out = C.CanAttempt(FContext::PathKey(Camp->Id)) ? MoveTo(C, *Camp) : Halt(C);
            return true;
        }
        // Arrival without an attackable member is only "nothing visible now", never "camp cleared".
        C.RecordVisit(Camp->Id);
        EndVisit(State);
        Camp = nullptr;
    }
    Out = Halt(C);
    return true;
}

// Utility errands: every optional field errand is valued in XP-equivalent per ms from approved rewards only, and the one with
// the most beats the best camp (SelectCamp's rate). An attribute point is worth the XP of the own level's step over the
// points that level pays; at the top level it is the AI's own AI.MaxLevelPointXP, decoupled from the overflow ladder (whose
// growing steps would otherwise make every later point look worth more and pull the AI off its farm).
double PointXP(const FContext& C)
{
    return LDOpponentPolicy::PointValueXP(C.Catalog.Get(), C.Self.Level);
}

double WalkMs(const FContext& C, const FVector& Point, double StopCm = 0.)
{
    const double Speed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
    return Speed > 0 ? FMath::Max(0., C.Distance(Point) - StopCm) / Speed * 1000. : 0.;
}

// The camp cost model on a single target: own basic attacks and skills (OwnOutput, with the observed correction) bring HpP2
// to zero through ResistP2 within BudgetMs; unset when a hit deals nothing or the kill takes longer.
TOptional<double> KillMs(const FContext& C, int64 HpP2, int64 ResistP2, int64 BudgetMs)
{
    if (HpP2 <= 0) { return 0.; }
    FLDCampCostInput Input;
    Input.CurrentHpP2 = C.Self.HpP2;
    Input.MaxHpP2 = C.Self.MaxHpP2;
    Input.Attributes = C.Self.Attributes;
    Input.BasicReadyInMs = FMath::Max<int64>(0, C.Self.BasicReadyAtMs - C.Now);
    Input.EngagementBudgetMs = BudgetMs;
    FLDOwnOutput Own;
    FString OwnError;
    Input.OutputScaleBp = LDOpponentPolicy::OwnOutput(C.Self, C.Catalog, ResistP2, Own, OwnError)
        ? Own.ScaleBp() * LDOpponentPolicy::OutputCorrectionBp(C.State) / 10000 : 10000;
    FLDDemoMonsterDefinition Body;
    Body.CountPerCamp = 1;
    Body.HPP2 = HpP2;
    Body.ResistP2 = ResistP2;
    Body.AttackP2 = 0;
    Body.AttackIntervalMs = 2;
    Body.AttackWindupMs = 1;
    const auto Estimate = LDOpponentPolicy::EstimateCampCost(Input, Body, C.Catalog);
    return Estimate.Status == ELDCampCostStatus::Ok ? TOptional<double>(double(Estimate.ClearMs)) : TOptional<double>();
}

// A rival's build is hidden, so its damage is taken to scale with its max HP as the own does (a mirror): the chance to win a
// straight fight is a / (a + b) with a = own HP x own max HP and b = rival HP x rival max HP.
double WinChance(const FContext& C, double RivalHp, double RivalMax)
{
    const double A = double(C.Self.HpP2) * double(C.Self.MaxHpP2);
    const double B = RivalHp * RivalMax;
    return A + B > 0 ? A / (A + B) : 0.;
}

// 威胁档案: the own sustained output on a contender (per ms, P2; the own resistance stands for his hidden one, as KillMs reads
// it), with the measured correction; 0 when it cannot be evaluated.
double OwnRivalPerMs(const FContext& C)
{
    if (!C.OwnRivalPerMsMemo.IsSet())
    {
        FLDOwnOutput Own;
        FString Error;
        C.OwnRivalPerMsMemo = LDOpponentPolicy::OwnOutput(C.Self, C.Catalog, C.Self.Attributes.ResistP2, Own, Error)
            ? Own.TotalPerMs * double(LDOpponentPolicy::OutputCorrectionBp(C.State)) / 10000. : 0.;
    }
    return C.OwnRivalPerMsMemo.GetValue();
}

// 威胁档案 (OPPONENT_AI.md): the chance to win against Unit from two kill times instead of the bare health mirror. The own
// kill time is his visible health over the own output; his is the own health over what he has been seen to deal to this body
// (RivalDamagePerMs, its prior the own output scaled by his visible pool over the own, so an unseen rival reads exactly as
// WinChance), plus half of what every other unprotected rival within the acquisition radius deals (a third body joins in).
double ThreatWin(const FContext& C, const FLDOpponentUnit& Unit)
{
    const double SelfMax = double(FMath::Max<int64>(1, C.Self.MaxHpP2));
    const auto PoolOf = [&C](const FLDOpponentUnit& Each)
        { return Each.MaxHpP2.IsSet() ? double(Each.MaxHpP2.GetValue()) : double(C.Self.MaxHpP2); };
    const double Max = PoolOf(Unit);
    const double Hp = Unit.HpP2.IsSet() ? double(Unit.HpP2.GetValue()) : Max;
    const double Own = OwnRivalPerMs(C);
    if (!Smart(C, LDOpponentTactic::Dossier) || !(Own > 0)) { return WinChance(C, Hp, Max); }
    // 集火: a third contender standing nearer to him than to the own body is taken to be fighting him.
    double OwnKillMs = FMath::Max(1., Hp) / Own;
    for (const FLDOpponentUnit* Other : C.Enemies)
    {
        if (!Smart(C, LDOpponentTactic::Focus) || Other == &Unit || Other->bProtected || FVector::Dist2D(Other->FootCm, Unit.FootCm) > C.AcquireRadiusCm
            || FVector::Dist2D(Other->FootCm, Unit.FootCm) >= C.Distance(Other->FootCm)) { continue; }
        OwnKillMs *= double(Persona(C).BrawlKillBp) / 10000.;
        break;
    }
    double Incoming = LDOpponentPolicy::RivalDamagePerMs(C.State, Unit.ContenderId, Own * Max / SelfMax);
    for (const FLDOpponentUnit* Other : C.Enemies)
    {
        if (Other == &Unit || Other->bProtected || C.Distance(Other->FootCm) > C.AcquireRadiusCm
            || (Smart(C, LDOpponentTactic::Focus) && FVector::Dist2D(Other->FootCm, Unit.FootCm) < C.Distance(Other->FootCm))) { continue; }
        Incoming += .5 * LDOpponentPolicy::RivalDamagePerMs(C.State, Other->ContenderId, Own * PoolOf(*Other) / SelfMax);
    }
    if (!(Incoming > 0)) { return 1.; }
    return LDOpponentPolicy::DuelWinChance(OwnKillMs, double(C.Self.HpP2) / Incoming);
}

// The XP a contender kill pays this body for a victim of VictimLevel (plus the trending bounty), or 0 on invalid data.
double KillGainXP(const FContext& C, uint8 VictimLevel, bool bBounty)
{
    const auto& Content = C.Catalog.Get();
    const auto& P = Content.Parameters;
    LDProgression::FRewardAmounts Base;
    int64 Scaled = 0;
    if (LDProgression::ContenderKillReward(P, uint8(Content.Progression.MaxLevel), VictimLevel, Base) != ELDGrowthReason::None
        || LDProgression::LevelGapXP(P, Base.XP, C.Self.Level, VictimLevel, Scaled) != ELDGrowthReason::None) { return 0.; }
    // Phase 2D: the trending victim's public bounty pool, clamped to the payout range.
    const int64 Bounty = FMath::Clamp<int64>(C.Frame.Public.LeaderBountyPool, P.BountyPoints, FMath::Max(P.BountyPoints, P.BountyMaxPoints));
    return double(Scaled) + (bBounty ? double(P.BountyXP) + double(Bounty) * PointXP(C) : 0.);
}

// A fight's rate: its expected gain minus the farm time a death would cost (the respawn wait at the farm rate), per ms of
// walk and kill. Unset when it is not worth it at all or the kill does not fit the engagement budget.
TOptional<double> FightRate(const FContext& C, double RivalHp, double RivalMax, double GainXP, double WalkTimeMs, double FarmRate,
    const FLDOpponentUnit* Rival = nullptr)
{
    const TOptional<double> Kill = KillMs(C, int64(RivalHp), C.Self.Attributes.ResistP2, C.AI.EngagementBudgetMs);
    if (!Kill.IsSet()) { return TOptional<double>(); }
    // A seen rival is judged by his dossier (ThreatWin); the unseen leader of a hunt by the mirror.
    const double Win = Rival ? ThreatWin(C, *Rival) : WinChance(C, RivalHp, RivalMax);
    const double DeathXP = double(LDPacing::FieldRespawnWaitMs(C.Catalog.Get().Parameters, C.Self.Level)) * FarmRate;
    const double Expected = Win * GainXP - (1. - Win) * DeathXP;
    if (!(Expected > 0)) { return TOptional<double>(); }
    return Expected / FMath::Max(1., WalkTimeMs + Kill.GetValue());
}

// The online correction of OwnOutput: while the own target is a camp member in reach, the HP it visibly lost between two
// close decisions is weighed against what the analytic output predicted for that span. Both sums decay so the newest build
// counts most. Other attackers on the same member and its leech blur the sample; OutputCorrectionBp bounds the result.
void WatchOutput(const FContext& C)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_WatchOutput);
    FLDOpponentPolicyState& State = C.State;
    const FLDOpponentUnit* Target = nullptr;
    for (const auto& Unit : C.Frame.Units)
    {
        if (Unit.Handle == State.TargetHandle && Unit.Kind == ELDOpponentUnitKind::CampMember && Unit.HpP2.IsSet()) { Target = &Unit; }
    }
    if (!Target || !State.TargetHandle.IsValid() || C.Distance(Target->FootCm) > C.AttackRangeCm || Target->bReturning)
    {
        State.OutputWatchHandle.Invalidate();
        return;
    }
    const int64 Hp = Target->HpP2.GetValue();
    const int64 SpanMs = C.Now - State.OutputWatchAtMs;
    if (State.OutputWatchHandle == Target->Handle && SpanMs > 0 && SpanMs <= 2000 && Hp < State.OutputWatchHpP2)
    {
        const FLDDemoMonsterDefinition* Monster = nullptr;
        FLDDemoMonsterDefinition Grown;
        FLDOwnOutput Own;
        FString Error;
        const auto& Params = C.Catalog.Get().Parameters;
        if (C.Catalog.FindMonster(Target->MonsterId, Monster, Error) && Monster
            && LDCampGrowth::ScaleBody(Params, *Monster, LDCampGrowth::Stage(Params, C.Frame.Public.FieldNowMs), Grown, Error)
            && LDOpponentPolicy::OwnOutput(C.Self, C.Catalog, Grown.ResistP2, Own, Error) && Own.TotalPerMs > 0)
        {
            State.OutputObservedP2 = State.OutputObservedP2 * .995 + double(State.OutputWatchHpP2 - Hp);
            State.OutputPredictedP2 = State.OutputPredictedP2 * .995 + Own.TotalPerMs * double(SpanMs);
        }
    }
    State.OutputWatchHandle = Target->Handle;
    State.OutputWatchHpP2 = Hp;
    State.OutputWatchAtMs = C.Now;
}

enum class EErrand : uint8 { None, Engage, Airdrop, Objective, Dealer, Locker, Hunt, Orb, Escort, Wayside };

struct FErrand
{
    EErrand Kind = EErrand::None;
    double Rate = 0;
    const FLDOpponentUnit* Unit = nullptr;
    const FLDOpponentPOI* POI = nullptr;
    // Objective and Escort: the public row taken.
    const FLDObjectiveView* View = nullptr;
};

// Prefer a reachable, viable arena over routine farming, including a camp already started. Other errands still compete
// on XP-equivalent per ms; immediate danger, current fights and recovery retain their priority.
FErrand ChooseErrand(const FContext& C)
{
    C.ErrandTrace.Reset();
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_ChooseErrand);
    const auto& P = C.Catalog.Get().Parameters;
    const auto& Public = C.Frame.Public;
    double FarmRate = 0;
    SelectCamp(C, &FarmRate);
    FErrand Best;
    Best.Rate = FarmRate;
    const FLDObjectiveView* GoalView = nullptr;
    const FLDOpponentPOI* Goal = C.ObjectiveTarget(&GoalView);
    static const FLDObjectiveView NoView;
    const FLDObjectiveView& View = GoalView ? *GoalView : NoView;
    const double Point = PointXP(C);
    const double Wait = double(FMath::Max<int64>(0, View.OpensAtT - Public.FieldNowMs));
    // Phase 2B F3: the carrier of the black box always takes it to the dock; anyone else weighs taking the loose box or cutting
    // the carrier off like any other errand.
    if (const FLDObjectiveView* Box = C.OpenEscort(); Box && C.Self.Phase == ELDLifePhase::Alive && !EscortDead(C, *Box))
    {
        const double Reward = double(P.Objective.EscortRewardXP) + double(P.Objective.EscortPoints) * Point;
        if (Box->Carrier == C.Self.ContenderId) { return FErrand{EErrand::Escort, TNumericLimits<double>::Max(), nullptr, nullptr, Box}; }
        if (RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, C.AI.ObjectiveEntryHPBp) && C.CanWalk())
        {
            // The loose box within twice the objective reach (it is the act's one prize); a carried one is cut off at the dock.
            const FVector Target = Box->Carrier.IsValid() ? Box->CentreCm : Box->BoxCm;
            if (C.Distance(Target) <= 2. * C.ObjectiveReachCm)
            {
                const double Time = WalkMs(C, Target, double(Box->RadiusCm) * .5) + double(Box->SprayNeedMs);
                Best = FErrand{EErrand::Escort, Reward / FMath::Max(1., Time) * (Box->Carrier.IsValid() ? .5 : 1.), nullptr, nullptr, Box};
            }
        }
    }
    if (Goal && View.Kind == ELDObjectiveKind::Arena && ToDouble(C.Self.Attributes.MoveSpeedCmPerSec) > 0)
    {
        const double Arrival = FMath::Max(Wait, WalkMs(C, Goal->FootCm, View.RadiusCm));
        const double UntilClose = double(View.ClosesAtT - Public.FieldNowMs);
        const FLDOpponentUnit* RivalInside = nullptr;
        int32 Seen = 0;
        // Review1-C: from outside the cage only the own health under AI.ResumeFarmHPRatio, or a rival inside whose pool is
        // above AI.ArenaOutmatchMaxHPRatio of the own, turns the body away.
        bool bOutmatched = !RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, C.AI.ResumeFarmHPBp);
        for (const auto* Enemy : C.Enemies)
        {
            if (!View.ContainsFoot(Enemy->FootCm)) { continue; }
            ++Seen;
            RivalInside = Enemy;
            bOutmatched |= Enemy->MaxHpP2.IsSet()
                && double(Enemy->MaxHpP2.GetValue()) * 10000. > double(C.Self.MaxHpP2) * double(C.AI.ArenaOutmatchMaxHPBp);
        }
        if (!bOutmatched && Arrival < UntilClose)
        {
            // The expected stay in the cage is capped at AI.ArenaStayCapSec.
            double Time = Arrival + FMath::Min(UntilClose - Arrival, double(C.AI.ArenaStayCapMs));
            if (Seen == 1 && !RivalInside->bProtected && RivalInside->HpP2.IsSet())
            {
                if (const TOptional<double> Kill = KillMs(C, RivalInside->HpP2.GetValue(), C.Self.Attributes.ResistP2, C.AI.EngagementBudgetMs))
                {
                    Time = FMath::Min(Time, FMath::Max(Arrival, WalkMs(C, RivalInside->FootCm, C.AttackRangeCm)) + *Kill);
                }
            }
            const int32 Entrants = FMath::Max(2, Seen + 1);
            // The winner's pay and the entrant's 参与保底 (OBJECTIVE.ArenaFloorPoints).
            const double Value = double(P.Objective.ArenaRewardXP)
                + double(P.Objective.ArenaWinnerPoints(Entrants) + P.Objective.ArenaFloorPoints) * Point;
            Best = FErrand{EErrand::Objective, Value / FMath::Max(1., Time), nullptr, Goal, GoalView};
        }
    }
    C.ErrandTrace.Emplace(uint8(255), FarmRate);
    const auto Offer = [&Best, &C](EErrand Kind, double Rate, const FLDOpponentPOI* POI, const FLDOpponentUnit* Unit,
        const FLDObjectiveView* Row = nullptr)
    {
        C.ErrandTrace.Emplace(uint8(Kind), Rate);
        if (Rate > Best.Rate) { Best = FErrand{Kind, Rate, Unit, POI, Row}; }
    };

    // A rival in reach that is worth fighting is fought whatever the farm pays: turning away from it gives it free hits.
    const FLDOpponentUnit* Close = nullptr;
    double CloseWin = -1.;
    const FLDOpponentUnit* Rival = nullptr;
    double RivalRate = 0;
    for (const auto* Unit : C.Enemies)
    {
        if (Unit->bProtected || C.Distance(Unit->FootCm) > C.AcquireRadiusCm || HandleSuppressed(C, *Unit)
            || !WorthOpening(C, *Unit)) { continue; }
        const double Max = Unit->MaxHpP2.IsSet() ? double(Unit->MaxHpP2.GetValue()) : double(C.Self.MaxHpP2);
        const double Hp = Unit->HpP2.IsSet() ? double(Unit->HpP2.GetValue()) : Max;
        const bool bLeader = Public.Leader.IsValid() && Unit->ContenderId == Public.Leader;
        const uint8 Victim = bLeader && Public.LeaderLevel > 0 ? Public.LeaderLevel : C.Self.Level;
        const TOptional<double> Rate = FightRate(C, Hp, Max, KillGainXP(C, Victim, bLeader),
            WalkMs(C, Unit->FootCm, C.AttackRangeCm), FarmRate, Unit);
        if (!Rate.IsSet()) { continue; }
        if (C.Distance(Unit->FootCm) <= C.AttackRangeCm)
        {
            if (!Smart(C, LDOpponentTactic::Focus)) { if (!Close || UnitBefore(C, *Unit, *Close)) { Close = Unit; } }
            else
            {
                // 集火: of the rivals in reach, the one the own body wins against most (the nearly dead, the one fighting a
                // third contender); the current target stays unless another wins by FocusSwitchWinBp more.
                const double Win = ThreatWin(C, *Unit) + (IsCurrentTarget(C, *Unit) ? double(LDOpponentPolicy::FocusSwitchWinBp) / 10000. : 0.)
                    + (bLeader ? double(Persona(C).LeaderBonusBp) / 10000. : 0.);
                if (!Close || Win > CloseWin || (Win == CloseWin && UnitBefore(C, *Unit, *Close))) { Close = Unit; CloseWin = Win; }
            }
        }
        if (!Rival || Rate.GetValue() > RivalRate || (Rate.GetValue() == RivalRate && UnitBefore(C, *Unit, *Rival)))
        {
            Rival = Unit;
            RivalRate = Rate.GetValue();
        }
    }
    if (Close) { return FErrand{EErrand::Engage, TNumericLimits<double>::Max(), Close, nullptr}; }
    // Review1-C: a camp member nearly finished is not left for a rival out of reach.
    if (Rival && !FinishingCamp(C))
    {
        // 先手交战: a rival inside the acquisition radius worth opening on (a positive expectation) is a step from reach and
        // would close on a body walking off to a camp, so the camp's rate is not what turning away earns: he goes before the
        // farm. The arena and the loose box still weigh against him by rate, and every later errand still has to beat the farm.
        if (Best.Kind == EErrand::None) { Best = FErrand{EErrand::Engage, FMath::Max(RivalRate, Best.Rate), Rival, nullptr}; }
        else { Offer(EErrand::Engage, RivalRate, nullptr, Rival); }
    }
    if (C.State.VisitEngagedAtMs != 0) { return Best; }

    if (const FLDOpponentPOI* Drop = C.AirdropTarget())
    {
        double Time = WalkMs(C, Drop->FootCm, C.AirdropRadiusCm);
        if (!Public.bAirdropLanded)
        {
            for (const int64 Land : P.AirdropLandMs)
            {
                if (Land >= Public.FieldNowMs) { Time = FMath::Max(Time, double(Land - Public.FieldNowMs)); break; }
            }
        }
        // Review1-E: the head prize also carries AIRDROP.MoveSpeedSec of AIRDROP.MoveSpeedRatio (a share of the base speed,
        // additive to the own); the walking time it saves afterwards is valued at the farm rate, as FightRate values a respawn wait.
        const double OwnSpeed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
        const double SavedWalkMs = OwnSpeed > 0 ? double(P.AirdropMoveSpeedMs) * double(P.AirdropMoveSpeedBp) / 10000.
            * ToDouble(P.MoveSpeedCmPerSec.Base) / OwnSpeed : 0.;
        Offer(EErrand::Airdrop, (double(P.AirdropRewardXPFor(LDCampGrowth::FieldSegment(P, Public.FieldNowMs)))
            + double(P.AirdropRewardPoints) * Point + SavedWalkMs * FarmRate) / FMath::Max(1., Time), Drop, nullptr);
    }
    if (Goal && View.Kind == ELDObjectiveKind::MiniFlag)
    {
        const double Hold = View.SprayNeedMs > 0 ? FMath::Max<int64>(0, View.SprayNeedMs - (View.Sprayer == C.Self.ContenderId ? View.SprayMs : 0))
            : P.Objective.FlagSprayMs;
        const double Time = FMath::Max(WalkMs(C, Goal->FootCm, double(View.RadiusCm) / 2.), Wait) + Hold;
        Offer(EErrand::Objective, (double(P.Objective.FlagRewardXP) + double(P.Objective.FlagPoints) * Point) / FMath::Max(1., Time),
            Goal, nullptr, GoalView);
    }
    // Phase 2D: a visible point orb is one point (and a heal) for the walk; one already reached without a pick (the event's
    // limit, or a contested touch) waits out the revisit interval.
    for (const auto& POI : C.Frame.POIs)
    {
        if (POI.Kind != ELDOpponentPOIKind::PointOrb || C.RecentlyVisited(POI.Id) || !C.CanAttempt(FContext::PathKey(POI.Id))) { continue; }
        Offer(EErrand::Orb, double(P.Economy.PointOrbPoints) * Point / FMath::Max(1., WalkMs(C, POI.FootCm, C.RecoveryRadiusCm)), &POI, nullptr);
    }
    const FLDOpponentUnit* Dealer = C.DealerTarget();
    if (Dealer && !HandleSuppressed(C, *Dealer))
    {
        // The dealer's body is a camp creature's; its resistance is not public, so it is weighed by its health alone.
        if (const TOptional<double> Kill = KillMs(C, Dealer->HpP2.GetValue(), 0, MAX_int32))
        {
            Offer(EErrand::Dealer, double(P.Explore.PeddlerPoints) * Point
                / FMath::Max(1., WalkMs(C, Dealer->FootCm, C.AttackRangeCm) + Kill.GetValue()), nullptr, Dealer);
        }
    }
    // Phase 2B F2: the cold-zone locker against the arena (and the rest), by its own rate. Review1-C: while the arena is the
    // body's errand the locker is only the far end's choice (nearer than the cage), and each visible rival nearer to it than
    // this body divides its rate (竞争折损).
    if (const FLDOpponentPOI* Cold = C.ColdLockerTarget())
    {
        const bool bArenaBound = Best.Kind == EErrand::Objective && Best.View && Best.View->Kind == ELDObjectiveKind::Arena && Best.POI;
        if (!bArenaBound || C.Distance(Cold->FootCm) < C.Distance(Best.POI->FootCm))
        {
            int32 Nearer = 0;
            for (const FLDOpponentUnit* Enemy : C.Enemies)
            {
                Nearer += FVector::Dist2D(Enemy->FootCm, Cold->FootCm) < C.Distance(Cold->FootCm) ? 1 : 0;
            }
            Offer(EErrand::Locker, (double(P.Explore.ColdLockerRewardXP) + double(P.Explore.ColdLockerPoints) * Point)
                / FMath::Max(1., WalkMs(C, Cold->FootCm, C.LockerStandCm) + double(P.Explore.LockerChannelMs)) / double(1 + Nearer),
                Cold, nullptr);
        }
    }
    if (const FLDOpponentPOI* Locker = C.LockerTarget())
    {
        Offer(EErrand::Locker, double(P.Explore.LockerPoints) * Point
            / FMath::Max(1., WalkMs(C, Locker->FootCm, C.LockerStandCm) + double(P.Explore.LockerChannelMs)), Locker, nullptr);
    }
    if (const FLDOpponentPOI* Hunt = C.LeaderHuntTarget())
    {
        // The leader's health is hidden until seen; its public level stands for its pool (the own pool per own level).
        const double Max = double(C.Self.MaxHpP2) * double(FMath::Max<uint8>(Public.LeaderLevel, 1)) / double(FMath::Max<uint8>(C.Self.Level, 1));
        if (const TOptional<double> Rate = FightRate(C, Max, Max, KillGainXP(C, FMath::Max<uint8>(Public.LeaderLevel, 1), true),
            WalkMs(C, Hunt->FootCm), FarmRate))
        {
            Offer(EErrand::Hunt, Rate.GetValue(), Hunt, nullptr);
        }
    }
    // Playtest 0.17.0 (the human out-farmed every AI several times over): in a quiet window (no objective act open, no rival
    // worth a fight in reach) a body bound for an errand that is no fight (an airdrop not landed yet, an objective not open
    // yet, the dealer, a locker) first clears a feasible camp whose leash circle its walk crosses, when that camp's XP per ms
    // of the walk it adds plus its clear beats the errand's own rate (WaysideCamp). The errand still follows.
    const bool bActOpen = Public.Objectives.ContainsByPredicate([](const FLDObjectiveView& Each) { return Each.Phase == ELDObjectivePhase::Open; });
    const bool bQuietErrand = (Best.Kind == EErrand::Airdrop && !Public.bAirdropLanded)
        || (Best.Kind == EErrand::Objective && Best.View && Best.View->Phase != ELDObjectivePhase::Open)
        || Best.Kind == EErrand::Dealer || Best.Kind == EErrand::Locker;
    if (bQuietErrand && !bActOpen && !Rival && (Best.POI || Best.Unit))
    {
        double WaysideRate = 0;
        const FVector Toward = Best.POI ? Best.POI->FootCm : Best.Unit->FootCm;
        if (const FLDOpponentPOI* Camp = WaysideCamp(C, Toward, WaysideRate); Camp && WaysideRate > Best.Rate)
        {
            return FErrand{EErrand::Wayside, WaysideRate, nullptr, Camp};
        }
    }
    return Best;
}

bool ExploreBody(const FContext& C, FLDOpponentBodyIntent& Out)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_ExploreBody);
    auto& State = C.State;
    if (!State.ExplorePOI.IsNone())
    {
        const auto& Order = C.Frame.Order;
        if (Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == State.ExplorePOI
            && Order.Status == ELDOpponentOrderStatus::Completed)
        {
            C.RecordVisit(State.ExplorePOI);
            State.ExplorePOI = NAME_None;
        }
    }
    const FLDOpponentPOI* Target = State.ExplorePOI.IsNone() ? nullptr : C.FindPOI(State.ExplorePOI);
    if (Target && !C.CanAttempt(FContext::PathKey(Target->Id))) { Target = nullptr; }
    if (!Target)
    {
        for (const auto& POI : C.Frame.POIs)
        {
            if (POI.Kind == ELDOpponentPOIKind::Capture || POI.Kind == ELDOpponentPOIKind::PointOrb
                || !C.CanAttempt(FContext::PathKey(POI.Id))) { continue; }
            // Least recently visited public place first, then nearest, then stable id.
            bool bBetter = !Target;
            if (Target)
            {
                const int64 Visited = C.VisitedAt(POI.Id), TargetVisited = C.VisitedAt(Target->Id);
                const double Distance = C.Distance(POI.FootCm), TargetDistance = C.Distance(Target->FootCm);
                bBetter = Visited != TargetVisited ? Visited < TargetVisited
                    : Distance != TargetDistance ? Distance < TargetDistance
                    : POI.Id.Compare(Target->Id) < 0;
            }
            if (bBetter) { Target = &POI; }
        }
    }
    if (!Target)
    {
        State.ExplorePOI = NAME_None;
        return false;
    }
    State.ExplorePOI = Target->Id;
    Out = MoveTo(C, *Target);
    return true;
}

// Where the match is for a build command, as the growth domain judges it at commit (LDProgression::CommandGate).
LDProgression::FBuildContext BuildContext(const FLDOpponentDecisionFrame& Frame)
{
    LDProgression::FBuildContext Context;
    Context.Stage = Frame.Public.BuildStage();
    Context.LifePhase = Frame.Self.Phase;
    return Context;
}

FLDOpponentRetryKey BuildKey(ELDOpponentBuildKind Kind)
{
    FLDOpponentRetryKey Key;
    Key.Category = ELDOpponentFailure::Build;
    Key.Slot = uint8(Kind);
    return Key;
}

// §6.4 build order: a delivery placed or changed first, then the final mod, the card offer's skip or pick; a stored card into
// a free slot; a respec and the shop; then the unspent points. Each is sent only when the growth domain would admit it now;
// one build request at a time. The shop comes before the points because the points step spends every unspent point.
bool DecideBuild(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog, FLDOpponentPolicyState& State,
    FLDOpponentBuildIntent& Out)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_DecideBuild);
    const FLDOpponentSelf& Self = Frame.Self;
    if (Frame.bBuildChangeInFlight) { return false; }
    const int64 Now = Frame.Public.NowMs;
    const uint64 Print = LDOpponentPolicy::Fingerprint(ELDOpponentFailure::Build, Self);
    const LDProgression::FBuildContext Context = BuildContext(Frame);
    FString Error;
    // Spec §13: the match's breakout goal is decided at the first card offer the AI sees (DrawOfferBreakoutGoal), whose goal
    // card is that offer's pick; an offer without a goal card, or a first offer resolved before the AI saw it, draws it from
    // the presets (DrawBreakoutGoal). Until then the points follow the build's own weights.
    if (!State.bBreakoutDrawn && (Self.CardOffer.IsSet() || !Self.Cards.IsEmpty()))
    {
        const FLDDemoAIParameters& AI = Catalog.Get().Parameters.AI;
        FString GoalCard;
        if (LDOpponentPolicy::DrawOfferBreakoutGoal(Self, Frame.Generation, AI, GoalCard, State.BreakoutGoal))
        {
            State.BreakoutOfferId = Self.CardOffer->OfferId;
            State.BreakoutCard = GoalCard;
        }
        else
        {
            State.BreakoutGoal = LDOpponentPolicy::DrawBreakoutGoal(Self.ContenderId, Frame.Generation, Frame.Public.Roster, AI);
        }
        State.bBreakoutDrawn = true;
    }
    const bool bGoalPick = Self.CardOffer.IsSet() && !State.BreakoutCard.IsEmpty() && Self.CardOffer->OfferId == State.BreakoutOfferId
        && Self.CardOffer->Options.Contains(State.BreakoutCard);
    // Modular skill crafting: the Q/W/E skills are crafted. Every empty unlocked slot takes its best delivery, and once per
    // rest window or living field segment one slot may change to a delivery that carries clearly more of the owned build
    // cards or that suits the build's stat focus (SelectDelivery, DeliveryScore).
    // 淫人王: a roster opponent's three skills are its family's, set at the start of the match (InstallBrawlStartBuilds).
    if (!Self.Duel.bOn && LDProgression::CommandGate(ELDBuildCommandKind::SetDelivery, Context) == ELDGrowthReason::None)
    {
        // One change per window: each rest (1 + RestIndex), each field segment (10 + FieldSegment), each brawl pick window (40 +
        // round).
        const FLDTimelineView& Timeline = Frame.Public.Timeline;
        const uint8 RestMark = Context.Stage == LDProgression::EMatchStage::BrawlPick ? uint8(40 + Frame.Public.BrawlRound)
            : LDProgression::IsRestWindow(Context) ? uint8(Timeline.RestIndex + 1)
            : (Timeline.Stage == ELDMatchStage::Field || Timeline.Stage == ELDMatchStage::FinalField) && Self.Phase == ELDLifePhase::Alive
                ? uint8(10 + Timeline.FieldSegment) : 0;
        const bool bSwap = RestMark != 0 && State.DeliverySwapRest != RestMark;
        uint8 Slot = 0;
        FString Row;
        if (LDOpponentPolicy::SelectDelivery(Self, Catalog, true, bSwap, Slot, Row))
        {
            FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::SetDelivery);
            Key.POI = FName(*Row);
            if (State.Failures.CanAttempt(Key, Print, Now))
            {
                // Changing a held delivery spends this window's one change.
                if (Self.Actives.ContainsByPredicate([Slot](const FLDOpponentActive& Active) { return Active.Slot == Slot; }))
                { State.DeliverySwapRest = RestMark; }
                Out = FLDOpponentBuildIntent();
                Out.Kind = ELDOpponentBuildKind::SetDelivery;
                Out.Slot = Slot;
                Out.Option = Row;
                Out.Key = Key;
                return true;
            }
        }
    }
    // A slot of mainly support cards turns 非攻击 while another slot attacks, and back when that no longer holds. A brawl duelist
    // keeps every skill attacking: nobody else deals the damage it would give up.
    if (!Self.Duel.bOn)
    {
        uint8 Slot = 0;
        bool bNonAttack = false;
        if (LDOpponentPolicy::SelectNonAttack(Self, Catalog, Context, Slot, bNonAttack))
        {
            FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::SetNonAttack);
            Key.POI = FName(TEXT("non_attack"), int32(Slot) * 2 + (bNonAttack ? 1 : 0));
            if (State.Failures.CanAttempt(Key, Print, Now))
            {
                Out = FLDOpponentBuildIntent();
                Out.Kind = ELDOpponentBuildKind::SetNonAttack;
                Out.Slot = Slot;
                Out.bNonAttack = bNonAttack;
                Out.Key = Key;
                return true;
            }
        }
    }
    // Spec §13: the card offer is always resolved by a pick (installed on its default place when a slot is free).
    // Spec §13: an offer sharing nothing with the build goes for vouchers now and then.
    if (!bGoalPick && Self.CardOffer.IsSet() && LDProgression::CommandGate(ELDBuildCommandKind::SkipCards, Context) == ELDGrowthReason::None
        && LDOpponentPolicy::WantsCardSkip(Self, Catalog))
    {
        FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::SkipCards);
        Key.Target = Self.CardOffer->OfferId;
        if (State.Failures.CanAttempt(Key, Print, Now))
        {
            Out = FLDOpponentBuildIntent();
            Out.Kind = ELDOpponentBuildKind::SkipCards;
            Out.OfferId = Self.CardOffer->OfferId;
            Out.OfferRevision = Self.CardOffer->OfferRevision;
            Out.Key = Key;
            return true;
        }
    }
    if (Self.CardOffer.IsSet() && LDProgression::CommandGate(ELDBuildCommandKind::PickCard, Context) == ELDGrowthReason::None)
    {
        FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::PickCard);
        Key.Target = Self.CardOffer->OfferId;
        FString Card = bGoalPick ? State.BreakoutCard : FString();
        if (State.Failures.CanAttempt(Key, Print, Now)
            && (bGoalPick || LDOpponentPolicy::SelectCard(Self, Catalog, State.BreakoutGoal, Card, Error,
                Frame.Public.Daily != ELDDailyModifier::None ? Frame.Public.Daily : Frame.Public.DailyVoted)))
        {
            Out = FLDOpponentBuildIntent();
            Out.Kind = ELDOpponentBuildKind::PickCard;
            Out.OfferId = Self.CardOffer->OfferId;
            Out.OfferRevision = Self.CardOffer->OfferRevision;
            Out.Option = Card;
            FLDCardTarget Target;
            if (LDOpponentPolicy::InstalledCards(Self, Catalog) < Self.CardCapacity && LDOpponentPolicy::CardTarget(Self, Catalog, Card, Target))
            {
                Out.CardTarget = Target.Kind;
                Out.TargetId = Target.Active.IsNone() ? FString() : Target.Active.ToString();
                Out.Element = Target.Element;
            }
            Out.Key = Key;
            return true;
        }
    }
    // A stored card goes into a free slot as soon as it has a place (a delivery that carries a build card, a slot freed by a level).
    if (LDProgression::InstallGate(Context) == ELDGrowthReason::None)
    {
        uint16 Serial = 0;
        FLDCardTarget Target;
        if (LDOpponentPolicy::SelectCardInstall(Self, Catalog, Serial, Target, State.BreakoutGoal))
        {
            FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::InstallCard);
            Key.Slot = uint8(Serial & 0xFF);
            if (State.Failures.CanAttempt(Key, Print, Now))
            {
                Out = FLDOpponentBuildIntent();
                Out.Kind = ELDOpponentBuildKind::InstallCard;
                Out.CardSerial = Serial;
                Out.CardTarget = Target.Kind;
                Out.TargetId = Target.Active.IsNone() ? FString() : Target.Active.ToString();
                Out.Element = Target.Element;
                Out.Key = Key;
                return true;
            }
        }
        // B01 T04-04: a full workshop takes off its least fitting card for a stored one that fits better (build cards and
        // passives on one scale); the install step above then puts the better card in.
        if (LDOpponentPolicy::SelectCardSwap(Self, Catalog, State.BreakoutGoal, Serial))
        {
            FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::UninstallCard);
            Key.Slot = uint8(Serial & 0xFF);
            if (State.Failures.CanAttempt(Key, Print, Now))
            {
                Out = FLDOpponentBuildIntent();
                Out.Kind = ELDOpponentBuildKind::UninstallCard;
                Out.CardSerial = Serial;
                Out.Key = Key;
                return true;
            }
        }
    }
    // The idle library cards (IdleCards): a trade's worth goes for a build-card offer; fewer are sold in a rest window, where
    // the points they pay are spent next.
    if (LDProgression::CommandGate(ELDBuildCommandKind::TradeCards, Context) == ELDGrowthReason::None)
    {
        TArray<uint16> Idle = LDOpponentPolicy::IdleCards(Self, Catalog, State.BreakoutGoal);
        const bool bTrade = Idle.Num() >= LDProgression::CardTradeCount;
        if (bTrade || (!Idle.IsEmpty() && LDProgression::IsRestWindow(Context)))
        {
            if (bTrade) { Idle.SetNum(LDProgression::CardTradeCount); }
            const ELDOpponentBuildKind Kind = bTrade ? ELDOpponentBuildKind::TradeCards : ELDOpponentBuildKind::SellCard;
            FLDOpponentRetryKey Key = BuildKey(Kind);
            Key.POI = FName(TEXT("idle"), int32(Idle[0]));
            if (State.Failures.CanAttempt(Key, Print, Now))
            {
                Out = FLDOpponentBuildIntent();
                Out.Kind = Kind;
                Out.Serials = MoveTemp(Idle);
                Out.Key = Key;
                return true;
            }
        }
    }
    // #198 rest respec: points sitting outside the stats the AI spends on come back once; the points step re-spends them.
    if (LDProgression::CommandGate(ELDBuildCommandKind::Respec, Context) == ELDGrowthReason::None)
    {
        const FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::Respec);
        if (State.Failures.CanAttempt(Key, Print, Now) && LDOpponentPolicy::WantsRespec(Self, Catalog, Error, State.BreakoutGoal))
        {
            Out = FLDOpponentBuildIntent();
            Out.Kind = ELDOpponentBuildKind::Respec;
            Out.Key = Key;
            return true;
        }
    }
    // B02 A13: single points back from the spare stats when they fund a wanted purchase; the shop step buys it next and
    // AllocatePoints spends anything left.
    if (Self.Shop.bStocked && LDProgression::CommandGate(ELDBuildCommandKind::Respec, Context) == ELDGrowthReason::None
        && LDProgression::CommandGate(ELDBuildCommandKind::ShopBuy, Context) == ELDGrowthReason::None)
    {
        const FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::Respec);
        TArray<uint8> Counts;
        FString RespecError;
        if (State.Failures.CanAttempt(Key, Print, Now) && LDOpponentPolicy::ShopRespecPoints(Self, Catalog, State.BreakoutGoal, Counts, RespecError))
        {
            Out = FLDOpponentBuildIntent();
            Out.Kind = ELDOpponentBuildKind::Respec;
            Out.PointCounts = MoveTemp(Counts);
            Out.Key = Key;
            return true;
        }
    }
    // Spec §13 rest shop: the build-card offer while affordable and not bought out, otherwise the best affordable card.
    if (Self.Shop.bStocked && LDProgression::CommandGate(ELDBuildCommandKind::ShopBuy, Context) == ELDGrowthReason::None)
    {
        uint8 ShopSlot = 0;
        if (LDOpponentPolicy::SelectShopBuy(Self, Catalog, State.BreakoutGoal, ShopSlot))
        {
            FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::ShopBuy);
            Key.Slot = ShopSlot;
            if (State.Failures.CanAttempt(Key, Print, Now))
            {
                Out = FLDOpponentBuildIntent();
                Out.Kind = ELDOpponentBuildKind::ShopBuy;
                Out.Slot = ShopSlot;
                Out.OfferRevision = Self.Shop.Revision;
                Out.Key = Key;
                return true;
            }
        }
    }
    if (Self.UnspentPoints > 0
        && LDProgression::CommandGate(ELDBuildCommandKind::AllocatePoints, Context) == ELDGrowthReason::None)
    {
        const FLDOpponentRetryKey Key = BuildKey(ELDOpponentBuildKind::AllocatePoints);
        TArray<uint8> Counts;
        if (State.Failures.CanAttempt(Key, Print, Now) && LDOpponentPolicy::AllocatePoints(Self, Catalog, Counts, Error, State.BreakoutGoal))
        {
            Out = FLDOpponentBuildIntent();
            Out.Kind = ELDOpponentBuildKind::AllocatePoints;
            Out.PointCounts = MoveTemp(Counts);
            Out.Key = Key;
            return true;
        }
    }
    Out = FLDOpponentBuildIntent();
    return false;
}

const FLDBreakoutPreset* GoalPreset(FName Goal) { return Goal.IsNone() ? nullptr : LDBreakoutPresets::Find(Goal); }

// Each stat's milestone progress in design order: its allocated points plus one per installed card naming it.
TArray<int64> MilestonePoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const TArray<int64>& Allocated)
{
    TArray<int64> Out = Allocated;
    const TArray<const FLDDemoStatDefinition*> Order = Catalog.Get().StatsInDesignOrder();
    for (const FLDOpponentCard& Card : Self.Cards)
    {
        if (!Card.IsInstalled()) { continue; }
        const FLDDemoCardDefinition* Row = Catalog.Get().FindCard(Card.DefinitionId);
        const int32 Index = Row ? Order.IndexOfByPredicate([Row](const FLDDemoStatDefinition* Stat) { return Stat && Stat->GetNativeId() == Row->GetStat(); }) : INDEX_NONE;
        if (Out.IsValidIndex(Index)) { ++Out[Index]; }
    }
    return Out;
}

// A goal that names a stat (攒个大的: strength, 刺猬肉山: thick skin) makes it relevant and the primary milestone stat, the
// build's own primary becoming the secondary. Indices are the stats' design order, as RelevantStats returns them.
void ApplyGoalStat(const FLDBreakoutPreset* Preset, const FLDDemoContentSnapshot& Catalog, TArray<bool>& Relevant,
    int32& Primary, int32& Secondary)
{
    if (!Preset || !Preset->Stat || Preset->StatPoints <= 0) { return; }
    const TArray<const FLDDemoStatDefinition*> Order = Catalog.Get().StatsInDesignOrder();
    const int32 Index = Order.IndexOfByPredicate([Preset](const FLDDemoStatDefinition* Stat) { return Stat && Stat->Id == Preset->Stat; });
    if (!Relevant.IsValidIndex(Index)) { return; }
    Relevant[Index] = true;
    if (Primary != Index) { Secondary = Primary; Primary = Index; }
}

// The own allocated points per stat (design order), whether AllocatePoints/WantsRespec treat each as build-relevant,
// and the primary + secondary milestone stats. Accounts for the composed Q/W/E ratios (a face's own skill power
// follows the build's lean), and
// basic-attack/attack-speed/crit/mobility card & skill vocabulary, without excluding StatAgility.
// OutOutputStat (optional) is the build's damage stat, strength or brains, always relevant: a goal naming a defensive or
// agility stat would otherwise leave the body without damage and its camps would take minutes to clear.
bool RelevantStats(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, TArray<int64>& OutPoints,
    TArray<bool>& OutRelevant, int32& OutPrimaryStat, int32& OutSecondaryStat, FString& Error, int32* OutOutputStat = nullptr)
{
    OutPoints.Reset();
    OutRelevant.Reset();
    OutPrimaryStat = INDEX_NONE;
    OutSecondaryStat = INDEX_NONE;
    if (OutOutputStat) { *OutOutputStat = INDEX_NONE; }
    const auto& Content = Catalog.Get();
    if (Self.StatPoints.Num() != Content.Stats.Num())
    {
        Error = TEXT("The own stat points do not list every catalog stat.");
        return false;
    }
    const TArray<const FLDDemoStatDefinition*> StatOrder = Content.StatsInDesignOrder();
    int64 ExistingStrength = 0, ExistingBrains = 0;
    for (int32 Index = 0; Index < StatOrder.Num(); ++Index)
    {
        const FLDDemoStatDefinition& Stat = *StatOrder[Index];
        if (!Self.StatPoints[Index].StatId.Equals(Stat.Id, ESearchCase::CaseSensitive))
        {
            Error = TEXT("The own stat points are not in the stats' design order.");
            OutPoints.Reset();
            return false;
        }
        const int64 Pts = Self.StatPoints[Index].Points;
        OutPoints.Add(Pts);
        if (Stat.GetNativeId() == ELDDemoStatId::StatStrength) { ExistingStrength = Pts; }
        else if (Stat.GetNativeId() == ELDDemoStatId::StatBrains) { ExistingBrains = Pts; }
    }

    constexpr uint32 BasicSpeedCritVocab = (1u << uint32(ELDCardVocab::BasicHit))
        | (1u << uint32(ELDCardVocab::Combo3))
        | (1u << uint32(ELDCardVocab::AttackSpeed))
        | (1u << uint32(ELDCardVocab::Crit));
    constexpr uint32 MobilityVocab = (1u << uint32(ELDCardVocab::Dash))
        | (1u << uint32(ELDCardVocab::DashContact))
        | (1u << uint32(ELDCardVocab::MoveSpeed));
    constexpr uint32 CastElementVocab = (1u << uint32(ELDCardVocab::Reaction))
        | (1u << uint32(ELDCardVocab::Element))
        | (1u << uint32(ELDCardVocab::SkillCast));
    constexpr uint32 SurvivalHPVocab = (1u << uint32(ELDCardVocab::MaxHP))
        | (1u << uint32(ELDCardVocab::Heal))
        | (1u << uint32(ELDCardVocab::Shield));

    int64 ADWeight = 0;
    int64 APWeight = 0;
    // The crafted faces' own skill power: every delivery has it, so it says nothing about the build's lean.
    int64 FaceWeight = 0;
    int64 AgilityWeight = 0;
    int64 PhysiqueWeight = 2000;
    int64 SkinWeight = 1500;
    int32 BasicCardCount = 0;
    int32 CastCardCount = 0;

    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (!Owned.IsInstalled()) { continue; }
        const FLDDemoCardDefinition* Card = Content.FindCard(Owned.DefinitionId);
        if (!Card) { continue; }
        if ((Card->VocabMask & BasicSpeedCritVocab) != 0)
        {
            ++BasicCardCount;
            AgilityWeight += 5000;
            ADWeight += 3500;
        }
        if ((Card->VocabMask & MobilityVocab) != 0)
        {
            AgilityWeight += 2500;
        }
        if ((Card->VocabMask & CastElementVocab) != 0)
        {
            ++CastCardCount;
        }
        if ((Card->VocabMask & SurvivalHPVocab) != 0)
        {
            PhysiqueWeight += 1500;
        }
        if ((Card->VocabMask & (1u << uint32(ELDCardVocab::Armor))) != 0)
        {
            SkinWeight += 2000;
        }
    }

    for (const FLDOpponentActive& Active : Self.Actives)
    {
        // A crafted skill weighs the ratios its build cards composed in.
        FLDOpponentActiveTerms Terms;
        if (!LDOpponentPolicy::EffectiveActive(Self, Active, Catalog, Terms, Error))
        {
            OutPoints.Reset();
            return false;
        }
        const uint32 ActiveVocab = Terms.VocabMask;
        int64 FaceAP = 0;
        const FLDDemoAbilityDefinition* Face = nullptr;
        if (Catalog.FindAbility(Active.DefinitionId, Face, Error) && Face)
        {
            for (const FLDDemoEffectDefinition& Effect : Face->Values.Effects)
            {
                FaceAP += Effect.GetOp() == ELDDemoEffectOp::Damage ? Effect.APRatioBp : 0;
            }
        }
        for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            ADWeight += Effect.ADRatioBp;
            APWeight += Effect.APRatioBp;
            PhysiqueWeight += Effect.MaxHPRatioBp;
            SkinWeight += Effect.ArmorRatioBp;
            const ELDDemoEffectOp Op = Effect.GetOp();
            if (Op == ELDDemoEffectOp::EmpowerBasic)
            {
                AgilityWeight += 4500;
                ADWeight += 2500;
            }
        }
        if ((ActiveVocab & BasicSpeedCritVocab) != 0)
        {
            AgilityWeight += 3000;
            ADWeight += 1500;
        }
        // The face's own share no longer rides the composed ratios (白板五维线性共鸣 folds it into the base, read from every
        // invested point), so the composed ratios are the cards' alone; the face's share still follows the build's lean below.
        const int64 FaceShare = Active.bNonAttack ? 0 : FMath::Max<int64>(FaceAP, 0);
        FaceWeight += FaceShare;
    }

    if (FaceWeight > 0)
    {
        const bool bPreferAP = APWeight > ADWeight
            || (APWeight == ADWeight && (ExistingBrains > ExistingStrength || (CastCardCount > BasicCardCount && ExistingStrength == 0)));
        if (bPreferAP) { APWeight += FaceWeight; }
        else { ADWeight += FaceWeight; }
    }

    const int64 EffectiveStrengthWeight = ADWeight > 0 ? ADWeight
        : (APWeight == 0 && AgilityWeight == 0 && Content.Character.BasicADRatioBp > 0 ? Content.Character.BasicADRatioBp : 0);

    TArray<int64, TInlineAllocator<5>> Weights;
    for (int32 Index = 0; Index < StatOrder.Num(); ++Index)
    {
        const ELDDemoStatId Id = StatOrder[Index]->GetNativeId();
        bool bRel = false;
        int64 Weight = 0;
        switch (Id)
        {
        case ELDDemoStatId::StatPhysique:
            bRel = true;
            Weight = PhysiqueWeight;
            break;
        case ELDDemoStatId::StatThickSkin:
            bRel = true;
            Weight = SkinWeight;
            break;
        case ELDDemoStatId::StatStrength:
            bRel = EffectiveStrengthWeight > 0 || BasicCardCount > 0;
            Weight = EffectiveStrengthWeight;
            break;
        case ELDDemoStatId::StatBrains:
            bRel = APWeight > 0;
            Weight = APWeight;
            break;
        case ELDDemoStatId::StatAgility:
            bRel = true;
            Weight = AgilityWeight;
            break;
        default:
            break;
        }
        OutRelevant.Add(bRel);
        Weights.Add(bRel ? Weight : -1);
    }

    // The damage stat: brains for a build leaning on skill power, strength otherwise (basic attacks always scale with it).
    {
        const int32 StrengthStat = StatOrder.IndexOfByPredicate(
            [](const FLDDemoStatDefinition* Stat) { return Stat->GetNativeId() == ELDDemoStatId::StatStrength; });
        const int32 BrainsStat = StatOrder.IndexOfByPredicate(
            [](const FLDDemoStatDefinition* Stat) { return Stat->GetNativeId() == ELDDemoStatId::StatBrains; });
        const bool bBrains = OutRelevant.IsValidIndex(BrainsStat) && OutRelevant[BrainsStat]
            && (APWeight > EffectiveStrengthWeight || !OutRelevant.IsValidIndex(StrengthStat) || !OutRelevant[StrengthStat]);
        const int32 Output = bBrains ? BrainsStat : StrengthStat;
        if (OutRelevant.IsValidIndex(Output) && !OutRelevant[Output])
        {
            OutRelevant[Output] = true;
            Weights[Output] = 0;
        }
        if (OutOutputStat) { *OutOutputStat = Output; }
    }

    // The primary milestone stat is the heaviest relevant stat; a goal naming a stat overrides it afterwards (ApplyGoalStat).
    // The secondary is the heaviest other relevant stat.
    for (int32 Index = 0; Index < Weights.Num(); ++Index)
    {
        if (!OutRelevant[Index]) { continue; }
        if (OutPrimaryStat == INDEX_NONE || Weights[Index] > Weights[OutPrimaryStat]) { OutPrimaryStat = Index; }
    }
    for (int32 Index = 0; Index < Weights.Num(); ++Index)
    {
        if (!OutRelevant[Index] || Index == OutPrimaryStat) { continue; }
        if (OutSecondaryStat == INDEX_NONE || Weights[Index] > Weights[OutSecondaryStat]) { OutSecondaryStat = Index; }
    }
    return true;
}
}

const FLDOpponentRetryLedger::FEntry* FLDOpponentRetryLedger::Find(const FLDOpponentRetryKey& Key) const
{
    return Entries.FindByPredicate([&Key](const FEntry& Entry) { return Entry.Key == Key; });
}

FLDOpponentRetryLedger::FEntry& FLDOpponentRetryLedger::FindOrAdd(const FLDOpponentRetryKey& Key, uint64 Fingerprint)
{
    if (FEntry* Existing = Entries.FindByPredicate([&Key](const FEntry& Entry) { return Entry.Key == Key; }))
    {
        if (Existing->Fingerprint != Fingerprint)
        {
            *Existing = FEntry();
            Existing->Key = Key;
            Existing->Fingerprint = Fingerprint;
            Existing->Order = NextOrder++;
        }
        return *Existing;
    }
    if (Entries.Num() >= Capacity)
    {
        int32 Oldest = 0;
        for (int32 Index = 1; Index < Entries.Num(); ++Index)
        {
            if (Entries[Index].Order < Entries[Oldest].Order) { Oldest = Index; }
        }
        Entries.RemoveAtSwap(Oldest, EAllowShrinking::No);
    }
    FEntry& Added = Entries.AddDefaulted_GetRef();
    Added.Key = Key;
    Added.Fingerprint = Fingerprint;
    Added.Order = NextOrder++;
    return Added;
}

bool FLDOpponentRetryLedger::CanAttempt(const FLDOpponentRetryKey& Key, uint64 Fingerprint, int64 NowMs) const
{
    const FEntry* Entry = Find(Key);
    return !Entry || Entry->Fingerprint != Fingerprint || (!Entry->bSuppressed && NowMs >= Entry->RetryAtMs);
}

bool FLDOpponentRetryLedger::IsSuppressed(const FLDOpponentRetryKey& Key, uint64 Fingerprint) const
{
    const FEntry* Entry = Find(Key);
    return Entry && Entry->Fingerprint == Fingerprint && Entry->bSuppressed;
}

void FLDOpponentRetryLedger::RecordFailure(const FLDOpponentRetryKey& Key, uint64 Fingerprint, int64 NowMs,
    const FLDDemoAIParameters& AI)
{
    FEntry& Entry = FindOrAdd(Key, Fingerprint);
    if (Entry.bSuppressed) { return; }
    ++Entry.Attempts;
    if (Entry.Attempts >= FMath::Max<int64>(1, AI.RetryMaxAttempts))
    {
        Entry.bSuppressed = true;
        return;
    }
    const int64 Cap = FMath::Max<int64>(0, AI.RetryMaxBackoffMs);
    int64 Wait = FMath::Clamp<int64>(AI.RetryInitialBackoffMs, 0, Cap);
    for (int64 Step = 1; Step < Entry.Attempts && Wait < Cap; ++Step) { Wait = Wait > Cap / 2 ? Cap : Wait * 2; }
    Entry.RetryAtMs = LDOpponentPolicy::Detail::SaturatingAdd(NowMs, Wait);
}

void FLDOpponentRetryLedger::Suppress(const FLDOpponentRetryKey& Key, uint64 Fingerprint)
{
    FindOrAdd(Key, Fingerprint).bSuppressed = true;
}

void FLDOpponentRetryLedger::RecordSuccess(const FLDOpponentRetryKey& Key)
{
    Entries.RemoveAll([&Key](const FEntry& Entry) { return Entry.Key == Key; });
}

namespace
{
// One Decide reuses EffectiveActive, BuildCardGain and SwapHostGain results: the build cards a decision weighs are scored
// against the same few builds many times. A result is keyed by every build input its function reads and compared exactly
// on a hash hit; the cache lives only for that call.
namespace ScoreMemo
{
enum class EKind : uint8 { Active, CardGain, SwapGain, CardGainLegacy };

// The build one scoring call reads: the level, the Q/W/E skills (the compiled one alone for an active), the owned cards
// (only the installed ones for an active), the scored card and the copy left out.
struct FView
{
    EKind Kind = EKind::Active;
    const FLDDemoContentSnapshot* Catalog = nullptr;
    uint8 Level = 0;
    TConstArrayView<FLDOpponentActive> Actives;
    TConstArrayView<FLDOpponentCard> Cards;
    bool bInstalledOnly = false;
    const FString* Subject = nullptr;
    uint16 IgnoreSerial = 0;
    // Own attributes read by CARDS.SkillScale* and the flight-speed term; null when unused.
    const FLDProjectedAttributes* Stats = nullptr;
};

// The attributes FView::Stats keys on, in a fixed order.
TStaticArray<int64, 8> StatKey(const FLDProjectedAttributes* Stats)
{
    TStaticArray<int64, 8> Out(InPlace, 0);
    if (!Stats) { return Out; }
    Out[0] = Stats->ADP2; Out[1] = Stats->APP2; Out[2] = Stats->MaxHPP2; Out[3] = Stats->ResistP2;
    Out[4] = Stats->AttackSpeed.Numerator; Out[5] = Stats->AttackSpeed.Denominator;
    Out[6] = Stats->MoveSpeedCmPerSec.Numerator; Out[7] = Stats->MoveSpeedCmPerSec.Denominator;
    return Out;
}

struct FKey
{
    EKind Kind = EKind::Active;
    const FLDDemoContentSnapshot* Catalog = nullptr;
    uint8 Level = 0;
    TArray<FLDOpponentActive> Actives;
    TArray<FLDOpponentCard> Cards;
    FString Subject;
    uint16 IgnoreSerial = 0;
    TStaticArray<int64, 8> Stats = TStaticArray<int64, 8>(InPlace, 0);
};

bool SameString(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }

bool SameActive(const FLDOpponentActive& A, const FLDOpponentActive& B)
{
    return A.Slot == B.Slot && A.bNonAttack == B.bNonAttack && SameString(A.DefinitionId, B.DefinitionId);
}

bool SameCard(const FLDOpponentCard& A, const FLDOpponentCard& B)
{
    return A.Serial == B.Serial && A.TargetKind == B.TargetKind && A.Element == B.Element
        && SameString(A.DefinitionId, B.DefinitionId) && SameString(A.TargetActive, B.TargetActive);
}

bool Counts(const FView& View, const FLDOpponentCard& Card) { return !View.bInstalledOnly || Card.IsInstalled(); }

uint32 Hash(const FView& View)
{
    uint32 Out = HashCombineFast(uint32(View.Kind), PointerHash(View.Catalog));
    Out = HashCombineFast(Out, uint32(View.Level) | (uint32(View.IgnoreSerial) << 8));
    if (View.Subject) { Out = HashCombineFast(Out, FCrc::StrCrc32(**View.Subject)); }
    for (const int64 Value : StatKey(View.Stats)) { Out = HashCombineFast(Out, GetTypeHash(Value)); }
    for (const FLDOpponentActive& Active : View.Actives)
    {
        Out = HashCombineFast(Out, HashCombineFast(FCrc::StrCrc32(*Active.DefinitionId),
            uint32(Active.Slot) | (uint32(Active.bNonAttack) << 8)));
    }
    for (const FLDOpponentCard& Card : View.Cards)
    {
        if (!Counts(View, Card)) { continue; }
        Out = HashCombineFast(Out, uint32(Card.Serial) | (uint32(Card.TargetKind) << 16) | (uint32(Card.Element) << 24));
        Out = HashCombineFast(Out, HashCombineFast(FCrc::StrCrc32(*Card.DefinitionId), FCrc::StrCrc32(*Card.TargetActive)));
    }
    return Out;
}

bool Matches(const FKey& Key, const FView& View)
{
    if (Key.Kind != View.Kind || Key.Catalog != View.Catalog || Key.Level != View.Level || Key.IgnoreSerial != View.IgnoreSerial
        || Key.Actives.Num() != View.Actives.Num() || !SameString(Key.Subject, View.Subject ? *View.Subject : FString())
        || Key.Stats != StatKey(View.Stats))
    { return false; }
    for (int32 Index = 0; Index < Key.Actives.Num(); ++Index)
    {
        if (!SameActive(Key.Actives[Index], View.Actives[Index])) { return false; }
    }
    int32 Matched = 0;
    for (const FLDOpponentCard& Card : View.Cards)
    {
        if (!Counts(View, Card)) { continue; }
        if (Matched >= Key.Cards.Num() || !SameCard(Key.Cards[Matched], Card)) { return false; }
        ++Matched;
    }
    return Matched == Key.Cards.Num();
}

FKey MakeKey(const FView& View)
{
    FKey Key;
    Key.Kind = View.Kind;
    Key.Catalog = View.Catalog;
    Key.Level = View.Level;
    Key.Actives = TArray<FLDOpponentActive>(View.Actives);
    for (const FLDOpponentCard& Card : View.Cards) { if (Counts(View, Card)) { Key.Cards.Add(Card); } }
    if (View.Subject) { Key.Subject = *View.Subject; }
    Key.IgnoreSerial = View.IgnoreSerial;
    Key.Stats = StatKey(View.Stats);
    return Key;
}

// EffectiveActive's whole result: its return, Out and Error exactly as the computation left them (Error untouched or written).
struct FActiveResult
{
    bool bOk = false;
    FLDOpponentActiveTerms Terms;
    bool bErrorWritten = false;
    FString Error;
};

struct FCardGainResult
{
    bool bOk = false;
    FLDCardTarget Host;
    double Score = 0;
};

template <typename TResult>
struct TStore
{
    struct FEntry
    {
        FKey Key;
        TResult Result;
    };
    TArray<FEntry> Entries;
    TMultiMap<uint32, int32> ByHash;

    const TResult* Find(uint32 KeyHash, const FView& View) const
    {
        for (auto It = ByHash.CreateConstKeyIterator(KeyHash); It; ++It)
        {
            if (Matches(Entries[It.Value()].Key, View)) { return &Entries[It.Value()].Result; }
        }
        return nullptr;
    }
    void Add(uint32 KeyHash, const FView& View, TResult Result) { ByHash.Add(KeyHash, Entries.Add({MakeKey(View), MoveTemp(Result)})); }
};

struct FMemo
{
    TStore<FActiveResult> Actives;
    TStore<FCardGainResult> CardGains;
    TStore<double> SwapGains;
    uint64 Hits = 0;
};

thread_local FMemo* Current = nullptr;
#if WITH_DEV_AUTOMATION_TESTS
thread_local bool bDisabled = false;
thread_local uint64 TotalHits = 0;
#endif

// The memo of one Decide (or follow-up build); a nested one shares the outer call's.
class FScope
{
public:
    FScope()
    {
#if WITH_DEV_AUTOMATION_TESTS
        if (bDisabled) { return; }
#endif
        if (!Current)
        {
            Owned.Emplace();
            Current = Owned.GetPtrOrNull();
        }
    }
    ~FScope()
    {
        if (!Owned.IsSet()) { return; }
#if WITH_DEV_AUTOMATION_TESTS
        TotalHits += Owned->Hits;
#endif
        Current = nullptr;
    }
    FScope(const FScope&) = delete;
    FScope& operator=(const FScope&) = delete;
private:
    TOptional<FMemo> Owned;
};
}
}

#if WITH_DEV_AUTOMATION_TESTS
LDOpponentPolicy::FScopedScoreMemoOff::FScopedScoreMemoOff() : bWasDisabled(ScoreMemo::bDisabled) { ScoreMemo::bDisabled = true; }
LDOpponentPolicy::FScopedScoreMemoOff::~FScopedScoreMemoOff() { ScoreMemo::bDisabled = bWasDisabled; }
uint64 LDOpponentPolicy::ScoreMemoHits() { return ScoreMemo::TotalHits; }
#endif

namespace LDOpponentPolicy
{
int64 RetaliationHits(int64 RetaliateFromMs, int64 DeathMs, int64 IntervalMs, int64 WindupMs)
{
    if (IntervalMs <= 0 || WindupMs < 0 || RetaliateFromMs > DeathMs || DeathMs - RetaliateFromMs < WindupMs) { return 0; }
    return (DeathMs - RetaliateFromMs - WindupMs) / IntervalMs + 1;
}

FLDCampCostEstimate EstimateSpeciesCost(const FLDCampCostInput& Base, const FLDOpponentSelf& Self,
    const FLDDemoMonsterDefinition& Species, uint8 Stage, int64 CorrectionBp, const FLDDemoContentSnapshot& Catalog)
{
    FLDDemoMonsterDefinition Grown;
    FString Error;
    if (!LDCampGrowth::ScaleBody(Catalog.Get().Parameters, Species, Stage, Grown, Error))
    {
        FLDCampCostEstimate Failed;
        Failed.Error = Error;
        return Failed;
    }
    // The skill pattern's average weight on each swing; a guard's extra health.
    const auto& Skill = Species.Skill;
    const int64 DamageBp = Skill.Pattern == ELDMonsterPattern::Enrage
        ? 10000 + (Stage >= Skill.EvolveStage ? Skill.EvolvedPassiveBp : Skill.PassiveBp)
        : ((Skill.Every - 1) * 10000 + Skill.RatioBp * Skill.Pulses + (Stage >= Skill.EchoStage ? Skill.EchoRatioBp : 0)) / Skill.Every;
    Grown.AttackP2 = Grown.AttackP2 / 10000 * DamageBp + Grown.AttackP2 % 10000 * DamageBp / 10000;
    if (Skill.LowHPHasteBp > 0)
    {
        Grown.AttackP2 = Grown.AttackP2 / 10000 * (10000 + Skill.LowHPHasteBp) + Grown.AttackP2 % 10000 * (10000 + Skill.LowHPHasteBp) / 10000;
    }
    if (Skill.Pattern == ELDMonsterPattern::Guard) { Grown.HPP2 += Grown.HPP2 / 4; }
    // The own skills and build scale the basic-only clear, corrected by what the fights so far showed; the tier's expected
    // camp cards make the members tougher.
    FLDCampCostInput Scaled = Base;
    FLDOwnOutput Own;
    FString OwnError;
    Scaled.OutputScaleBp = OwnOutput(Self, Catalog, Grown.ResistP2, Own, OwnError) ? Own.ScaleBp() * CorrectionBp / 10000 : 10000;
    const FLDCampCardExpectation Cards = CampCardExpectation(Catalog.Get(), Species.Tier, Grown.ResistP2);
    Scaled.ReflectBp = Cards.ReflectBp;
    Scaled.LeechBp = Cards.LeechBp;
    Scaled.ExtraMsPerMember = Cards.ExtraMsPerMember;
    Scaled.AttackSpeedBp = Cards.AttackSpeedBp;
    Scaled.ChaseResistPerStackBp = Cards.ChaseResistPerStackBp;
    Scaled.ChaseMaxStacks = Cards.ChaseMaxStacks;
    return EstimateCampCost(Scaled, Grown, Catalog);
}

FLDCampCostEstimate EstimateCampCost(const FLDCampCostInput& Input, const FLDDemoMonsterDefinition& Monster,
    const FLDDemoContentSnapshot& Catalog)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_EstimateCampCost);
    FLDCampCostEstimate Out;
    const auto Unavailable = [](const FString& Message)
    {
        FLDCampCostEstimate Failed;
        Failed.Status = ELDCampCostStatus::EstimateUnavailable;
        Failed.Error = Message;
        return Failed;
    };
    const auto& Content = Catalog.Get();
    if (Input.MaxHpP2 <= 0 || Input.CurrentHpP2 <= 0 || Input.CurrentHpP2 > Input.MaxHpP2 || Input.BasicReadyInMs < 0
        || Input.EngagementBudgetMs <= 0)
    {
        return Unavailable(TEXT("Camp cost needs a live HP pool and a positive engagement budget."));
    }
    if (Monster.CountPerCamp <= 0 || Monster.HPP2 <= 0 || Monster.AttackP2 < 0 || Monster.AttackIntervalMs <= 0
        || Monster.AttackWindupMs <= 0 || Monster.AttackWindupMs >= Monster.AttackIntervalMs)
    {
        return Unavailable(TEXT("The public camp template has no valid member count, health or attack timing."));
    }
    FLDBasicTimingInput Timing;
    Timing.BaseAttackSpeed = Content.Parameters.AttackSpeed.Base;
    Timing.CurrentAttackSpeed = Input.Attributes.AttackSpeed;
    Timing.BaseWindupMs = Content.Parameters.BasicAttackWindupMs;
    const auto Basic = LDTactical::EvaluateBasicTiming(Timing, Catalog);
    if (!Basic.IsSuccess()) { return Unavailable(Basic.Error.Message); }

    FLDDamageEvaluationInput Dealt;
    Dealt.Definition.Emplace(0, Content.Character.BasicADRatioBp, 0);
    Dealt.HitClass = ELDCombatHitClass::BasicPrimary;
    Dealt.bCritical = false;
    Dealt.SourceADP2 = Input.Attributes.ADP2;
    Dealt.TargetResistanceP2 = Monster.ResistP2;
    Dealt.TargetHPP2 = Monster.HPP2;
    Dealt.TargetShieldP2 = int64(0);
    Dealt.bTargetProtected = false;
    const auto PerHit = LDTactical::EvaluateDamage(Dealt, Catalog);
    if (!PerHit.IsSuccess()) { return Unavailable(PerHit.Error.Message); }

    // Members strike once per public attack template: the attack points as a basic hit.
    FLDDamageEvaluationInput Taken;
    Taken.Definition.Emplace(Monster.AttackP2, 0, 0);
    Taken.HitClass = ELDCombatHitClass::BasicPrimary;
    Taken.bCritical = false;
    Taken.TargetResistanceP2 = Input.Attributes.ResistP2;
    Taken.TargetHPP2 = Input.CurrentHpP2;
    Taken.TargetShieldP2 = int64(0);
    Taken.bTargetProtected = false;
    const auto PerRetaliation = LDTactical::EvaluateDamage(Taken, Catalog);
    if (!PerRetaliation.IsSuccess()) { return Unavailable(PerRetaliation.Error.Message); }

    const int64 Damage = Input.OutputScaleBp == 10000 ? PerHit.Value->DamageP2
        : int64(double(PerHit.Value->DamageP2) * double(FMath::Max<int64>(Input.OutputScaleBp, 0)) / 10000.);
    if (Damage <= 0)
    {
        Out.Status = ELDCampCostStatus::NotFeasible;
        Out.Error = TEXT("A basic hit deals no effective damage to this camp template.");
        return Out;
    }
    const int64 Interval = Basic.Value->IntervalMs;
    const int64 FirstHitMs = Input.BasicReadyInMs + Basic.Value->WindupMs;
    const int64 ExtraMs = FMath::Max<int64>(Input.ExtraMsPerMember, 0);
    // A member's attack speed bonus shortens its swing (and its windup with it).
    const int64 Hasted = 10000 + FMath::Max<int64>(Input.AttackSpeedBp, 0);
    const int64 RetaliationInterval = FMath::Max<int64>(2, Monster.AttackIntervalMs * 10000 / Hasted);
    const int64 RetaliationWindup = FMath::Clamp<int64>(Monster.AttackWindupMs * 10000 / Hasted, 1, RetaliationInterval - 1);
    // The leech a member heals back from the retaliation it lands lengthens its kill once (no second round).
    int64 MemberHpP2 = Monster.HPP2;
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        const int64 HitsPerMember = (MemberHpP2 - 1) / Damage + 1;
        if (FirstHitMs > Input.EngagementBudgetMs || HitsPerMember > MAX_int64 / Monster.CountPerCamp
            || ExtraMs > (Input.EngagementBudgetMs - FirstHitMs) / Monster.CountPerCamp
            || HitsPerMember * Monster.CountPerCamp - 1 > (Input.EngagementBudgetMs - FirstHitMs - ExtraMs * Monster.CountPerCamp) / Interval)
        {
            Out.Status = ELDCampCostStatus::NotFeasible;
            Out.Error = TEXT("Clearing this camp template exceeds the engagement budget.");
            return Out;
        }
        Out.PlayerHits = HitsPerMember * Monster.CountPerCamp;
        Out.ClearMs = FirstHitMs + (Out.PlayerHits - 1) * Interval + ExtraMs * Monster.CountPerCamp;
        Out.RetaliationHits = 0;
        for (int64 Member = 0; Member < Monster.CountPerCamp; ++Member)
        {
            const int64 DeathMs = FirstHitMs + ((Member + 1) * HitsPerMember - 1) * Interval + (Member + 1) * ExtraMs;
            Out.RetaliationHits += RetaliationHits(FirstHitMs, DeathMs, RetaliationInterval, RetaliationWindup);
        }
        if (Pass > 0 || Input.LeechBp <= 0) { break; }
        const int64 PerMemberHits = Out.RetaliationHits / Monster.CountPerCamp;
        MemberHpP2 = Monster.HPP2 + PerMemberHits * (PerRetaliation.Value->DamageP2 * Input.LeechBp / 10000);
    }
    // chase_steal: a member's hits ignore its stacks' share of the resistance; its stacks rise by one per own hit, so a
    // member's mean is half its hits up to the cap.
    int64 Received = PerRetaliation.Value->DamageP2;
    if (Input.ChaseResistPerStackBp > 0 && Input.ChaseMaxStacks > 0 && Out.RetaliationHits > 0)
    {
        const int64 PerMemberHits = FMath::Max<int64>(1, Out.RetaliationHits / Monster.CountPerCamp);
        const int64 MeanStacks = FMath::Min<int64>(PerMemberHits, Input.ChaseMaxStacks) / 2;
        const int64 ShareBp = FMath::Min<int64>(MeanStacks * Input.ChaseResistPerStackBp, 10000);
        const int64 Resist = FMath::Max<int64>(Input.Attributes.ResistP2, 0);
        FLDDamageEvaluationInput Chased = Taken;
        Chased.TargetResistanceP2 = Resist - (Resist / 10000 * ShareBp + Resist % 10000 * ShareBp / 10000);
        const auto Cut = LDTactical::EvaluateDamage(Chased, Catalog);
        if (!Cut.IsSuccess()) { return Unavailable(Cut.Error.Message); }
        Received = Cut.Value->DamageP2;
    }
    Out.DamageTakenP2 = Received > 0 && Out.RetaliationHits > MAX_int64 / Received ? MAX_int64 : Out.RetaliationHits * Received;
    // thorns: every direct hit reflects its share; the members' whole health (leech included) is dealt.
    if (Input.ReflectBp > 0 && Out.DamageTakenP2 < MAX_int64)
    {
        FLDDamageEvaluationInput Reflected = Taken;
        Reflected.Definition.Emplace(MemberHpP2 * Monster.CountPerCamp / 10000 * Input.ReflectBp
            + MemberHpP2 * Monster.CountPerCamp % 10000 * Input.ReflectBp / 10000, 0, 0);
        const auto Reflect = LDTactical::EvaluateDamage(Reflected, Catalog);
        if (!Reflect.IsSuccess()) { return Unavailable(Reflect.Error.Message); }
        Out.DamageTakenP2 = Detail::SaturatingAdd(Out.DamageTakenP2, Reflect.Value->DamageP2);
    }
    Out.RemainingHpP2 = FMath::Max<int64>(0, Input.CurrentHpP2 - Out.DamageTakenP2);
    Out.Status = Out.RemainingHpP2 > 0 ? ELDCampCostStatus::Ok : ELDCampCostStatus::NotFeasible;
    if (Out.Status == ELDCampCostStatus::NotFeasible) { Out.Error = TEXT("The template's retaliation exhausts current HP."); }
    return Out;
}

bool OwnOutput(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, int64 TargetResistP2, FLDOwnOutput& Out,
    FString& Error)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_OwnOutput);
    Out = FLDOwnOutput();
    const auto& Content = Catalog.Get();
    const auto& P = Content.Parameters;
    FLDBasicTimingInput Timing;
    Timing.BaseAttackSpeed = P.AttackSpeed.Base;
    Timing.CurrentAttackSpeed = Self.Attributes.AttackSpeed;
    Timing.BaseWindupMs = P.BasicAttackWindupMs;
    const auto Basic = LDTactical::EvaluateBasicTiming(Timing, Catalog);
    if (!Basic.IsSuccess()) { Error = Basic.Error.Message; return false; }
    const double Interval = double(Basic.Value->IntervalMs);
    if (!(Interval > 0)) { Error = TEXT("The basic interval is not positive."); return false; }
    const auto Evaluate = [&](const FLDDamageDefinitionValues& Definition, ELDCombatHitClass Class, double& OutP2)
    {
        FLDDamageEvaluationInput In;
        In.Definition.Emplace(Definition);
        In.HitClass = Class;
        In.bCritical = false;
        In.SourceADP2 = Self.Attributes.ADP2;
        In.SourceAPP2 = Self.Attributes.APP2;
        In.SourceMaxHPP2 = LDTactical::BonusMaxHPOf(P, Self.Level, Self.Attributes.MaxHPP2);
        In.TargetResistanceP2 = FMath::Clamp(TargetResistP2, P.Resist.MinP2, P.Resist.MaxP2);
        In.TargetHPP2 = MAX_int64;
        In.TargetShieldP2 = int64(0);
        In.bTargetProtected = false;
        const auto Result = LDTactical::EvaluateDamage(In, Catalog);
        if (!Result.IsSuccess()) { Error = Result.Error.Message; return false; }
        OutP2 = double(Result.Value->DamageP2);
        return true;
    };
    double PlainP2 = 0;
    if (!Evaluate(FLDDamageDefinitionValues(0, Content.Character.BasicADRatioBp, 0), ELDCombatHitClass::BasicPrimary, PlainP2))
    { return false; }
    Out.PlainPerMs = PlainP2 / Interval;
    // The three-step combo cycles evenly in a sustained fight; a primary basic crits once per attack.
    double Combo = 1.;
    if (!P.Combo.StepRatiosBp.IsEmpty())
    {
        double Sum = 0;
        for (const int64 Step : P.Combo.StepRatiosBp) { Sum += double(Step); }
        Combo = Sum / double(P.Combo.StepRatiosBp.Num()) / 10000.;
    }
    const double Crit = 1. + double(FMath::Clamp<int64>(Self.Attributes.CritChanceBp, 0, 10000)) / 10000.
        * double(FMath::Max<int64>(P.CritMultiplierBp - 10000, 0)) / 10000.;
    const double BasicPerMs = Out.PlainPerMs * Combo * Crit;
    // Each attacking skill at its hasted cooldown: its damage, cost and windup per ms.
    double SkillDamage = 0, SkillCost = 0, SkillWindup = 0, SkillHits = 0;
    for (const FLDOpponentActive& Active : Self.Actives)
    {
        if (Active.bNonAttack) { continue; }
        FLDOpponentActiveTerms Terms;
        FString SkillError;
        if (!EffectiveActive(Self, Active, Catalog, Terms, SkillError)) { continue; }
        double Cast = 0;
        for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            const ELDDemoEffectOp Op = Effect.GetOp();
            if (Op != ELDDemoEffectOp::Damage && Op != ELDDemoEffectOp::ZoneDamage) { continue; }
            double HitP2 = 0;
            if (!Evaluate(FLDDamageDefinitionValues(Effect.BaseP2, Effect.ADRatioBp, Effect.APRatioBp, Effect.MaxHPRatioBp),
                ELDCombatHitClass::Ability, HitP2)) { return false; }
            // A zone's damage beats once per pulse of its layer.
            int32 Pulses = 1;
            if (Op == ELDDemoEffectOp::ZoneDamage)
            {
                const FLDDemoEffectDefinition* Zone = Terms.Values.Effects.FindByPredicate([&Effect](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp() == ELDDemoEffectOp::Zone && Row.Layer == Effect.Layer; });
                Pulses = Zone && Zone->Count > 0 ? Zone->Count : 1;
            }
            // 势大力沉: a fast flight's hits take its kinetic flight damage (SKILL.FlightDamageCap).
            else if (Terms.KineticDamageBp > 0)
            {
                HitP2 *= double(10000 + LDSkillCraft::FlightDamageBp(P.Flight, 0, Terms.KineticDamageBp)) / 10000.;
            }
            Cast += HitP2 * double(Pulses);
        }
        if (!(Cast > 0)) { continue; }
        // 连珠炮: every follow-up shot of its barrage deals its share again.
        if (Terms.BarrageShots > 1)
        {
            // Every follow-up strikes the body the first shot did (BUILD.FollowupShare).
            Cast *= 1. + double(Terms.BarrageShots - 1) * double(Terms.BarrageScaleBp) / 10000. * double(Content.Build.FollowupShareBp) / 10000.;
        }
        int64 CooldownMs = 0;
        if (!LDTactical::CooldownDurationMs(Terms.Values.CooldownMs, Self.Attributes.CooldownHasteP2, Content.Formulas.HasteScaleP2,
            CooldownMs, SkillError)) { continue; }
        CooldownMs = FMath::Max3<int64>(CooldownMs, P.SkillRanks.CooldownFloorMs, Terms.WindupMs + 1);
        // Its slot's shortest reuse (SKILL.<Q|W|E>MinReuseSec) bounds how often it can go.
        CooldownMs = FMath::Max<int64>(CooldownMs, P.Slots.MinReuseMs(int32(Active.Slot)));
        int64 CostP2 = Terms.Values.MomentumCostP2;
        for (const FLDOpponentSource& Source : Self.Sources)
        {
            if (uint8(Source.Slot) == Active.Slot && Source.DefinitionId == Active.DefinitionId) { CostP2 = Source.MomentumCostP2; }
        }
        const double Rate = 1. / double(CooldownMs);
        SkillDamage += Rate * Cast;
        SkillCost += Rate * double(FMath::Max<int64>(CostP2, 0));
        SkillWindup += Rate * double(FMath::Max<int64>(Terms.WindupMs, 0));
        SkillHits += Rate;
    }
    // The casts all slow together (share S) when the fight's momentum cannot pay them: in-combat regeneration plus the basic
    // gain over the basic's share of the time plus a skill hit per cast.
    const double RegenPerMs = Detail::ToDouble(Self.Attributes.MomentumRegenPerSec) * 100. / 1000.;
    const double BasicGainPerMs = double(LDMomentum::BasicGainP2(P.Momentum, Basic.Value->IntervalMs)) / Interval;
    // A cast's windup is basic time lost, so it also loses that time's basic gain.
    const double Need = SkillCost + SkillWindup * BasicGainPerMs - SkillHits * double(P.Momentum.SkillHitP2);
    double Share = Need > 0 ? FMath::Min(1., (RegenPerMs + BasicGainPerMs) / Need) : 1.;
    Share = FMath::Min(Share, SkillWindup > 0 ? 1. / SkillWindup : 1.);
    Out.TotalPerMs = (1. - Share * SkillWindup) * BasicPerMs + Share * SkillDamage;
    return true;
}

FLDCampCardExpectation CampCardExpectation(const FLDDemoContentDefinitions& Content, ELDDemoCampTier Tier, int64 MemberResistP2)
{
    FLDCampCardExpectation Out;
    int32 Pool = 0;
    for (const FLDDemoCardDefinition& Card : Content.Cards) { Pool += Card.bCamp ? 1 : 0; }
    const int32 Drawn = FMath::Min(LDCampGrowth::CardCount(Content.Parameters, Tier), Pool);
    if (Pool <= 0 || Drawn <= 0) { return Out; }
    // Each camp card is among a spawn's Drawn of Pool with chance Drawn / Pool; the chance terms are in bp of bp.
    const auto Expected = [Drawn, Pool](int64 Value) { return Value * Drawn / Pool; };
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        if (!Card.bCamp) { continue; }
        for (const FLDDemoEffectDefinition& Effect : Card.Effects)
        {
            switch (Effect.GetOp())
            {
            case ELDDemoEffectOp::Thorns: Out.ReflectBp += Expected(Effect.RatioBp); break;
            case ELDDemoEffectOp::IronHedgehog:
                Out.ReflectBp += Expected(Effect.RatioBp * (FMath::Max<int64>(MemberResistP2, 0) / 100));
                break;
            // 揍人续命 (Phase 2E) heals only a contender's third punch, by its own max HP: a camp member's copy leeches nothing.
            case ELDDemoEffectOp::Lifesteal: break;
            case ELDDemoEffectOp::LastStand: Out.ExtraMsPerMember += Expected(Effect.DurationMs); break;
            case ELDDemoEffectOp::FocusAttackSpeed: Out.AttackSpeedBp += Expected(Effect.RatioBp * Effect.Count / 2); break;
            case ELDDemoEffectOp::ChaseSteal:
                Out.ChaseResistPerStackBp += Expected(Effect.ResistRatioBp);
                Out.ChaseMaxStacks = FMath::Max(Out.ChaseMaxStacks, Effect.Count);
                break;
            default: break;
            }
        }
    }
    // A camp member reflects only CAMP.ThornsShare of its thorns (LDCombatCards).
    Out.ReflectBp = Out.ReflectBp * FMath::Clamp<int64>(Content.Parameters.CampThornsShareBp, 0, 10000) / 10000;
    return Out;
}

int64 OutputCorrectionBp(const FLDOpponentPolicyState& State)
{
    constexpr double PriorP2 = 30000.;
    const double Ratio = (FMath::Max(State.OutputObservedP2, 0.) + PriorP2) / (FMath::Max(State.OutputPredictedP2, 0.) + PriorP2);
    return int64(FMath::Clamp(Ratio, .5, 2.) * 10000.);
}

double PointValueXP(const FLDDemoContentDefinitions& Content, uint8 Level)
{
    const auto& P = Content.Parameters;
    const int32 Index = int32(Level) - 1;
    if (Index >= 0 && Index < Content.Progression.XPToNext.Num() && P.PointsPerLevel > 0)
    {
        return double(Content.Progression.XPToNext[Index]) / double(P.PointsPerLevel);
    }
    return double(P.AI.MaxLevelPointXP);
}

FLDOpponentUsage AbilityUsage(const FLDDemoAbilityDefinition& Ability)
{
    using namespace Detail;
    FLDOpponentUsage Usage;
    const bool bSelfTarget = Ability.Target.Mode == ELDDemoTargetMode::Self;
    for (const auto& Effect : Ability.Values.Effects) { ClassifyEffect(Effect, bSelfTarget, Usage); }
    return Usage;
}

static bool ComputeEffectiveActive(const FLDOpponentSelf& Self, const FLDOpponentActive& Active, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentActiveTerms& Out, FString& Error)
{
    Out = FLDOpponentActiveTerms();
    const FLDDemoAbilityDefinition* Ability = nullptr;
    if (!Catalog.FindAbility(Active.DefinitionId, Ability, Error) || !Ability) { return false; }
    // The release snapshot as Combat's ActiveOf starts it: the row's target and windup, the values grown for the own level.
    const FLDDemoAbilityValues* Grown = Catalog.FindValues(*Ability, Self.Level);
    if (!Grown)
    {
        Error = FString::Printf(TEXT("Active %s has no values for level %u."), *Active.DefinitionId, uint32(Self.Level));
        return false;
    }
    // Every learned Q/W/E skill is a crafted delivery.
    Out.bCrafted = true;
    Out.Element = Ability->Element;
    Out.VocabMask = Ability->VocabMask;
    FLDCombatActiveTerms Terms;
    Terms.Target = Ability->Target;
    Terms.WindupMs = Ability->WindupMs;
    Terms.Values = *Grown;
    // Every installed card of the own build, as the projection lists them (by serial): the compiler keeps those that target
    // this skill, folds a crafted host's build cards (LDSkillCraft::Compose) and then applies the workshop modifiers
    // (reshape ...), the same pure fold Combat compiles its release terms with.
    FLDAttributeProjection Own;
    Own.Final.MoveSpeedCmPerSec = Self.Attributes.MoveSpeedCmPerSec;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (!Owned.IsInstalled()) { continue; }
        FLDInstalledCardTerm& Term = Own.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = FName(*Owned.DefinitionId);
        Term.Serial = Owned.Serial;
        Term.TargetKind = Owned.TargetKind;
        Term.Active = Owned.TargetActive.IsEmpty() ? NAME_None : FName(*Owned.TargetActive);
        Term.Element = Owned.Element;
        Term.Level = Self.Level;
    }
    Own.InstalledCards.StableSort([](const FLDInstalledCardTerm& A, const FLDInstalledCardTerm& B) { return A.Serial < B.Serial; });
    // The blank's five-stat scale reads the own points (allocated, plus one per installed card naming a stat).
    for (const auto& Row : Self.StatPoints) { LDMilestones::AddAllocated(Own.StatPoints, Row.StatId, int32(Row.Points)); }
    for (const FLDInstalledCardTerm& Term : Own.InstalledCards) { LDMilestones::AddCard(Own.StatPoints, Catalog.Get(), Term.CardId); }
    if (Active.bNonAttack) { Own.NonAttackActives.Add(FName(*Active.DefinitionId)); }
    FLDCombatSourceRef Source;
    Source.Kind = ELDCombatSourceKind::Learned;
    Source.DefinitionId = FName(*Active.DefinitionId);
    // CARDS.SkillScale* reads the own attributes, as Combat's release does (ActiveOf).
    if (!LDCombatSourceRules::CompileCardActive(Own, Source, &Catalog, Terms, Error, &Self.Attributes)) { return false; }
    Out.Target = Terms.Target;
    Out.WindupMs = Terms.WindupMs;
    Out.Values = MoveTemp(Terms.Values);
    Out.KineticDamageBp = Terms.KineticDamageBp;
    Out.BarrageShots = Terms.BarrageShots;
    Out.BarrageScaleBp = Terms.BarrageScaleBp;
    Out.BarrageWindowMs = Terms.BarrageWindowMs;
    // The compiler moves a pull that rides a knockback out of the value set; the AI reads it with the other payloads.
    if (Terms.PullTerms.IsSet()) { Out.Values.Effects.Add(Terms.PullTerms.GetValue()); }
    if (Out.bCrafted && Out.Element == ELDDemoSkillElement::None)
    {
        // A hit's elements apply in the order fire, water, shock, chill, rot; the first one present names the skill's element.
        struct FElementOp { ELDDemoEffectOp Op; ELDDemoSkillElement Element; };
        static const FElementOp Elements[] = {
            {ELDDemoEffectOp::Burn, ELDDemoSkillElement::Fire}, {ELDDemoEffectOp::Wet, ELDDemoSkillElement::Water},
            {ELDDemoEffectOp::Electrify, ELDDemoSkillElement::Shock}, {ELDDemoEffectOp::Chill, ELDDemoSkillElement::Chill},
            {ELDDemoEffectOp::Rot, ELDDemoSkillElement::Rot}};
        for (const FElementOp& Pair : Elements)
        {
            if (Out.Values.Effects.ContainsByPredicate([&Pair](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Pair.Op; }))
            {
                Out.Element = Pair.Element;
                break;
            }
        }
    }
    return true;
}

bool EffectiveActive(const FLDOpponentSelf& Self, const FLDOpponentActive& Active, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentActiveTerms& Out, FString& Error)
{
    ScoreMemo::FMemo* Memo = ScoreMemo::Current;
    if (!Memo) { return ComputeEffectiveActive(Self, Active, Catalog, Out, Error); }
    ScoreMemo::FView View;
    View.Kind = ScoreMemo::EKind::Active;
    View.Catalog = &Catalog;
    View.Level = Self.Level;
    View.Actives = MakeArrayView(&Active, 1);
    View.Cards = Self.Cards;
    View.bInstalledOnly = true;
    View.Stats = &Self.Attributes;
    const uint32 KeyHash = ScoreMemo::Hash(View);
    if (const ScoreMemo::FActiveResult* Hit = Memo->Actives.Find(KeyHash, View))
    {
        ++Memo->Hits;
        Out = Hit->Terms;
        if (Hit->bErrorWritten) { Error = Hit->Error; }
        return Hit->bOk;
    }
    // A sentinel tells an Error the computation never wrote from one it wrote, whatever the caller passed in.
    static const FString Unwritten(TEXT("<ld-score-memo-unwritten>"));
    ScoreMemo::FActiveResult Result;
    Result.Error = Unwritten;
    Result.bOk = ComputeEffectiveActive(Self, Active, Catalog, Result.Terms, Result.Error);
    Result.bErrorWritten = !ScoreMemo::SameString(Result.Error, Unwritten);
    Out = Result.Terms;
    if (Result.bErrorWritten) { Error = Result.Error; }
    const bool bOk = Result.bOk;
    Memo->Actives.Add(KeyHash, View, MoveTemp(Result));
    return bOk;
}

bool AllocatePoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, TArray<uint8>& Out, FString& Error, FName Goal)
{
    using namespace Detail;
    Out.Reset();
    if (Self.UnspentPoints <= 0)
    {
        Error = TEXT("No unspent points.");
        return false;
    }
    TArray<int64> Points;
    TArray<bool> Relevant;
    int32 PrimaryStat = INDEX_NONE;
    int32 SecondaryStat = INDEX_NONE;
    int32 OutputStat = INDEX_NONE;
    if (!RelevantStats(Self, Catalog, Points, Relevant, PrimaryStat, SecondaryStat, Error, &OutputStat)) { return false; }
    ApplyGoalStat(GoalPreset(Goal), Catalog, Relevant, PrimaryStat, SecondaryStat);
    Out.SetNumZeroed(Catalog.Get().Stats.Num());
    int64 Left = Self.UnspentPoints;
    const FLDDemoMilestoneParameters& Milestone = Catalog.Get().Parameters.Milestone;
    if (LDMilestones::Threshold(Milestone, 1) <= 0)
    {
        Error = TEXT("The catalog has no valid milestone thresholds.");
        Out.Reset();
        return false;
    }
    if (!Points.IsValidIndex(PrimaryStat) || !Relevant[PrimaryStat])
    {
        Error = TEXT("The catalog has no relevant stat for a milestone.");
        Out.Reset();
        return false;
    }
    // Milestones count each stat's points with its installed cards' (LDMilestones): the primary stat takes its first two tiers,
    // then physique takes its first tier so no build fights on base health alone, then the primary climbs to its top tier
    // (experience ends with the last field segment and the top tier needs the most points); then the secondary takes its
    // first and second tiers, and only then does the surplus spread over the relevant stats. A primary that is not the
    // damage stat (a goal naming physique, thick skin or agility) lets the damage stat take its first tier right after the
    // primary's, so camps still fall at a normal pace.
    TArray<int64> Progress = MilestonePoints(Self, Catalog, Points);
    const TArray<const FLDDemoStatDefinition*> StatOrder = Catalog.Get().StatsInDesignOrder();
    const int32 PhysiqueStat = StatOrder.IndexOfByPredicate(
        [](const FLDDemoStatDefinition* Stat) { return Stat && Stat->GetNativeId() == ELDDemoStatId::StatPhysique; });
    const int32 DamageStat = OutputStat != PrimaryStat ? OutputStat : INDEX_NONE;
    const TPair<int32, int32> Goals[] = {{PrimaryStat, 1}, {DamageStat, 1}, {PrimaryStat, 2}, {PhysiqueStat, 1},
        {PrimaryStat, LDMilestones::TopTier}, {SecondaryStat, 1}, {SecondaryStat, 2}};
    for (const TPair<int32, int32>& Target : Goals)
    {
        const int32 Stat = Target.Key;
        if (!Points.IsValidIndex(Stat) || !Relevant[Stat]) { continue; }
        const int64 Need = LDMilestones::Threshold(Milestone, Target.Value);
        while (Left > 0 && Progress[Stat] < Need && Out[Stat] < MAX_uint8)
        {
            ++Points[Stat];
            ++Progress[Stat];
            ++Out[Stat];
            --Left;
        }
    }
    for (; Left > 0; --Left)
    {
        int32 Best = INDEX_NONE;
        for (int32 Index = 0; Index < Points.Num(); ++Index)
        {
            if (!Relevant[Index] || Out[Index] == MAX_uint8) { continue; }
            if (Best == INDEX_NONE || Points[Index] < Points[Best]) { Best = Index; }
        }
        if (Best == INDEX_NONE) { break; }
        ++Points[Best];
        ++Out[Best];
    }
    if (!Out.ContainsByPredicate([](uint8 Count) { return Count > 0; }))
    {
        Error = TEXT("No relevant catalog stat takes a point.");
        Out.Reset();
        return false;
    }
    return true;
}

bool WantsRespec(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FString& Error, FName Goal)
{
    using namespace Detail;
    TArray<int64> Points;
    TArray<bool> Relevant;
    int32 PrimaryStat = INDEX_NONE;
    int32 SecondaryStat = INDEX_NONE;
    if (!RelevantStats(Self, Catalog, Points, Relevant, PrimaryStat, SecondaryStat, Error)) { return false; }
    ApplyGoalStat(GoalPreset(Goal), Catalog, Relevant, PrimaryStat, SecondaryStat);
    for (int32 Index = 0; Index < Points.Num(); ++Index)
    {
        if (Points[Index] > 0 && !Relevant[Index]) { return true; }
    }
    Error = TEXT("Every allocated point sits in a stat the AI spends on.");
    return false;
}


FName DrawBreakoutGoal(const FGuid& Contender, uint32 Generation, const TArray<FGuid>& Roster, const FLDDemoAIParameters& AI)
{
    TArray<const FLDBreakoutPreset*> Presets;
    for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All()) { if (Preset.bAIGoal) { Presets.Add(&Preset); } }
    if (Presets.IsEmpty() || AI.BreakoutChanceBp <= 0) { return NAME_None; }
    // One deterministic draw per contender and match: the chance roll comes from its own hash.
    const uint32 Hash = HashCombine(GetTypeHash(Contender), GetTypeHash(Generation));
    if (int64(Hash % 10000) >= AI.BreakoutChanceBp) { return NAME_None; }
    // The match rotates the presets and each roster seat takes the next one, so a room's AIs take different goals while
    // there are presets for them; a contender off the roster draws from its own hash.
    const int32 Seat = Roster.IndexOfByKey(Contender);
    const uint32 Offset = HashCombine(GetTypeHash(Generation), 0x42524b4fu);
    const uint32 Pick = Seat == INDEX_NONE ? Hash / 10000 : Offset + uint32(Seat);
    return FName(Presets[Pick % uint32(Presets.Num())]->Id);
}

bool DrawOfferBreakoutGoal(const FLDOpponentSelf& Self, uint32 Generation, const FLDDemoAIParameters& AI, FString& OutCard,
    FName& OutGoal)
{
    OutCard.Reset();
    OutGoal = NAME_None;
    if (!Self.CardOffer.IsSet() || AI.BreakoutChanceBp <= 0) { return false; }
    // The same chance roll as DrawBreakoutGoal, so a contender without a goal there has none here either.
    const uint32 Hash = HashCombine(GetTypeHash(Self.ContenderId), GetTypeHash(Generation));
    if (int64(Hash % 10000) >= AI.BreakoutChanceBp) { return false; }
    const auto GoalsWith = [](const FString& Card)
    {
        TArray<const FLDBreakoutPreset*> Out;
        for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
        {
            if (Preset.bAIGoal && LDBreakoutPresets::HasCard(Preset, FName(*Card))) { Out.Add(&Preset); }
        }
        return Out;
    };
    TArray<FString> Cards;
    for (const FString& Option : Self.CardOffer->Options)
    {
        if (!Cards.Contains(Option) && !GoalsWith(Option).IsEmpty()) { Cards.Add(Option); }
    }
    if (Cards.IsEmpty()) { return false; }
    OutCard = Cards[HashCombine(Hash, 0x43415244u) % uint32(Cards.Num())];
    const TArray<const FLDBreakoutPreset*> Goals = GoalsWith(OutCard);
    OutGoal = FName(Goals[HashCombine(Hash, 0x474f414cu) % uint32(Goals.Num())]->Id);
    return true;
}

void BreakoutProgress(const FLDOpponentSelf& Self, FName Goal, int32& OutCards, int32& OutCardsTotal)
{
    OutCards = OutCardsTotal = 0;
    const FLDBreakoutPreset* Preset = Detail::GoalPreset(Goal);
    if (!Preset) { return; }
    OutCardsTotal = Preset->Cards.Num();
    TArray<bool> Used;
    Used.SetNumZeroed(Self.Cards.Num());
    for (const FLDBreakoutCard& Wanted : Preset->Cards)
    {
        for (int32 Index = 0; Index < Self.Cards.Num(); ++Index)
        {
            if (!Used[Index] && Self.Cards[Index].IsInstalled() && Self.Cards[Index].DefinitionId == Wanted.Card)
            {
                Used[Index] = true;
                ++OutCards;
                break;
            }
        }
    }
}

namespace
{
// The own build as growth reads it for a card's place: the Q/W/E skills in their slots on a match-start build.
FLDGrowthBuild OpponentBuild(const FLDOpponentSelf& Self, const FLDDemoContentDefinitions& Content)
{
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = Self.Level;
    Build.Actives.Reset();
    // Every open slot holds a delivery (the rests fill them), so the highest held slot gives the open count.
    for (const FLDOpponentActive& Active : Self.Actives)
    {
        Build.Actives.Add({FName(*Active.DefinitionId), Active.Slot, Active.bNonAttack});
        Build.SlotCount = FMath::Max<uint8>(Build.SlotCount, uint8(FMath::Min<int32>(Active.Slot + 1, 3)));
    }
    // The owned cards too: the install rule (LDProgression::CheckInstall) reads the cards already on a skill.
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        FLDCardInstance& Card = Build.Cards.AddDefaulted_GetRef();
        Card.Serial = Owned.Serial;
        Card.Id = FName(*Owned.DefinitionId);
        Card.Target.Kind = Owned.TargetKind;
        Card.Target.Active = Owned.TargetActive.IsEmpty() ? NAME_None : FName(*Owned.TargetActive);
        Card.Target.Element = Owned.Element;
        Build.NextCardSerial = FMath::Max<uint16>(Build.NextCardSerial, uint16(FMath::Min<int32>(int32(Owned.Serial) + 1, MAX_uint16)));
    }
    LDProgression::NormalizeBuild(Build);
    return Build;
}

// The build card's own place and what it adds there (BuildCardGain); unset for any other card or one without a place.
TOptional<TPair<FLDCardTarget, double>> BuildCardPlace(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog,
    const FString& Id, uint16 IgnoreSerial = 0)
{
    FLDCardTarget Host;
    double Gain = 0;
    if (!LDOpponentPolicy::BuildCardGain(Self, Catalog, Id, Host, Gain, IgnoreSerial)) { return {}; }
    return TPair<FLDCardTarget, double>(Host, Gain);
}

bool IsBuildCard(const FLDDemoContentDefinitions& Content, const FString& Id)
{
    const FLDDemoCardDefinition* Card = Content.FindCard(Id);
    return Card && Card->Form == ELDCardForm::Build;
}

const FLDDemoCardDefinition* FindCardRow(const FLDDemoContentDefinitions& Content, const FString& Id)
{
    return Content.FindCard(Id);
}

// What an owned or offered card adds to the build on one scale: a build card its BuildCardGain on its host (with Serial
// itself left out), a passive its PassiveGain; plus AI.BreakoutCardScore for a card of Goal. -1 without a place now.
double OpponentCardFit(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, const FString& Id,
    uint16 Serial = 0)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDDemoCardDefinition* Card = FindCardRow(Content, Id);
    if (!Card) { return -1.; }
    const FLDBreakoutPreset* BuildGoal = Goal.IsNone() ? nullptr : LDBreakoutPresets::Find(Goal);
    const double GoalBonus = BuildGoal && LDBreakoutPresets::HasCard(*BuildGoal, FName(*Id)) ? double(Content.Parameters.AI.BreakoutCardScore) : 0.;
    if (Card->Form == ELDCardForm::Build)
    {
        const TOptional<TPair<FLDCardTarget, double>> Place = BuildCardPlace(Self, Catalog, Id, Serial);
        return Place.IsSet() ? FMath::Max(0., Place->Value) + GoalBonus : -1.;
    }
    const double Gain = LDOpponentPolicy::PassiveGain(Self, Catalog, Id, Serial);
    return Gain < 0. ? -1. : Gain + GoalBonus;
}

// Whether a composed payload row carries more than Before's row of the same operation (any amount, ratio, count, time or
// distance grew).
bool Strengthens(const FLDDemoEffectDefinition& Before, const FLDDemoEffectDefinition& After)
{
    const auto Cm = [](const FLDDemoRational& Value) { return Value.ToDouble(); };
    return After.BaseP2 > Before.BaseP2 || After.ADRatioBp > Before.ADRatioBp || After.APRatioBp > Before.APRatioBp
        || After.MaxHPRatioBp > Before.MaxHPRatioBp || After.Count > Before.Count
        || After.RatioBp > Before.RatioBp || After.DurationMs > Before.DurationMs || Cm(After.DistanceCm) > Cm(Before.DistanceCm);
}
}

static bool ComputeBuildCardGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card,
    FLDCardTarget& OutHost, double& OutScore, uint16 IgnoreSerial)
{
    OutHost = FLDCardTarget();
    OutScore = 0;
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDDemoCardDefinition* Definition = nullptr;
    FString Error;
    if (!Catalog.FindCard(Card, Definition, Error) || !Definition || Definition->Form != ELDCardForm::Build) { return false; }
    const int64 MaxP2 = Content.Parameters.Momentum.MaxP2;
    if (MaxP2 <= 0) { return false; }
    const double Unit = double(Content.Parameters.AI.CardVocabScore);
    const FLDGrowthBuild Build = OpponentBuild(Self, Content);
    FLDOpponentSelf Without = Self;
    if (IgnoreSerial != 0) { Without.Cards.RemoveAll([IgnoreSerial](const FLDOpponentCard& Owned) { return Owned.Serial == IgnoreSerial; }); }
    TArray<const FLDOpponentActive*> Hosts;
    for (const FLDOpponentActive& Active : Self.Actives) { Hosts.Add(&Active); }
    Hosts.StableSort([](const FLDOpponentActive& A, const FLDOpponentActive& B) { return A.Slot < B.Slot; });
    // An element card is installed with one of its offered elements (LDProgression::CardTargetReason refuses none): each is
    // a place of its own, so the element that completes a recipe on a host is found (Q/W/E, then the card's element order).
    TArray<ELDDemoElement, TInlineAllocator<6>> ElementChoices;
    if (Definition->ChooseElements.IsEmpty()) { ElementChoices.Add(ELDDemoElement::None); }
    else { ElementChoices.Append(Definition->ChooseElements); }
    TArray<TPair<const FLDOpponentActive*, ELDDemoElement>> Places;
    for (const FLDOpponentActive* Each : Hosts)
    {
        for (const ELDDemoElement Element : ElementChoices) { Places.Emplace(Each, Element); }
    }
    bool bFound = false;
    for (const TPair<const FLDOpponentActive*, ELDDemoElement>& Place : Places)
    {
        const FLDOpponentActive* Active = Place.Key;
        FLDCardTarget Target;
        Target.Kind = ELDCardTargetKind::Skill;
        Target.Active = FName(*Active->DefinitionId);
        Target.Element = Place.Value;
        // The player's install rule (LDProgression::CheckInstall); a full workshop still scores, a replace frees the place. A
        // place at its own limit (淫人王's slot caps) does not: another host takes the card, or a swap frees that place first.
        const LDProgression::EInstallFit Fit = LDProgression::CheckInstall(Content, Build, FName(*Card), Target, IgnoreSerial).Fit;
        if (Fit != LDProgression::EInstallFit::Fits && Fit != LDProgression::EInstallFit::Full) { continue; }
        FLDOpponentActiveTerms Before, After;
        if (!EffectiveActive(Without, *Active, Catalog, Before, Error)) { continue; }
        FLDOpponentSelf With = Without;
        FLDOpponentCard& Copy = With.Cards.AddDefaulted_GetRef();
        Copy.Serial = MAX_uint16;
        Copy.DefinitionId = Card;
        Copy.TargetKind = ELDCardTargetKind::Skill;
        Copy.TargetActive = Active->DefinitionId;
        Copy.Element = Place.Value;
        if (!EffectiveActive(With, *Active, Catalog, After, Error)) { continue; }
        int32 Added = 0;
        bool bStronger = false;
        for (const FLDDemoEffectDefinition& Effect : After.Values.Effects)
        {
            if (!LDSkillCraft::IsPayloadOp(Effect.GetOp())) { continue; }
            const FLDDemoEffectDefinition* Had = Before.Values.Effects.FindByPredicate([&Effect](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp() == Effect.GetOp(); });
            // A whole mechanic (an area, a bag, a trap, a shield, a heal) counts as two riders: a card that brings one alone
            // would otherwise always lose to a card with two small riders.
            const ELDDemoEffectOp Op = Effect.GetOp();
            const bool bMechanic = Op == ELDDemoEffectOp::Zone || Op == ELDDemoEffectOp::Bag || Op == ELDDemoEffectOp::ContactTrap
                || Op == ELDDemoEffectOp::Shield || Op == ELDDemoEffectOp::Heal;
            if (!Had) { Added += bMechanic ? 2 : 1; }
            else { bStronger |= Strengthens(*Had, Effect); }
        }
        const double CostShare = double(After.Values.MomentumCostP2 - Before.Values.MomentumCostP2) / double(MaxP2)
            + double((After.Values.CooldownMs - Before.Values.CooldownMs) + (After.WindupMs - Before.WindupMs))
                / double(FMath::Max<int64>(After.Values.CooldownMs, 1));
        // Synergy with the host (the vocabulary its row and build cards share with the card, the delivery the card leans to)
        // against piling on one host: every build card already there past two weighs the card down.
        const FLDDemoAbilityDefinition* HostRow = Content.FindAbility(Active->DefinitionId);
        uint32 HostVocab = HostRow ? HostRow->VocabMask : 0u;
        int32 OnHost = 0;
        for (const FLDOpponentCard& Owned : Without.Cards)
        {
            if (Owned.TargetKind != ELDCardTargetKind::Skill || Owned.TargetActive != Active->DefinitionId) { continue; }
            const FLDDemoCardDefinition* Held = Content.FindCard(Owned.DefinitionId);
            if (!Held || Held->Form != ELDCardForm::Build) { continue; }
            ++OnHost;
            HostVocab |= Held->VocabMask;
        }
        ELDDemoTargetMode Lean = ELDDemoTargetMode::Self;
        const bool bLeans = HostRow && CardLean(*Definition, Lean) && Lean == HostRow->Target.Mode;
        const double Synergy = .25 * double(FMath::Min(2, int32(FMath::CountBits64(uint64(HostVocab & Definition->VocabMask)))))
            + (bLeans ? .5 : 0.);
        // 主技能: the main host (the damaging skill holding the most build cards, then the lowest slot) is stacked on, not
        // spread from: its cards pay MainHostCardScore each instead of the stacking penalty.
        bool bMainHost = false;
        if ((Self.TacticsOff & LDOpponentTactic::MainHost) == 0 && HostRow && !Active->bNonAttack)
        {
            const auto CardsOn = [&Without, &Content](const FString& Id)
            {
                int32 Count = 0;
                for (const FLDOpponentCard& Owned : Without.Cards)
                {
                    const FLDDemoCardDefinition* Held = Owned.TargetKind == ELDCardTargetKind::Skill && Owned.TargetActive == Id
                        ? Content.FindCard(Owned.DefinitionId) : nullptr;
                    Count += Held && Held->Form == ELDCardForm::Build ? 1 : 0;
                }
                return Count;
            };
            bMainHost = OnHost > 0;
            for (const FLDOpponentActive* Other : Hosts)
            {
                if (Other == Active || Other->bNonAttack) { continue; }
                const int32 OtherOn = CardsOn(Other->DefinitionId);
                if (OtherOn > OnHost || (OtherOn == OnHost && Other->Slot < Active->Slot)) { bMainHost = false; break; }
            }
        }
        // From MainHostCardCap cards on, the main host weighs a card down as a crowded host does (the spread rule).
        const double Stack = bMainHost && OnHost < LDOpponentPolicy::MainHostCardCap
            ? -LDOpponentPolicy::MainHostCardScore * double(OnHost)
            : .75 * double(FMath::Max(0, OnHost - (bMainHost ? LDOpponentPolicy::MainHostCardCap - 2 : 2)));
        // A recipe (LDSkillCraft::MatchRecipes) the card newly completes on this host with the cards already installed there
        // scores AI.RecipeScore plus AI.RecipeCompleteScore (a strong weight) on top of its rows, which the compile
        // (EffectiveActive) already folds into After as riders, and the craft costs its component copies no longer pay; one it
        // leaves a single copy short of, half of AI.RecipeScore. The card is installed with this place's element.
        double RecipeBonus = 0.;
        if (HostRow && !Content.Recipes.IsEmpty())
        {
            TArray<FName> Held;
            TArray<ELDDemoElement> Elements;
            for (const FLDOpponentCard& Owned : Without.Cards)
            {
                if (Owned.TargetKind != ELDCardTargetKind::Skill || Owned.TargetActive != Active->DefinitionId) { continue; }
                Held.Add(FName(*Owned.DefinitionId));
                Elements.Add(Owned.Element);
            }
            TArray<const FLDDemoRecipeDefinition*> Had, Has;
            LDSkillCraft::MatchRecipes(Content.Recipes, HostRow->Target.Mode, Held, Elements, Had);
            Held.Add(FName(*Card));
            Elements.Add(Place.Value);
            LDSkillCraft::MatchRecipes(Content.Recipes, HostRow->Target.Mode, Held, Elements, Has);
            const bool bCompletes = Has.ContainsByPredicate([&Had](const FLDDemoRecipeDefinition* Recipe) { return !Had.Contains(Recipe); });
            if (bCompletes)
            {
                RecipeBonus = double(Content.Parameters.AI.RecipeScore) + double(Content.Parameters.AI.RecipeCompleteScore);
            }
            else
            {
                // Only when this copy moves a recipe one short: a surplus copy leaves the same card missing and earns nothing.
                TArray<FName> HeldBefore(Held.GetData(), Held.Num() - 1);
                TArray<ELDDemoElement> ElementsBefore(Elements.GetData(), Elements.Num() - 1);
                for (const FLDDemoRecipeDefinition& Recipe : Content.Recipes)
                {
                    if (LDSkillCraft::RecipeMissing(Recipe, HostRow->Target.Mode, Held, Elements) == 1
                        && LDSkillCraft::RecipeMissing(Recipe, HostRow->Target.Mode, HeldBefore, ElementsBefore) == 2)
                    {
                        RecipeBonus = .5 * double(Content.Parameters.AI.RecipeScore);
                        break;
                    }
                }
            }
        }
        // Phase 2E action cards change how the host is played rather than its payload: each counts as one rider.
        for (const FLDDemoEffectDefinition& Effect : Definition->Effects)
        {
            switch (Effect.GetOp())
            {
            case ELDDemoEffectOp::RapidFire: case ELDDemoEffectOp::SweetSpot: case ELDDemoEffectOp::HeadOn: case ELDDemoEffectOp::HpLead:
            case ELDDemoEffectOp::GuardRebound: case ELDDemoEffectOp::CrowdSurge: case ELDDemoEffectOp::QuickWit:
            case ELDDemoEffectOp::HitRefund: case ELDDemoEffectOp::Juggle:
                ++Added;
                break;
            default: break;
            }
        }
        const double Score = Unit * (double(Added + (bStronger ? 1 : 0)) - CostShare + Synergy - Stack) + RecipeBonus;
        if (!bFound || Score > OutScore)
        {
            bFound = true;
            OutScore = Score;
            OutHost = Target;
        }
    }
    return bFound;
}

bool BuildCardGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card, FLDCardTarget& OutHost,
    double& OutScore, uint16 IgnoreSerial)
{
    ScoreMemo::FMemo* Memo = ScoreMemo::Current;
    if (!Memo) { return ComputeBuildCardGain(Self, Catalog, Card, OutHost, OutScore, IgnoreSerial); }
    ScoreMemo::FView View;
    View.Kind = (Self.TacticsOff & LDOpponentTactic::MainHost) != 0 ? ScoreMemo::EKind::CardGainLegacy : ScoreMemo::EKind::CardGain;
    View.Catalog = &Catalog;
    View.Level = Self.Level;
    View.Actives = Self.Actives;
    View.Cards = Self.Cards;
    View.Subject = &Card;
    View.IgnoreSerial = IgnoreSerial;
    const uint32 KeyHash = ScoreMemo::Hash(View);
    if (const ScoreMemo::FCardGainResult* Hit = Memo->CardGains.Find(KeyHash, View))
    {
        ++Memo->Hits;
        OutHost = Hit->Host;
        OutScore = Hit->Score;
        return Hit->bOk;
    }
    ScoreMemo::FCardGainResult Result;
    Result.bOk = ComputeBuildCardGain(Self, Catalog, Card, Result.Host, Result.Score, IgnoreSerial);
    OutHost = Result.Host;
    OutScore = Result.Score;
    Memo->CardGains.Add(KeyHash, View, Result);
    return Result.bOk;
}

static double ComputeSwapHostGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDDemoCardDefinition* Definition = Content.FindCard(Card);
    if (!Definition || Definition->Form != ELDCardForm::Build) { return -1.; }
    static const ELDDemoTargetMode Modes[] = {ELDDemoTargetMode::Unit, ELDDemoTargetMode::GroundPoint,
        ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::Self};
    const FLDGrowthBuild Build = OpponentBuild(Self, Content);
    double Best = -1.;
    for (int32 Index = 0; Index < Self.Actives.Num(); ++Index)
    {
        const FLDOpponentActive& Active = Self.Actives[Index];
        const FLDDemoAbilityDefinition* Row = Content.FindAbility(Active.DefinitionId);
        if (!Row || Active.Slot > 2) { continue; }
        for (const ELDDemoTargetMode Mode : Modes)
        {
            const FName Other = LDProgression::CraftedRow(Content, Active.Slot, Mode);
            if (Mode == Row->Target.Mode || Other.IsNone() || !LDSkillCraft::Fits(Mode, *Definition)) { continue; }
            // The build after the change, as the server swaps it (LDProgression::SwapSlotDelivery): the slot holds the other
            // row, the cards it carries move with it, the rest go back to the library.
            FLDGrowthBuild After;
            FName Replaced;
            TArray<uint16> Reclaimed;
            if (LDProgression::SwapSlotDelivery(Content, Build, Active.Slot, Other, After, Replaced, Reclaimed) != ELDGrowthReason::None)
            {
                continue;
            }
            FLDOpponentSelf Swapped = Self;
            Swapped.Actives[Index].DefinitionId = Other.ToString();
            for (FLDOpponentCard& Owned : Swapped.Cards)
            {
                const FLDCardInstance* Moved = After.FindCard(Owned.Serial);
                if (!Moved || (Moved->Target.Kind == Owned.TargetKind && Moved->Target.Active == FName(*Owned.TargetActive))) { continue; }
                Owned.TargetKind = Moved->Target.Kind;
                Owned.TargetActive = Moved->Target.Active.IsNone() ? FString() : Moved->Target.Active.ToString();
                Owned.Element = Moved->Target.Element;
            }
            FLDCardTarget Host;
            double Gain = 0;
            if (BuildCardGain(Swapped, Catalog, Card, Host, Gain) && Host.Active == Other) { Best = FMath::Max(Best, FMath::Max(Gain, 0.)); }
        }
    }
    return Best;
}

double SwapHostGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card)
{
    ScoreMemo::FMemo* Memo = ScoreMemo::Current;
    if (!Memo) { return ComputeSwapHostGain(Self, Catalog, Card); }
    ScoreMemo::FView View;
    View.Kind = ScoreMemo::EKind::SwapGain;
    View.Catalog = &Catalog;
    View.Level = Self.Level;
    View.Actives = Self.Actives;
    View.Cards = Self.Cards;
    View.Subject = &Card;
    const uint32 KeyHash = ScoreMemo::Hash(View);
    if (const double* Hit = Memo->SwapGains.Find(KeyHash, View))
    {
        ++Memo->Hits;
        return *Hit;
    }
    const double Gain = ComputeSwapHostGain(Self, Catalog, Card);
    Memo->SwapGains.Add(KeyHash, View, Gain);
    return Gain;
}

bool HasCraftedDeliveries(const FLDDemoContentSnapshot& Catalog)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    for (uint8 Slot = 0; Slot < 3; ++Slot) { if (LDProgression::DefaultDelivery(Content, Slot).IsNone()) { return false; } }
    return true;
}

// Playtest 0.17.0: the build's stat focus, the stat with strictly the most allocated points, and the delivery it asks for on
// W or E: strength the targeted strike, physique or thick skin the burst round the body, brains the thrown area, agility the
// long projectile. False without a single leading stat.
bool StatFocusMode(const FLDOpponentSelf& Self, const FLDDemoContentDefinitions& Content, ELDDemoTargetMode& OutMode)
{
    const FLDDemoStatDefinition* Lead = nullptr;
    int32 LeadPoints = 0;
    bool bTied = false;
    for (const FLDOpponentStatPoints& Row : Self.StatPoints)
    {
        if (Row.Points <= 0) { continue; }
        const FLDDemoStatDefinition* Stat = Content.Stats.FindByPredicate([&Row](const FLDDemoStatDefinition& Each)
            { return Each.Id.Equals(Row.StatId, ESearchCase::CaseSensitive); });
        if (!Stat) { continue; }
        if (Row.Points == LeadPoints) { bTied = true; }
        else if (Row.Points > LeadPoints)
        {
            Lead = Stat;
            LeadPoints = Row.Points;
            bTied = false;
        }
    }
    if (!Lead || bTied) { return false; }
    switch (Lead->GetNativeId())
    {
    case ELDDemoStatId::StatStrength: OutMode = ELDDemoTargetMode::Unit; return true;
    case ELDDemoStatId::StatPhysique: case ELDDemoStatId::StatThickSkin: OutMode = ELDDemoTargetMode::Self; return true;
    case ELDDemoStatId::StatBrains: OutMode = ELDDemoTargetMode::GroundPoint; return true;
    case ELDDemoStatId::StatAgility: OutMode = ELDDemoTargetMode::DirectionProjectile; return true;
    default: return false;
    }
}

double DeliveryScore(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, uint8 Slot, ELDDemoTargetMode Mode)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDOpponentActive* Held = Self.Actives.FindByPredicate([Slot](const FLDOpponentActive& Active) { return Active.Slot == Slot; });
    // The host terms Slot would provide on Mode: its row and the cards on it that Mode carries (a stored card that needs
    // terms it would not provide stays stuck there too).
    const FName ModeRow = LDProgression::CraftedRow(Content, Slot, Mode);
    const FLDDemoAbilityDefinition* ModeAbility = Content.FindAbility(ModeRow.ToString());
    TArray<const FLDDemoCardDefinition*> Moving;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (!Held || Owned.TargetKind != ELDCardTargetKind::Skill || Owned.TargetActive != Held->DefinitionId) { continue; }
        const FLDDemoCardDefinition* Card = Content.FindCard(Owned.DefinitionId);
        if (Card && Card->Form == ELDCardForm::Build && LDSkillCraft::Fits(Mode, *Card)) { Moving.Add(Card); }
    }
    const uint16 ModeTerms = ModeAbility ? LDSkillCraft::Provided(Mode, ModeAbility->Values, Moving, Held && Held->bNonAttack) : 0;
    double Score = 0;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        const FLDDemoCardDefinition* Card = Content.FindCard(Owned.DefinitionId);
        if (!Card || Card->Form != ELDCardForm::Build) { continue; }
        const bool bFits = LDSkillCraft::Fits(Mode, *Card);
        if (Held && Owned.TargetKind == ELDCardTargetKind::Skill && Owned.TargetActive == Held->DefinitionId)
        {
            // A card on this slot moves with a delivery that carries it and goes back to the library otherwise; one that leans
            // to Mode (CardLean) asks for it, so two of them outweigh the default's tie-break and the swap margin.
            Score += bFits ? 2. : -2.;
            ELDDemoTargetMode Lean = ELDDemoTargetMode::Self;
            if (bFits && LDOpponentPolicy::CardLean(*Card, Lean) && Lean == Mode) { Score += 1.; }
        }
        else if (!Owned.IsInstalled() && bFits && (Card->RequiresMask & ~ModeTerms) == 0)
        {
            // A stored card no learned skill can take now (BuildCardGain finds no host) is stuck: Mode would free it.
            FLDCardTarget Host;
            double Gain = 0;
            Score += BuildCardGain(Self, Catalog, Owned.DefinitionId, Host, Gain) ? 1. : 2.;
        }
    }
    // The slot's default delivery breaks ties; a delivery another slot already holds counts a little less (a varied kit).
    const FName Default = LDProgression::DefaultDelivery(Content, Slot);
    const FLDDemoAbilityDefinition* DefaultRow = Content.FindAbility(Default.ToString());
    if (DefaultRow && DefaultRow->Target.Mode == Mode) { Score += .5; }
    for (const FLDOpponentActive& Other : Self.Actives)
    {
        if (Other.Slot == Slot) { continue; }
        const FLDDemoAbilityDefinition* Row = Content.FindAbility(Other.DefinitionId);
        if (Row && Row->Target.Mode == Mode) { Score -= .25; }
    }
    // The stat focus asks for its delivery on W or E, once in the pair: it weighs like one fitting card on the slot, so a
    // held default gives way to it (past the swap margin) while the cards on a slot still decide.
    ELDDemoTargetMode Focus = ELDDemoTargetMode::Self;
    if ((Slot == 1 || Slot == 2) && StatFocusMode(Self, Content, Focus) && Focus == Mode
        && !Self.Actives.ContainsByPredicate([&Content, Slot, Focus](const FLDOpponentActive& Other)
        {
            if (Other.Slot == Slot || (Other.Slot != 1 && Other.Slot != 2)) { return false; }
            const FLDDemoAbilityDefinition* Row = Content.FindAbility(Other.DefinitionId);
            return Row && Row->Target.Mode == Focus;
        }))
    { Score += 2.; }
    return Score;
}

bool SelectDelivery(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, bool bAllowFill, bool bAllowSwap, uint8& OutSlot,
    FString& OutRow)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_SelectDelivery);
    OutSlot = 0;
    OutRow.Reset();
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    if (!HasCraftedDeliveries(Catalog)) { return false; }
    static const ELDDemoTargetMode Modes[] = {ELDDemoTargetMode::Unit, ELDDemoTargetMode::GroundPoint,
        ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::Self};
    // The best delivery row of Slot by DeliveryScore (Modes order on ties), Except left out.
    const auto Best = [&](uint8 Slot, TOptional<ELDDemoTargetMode> Except, FName& OutBest, double& OutScore)
    {
        bool bFound = false;
        for (const ELDDemoTargetMode Mode : Modes)
        {
            if (Except.IsSet() && Mode == Except.GetValue()) { continue; }
            const FName Row = LDProgression::CraftedRow(Content, Slot, Mode);
            if (Row.IsNone()) { continue; }
            const double Score = DeliveryScore(Self, Catalog, Slot, Mode);
            if (!bFound || Score > OutScore)
            {
                bFound = true;
                OutScore = Score;
                OutBest = Row;
            }
        }
        return bFound;
    };
    const uint8 Unlocked = FMath::Min<uint8>(LDProgression::UnlockedSlots(Content, OpponentBuild(Self, Content)), 3);
    for (uint8 Slot = 0; bAllowFill && Slot < Unlocked; ++Slot)
    {
        if (Self.Actives.ContainsByPredicate([Slot](const FLDOpponentActive& Active) { return Active.Slot == Slot; })) { continue; }
        FName Row;
        double Score = 0;
        if (Best(Slot, TOptional<ELDDemoTargetMode>(), Row, Score))
        {
            OutSlot = Slot;
            OutRow = Row.ToString();
            return true;
        }
    }
    if (!bAllowSwap) { return false; }
    // A change needs a clear gain, so a slot never flips back and forth on a near tie.
    constexpr double SwapMargin = 1.;
    for (const FLDOpponentActive& Active : Self.Actives)
    {
        const FLDDemoAbilityDefinition* Row = Content.FindAbility(Active.DefinitionId);
        if (!Row || Active.Slot > 2) { continue; }
        FName Other;
        double Score = 0;
        if (Best(Active.Slot, TOptional<ELDDemoTargetMode>(Row->Target.Mode), Other, Score)
            && Score >= DeliveryScore(Self, Catalog, Active.Slot, Row->Target.Mode) + SwapMargin)
        {
            OutSlot = Active.Slot;
            OutRow = Other.ToString();
            return true;
        }
    }
    return false;
}

bool CardLean(const FLDDemoCardDefinition& Card, ELDDemoTargetMode& OutMode)
{
    using EOp = ELDDemoEffectOp;
    static const ELDDemoTargetMode Modes[] = {ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::Self, ELDDemoTargetMode::Unit};
    int32 Votes[UE_ARRAY_COUNT(Modes)] = {};
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        switch (Effect.GetOp())
        {
        case EOp::Zone: case EOp::ZoneDamage: case EOp::ZoneSlow: case EOp::ZoneBurn: case EOp::ZoneWet:
        case EOp::Bag: case EOp::ContactTrap: case EOp::GroundMark:
            ++Votes[0]; break;
        case EOp::Flight: case EOp::ProjectilePierce: case EOp::ProjectileReturn: case EOp::WallBounce: case EOp::ProjectileFan:
        case EOp::ProjectileCarry:
            ++Votes[1]; break;
        case EOp::Shield: case EOp::Heal: case EOp::SelfBuff: case EOp::Dash: case EOp::DispelSlow: case EOp::Cleanse:
            ++Votes[2]; break;
        case EOp::Stun: case EOp::Slow: case EOp::Swap: case EOp::ChainBounce: case EOp::Tether:
            ++Votes[3]; break;
        default: break;
        }
    }
    int32 Best = INDEX_NONE;
    bool bTie = false;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Modes); ++Index)
    {
        if (Votes[Index] == 0) { continue; }
        if (Best == INDEX_NONE || Votes[Index] > Votes[Best]) { Best = Index; bTie = false; }
        else if (Votes[Index] == Votes[Best]) { bTie = true; }
    }
    if (Best == INDEX_NONE || bTie) { return false; }
    OutMode = Modes[Best];
    return true;
}

bool IsSupportCard(const FLDDemoCardDefinition& Card)
{
    using EOp = ELDDemoEffectOp;
    if (Card.Form != ELDCardForm::Build) { return false; }
    bool bHelps = false;
    for (const FLDDemoEffectDefinition& Effect : Card.Effects)
    {
        switch (Effect.GetOp())
        {
        case EOp::Damage: case EOp::ZoneDamage: case EOp::HpDamage: case EOp::Bleed: case EOp::Burn: case EOp::ZoneBurn: case EOp::Rot:
            return false;
        case EOp::Shield: case EOp::Heal: case EOp::SelfBuff: case EOp::Dash: case EOp::DashBack: case EOp::DispelSlow:
        case EOp::Cleanse: case EOp::Stun: case EOp::Slow: case EOp::Pull: case EOp::Knockback: case EOp::Swap: case EOp::Tether:
        case EOp::Wet: case EOp::Chill: case EOp::Electrify: case EOp::Zone: case EOp::ZoneSlow: case EOp::ZoneWet:
        case EOp::Bag: case EOp::ContactTrap:
            bHelps = true;
            break;
        default: break;
        }
    }
    return bHelps;
}

bool SelectNonAttack(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const LDProgression::FBuildContext& Context,
    uint8& OutSlot, bool& bOutNonAttack)
{
    OutSlot = 0;
    bOutNonAttack = false;
    if (LDProgression::CommandGate(ELDBuildCommandKind::SetNonAttack, Context) != ELDGrowthReason::None) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const uint16 DamageTerm = uint16(1u << uint8(ELDSkillClause::Damage));
    // Per held slot: its build cards, the support ones among them, and whether one needs the damage term.
    struct FSlotCards { int32 Cards = 0; int32 Support = 0; bool bNeedsDamage = false; };
    TArray<FSlotCards> Held;
    Held.SetNum(Self.Actives.Num());
    for (int32 Index = 0; Index < Self.Actives.Num(); ++Index)
    {
        for (const FLDOpponentCard& Owned : Self.Cards)
        {
            if (Owned.TargetKind != ELDCardTargetKind::Skill || Owned.TargetActive != Self.Actives[Index].DefinitionId) { continue; }
            const FLDDemoCardDefinition* Card = FindCardRow(Content, Owned.DefinitionId);
            if (!Card || Card->Form != ELDCardForm::Build) { continue; }
            ++Held[Index].Cards;
            Held[Index].Support += IsSupportCard(*Card) ? 1 : 0;
            Held[Index].bNeedsDamage |= (Card->RequiresMask & DamageTerm) != 0;
        }
    }
    const auto MainlySupport = [&Held](int32 Index)
    { return Held[Index].Cards > 0 && !Held[Index].bNeedsDamage && Held[Index].Support * 3 >= Held[Index].Cards * 2; };
    // A slot that keeps attacking: attacking now and not about to turn 非攻击.
    const auto Attacks = [&](int32 Index) { return !Self.Actives[Index].bNonAttack && !MainlySupport(Index); };
    TArray<int32> Order;
    for (int32 Index = 0; Index < Self.Actives.Num(); ++Index) { Order.Add(Index); }
    Order.StableSort([&Self](int32 A, int32 B) { return Self.Actives[A].Slot < Self.Actives[B].Slot; });
    const FLDGrowthBuild Build = OpponentBuild(Self, Content);
    for (const int32 Index : Order)
    {
        const FLDOpponentActive& Active = Self.Actives[Index];
        bool bOtherAttacks = false;
        for (int32 Other = 0; Other < Self.Actives.Num(); ++Other) { bOtherAttacks |= Other != Index && Attacks(Other); }
        const bool bChange = Active.bNonAttack
            ? Held[Index].Cards == 0 || Held[Index].Support * 2 < Held[Index].Cards || !bOtherAttacks
            : MainlySupport(Index) && bOtherAttacks;
        if (!bChange) { continue; }
        FLDGrowthBuild After;
        TArray<uint16> Reclaimed;
        if (LDProgression::ApplySetNonAttack(Content, Build, Active.Slot, !Active.bNonAttack, Context, After, Reclaimed)
            != ELDGrowthReason::None)
        { continue; }
        OutSlot = Active.Slot;
        bOutNonAttack = !Active.bNonAttack;
        return true;
    }
    return false;
}

double PassiveGain(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Id, uint16 IgnoreSerial)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDDemoCardDefinition* Card = FindCardRow(Content, Id);
    if (!Card || Card->Form == ELDCardForm::Build) { return -1.; }
    // A card left out is gone from the whole build: its keys on a skill and its terms too, so a swap weighs the stored card
    // against exactly the workshop the install step will then see (otherwise the swapped-off card wins its place back).
    if (IgnoreSerial != 0)
    {
        FLDOpponentSelf Without = Self;
        Without.Cards.RemoveAll([IgnoreSerial](const FLDOpponentCard& Owned) { return Owned.Serial == IgnoreSerial; });
        return PassiveGain(Without, Catalog, Id, 0);
    }
    FLDCardTarget Place;
    if (!LDProgression::DefaultCardTarget(Content, OpponentBuild(Self, Content), FName(*Id), Place)) { return -1.; }
    const auto Bit = [](ELDCardVocab Key) { return 1u << uint32(Key); };
    // Every build has the basic attack, the dash and the body, whatever its skills.
    const uint32 Body = Bit(ELDCardVocab::BasicHit) | Bit(ELDCardVocab::Combo3) | Bit(ELDCardVocab::AttackSpeed) | Bit(ELDCardVocab::Crit)
        | Bit(ELDCardVocab::Dash) | Bit(ELDCardVocab::DashContact) | Bit(ELDCardVocab::MoveSpeed) | Bit(ELDCardVocab::MaxHP)
        | Bit(ELDCardVocab::Armor) | Bit(ELDCardVocab::Damaged) | Bit(ELDCardVocab::LowHP) | Bit(ELDCardVocab::Kill);
    // A Q/W/E skill's keys: its row's, every skill's own hit and cast, and those of the build cards composed into it.
    int32 Touched = 0;
    bool bAP = false;
    bool bCost = false;
    FString Error;
    for (const FLDOpponentActive& Active : Self.Actives)
    {
        const FLDDemoAbilityDefinition* Row = nullptr;
        if (!Catalog.FindAbility(Active.DefinitionId, Row, Error) || !Row) { continue; }
        uint32 Keys = Row->VocabMask | Bit(ELDCardVocab::SkillHit) | Bit(ELDCardVocab::SkillCast);
        for (const FLDOpponentCard& Owned : Self.Cards)
        {
            if (Owned.TargetKind != ELDCardTargetKind::Skill || Owned.TargetActive != Active.DefinitionId) { continue; }
            if (const FLDDemoCardDefinition* Installed = FindCardRow(Content, Owned.DefinitionId)) { Keys |= Installed->VocabMask; }
        }
        Touched += (Keys & Card->VocabMask) != 0 ? 1 : 0;
        FLDOpponentActiveTerms Terms;
        if (!EffectiveActive(Self, Active, Catalog, Terms, Error)) { continue; }
        bCost |= Terms.Values.MomentumCostP2 > 0;
        for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects) { bAP |= Effect.APRatioBp > 0; }
    }
    // Each stat it raises once: ability power only for a build that scales with it, cooldown haste for one with a skill,
    // momentum regeneration for one whose skills cost momentum; every other stat serves the basic attack or the body.
    TArray<ELDDemoBonusStat, TInlineAllocator<8>> Raised;
    for (const FLDDemoEffectDefinition& Effect : Card->Effects)
    {
        for (const FLDDemoStatBonus& Bonus : Effect.Stats) { Raised.AddUnique(Bonus.Stat); }
    }
    int32 Stats = 0;
    for (const ELDDemoBonusStat Stat : Raised)
    {
        const bool bUsed = Stat == ELDDemoBonusStat::APFlat || Stat == ELDDemoBonusStat::APBonusRatio ? bAP
            : Stat == ELDDemoBonusStat::CooldownHasteFlat ? !Self.Actives.IsEmpty()
            : Stat == ELDDemoBonusStat::MomentumRegenFlat ? bCost : true;
        Stats += bUsed ? 1 : 0;
    }
    int32 Passives = 0;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (!Owned.IsInstalled() || Owned.Serial == IgnoreSerial) { continue; }
        const FLDDemoCardDefinition* Installed = FindCardRow(Content, Owned.DefinitionId);
        Passives += Installed && Installed->Form != ELDCardForm::Build ? 1 : 0;
    }
    const double Capacity = double(FMath::Max(Self.CardCapacity, 1));
    const double Touches = double(Touched + ((Card->VocabMask & Body) != 0 ? 1 : 0) + Stats);
    return double(Content.Parameters.AI.CardVocabScore) * Touches * Capacity / (Capacity + double(Passives));
}

double HotspotCardBonus(const FLDDemoContentDefinitions& Content, ELDDailyModifier Hotspot, const FLDDemoCardDefinition& Card)
{
    if (Hotspot == ELDDailyModifier::None) { return 0.; }
    const FLDDemoHotspotCards* Row = Content.Parameters.AI.HotspotCards.FindByPredicate([Hotspot](const FLDDemoHotspotCards& Each)
        { return Each.Hotspot == uint8(Hotspot); });
    return Row && ((Row->VocabMask & Card.VocabMask) != 0 || Row->Cards.Contains(Card.Id)) ? double(Row->Score) : 0.;
}

bool SelectCard(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, FString& OutCard, FString& Error,
    ELDDailyModifier Hotspot)
{
    OutCard.Reset();
    if (!Self.CardOffer.IsSet() || Self.CardOffer->Options.IsEmpty()) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDDemoAIParameters& AI = Content.Parameters.AI;
    const FLDBreakoutPreset* Preset = Goal.IsNone() ? nullptr : LDBreakoutPresets::Find(Goal);
    double Best = -1.;
    for (const FString& Option : Self.CardOffer->Options)
    {
        const FLDDemoCardDefinition* Card = FindCardRow(Content, Option);
        if (!Card)
        {
            Error = FString::Printf(TEXT("Card option %s is not a catalog card."), *Option);
            return false;
        }
        // The jitter in [0, 1): a deterministic draw of this offer and card, so a retry picks the same card.
        const uint32 Hash = HashCombine(GetTypeHash(Self.CardOffer->OfferId), GetTypeHash(Option));
        const double Jitter = double(Hash % 10000) / 10000.;
        double Score = 0;
        if (Card->Form == ELDCardForm::Build)
        {
            // A build card scores what it adds to its best crafted host. Without a host now, a card a delivery change would
            // host (SwapHostGain) is worth half of what it adds there: stored, it makes the next change window move that slot
            // (SelectDelivery). One neither hosts only beats nothing.
            const TOptional<TPair<FLDCardTarget, double>> Place = BuildCardPlace(Self, Catalog, Option);
            const double Swap = Place.IsSet() ? -1. : LDOpponentPolicy::SwapHostGain(Self, Catalog, Option);
            Score = Place.IsSet() ? FMath::Max(0., Place->Value) + Jitter : Swap >= 0. ? .5 * Swap + Jitter : -.5 + Jitter / 10.;
        }
        else
        {
            const double Gain = PassiveGain(Self, Catalog, Option);
            Score = Gain >= 0. ? Gain + Jitter : -.5 + Jitter / 10.;
        }
        if (Preset && LDBreakoutPresets::HasCard(*Preset, FName(*Option))) { Score += double(AI.BreakoutCardScore); }
        Score += HotspotCardBonus(Content, Hotspot, *Card);
        if (Score > Best)
        {
            Best = Score;
            OutCard = Option;
        }
    }
    return !OutCard.IsEmpty();
}

bool WantsCardSkip(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog)
{
    if (!Self.CardOffer.IsSet() || Self.CardOffer->Options.IsEmpty()) { return false; }
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    for (const FString& Option : Self.CardOffer->Options)
    {
        const FLDDemoCardDefinition* Card = FindCardRow(Content, Option);
        if (!Card) { return false; }
        // A card that adds anything is worth taking.
        const bool bAdds = Card->Form == ELDCardForm::Build
            ? BuildCardPlace(Self, Catalog, Option).IsSet() || LDOpponentPolicy::SwapHostGain(Self, Catalog, Option) >= 0.
            : PassiveGain(Self, Catalog, Option) > 0.;
        if (bAdds) { return false; }
    }
    // A deterministic draw of the offer, so a retry decides the same.
    const uint32 Hash = HashCombine(GetTypeHash(Self.CardOffer->OfferId), 0x534b4950u);
    return int64(Hash % 10000) < Content.Parameters.AI.CardSkipChanceBp;
}

bool SelectShopBuy(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, uint8& OutSlot)
{
    OutSlot = 0;
    const FLDShopView& Shop = Self.Shop;
    if (!Shop.bStocked) { return false; }
    // Spec §13: the build-card offer (ShopSkillPointSlot) when the unspent stat points pay it and it is not bought out,
    // otherwise the best affordable card.
    if (Shop.SkillPointsBought < Shop.SkillPointsMax && Shop.SkillPointPrice > 0 && Self.UnspentPoints >= Shop.SkillPointPrice)
    {
        OutSlot = FLDBuildCommand::ShopSkillPointSlot;
        return true;
    }
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    double Best = -1.;
    for (int32 Index = 0; Index < Shop.Slots.Num(); ++Index)
    {
        const FLDShopSlotView& Slot = Shop.Slots[Index];
        if (Slot.Kind != ELDShopItemKind::Card || Slot.bSold || Slot.Price <= 0 || Self.UnspentPoints < Slot.Price) { continue; }
        // A card is worth what it adds; one without a place, or a passive that adds nothing, is not bought.
        const double Fit = OpponentCardFit(Self, Catalog, Goal, Slot.DefinitionId.ToString());
        const FLDDemoCardDefinition* Card = FindCardRow(Content, Slot.DefinitionId.ToString());
        if (!Card || Fit < 0. || (Card->Form != ELDCardForm::Build && Fit <= 0.)) { continue; }
        const uint32 Hash = HashCombine(GetTypeHash(Shop.Revision), GetTypeHash(Slot.DefinitionId));
        const double Score = Fit + double(Hash % 10000) / 10000.;
        if (Score > Best)
        {
            Best = Score;
            OutSlot = uint8(Index);
        }
    }
    return Best >= 0.;
}

bool ShopRespecPoints(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, TArray<uint8>& Out,
    FString& Error)
{
    using namespace Detail;
    Out.Reset();
    const FLDShopView& Shop = Self.Shop;
    uint8 Affordable = 0;
    if (!Shop.bStocked || SelectShopBuy(Self, Catalog, Goal, Affordable)) { return false; }
    // The wanted items' prices in SelectShopBuy's order; a card only when SelectShopBuy would buy it (it adds to the build).
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const int64 Unspent = FMath::Max<int64>(Self.UnspentPoints, 0);
    TArray<int64, TInlineAllocator<3>> Prices;
    if (Shop.SkillPointsBought < Shop.SkillPointsMax && Shop.SkillPointPrice > Unspent) { Prices.Add(Shop.SkillPointPrice); }
    int64 CardPrice = 0;
    for (const FLDShopSlotView& Slot : Shop.Slots)
    {
        if (Slot.Kind != ELDShopItemKind::Card || Slot.bSold || Slot.Price <= Unspent) { continue; }
        const FLDDemoCardDefinition* Card = FindCardRow(Content, Slot.DefinitionId.ToString());
        const double Fit = OpponentCardFit(Self, Catalog, Goal, Slot.DefinitionId.ToString());
        const bool bWanted = Card && Fit >= 0. && (Card->Form == ELDCardForm::Build || Fit > 0.);
        if (bWanted && (CardPrice == 0 || Slot.Price < CardPrice)) { CardPrice = Slot.Price; }
    }
    if (CardPrice > 0) { Prices.Add(CardPrice); }
    if (Prices.IsEmpty())
    {
        Error = TEXT("Nothing in the shop is worth a respec.");
        return false;
    }
    TArray<int64> Points;
    TArray<bool> Relevant;
    int32 PrimaryStat = INDEX_NONE;
    int32 SecondaryStat = INDEX_NONE;
    int32 OutputStat = INDEX_NONE;
    if (!RelevantStats(Self, Catalog, Points, Relevant, PrimaryStat, SecondaryStat, Error, &OutputStat)) { return false; }
    ApplyGoalStat(GoalPreset(Goal), Catalog, Relevant, PrimaryStat, SecondaryStat);
    const FLDDemoMilestoneParameters& Milestone = Content.Parameters.Milestone;
    if (LDMilestones::Threshold(Milestone, 1) <= 0)
    {
        Error = TEXT("The catalog has no valid milestone thresholds.");
        return false;
    }
    // Spare points per stat never cost a reached milestone tier (points with cards count): a primary or secondary stat keeps
    // every point below its top tier, the damage stat keeps every point below its first tier (AllocatePoints funds it next),
    // any other stat keeps its reached tier and gives the rest.
    const TArray<int64> Progress = MilestonePoints(Self, Catalog, Points);
    TArray<int32> Tiers;
    TArray<int64> Spare;
    Spare.SetNumZeroed(Points.Num());
    int64 SpareTotal = 0;
    for (int32 Index = 0; Index < Points.Num(); ++Index)
    {
        const bool bTarget = Index == PrimaryStat || Index == SecondaryStat;
        const int32 Tier = LDMilestones::TierFor(Milestone, Progress[Index]);
        Tiers.Add(Tier);
        const int64 Above = Progress[Index] - LDMilestones::Threshold(Milestone, Tier);
        const int64 Give = (bTarget && Tier < LDMilestones::TopTier) || (Index == OutputStat && Tier == 0) ? 0
            : Tier > 0 ? Above : Points[Index];
        Spare[Index] = FMath::Clamp<int64>(FMath::Min(Give, Points[Index]), 0, MAX_uint8);
        SpareTotal += Spare[Index];
    }
    // The first purchase in shop order that the spare points can fund; an unaffordable build-card offer falls through.
    const int64* Funded = Prices.FindByPredicate([SpareTotal, Unspent](int64 Price) { return Price - Unspent <= SpareTotal; });
    if (!Funded)
    {
        Error = TEXT("The spare points do not cover the purchase.");
        return false;
    }
    const int64 Gap = *Funded - Unspent;
    // Stats without a tier give first, then the points past a reached tier; the largest spare first in each group.
    Out.SetNumZeroed(Points.Num());
    int64 Left = Gap;
    for (const bool bPastTier : {false, true})
    {
        while (Left > 0)
        {
            int32 Best = INDEX_NONE;
            for (int32 Index = 0; Index < Points.Num(); ++Index)
            {
                if ((Tiers[Index] > 0) != bPastTier || Spare[Index] - Out[Index] <= 0) { continue; }
                if (Best == INDEX_NONE || Spare[Index] - Out[Index] > Spare[Best] - Out[Best]) { Best = Index; }
            }
            if (Best == INDEX_NONE) { break; }
            ++Out[Best];
            --Left;
        }
    }
    return true;
}

bool CardTarget(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, const FString& Card, FLDCardTarget& Out)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    // A build card goes on the crafted skill it adds most to (BuildCardGain, which also keeps that skill castable).
    if (IsBuildCard(Content, Card))
    {
        const TOptional<TPair<FLDCardTarget, double>> Place = BuildCardPlace(Self, Catalog, Card);
        Out = Place.IsSet() ? Place->Key : FLDCardTarget();
        return Place.IsSet();
    }
    const FLDGrowthBuild Build = OpponentBuild(Self, Content);
    if (!LDProgression::DefaultCardTarget(Content, Build, FName(*Card), Out)) { return false; }
    // A body at its own limit takes no further card.
    return !Content.Build.HasInstallLimits() || LDProgression::CheckInstall(Content, Build, FName(*Card), Out).Fit != LDProgression::EInstallFit::SlotFull;
}

// 淫人王's slot caps: a place can be full while the workshop has room, so the card to take off is the one whose place a stored
// card uses best, not the least fitting of the whole build. A stored card that has a place now needs no swap.
static bool SelectLimitedSwap(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, bool bFull, uint16& OutSerial)
{
    TArray<const FLDOpponentCard*> Waiting;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        FLDCardTarget Target;
        if (!Owned.IsInstalled() && (bFull || !CardTarget(Self, Catalog, Owned.DefinitionId, Target))) { Waiting.Add(&Owned); }
    }
    double Best = 0.;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (!Owned.IsInstalled() || Waiting.IsEmpty()) { continue; }
        const double Fit = OpponentCardFit(Self, Catalog, Goal, Owned.DefinitionId, Owned.Serial);
        FLDOpponentSelf Without = Self;
        Without.Cards.RemoveAll([&Owned](const FLDOpponentCard& Each) { return Each.Serial == Owned.Serial; });
        for (const FLDOpponentCard* Stored : Waiting)
        {
            FLDCardTarget Target;
            const double Gain = OpponentCardFit(Self, Catalog, Goal, Stored->DefinitionId, Owned.Serial);
            if (Gain < 0. || Gain - Fit <= Best || !CardTarget(Without, Catalog, Stored->DefinitionId, Target)) { continue; }
            Best = Gain - Fit;
            OutSerial = Owned.Serial;
        }
    }
    return Best > 0.;
}

int32 InstalledCards(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog)
{
    return Self.Cards.FilterByPredicate([](const FLDOpponentCard& Owned) { return Owned.IsInstalled(); }).Num();
}

bool SelectCardInstall(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, uint16& OutSerial, FLDCardTarget& OutTarget,
    FName Goal)
{
    if (InstalledCards(Self, Catalog) >= Self.CardCapacity) { return false; }
    double Best = -1.;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (Owned.IsInstalled()) { continue; }
        FLDCardTarget Target;
        if (!CardTarget(Self, Catalog, Owned.DefinitionId, Target)) { continue; }
        // B01 T04-04: the most fitting stored card takes a free slot, so a swap never puts the card it took off back.
        const double Score = OpponentCardFit(Self, Catalog, Goal, Owned.DefinitionId);
        if (Score > Best)
        {
            Best = Score;
            OutSerial = Owned.Serial;
            OutTarget = Target;
        }
    }
    return Best >= 0.;
}

bool SelectCardSwap(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal, uint16& OutSerial)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_SelectCardSwap);
    if (Self.CardCapacity <= 0) { return false; }
    const bool bFull = InstalledCards(Self, Catalog) >= Self.CardCapacity;
    if (Catalog.Get().Build.HasInstallLimits()) { return SelectLimitedSwap(Self, Catalog, Goal, bFull, OutSerial); }
    if (!bFull) { return false; }
    double Lowest = TNumericLimits<double>::Max();
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (!Owned.IsInstalled()) { continue; }
        // An installed card fits by what it adds with itself taken off.
        const double Fit = OpponentCardFit(Self, Catalog, Goal, Owned.DefinitionId, Owned.Serial);
        if (Fit < Lowest)
        {
            Lowest = Fit;
            OutSerial = Owned.Serial;
        }
    }
    // A stored card is weighed with that card taken off too, so both sides see the same workshop.
    double BestStored = -1.;
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        FLDCardTarget Target;
        if (Owned.IsInstalled() || !CardTarget(Self, Catalog, Owned.DefinitionId, Target)) { continue; }
        BestStored = FMath::Max(BestStored, OpponentCardFit(Self, Catalog, Goal, Owned.DefinitionId, OutSerial));
    }
    return BestStored >= 0. && BestStored > Lowest;
}

TArray<uint16> IdleCards(const FLDOpponentSelf& Self, const FLDDemoContentSnapshot& Catalog, FName Goal)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_IdleCards);
    TArray<uint16> Out;
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    for (const FLDOpponentCard& Owned : Self.Cards)
    {
        if (Owned.IsInstalled() || OpponentCardFit(Self, Catalog, Goal, Owned.DefinitionId) >= 0.) { continue; }
        if (IsBuildCard(Content, Owned.DefinitionId) && SwapHostGain(Self, Catalog, Owned.DefinitionId) >= 0.) { continue; }
        Out.Add(Owned.Serial);
    }
    Out.Sort();
    return Out;
}

bool IsCaptureDefenseUrgent(const FLDCaptureUrgencyInput& Input)
{
    using namespace Detail;
    if (Input.DueAtMs <= Input.NowMs) { return true; }
    const int64 Remaining = Input.DueAtMs - Input.NowMs;
    int64 Needed = FMath::Max<int64>(0, Input.ReactionBudgetMs);
    Needed = SaturatingAdd(Needed, FMath::Max<int64>(0, Input.MoveBlockedUntilMs - Input.NowMs));
    if (!Input.bInside)
    {
        const double Speed = ToDouble(Input.MoveSpeedCmPerSec);
        if (!Input.PathCm.IsSet() || !FMath::IsFinite(Input.PathCm.GetValue()) || Input.PathCm.GetValue() < 0
            || !FMath::IsFinite(Speed) || !(Speed > 0))
        {
            return true;
        }
        const double Travel = FMath::CeilToDouble(Input.PathCm.GetValue() * 1000. / Speed);
        if (!(Travel < double(Remaining))) { return true; }
        Needed = SaturatingAdd(Needed, int64(Travel));
    }
    return Needed >= Remaining;
}

uint64 Fingerprint(ELDOpponentFailure Category, const FLDOpponentSelf& Self)
{
    switch (Category)
    {
    case ELDOpponentFailure::Engagement: return Self.BuildRevision;
    // A build step is retried afresh once the build or the offer changed.
    case ELDOpponentFailure::Build: return Self.BuildRevision * 1000003ull;
    case ELDOpponentFailure::Walk:
    {
        // The standing point to the centimetre, in this life: any move or a respawn gives the body's walking a fresh budget.
        const FIntVector Spot(FMath::RoundToInt(Self.FootCm.X), FMath::RoundToInt(Self.FootCm.Y), FMath::RoundToInt(Self.FootCm.Z));
        return (uint64(Self.Life) << 32) | uint64(GetTypeHash(Spot));
    }
    default: return Self.Life;
    }
}

namespace Detail
{
// 顺手输出 (OPPONENT_AI.md): a body that is only walking or keeping a walk on a final or field errand (the turf, a carrier
// chase, an ambush, an airdrop, an objective, a roam) spends a ready Q/W/E on the nearest visible rival contender it
// reaches, as a player throws a skill on the way instead of carrying it ready (AI samples near a rival in the final had a
// skill ready at 75% of the decisions and cast at 7%). The dash is never spent here; a carrier only answers a rival in
// basic reach; nothing replaces a live action (a spray, a read).
void PokeBody(const FContext& C, ELDOpponentMode Mode, ELDOpponentReason Reason, FLDOpponentBodyIntent& Body)
{
    if (!Smart(C, LDOpponentTactic::Poke) || C.Self.Phase != ELDLifePhase::Alive || C.Self.bChanneling) { return; }
    if (C.Frame.Order.IsLive() && C.Frame.Order.Kind == ELDOpponentOrderKind::Action) { return; }
    if (Mode != ELDOpponentMode::Contest && Mode != ELDOpponentMode::Explore && Mode != ELDOpponentMode::Airdrop
        && Mode != ELDOpponentMode::Objective) { return; }
    if (Body.Kind != EBody::Keep && Body.Kind != EBody::MoveGround && Body.Kind != EBody::None && Body.Kind != EBody::Stop) { return; }
    const bool bCarrier = Reason == ELDOpponentReason::CarryEmblem
        || C.Frame.Public.Emblems.ContainsByPredicate([&C](const FLDEmblemView& Row) { return Row.Carrier == C.Self.ContenderId; });
    const FLDOpponentUnit* Target = nullptr;
    for (const FLDOpponentUnit* Enemy : C.Enemies)
    {
        if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || (bCarrier && C.Distance(Enemy->FootCm) > C.AttackRangeCm)) { continue; }
        if (!Target || C.Distance(Enemy->FootCm) < C.Distance(Target->FootCm)) { Target = Enemy; }
    }
    if (!Target) { return; }
    FActivationNeed Need;
    Need.bProtect = C.NeedProtection();
    Need.bAllowDamage = true;
    Need.bInterrupt = IsSprayer(C, *Target);
    Need.bChannel = IsHighValueChannel(C, *Target, &Need.ChannelCentreCm, &Need.ChannelRadiusCm);
    Need.Target = Target;
    if (const TOptional<FLDOpponentBodyIntent> Cast = PickActivation(C, Need);
        Cast.IsSet() && Cast->Source != ELDOpponentSourceSlot::Dash)
    {
        Body = Cast.GetValue();
    }
}

// ---- 淫人王 step 2: the duel brain (docs/systems/BRAWL_MODE.md「第 2 步」) ----
// A brawl roster opponent fights the one rival in its ring: it sees each visible attack on its body (FLDOpponentDuelThreat),
// answers it once its drawn reaction time has passed (walk out, else parry or dash), keeps its dash for those answers, holds
// its E for an opening, fights at its family's distance, stays off the edge, and plays its roster flaw.

using FDuelSeen = FLDOpponentDuelMemory::FSeen;

// The rival in the own ring: the duel rival the public board names (State.DuelRival), else the nearest visible enemy
// contender inside the ring.
const FLDOpponentUnit* DuelFoe(const FContext& C)
{
    const FLDOpponentDuel& D = C.Self.Duel;
    const FLDOpponentUnit* Foe = nullptr;
    for (const FLDOpponentUnit* Enemy : C.Enemies)
    {
        if (Enemy->bProtected || (C.State.DuelRival.IsValid() && Enemy->ContenderId != C.State.DuelRival)) { continue; }
        if (D.RingRadiusCm > 0 && FVector::Dist2D(Enemy->FootCm, D.RingCentreCm) > D.RingRadiusCm + LDOpponentPolicy::DuelEdgeBandCm) { continue; }
        if (!Foe || C.Distance(Enemy->FootCm) < C.Distance(Foe->FootCm)) { Foe = Enemy; }
    }
    return Foe;
}

// How far Point stands inside the ring's live boundary (huge outside a ring).
double DuelEdgeRoom(const FLDOpponentDuel& D, const FVector& Point)
{
    return D.RingRadiusCm > 0 ? D.RingRadiusCm - FVector::Dist2D(Point, D.RingCentreCm) : 1.e9;
}

// The ground a body keeps to the edge: DuelEdgeKeepCm, less in a ring too small for it.
double DuelKeepCm(const FLDOpponentDuel& D)
{
    return D.RingRadiusCm > 0 ? FMath::Min(LDOpponentPolicy::DuelEdgeKeepCm, .5 * D.RingRadiusCm) : LDOpponentPolicy::DuelEdgeKeepCm;
}

// Point pulled in to at least MarginCm inside the ring.
FVector DuelInside(const FLDOpponentDuel& D, const FVector& Point, double MarginCm)
{
    if (!(D.RingRadiusCm > 0)) { return Point; }
    FVector Offset = Point - D.RingCentreCm;
    Offset.Z = 0;
    const double Max = FMath::Max(D.RingRadiusCm - MarginCm, 0.);
    if (Offset.Size2D() <= Max) { return Point; }
    const FVector Way = Offset.GetSafeNormal2D();
    return FVector(D.RingCentreCm.X + Way.X * Max, D.RingCentreCm.Y + Way.Y * Max, Point.Z);
}

// The rival's dash (a speed no walk reaches), his parry windows, and the own spot (stays_home) this life.
void DuelObserve(const FContext& C, const FLDOpponentUnit* Foe)
{
    FLDOpponentDuelMemory& M = C.State.Duel;
    M.Seen.RemoveAll([&C](const FDuelSeen& Row) { return C.Now - Row.LastSeenMs > 2000; });
    if (!M.bHome)
    {
        M.HomeCm = C.Self.FootCm;
        M.bHome = true;
    }
    if (!Foe) { return; }
    if (M.FightSinceMs < 0) { M.FightSinceMs = C.Now; }
    if (M.Foe != Foe->Handle)
    {
        M.Foe = Foe->Handle;
        M.FoeLastAtMs = M.FoeDashAtMs = M.FoeStanceAtMs = -1;
        M.bApproachDashed = false;
        M.FoeOpenSinceMs = M.PunishAtMs = M.FoeShovedAtMs = M.FoeCastEndsAtMs = -1;
        M.bPunish = false;
        M.FoeCast = 0;
    }
    if (C.State.DuelFeintsOf != Foe->ContenderId)
    {
        C.State.DuelFeintsOf = Foe->ContenderId;
        C.State.DuelFeints.Reset();
        C.State.DuelParriesFirst = 0;
    }
    // A pushed or pulled body moves as fast as a dash, and has spent none.
    if (Foe->bShoved) { M.FoeShovedAtMs = C.Now; }
    const bool bCarried = M.FoeShovedAtMs >= 0 && C.Now - M.FoeShovedAtMs <= 250;
    // A windup gone well before its release, with nothing done to him, was cut short by the rival himself: a feint.
    if (M.FoeCast != 0 && Foe->DuelCast != M.FoeCast)
    {
        if (C.Now < M.FoeCastEndsAtMs - 60 && !Foe->bDuelControlled && !bCarried) { ++C.State.DuelFeints.FindOrAdd(M.FoeCast); }
        M.FoeCast = 0;
    }
    if (Foe->DuelCast != 0)
    {
        M.FoeCast = Foe->DuelCast;
        M.FoeCastEndsAtMs = C.Now + Foe->DuelCastLeftMs;
    }
    // He stands open: one draw decides whether this body goes in, a moment after it sees it.
    if (!Foe->bDuelOpen) { M.FoeOpenSinceMs = -1; M.bPunish = false; }
    else if (M.FoeOpenSinceMs < 0)
    {
        M.FoeOpenSinceMs = C.Now;
        M.PunishAtMs = C.Now + LDOpponentPolicy::DuelPunishDelayMs(C.Self.Duel);
        const uint32 Roll = HashCombine(GetTypeHash(C.Now), GetTypeHash(C.Self.ContenderId) ^ 0x7a3u) % 10000;
        M.bPunish = int64(Roll) < int64(C.Self.Duel.PunishBp);
    }
    if (M.FoeLastAtMs >= 0 && C.Now > M.FoeLastAtMs && !bCarried)
    {
        const double Speed = FVector::Dist2D(Foe->FootCm, M.FoeLastCm) * 1000. / double(C.Now - M.FoeLastAtMs);
        const double Walk = ToDouble(C.Catalog.Get().Parameters.MoveSpeedCmPerSec.Max);
        if (Speed > FMath::Max(2.5 * Walk, 900.)) { M.FoeDashAtMs = C.Now; }
    }
    M.FoeLastCm = Foe->FootCm;
    M.FoeLastAtMs = C.Now;
    if (Foe->bDuelStance)
    {
        const bool bRaised = M.FoeStanceAtMs < 0 || C.Now - M.FoeStanceAtMs > LDOpponentPolicy::DuelDashOpenMs;
        if (bRaised && (M.FoeDashAtMs < 0 || C.Now - M.FoeDashAtMs >= LDOpponentPolicy::DuelDashBackMs)) { ++C.State.DuelParriesFirst; }
        M.FoeStanceAtMs = C.Now;
    }
    if (C.Distance(Foe->FootCm) > 1.5 * LDOpponentPolicy::DuelCloseInCm) { M.bApproachDashed = false; }
}

// A walk to Point inside the ring; a live walk to about the same point is kept rather than sent again.
TOptional<FLDOpponentBodyIntent> DuelWalk(const FContext& C, FVector Point, const TCHAR* Why)
{
    if (C.Rooted() || !C.Capture || !C.CanWalk()) { return {}; }
    const FLDOpponentDuel& Ring = C.Self.Duel;
    Point = DuelInside(Ring, Point, DuelKeepCm(Ring));
    if (Ring.RingRadiusCm > 0)
    {
        // A spot inside a pillar would be walked to as the near face of whatever stands in the way: it stopped there. The
        // navigation keeps its 40 cm agent off the pillar; 10 more keep the spot off that border.
        const FVector2D Clear = LDBrawlArena::ClearOfPillars(FVector2D(Point - Ring.RingCentreCm), LDBrawlArena::PillarRadiusCm + 50.,
            FMath::Max(Ring.RingRadiusCm - DuelKeepCm(Ring), 0.));
        Point = FVector(Ring.RingCentreCm.X + Clear.X, Ring.RingCentreCm.Y + Clear.Y, Point.Z);
    }
    Point.Z = C.Self.FootCm.Z;
    const auto& Order = C.Frame.Order;
    const FLDOpponentRetryKey Key = FContext::PathKey(FName(Why));
    if (Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI.IsNone()
        && FVector::Dist2D(Point, C.State.Duel.WalkCm) < 80.) { return Hold(C); }
    if (!C.CanAttempt(Key)) { return {}; }
    FLDOpponentBodyIntent Step;
    Step.Kind = EBody::MoveGround;
    Step.Point = Point;
    Step.Surface = C.Capture->SurfaceId;
    Step.Key = Key;
    C.State.Duel.WalkCm = Point;
    return Step;
}

// The innate dash along Way, turned at most 90° either side to land inside the ring.
TOptional<FLDOpponentBodyIntent> DuelDash(const FContext& C, const FVector& Way, const FLDOpponentDuelThreat* Clear = nullptr)
{
    const FLDOpponentSource* Dash = C.Self.Sources.FindByPredicate([](const FLDOpponentSource& S) { return S.Slot == ELDOpponentSourceSlot::Dash; });
    if (!Dash || !Dash->bReady || C.Rooted() || Way.IsNearlyZero() || C.Now < C.Self.Duel.ActLockUntilMs) { return {}; }
    const double BodyCm = ToDouble(C.Catalog.Get().Parameters.CollisionRadiusCm);
    static constexpr double Turns[] = {0., 30., -30., 60., -60., 90., -90.};
    for (const double Turn : Turns)
    {
        const FVector Try = Way.RotateAngleAxis(Turn, FVector::UpVector).GetSafeNormal2D();
        const FVector End = C.Self.FootCm + Try * double(Dash->RangeCm);
        if (DuelEdgeRoom(C.Self.Duel, End) < BodyCm + 20.) { continue; }
        if (Clear && LDOpponentPolicy::DuelThreatCovers(*Clear, End)) { continue; }
        FLDOpponentBodyIntent Body;
        Body.Kind = EBody::Activate;
        Body.Source = ELDOpponentSourceSlot::Dash;
        Body.TargetMode = ELDDemoTargetMode::DirectionDash;
        Body.Direction = Try;
        Body.Key.Category = ELDOpponentFailure::Activation;
        Body.Key.Slot = uint8(ELDOpponentSourceSlot::Dash);
        if (C.CanAttempt(Body.Key)) { return Body; }
        return {};
    }
    return {};
}

struct FDuelAnswer
{
    TOptional<FLDOpponentBodyIntent> Body;
    bool bParry = false;
    uint8 Answer = 0;
    uint8 Threat = 0;
};

// The answer to the visible attack due first whose reaction time has passed: out of its reach or line on foot when the walk
// beats it, else the parry when the blow lands inside the window (a counter body tries that before its dash), else the dash
// (never on a light basic swing). fixed_parry parries every attack at its fixed reaction, in the window or not. A body busy
// in its own action only parries. An attack it cannot answer is noted once (too late).
FDuelAnswer DuelDefend(const FContext& C, bool bActionLive)
{
    FDuelAnswer Out;
    const FLDOpponentDuel& D = C.Self.Duel;
    FLDOpponentDuelMemory& M = C.State.Duel;
    M.WakeAtMs = -1;
    const FLDOpponentDuelThreat* Due = nullptr;
    FDuelSeen* DueRow = nullptr;
    for (const FLDOpponentDuelThreat& Threat : C.Frame.DuelThreats)
    {
        FDuelSeen* Row = M.Seen.FindByPredicate([&Threat](const FDuelSeen& Seen) { return Seen.Handle == Threat.Handle; });
        if (!Row)
        {
            if (M.Seen.Num() >= FLDOpponentDuelMemory::MaxSeen) { M.Seen.RemoveAt(0); }
            Row = &M.Seen.AddDefaulted_GetRef();
            Row->Handle = Threat.Handle;
            const int64 From = Threat.StartAtMs >= 0 ? FMath::Min(Threat.StartAtMs, C.Now) : C.Now;
            Row->ReactAtMs = From + LDOpponentPolicy::DuelReactionMs(D, Threat.Handle, C.Self.ContenderId);
            const uint32 Roll = HashCombine(GetTypeHash(Threat.Handle), GetTypeHash(C.Self.ContenderId) ^ 0x6d1u) % 10000;
            Row->bIgnored = int64(Roll) < int64(D.MissBp);
            // A skill it has seen cut short before gets less of a start out of it (its flight, once loose, is a new attack).
            if (const int32* Feints = Threat.Ability != 0 ? C.State.DuelFeints.Find(Threat.Ability) : nullptr)
            {
                const uint32 Trust = HashCombine(GetTypeHash(Threat.Handle), GetTypeHash(C.Self.ContenderId) ^ 0x51bu) % 10000;
                Row->bIgnored |= int64(Trust) >= int64(LDOpponentPolicy::DuelAnswerBp(*Feints));
            }
        }
        Row->LastSeenMs = C.Now;
        if (Row->bIgnored || Row->bAnswered) { continue; }
        if (C.Now < Row->ReactAtMs)
        {
            M.WakeAtMs = M.WakeAtMs < 0 ? Row->ReactAtMs : FMath::Min(M.WakeAtMs, Row->ReactAtMs);
            continue;
        }
        if (!Due || Threat.ImpactInMs < Due->ImpactInMs) { Due = &Threat; DueRow = Row; }
    }
    if (!Due) { return Out; }
    Out.Threat = 1 + uint8(Due->Kind);
    FVector Away = FVector::ZeroVector;
    double ExitCm = 0;
    LDOpponentPolicy::DuelThreatCovers(*Due, C.Self.FootCm, &Away, &ExitCm);
    const bool bParryReady = D.bParry && C.Now >= D.ParryReadyAtMs && C.Now >= D.ActLockUntilMs;
    const bool bParryFits = Due->ImpactInMs + LDOpponentPolicy::DuelParryMarginMs <= D.ParryWindowMs;
    const auto Parry = [&]()
    {
        Out.bParry = true;
        Out.Answer = 3;
        DueRow->bAnswered = true;
        return true;
    };
    if (D.Flaw == ELDOpponentDuelFlaw::FixedParry && bParryReady) { Parry(); return Out; }
    if (bActionLive)
    {
        if (bParryReady && bParryFits) { Parry(); }
        return Out;
    }
    const double Speed = ToDouble(C.Self.Attributes.MoveSpeedCmPerSec);
    if (Speed > 0 && !Away.IsNearlyZero())
    {
        const double WalkMs = (ExitCm + 20.) / Speed * 1000. + 60.;
        const FVector End = C.Self.FootCm + Away * (ExitCm + 30.);
        if (WalkMs <= double(Due->ImpactInMs) && DuelEdgeRoom(D, End) >= ToDouble(C.Catalog.Get().Parameters.CollisionRadiusCm))
        {
            if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, End, TEXT("duel_step_out")))
            {
                Out.Body = Walk;
                Out.Answer = 1;
                return Out;
            }
        }
    }
    const bool bLightSwing = Due->Kind == ELDOpponentDuelThreatKind::Basic && !Due->bHeavy;
    if (D.Family == ELDOpponentDuelFamily::Counter && bParryReady && bParryFits && !bLightSwing) { Parry(); return Out; }
    if (!bLightSwing)
    {
        const FVector Way = Away.IsNearlyZero() ? (C.Self.FootCm - Due->OriginCm).GetSafeNormal2D() : Away;
        if (TOptional<FLDOpponentBodyIntent> Dash = DuelDash(C, Way, Due))
        {
            Out.Body = Dash;
            Out.Answer = 2;
            DueRow->bAnswered = true;
            return Out;
        }
        if (bParryReady && bParryFits) { Parry(); return Out; }
    }
    else if (bParryReady && bParryFits && Due->bHeavy) { Parry(); return Out; }
    Out.Answer = 5;
    DueRow->bAnswered = true;
    return Out;
}

// early_dash (风筝): cornered near the edge with the rival closing in, it spends its dash at once on the way out.
TOptional<FLDOpponentBodyIntent> DuelEarlyDash(const FContext& C, const FLDOpponentUnit& Foe)
{
    const FLDOpponentDuel& D = C.Self.Duel;
    FLDOpponentDuelMemory& M = C.State.Duel;
    if (D.Flaw != ELDOpponentDuelFlaw::EarlyDash || M.bApproachDashed || C.Distance(Foe.FootCm) > LDOpponentPolicy::DuelCloseInCm
        || DuelEdgeRoom(D, C.Self.FootCm) > LDOpponentPolicy::DuelEdgeBandCm) { return {}; }
    // Out past him toward the middle.
    const FVector Way = (D.RingCentreCm - C.Self.FootCm).GetSafeNormal2D();
    TOptional<FLDOpponentBodyIntent> Dash = DuelDash(C, Way.IsNearlyZero() ? (C.Self.FootCm - Foe.FootCm).GetSafeNormal2D() : Way);
    if (Dash) { M.bApproachDashed = true; }
    return Dash;
}

// An opening for the held E: the rival's dash or parry is spent, he is held by a root or stun, he stands at the edge (a push
// puts him out), or the own body is low (all in).
bool DuelOpening(const FContext& C, const FLDOpponentUnit& Foe)
{
    const FLDOpponentDuel& D = C.Self.Duel;
    const FLDOpponentDuelMemory& M = C.State.Duel;
    if (Foe.bDuelControlled) { return true; }
    // 钉哥 (赶边钉墙): the push line from its body through the rival's meets the edge (or its rail) within the push.
    if (D.Family == ELDOpponentDuelFamily::Push && D.RingRadiusCm > 0)
    {
        const FVector Line = (Foe.FootCm - C.Self.FootCm).GetSafeNormal2D();
        if (!Line.IsNearlyZero() && DuelEdgeRoom(D, Foe.FootCm + Line * LDOpponentPolicy::DuelPushLineCm) <= 0) { return true; }
    }
    // 老包 (落地封路再锁定): its ground skill has just gone down.
    if (D.Family == ELDOpponentDuelFamily::Zone && M.GroundAtMs >= 0 && C.Now - M.GroundAtMs < LDOpponentPolicy::DuelZoneLockMs) { return true; }
    if (M.FoeDashAtMs >= 0 && C.Now - M.FoeDashAtMs < LDOpponentPolicy::DuelDashOpenMs) { return true; }
    if (M.FoeStanceAtMs >= 0 && !Foe.bDuelStance && C.Now - M.FoeStanceAtMs < LDOpponentPolicy::DuelParryOpenMs) { return true; }
    if (DuelEdgeRoom(D, Foe.FootCm) < LDOpponentPolicy::DuelEdgeBandCm) { return true; }
    if (Foe.WallBehindCm.IsSet() && Foe.WallBehindCm.GetValue() < 300.) { return true; }
    return !RatioAtLeast(C.Self.HpP2, C.Self.MaxHpP2, 3500);
}

// Whether a damaging Q/W/E could be cast now but for its reach (ready, paid for, not held), and the longest such reach.
bool DuelNextCast(const FContext& C, const FActivationNeed& Need, double& OutReachCm)
{
    OutReachCm = 0;
    for (const FLDOpponentSource& Source : C.Self.Sources)
    {
        FSourceShape Shape;
        if (Source.Slot == ELDOpponentSourceSlot::Dash || !Source.bReady || Source.MomentumCostP2 > C.Self.MomentumP2
            || (Need.bDuelHold && Source.Slot == ELDOpponentSourceSlot::E)
            || !ResolveSource(Source, C.Self, C.Catalog, Shape) || !Shape.bDamage
            || (Need.bDuelHoldLock && Shape.Mode == ELDDemoTargetMode::Unit)) { continue; }
        OutReachCm = FMath::Max(OutReachCm, Shape.Mode == ELDDemoTargetMode::Self ? Shape.AreaRadiusCm : Shape.RangeCm);
    }
    return OutReachCm > 0;
}

// A distance of PreferCm: back off a rival well inside it (along the edge when the edge is behind), step in from more than
// SlackCm beyond it, and in between strike in basic reach or step round him.
FLDOpponentBodyIntent DuelKeepDistance(const FContext& C, const FLDOpponentUnit& Foe, double PreferCm, double SlackCm)
{
    const FLDOpponentDuel& D = C.Self.Duel;
    const double Gap = C.Distance(Foe.FootCm);
    FVector Away = (C.Self.FootCm - Foe.FootCm).GetSafeNormal2D();
    if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
    if (Gap < PreferCm - 120.)
    {
        const double Step = FMath::Min(200., PreferCm - Gap);
        FVector Best = C.Self.FootCm + Away * Step;
        for (const double Turn : {0., 70., -70.})
        {
            const FVector Try = C.Self.FootCm + Away.RotateAngleAxis(Turn, FVector::UpVector) * Step;
            if (DuelEdgeRoom(D, Try) > DuelEdgeRoom(D, Best) + 1.) { Best = Try; }
            if (DuelEdgeRoom(D, Try) >= LDOpponentPolicy::DuelEdgeBandCm) { Best = Try; break; }
        }
        if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, Best, TEXT("duel_back_off"))) { return Walk.GetValue(); }
    }
    else if (Gap > PreferCm + SlackCm)
    {
        if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, Foe.FootCm + Away * PreferCm, TEXT("duel_step_in"))) { return Walk.GetValue(); }
    }
    if (Gap <= C.AttackRangeCm) { return AttackBody(C, Foe); }
    if (TOptional<FLDOpponentBodyIntent> Step = FootworkStep(C, Foe)) { return Step.GetValue(); }
    return Hold(C);
}

// A ranged family's rhythm: with a cast up it stands at its distance, but inside that cast's reach; after a cast it steps back
// for DuelKiteMs (never the tempo body, which keeps pressing); with nothing to cast it comes in and punches, which is what
// fills its bar again. Late in a ball (bPress) it only presses.
FLDOpponentBodyIntent DuelRanged(const FContext& C, const FLDOpponentUnit& Foe, const FActivationNeed& Need, bool bPress)
{
    const FLDOpponentDuel& D = C.Self.Duel;
    const FLDOpponentDuelMemory& M = C.State.Duel;
    if (!bPress)
    {
        double ReachCm = 0;
        if (DuelNextCast(C, Need, ReachCm))
        {
            return DuelKeepDistance(C, Foe, FMath::Min(D.PreferCm, FMath::Max(ReachCm - 60., C.AttackRangeCm - 20.)), 40.);
        }
        if (D.Family != ELDOpponentDuelFamily::Tempo && M.CastAtMs >= 0 && C.Now - M.CastAtMs < LDOpponentPolicy::DuelKiteMs)
        {
            return DuelKeepDistance(C, Foe, D.PreferCm, 150.);
        }
    }
    return AttackBody(C, Foe);
}

FLDOpponentBodyIntent DuelEngage(const FContext& C, const FLDOpponentUnit& Foe)
{
    Engage(C, Foe);
    const FLDOpponentDuel& D = C.Self.Duel;
    FLDOpponentDuelMemory& M = C.State.Duel;
    const double Gap = C.Distance(Foe.FootCm);
    const bool bPress = M.FightSinceMs >= 0 && C.Now - M.FightSinceMs >= LDOpponentPolicy::DuelPressMs;
    // The edge is coming in on it: inward first, whatever else is going on.
    if (D.bRailsDown && DuelEdgeRoom(D, C.Self.FootCm) < LDOpponentPolicy::DuelEdgeUrgentCm)
    {
        if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, D.RingCentreCm, TEXT("duel_edge_in"))) { return Walk.GetValue(); }
    }
    // Its own miss leaves it nothing to do but get away from him.
    if (C.Now < D.ActLockUntilMs)
    {
        FVector Away = (C.Self.FootCm - Foe.FootCm).GetSafeNormal2D();
        if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
        if (Gap < 500.)
        {
            if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, C.Self.FootCm + Away * 200., TEXT("duel_recover"))) { return Walk.GetValue(); }
        }
        return Hold(C);
    }
    // dry_spell (快手): with the bar unable to pay any skill it casts nothing at all for the flaw's time; it only punches.
    if (D.Flaw == ELDOpponentDuelFlaw::DrySpell)
    {
        bool bCanPay = false;
        for (const FLDOpponentSource& Source : C.Self.Sources)
        {
            if (Source.Slot != ELDOpponentSourceSlot::Dash && Source.MomentumCostP2 > 0 && Source.MomentumCostP2 <= C.Self.MomentumP2) { bCanPay = true; }
        }
        if (bCanPay) { M.bDryArmed = true; }
        else if (M.bDryArmed && C.Now >= M.DryUntilMs)
        {
            M.bDryArmed = false;
            M.DryUntilMs = C.Now + D.FlawMs;
        }
        if (C.Now < M.DryUntilMs) { return AttackBody(C, Foe); }
    }
    // stays_home (老包): it holds its spot; a shrink that leaves the spot outside the ring moves it to the middle, and a rival
    // who keeps out of its reach for DuelHomePatienceMs makes it pick up and set its spot again next to him (a rival who
    // never comes still gets a fight).
    if (D.Flaw == ELDOpponentDuelFlaw::StaysHome)
    {
        if (DuelEdgeRoom(D, M.HomeCm) < DuelKeepCm(D)) { M.HomeCm = D.RingCentreCm; }
        if (FVector::Dist2D(Foe.FootCm, M.HomeCm) <= D.PreferCm) { M.HomeFarSinceMs = -1; }
        else if (M.HomeFarSinceMs < 0) { M.HomeFarSinceMs = C.Now; }
        else if (C.Now - M.HomeFarSinceMs >= LDOpponentPolicy::DuelHomePatienceMs)
        {
            FVector Away = (D.RingCentreCm - Foe.FootCm).GetSafeNormal2D();
            if (Away.IsNearlyZero()) { Away = (C.Self.FootCm - Foe.FootCm).GetSafeNormal2D(); }
            M.HomeCm = DuelInside(D, Foe.FootCm + Away * D.PreferCm * .7, DuelKeepCm(D));
            M.HomeFarSinceMs = -1;
        }
    }
    FActivationNeed Need;
    Need.Target = &Foe;
    Need.bAllowDamage = true;
    Need.bProtect = C.NeedProtection();
    Need.bChase = D.Flaw == ELDOpponentDuelFlaw::EdgeChase;
    Need.bDuelKeepDash = D.Flaw != ELDOpponentDuelFlaw::EdgeChase;
    // Everyone keeps its E for an opening, 快手 too: thrown at sight, two of its three E hit nothing and cost it the exchange.
    Need.bDuelHold = !bPress && !DuelOpening(C, Foe);
    Need.bDuelHoldLock = !bPress && D.Family == ELDOpponentDuelFamily::Fists && !Foe.bDuelControlled
        && LDOpponentPolicy::DuelHoldsLock(C.State.DuelParriesFirst, M.FoeStanceAtMs < 0 ? -1 : C.Now - M.FoeStanceAtMs);
    const auto Threw = [&C, &M](const FLDOpponentBodyIntent& Cast)
    {
        if (Cast.Source == ELDOpponentSourceSlot::Dash) { return; }
        M.CastAtMs = C.Now;
        M.bFeint = false;
        if (Cast.TargetMode == ELDDemoTargetMode::GroundPoint) { M.GroundAtMs = C.Now; }
    };
    // 等你放空: the rival missed and stands open. Everything it has goes in, the dash only to get there.
    if (M.bPunish && C.Now >= M.PunishAtMs && Foe.bDuelOpen)
    {
        Need.bDuelHold = Need.bDuelHoldLock = false;
        if (TOptional<FLDOpponentBodyIntent> Cast = PickActivation(C, Need)) { Threw(Cast.GetValue()); return Cast.GetValue(); }
        const FLDOpponentSource* Dash = C.Self.Sources.FindByPredicate([](const FLDOpponentSource& S) { return S.Slot == ELDOpponentSourceSlot::Dash; });
        if (Dash && ChaseDirection(C, Foe, double(Dash->RangeCm)))
        {
            if (TOptional<FLDOpponentBodyIntent> In = DuelDash(C, Foe.FootCm - C.Self.FootCm)) { return In.GetValue(); }
        }
        return AttackBody(C, Foe);
    }
    // 贴身连段 (莽子): a punch between two casts, never two casts in a row while the rival is in reach.
    if (D.Family == ELDOpponentDuelFamily::Fists && Gap <= C.AttackRangeCm && M.CastAtMs >= 0
        && C.Now - M.CastAtMs < LDOpponentPolicy::DuelWeaveMs && C.Self.BasicReadyAtMs <= C.Now) { return AttackBody(C, Foe); }
    // 骗招: the E it would hold is shown now and then to draw the rival's dash or parry; a body without one to show uses W or Q.
    if (D.bFeint && D.FeintBp > 0 && Need.bDuelHold && C.Self.MomentumP2 > D.FeintCostP2
        && (M.FeintRollAtMs < 0 || C.Now - M.FeintRollAtMs >= LDOpponentPolicy::DuelFeintGapMs))
    {
        for (const ELDOpponentSourceSlot Slot : {ELDOpponentSourceSlot::E, ELDOpponentSourceSlot::W, ELDOpponentSourceSlot::Q})
        {
            FActivationNeed Bluff = Need;
            Bluff.bDuelHold = false;
            Bluff.OnlySlot = Slot;
            const TOptional<FLDOpponentBodyIntent> Cast = PickActivation(C, Bluff);
            if (!Cast) { continue; }
            M.FeintRollAtMs = C.Now;
            const uint32 Roll = HashCombine(GetTypeHash(C.Now), GetTypeHash(C.Self.ContenderId) ^ 0x3c5u) % 10000;
            if (int64(Roll) >= int64(D.FeintBp)) { break; }
            Threw(Cast.GetValue());
            M.GroundAtMs = -1;
            M.bFeint = true;
            return Cast.GetValue();
        }
    }
    double CloseInCm = 0;
    if (TOptional<FLDOpponentBodyIntent> Cast = PickActivation(C, Need, &CloseInCm))
    {
        Threw(Cast.GetValue());
        return Cast.GetValue();
    }
    // stays_home fights whoever comes onto its ground like any ranged body; for one who stays off it, it goes back and waits.
    if (D.Flaw == ELDOpponentDuelFlaw::StaysHome && !bPress && M.HomeFarSinceMs >= 0)
    {
        if (FVector::Dist2D(C.Self.FootCm, M.HomeCm) > 150.)
        {
            if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, M.HomeCm, TEXT("duel_home"))) { return Walk.GetValue(); }
        }
        return Gap <= C.AttackRangeCm ? AttackBody(C, Foe) : Hold(C);
    }
    // Every body but edge_chase (莽子) steps back in from the edge before it goes on.
    if (D.Flaw != ELDOpponentDuelFlaw::EdgeChase && DuelEdgeRoom(D, C.Self.FootCm) < DuelKeepCm(D) && Gap > C.AttackRangeCm)
    {
        const FVector In = (D.RingCentreCm - C.Self.FootCm).GetSafeNormal2D();
        if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, C.Self.FootCm + In * 200., TEXT("duel_edge"))) { return Walk.GetValue(); }
    }
    switch (D.Family)
    {
    case ELDOpponentDuelFamily::Element:
    case ELDOpponentDuelFamily::Zone:
    case ELDOpponentDuelFamily::Tempo:
        return DuelRanged(C, Foe, Need, bPress);
    case ELDOpponentDuelFamily::Push:
    {
        // 钉人的: it comes at the rival from the ring's middle, so its pushes go toward the edge. A rival holding the middle
        // leaves it nothing to pin him on: predictable_route then circles him, always the same way round.
        if (Gap > C.AttackRangeCm && D.RingRadiusCm > 0)
        {
            const FVector Out = (Foe.FootCm - D.RingCentreCm).GetSafeNormal2D();
            const bool bMiddle = FVector::Dist2D(Foe.FootCm, D.RingCentreCm) <= LDOpponentPolicy::DuelMiddleCm;
            FVector Stand;
            if (bMiddle && D.Flaw == ELDOpponentDuelFlaw::PredictableRoute)
            {
                FVector Away = (C.Self.FootCm - Foe.FootCm).GetSafeNormal2D();
                if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
                Stand = Foe.FootCm + Away.RotateAngleAxis(60., FVector::UpVector) * D.PreferCm;
            }
            else
            {
                Stand = Out.IsNearlyZero() ? Foe.FootCm : Foe.FootCm - Out * D.PreferCm;
            }
            if (FVector::Dist2D(Stand, C.Self.FootCm) > 80.)
            {
                if (TOptional<FLDOpponentBodyIntent> Walk = DuelWalk(C, Stand, TEXT("duel_pin"))) { return Walk.GetValue(); }
            }
        }
        return AttackBody(C, Foe);
    }
    default:
        if (const TOptional<FLDOpponentBodyIntent> Step = FootworkStep(C, Foe)) { return Step.GetValue(); }
        return AttackBody(C, Foe);
    }
}
}

FLDOpponentDecision Decide(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentPolicyState& State)
{
    using namespace Detail;
    const ScoreMemo::FScope Memo;
    const auto& Self = Frame.Self;
    if (State.Generation != Frame.Generation)
    {
        State = FLDOpponentPolicyState();
        State.Generation = Frame.Generation;
    }
    if (State.Life != Self.Life)
    {
        State.Life = Self.Life;
        ForgetBody(State);
        // Phase 2F: a new life walks its own way to the gate and watches its own stall.
        State.CarryRoute = State.ChaseRoute = 0;
        State.CarryBestCm = -1;
        State.CarrySideBestCm = -1;
        State.bStallGuard = false;
        State.Duel = FLDOpponentDuelMemory();
    }
    FLDOpponentDecision Out;
    FContext* Decided = nullptr;
    const auto Finish = [&Out, &State, &Decided](EMode Mode, EReason Reason)
    {
        Out.Mode = Mode;
        Out.Reason = Reason;
        State.Mode = Mode;
        if (Decided) { PokeBody(*Decided, Mode, Reason, Out.Body); }
        if (Decided)
        {
            const FContext& At = *Decided;
            Out.Trace.Errands = At.ErrandTrace;
            Out.Trace.HurtPerMs = State.HurtPerMs;
            Out.Trace.LastsMs = State.HurtPerMs > 0 ? int32(FMath::Min(double(At.Self.HpP2) / State.HurtPerMs, 3600000.)) : -1;
            const FLDOpponentUnit* Near = nullptr;
            for (const FLDOpponentUnit* Enemy : At.Enemies)
            {
                if (!Near || At.Distance(Enemy->FootCm) < At.Distance(Near->FootCm)) { Near = Enemy; }
            }
            if (Near && At.Self.Phase == ELDLifePhase::Alive) { Out.Trace.NearestWinBp = int32(ThreatWin(At, *Near) * 10000.); }
        }
        if (Decided) { FlushFinalNotes(*Decided, Out.Notes); }
        return Out;
    };
    const bool bRunning = Frame.Public.Phase == ELDMatchPhase::Development || Frame.Public.Phase == ELDMatchPhase::CaptureOpen;
    // Rest builds use the human's commands after this adapter's drawn moment and only in the open build window.
    const bool bRest = Frame.Public.Phase == ELDMatchPhase::Rest;
    if (!Frame.Generation || !(bRunning || bRest) || !Self.ContenderId.IsValid()
        || (Self.Phase != ELDLifePhase::Alive && Self.Phase != ELDLifePhase::Dead))
    {
        ForgetBody(State);
        return Finish(EMode::Stopped, EReason::Stopped);
    }
    if (bRest)
    {
        // A rest is combat-free on the city map: the body builds in the open window (after the own drawn moment) and then
        // walks toward the camp it would farm first, where its next field life stands. Nothing is ever engaged here.
        const bool bBuildWindow = Frame.Public.BuildStage() == LDProgression::EMatchStage::Rest;
        const bool bRestPickDue = Frame.Public.NowMs >= Self.OpeningPickAtMs;
        if (bBuildWindow && bRestPickDue && DecideBuild(Frame, Catalog, State, Out.Build))
        {
            ForgetBody(State);
            return Finish(EMode::Choose, EReason::ChooseOffer);
        }
        const bool bActionLive = Self.bChanneling || (Frame.Order.IsLive() && Frame.Order.Kind == ELDOpponentOrderKind::Action);
        if (bRestPickDue && !Frame.bBuildChangeInFlight && Self.Phase == ELDLifePhase::Alive && !bActionLive)
        {
            FContext C(Frame, Catalog, State);
            if (!C.Initialize())
            {
                ForgetBody(State);
                return Finish(EMode::Stopped, EReason::ProviderUnavailable);
            }
            ForgetTarget(State);
            if (const FLDOpponentPOI* Camp = SelectCamp(C))
            {
                Out.Body = ReachedPOI(C, Camp->Id) ? Halt(C) : MoveTo(C, *Camp);
                return Finish(EMode::Explore, EReason::RestRoam);
            }
        }
        ForgetBody(State);
        return Finish(EMode::Stopped, EReason::Stopped);
    }
    FContext C(Frame, Catalog, State);
    if (!C.Initialize())
    {
        ForgetBody(State);
        return Finish(EMode::Stopped, EReason::ProviderUnavailable);
    }
    Decided = &C;
    ArmReserve(C);
    const bool bBuilt = DecideBuild(Frame, Catalog, State, Out.Build);
    if (Self.Phase == ELDLifePhase::Dead)
    {
        if (!State.bDeathNoted)
        {
            State.bDeathNoted = true;
            if (Smart(C, LDOpponentTactic::Grudge)) { NoteDeath(State, C.Now, Self.MaxHpP2); }
        }
        ForgetBody(State);
        return Finish(EMode::DeadWaiting, bBuilt ? EReason::ChooseOffer : EReason::DeadWaiting);
    }
    State.bDeathNoted = false;
    WatchOutput(C);
    ObserveMotion(Frame, State);
    ObserveThreats(Frame, State, C.AcquireRadiusCm, Catalog.Get().Boss.Id);
    // While an accepted action owns the body, nothing new is sent that could cancel its windup.
    const bool bActionLive = Self.bChanneling || (Frame.Order.IsLive() && Frame.Order.Kind == ELDOpponentOrderKind::Action);
    // 淫人王 step 2: a brawl roster opponent fights the rival in its ring with the duel brain (it never retreats there).
    if (Self.Duel.bOn && Self.Phase == ELDLifePhase::Alive)
    {
        const FLDOpponentUnit* Foe = Self.Duel.bLive ? DuelFoe(C) : nullptr;
        DuelObserve(C, Foe);
        if (Foe)
        {
            State.bRecovering = State.bRecoverFarm = State.bEscapingBoss = false;
            State.RetreatPOI = NAME_None;
            const FDuelAnswer Answer = DuelDefend(C, bActionLive);
            FLDOpponentDuelMemory& M = State.Duel;
            const auto WakeBy = [&M](int64 AtMs) { M.WakeAtMs = M.WakeAtMs < 0 ? AtMs : FMath::Min(M.WakeAtMs, AtMs); };
            if (M.bPunish && C.Now < M.PunishAtMs) { WakeBy(M.PunishAtMs); }
            // The bluff under way is cut at DuelFeintShare of its windup, or as soon as the rival's parry goes up for it. A
            // windup too short to read is thrown for real.
            if (M.bFeint)
            {
                const int64 Length = Self.Duel.WindupUntilMs - Self.Duel.WindupFromMs;
                if (Self.Duel.WindupUntilMs > C.Now && Length >= LDOpponentPolicy::DuelFeintWindupMs)
                {
                    const int64 CutAtMs = Self.Duel.WindupFromMs + int64(double(Length) * LDOpponentPolicy::DuelFeintShare);
                    if (C.Now >= CutAtMs || Foe->bDuelStance)
                    {
                        Out.bDuelFeint = !Answer.bParry;
                        M.bFeint = false;
                    }
                    else { WakeBy(CutAtMs); }
                }
                else if (C.Now - M.CastAtMs > 300) { M.bFeint = false; }
            }
            Out.bDuelParry = Answer.bParry;
            Out.DuelAnswer = Answer.Answer;
            Out.DuelThreat = Answer.Threat;
            if (Answer.Body.IsSet()) { Out.Body = Answer.Body.GetValue(); }
            else if (Answer.bParry) { Out.Body = Hold(C); }
            else if (const TOptional<FLDOpponentBodyIntent> Early = DuelEarlyDash(C, *Foe))
            {
                Out.Body = Early.GetValue();
                Out.DuelAnswer = 4;
            }
            else { Out.Body = DuelEngage(C, *Foe); }
            if (bActionLive) { Out.Body = FLDOpponentBodyIntent(); Out.Body.Kind = EBody::Keep; }
            return Finish(EMode::Engage, EReason::EngageTarget);
        }
        if (!Self.Duel.bLive)
        {
            // The pick window, a countdown or the moment after a knockout: nothing to answer and nowhere to go (the classic
            // brain below would send a body without a rival off to farm).
            ForgetTarget(State);
            Out.Body = Halt(C);
            return Finish(EMode::Engage, bBuilt ? EReason::ChooseOffer : EReason::EngageTarget);
        }
        // Nobody to fight in its ring yet or any more (protected, or behind a pillar): it waits inside, and
        // never takes up the field's errands or steps away from a stronger rival, which would walk it out through a gap.
        if (Self.Duel.RingRadiusCm > 0)
        {
            State.bRecovering = State.bRecoverFarm = State.bEscapingBoss = false;
            State.RetreatPOI = NAME_None;
            // A rival out of sight behind a pillar is looked for where he was last seen, then from the middle.
            const FLDOpponentDuelMemory& M = State.Duel;
            const bool bSeen = C.Enemies.ContainsByPredicate([&State](const FLDOpponentUnit* Enemy)
                { return !State.DuelRival.IsValid() || Enemy->ContenderId == State.DuelRival; });
            const FVector Look = M.FoeLastAtMs >= 0 && C.Now - M.FoeLastAtMs < 3000 ? M.FoeLastCm : Self.Duel.RingCentreCm;
            const bool bEdge = DuelEdgeRoom(Self.Duel, Self.FootCm) < DuelKeepCm(Self.Duel);
            Out.Body = Hold(C);
            if (bEdge || (!bSeen && C.Distance(Look) > 100.))
            {
                if (TOptional<FLDOpponentBodyIntent> In = DuelWalk(C, bEdge ? Self.Duel.RingCentreCm : Look, TEXT("duel_wait_in"))) { Out.Body = In.GetValue(); }
            }
            if (bActionLive) { Out.Body = FLDOpponentBodyIntent(); Out.Body.Kind = EBody::Keep; }
            return Finish(EMode::Engage, EReason::NoLegalTarget);
        }
    }

    const bool bWasRecovering = State.bRecovering;
    // D21: a recovering body that reached a dorm stays until full instead of leaving at the resume line.
    State.bRecovering = bWasRecovering
        ? !RatioAtLeast(Self.HpP2, Self.MaxHpP2, C.AI.ResumeFarmHPBp)
        : !RatioAtLeast(Self.HpP2, Self.MaxHpP2, C.AI.RetreatHPBp);
    // 预判撤退 / 对拼中止损: the retreat line is a rate, not only a level. In the field, above the line but under the resume
    // line and with a rival contender near, the body leaves early when it will not last ForesightLeadMs at the rate it is
    // being hurt and is not winning, or when the fight has turned under its bail line. The final never retreats.
    if (!State.bRecovering && !bWasRecovering && Smart(C, LDOpponentTactic::Foresight)
        && Frame.Public.Timeline.Stage != ELDMatchStage::FinalField
        && !RatioAtLeast(Self.HpP2, Self.MaxHpP2, C.AI.ResumeFarmHPBp))
    {
        const FLDOpponentUnit* Foe = nullptr;
        for (const FLDOpponentUnit* Enemy : C.Enemies)
        {
            if (Enemy->bProtected || C.Distance(Enemy->FootCm) > C.AcquireRadiusCm) { continue; }
            if (IsCurrentTarget(C, *Enemy)) { Foe = Enemy; break; }
            if (!Foe || C.Distance(Enemy->FootCm) < C.Distance(Foe->FootCm)) { Foe = Enemy; }
        }
        if (Foe)
        {
            const double Win = ThreatWin(C, *Foe);
            const auto Terms = Persona(C);
            const double LeadMs = double(LDOpponentPolicy::ForesightLeadMs) * double(Terms.LeadBp) / 10000.;
            const bool bDying = State.HurtPerMs > 0 && double(Self.HpP2) / State.HurtPerMs < LeadMs && Win < .5;
            if (bDying || (IsCurrentTarget(C, *Foe) && Win * 10000. < double(Terms.BailWinBp)))
            {
                State.bRecovering = true;
                Out.Trace.bBailed = true;
            }
        }
    }
    // 残血收尾: the last visible member of the own camp nearly down, nothing hostile in sight and the body not yet critical: it is
    // finished first (walking away lets it heal back and wastes the clear).
    if (State.bRecovering && !bWasRecovering && FinishingLastMember(C)) { State.bRecovering = false; }
    if (!State.bRecovering) { State.bRecoverFarm = false; }
    if (State.bRecovering && !bWasRecovering)
    {
        // Stop-loss ends this investment; a camp abandoned under this build is not retried at once.
        if (!State.VisitPOI.IsNone() && State.VisitEngagedAtMs != 0)
        {
            State.Failures.Suppress(FContext::EngagementKey(State.VisitPOI, FGuid()), C.Print(ELDOpponentFailure::Engagement));
            C.RecordVisit(State.VisitPOI);
        }
        EndVisit(State);
    }
    // D26 (#160): an escape from the Boss lasts while its walk to the retreat place is live and the Boss is in sight.
    if (State.bEscapingBoss)
    {
        const auto& Order = Frame.Order;
        State.bEscapingBoss = C.Boss && !State.RetreatPOI.IsNone() && Order.IsLive()
            && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == State.RetreatPOI;
    }
    if (!State.bRecovering && !State.bEscapingBoss) { State.RetreatPOI = NAME_None; }
    const auto Body = [&Out, bActionLive](const FLDOpponentBodyIntent& Intent)
    {
        Out.Body = Intent;
        if (bActionLive) { Out.Body = FLDOpponentBodyIntent(); Out.Body.Kind = EBody::Keep; }
    };
    const FLDObjectiveView* ArenaRow = LDFieldPacing::FindArena(Frame.Public.Objectives, true);
    const bool bInArena = ArenaRow && ArenaRow->ContainsFoot(Self.FootCm);
    // Review1-C 押运优先: the black box this body carries, and whether it already stands in the dock reading.
    const FLDObjectiveView* CarriedBox = C.OpenEscort();
    if (CarriedBox && CarriedBox->Carrier != Self.ContenderId) { CarriedBox = nullptr; }
    const bool bDockReading = CarriedBox && CarriedBox->ContainsFoot(Self.FootCm);
    // A telegraph about to land on the own foot comes first (issue #287 spec §13); a carrier reading in the dock only dashes
    // where it stays in the dock, and stays in an enemy ground rather than break the read.
    if (!bActionLive && Self.Phase == ELDLifePhase::Alive)
    {
        if (const TOptional<FLDOpponentBodyIntent> Dodge = DodgeIntent(C, true, bDockReading ? CarriedBox : nullptr))
        {
            Body(Dodge.GetValue());
            return Finish(State.Mode, EReason::EngageTarget);
        }
        if (const TOptional<FLDOpponentBodyIntent> Leave = bDockReading ? TOptional<FLDOpponentBodyIntent>() : LeaveGroundIntent(C))
        {
            Body(Leave.GetValue());
            return Finish(State.Mode, EReason::EngageTarget);
        }
        // 淫人王 plan v2: a brawl duelist fights its duel rival whenever it sees it (the ring holds nothing else).
        if (State.DuelRival.IsValid())
        {
            for (const auto* Enemy : C.Enemies)
            {
                if (Enemy->ContenderId != State.DuelRival || Enemy->bProtected) { continue; }
                Body(EngageBody(C, *Enemy));
                return Finish(EMode::Engage, EReason::EngageTarget);
            }
        }
        // B01 T03-02: a camp member that walls off the kept walk with no way round is fought through.
        if (const FLDOpponentUnit* Wall = bInArena ? nullptr : WallingUnit(Frame))
        {
            Body(EngageBody(C, *Wall));
            return Finish(EMode::Engage, EReason::EngageTarget);
        }
        // 烫手山芋: the holder punches the nearest rival in sight to pass the bomb; the others keep away from the holder.
        if (Frame.Public.HasDaily(ELDDailyModifier::HotPotato) && Frame.Public.PotatoHolder.IsValid())
        {
            const bool bHolder = Frame.Public.PotatoHolder == Self.ContenderId;
            const FLDOpponentUnit* Nearest = nullptr;
            for (const auto* Enemy : C.Enemies)
            {
                if (Enemy->bProtected) { continue; }
                if (!bHolder && Enemy->ContenderId != Frame.Public.PotatoHolder) { continue; }
                if (!Nearest || C.Distance(Enemy->FootCm) < C.Distance(Nearest->FootCm)) { Nearest = Enemy; }
            }
            if (Nearest && bHolder)
            {
                Body(EngageBody(C, *Nearest));
                return Finish(EMode::Engage, EReason::EngageTarget);
            }
            if (Nearest && C.Distance(Nearest->FootCm) <= LDOpponentPolicy::PotatoKeepAwayCm)
            {
                Body(DisengageBody(C));
                return Finish(EMode::Disengage, EReason::Recover);
            }
        }
        // 连体婴: a tied body cannot walk away from its partner (every step reels it back), so it never runs from the rope:
        // it fights the partner it is tied to, even while recovering, and only a partner it cannot see leaves it to its errand,
        // which then drags the partner along. Review1-C: the black box's carrier always drags the partner to the dock.
        if (Frame.Public.HasDaily(ELDDailyModifier::Tether) && !CarriedBox)
        {
            FGuid Partner;
            for (const FLDDailyTetherView& Tie : Frame.Public.Tethers)
            {
                if (const FGuid Other = Tie.PartnerOf(Self.ContenderId); Other.IsValid()) { Partner = Other; break; }
            }
            for (const auto* Enemy : C.Enemies)
            {
                if (!Partner.IsValid() || Enemy->ContenderId != Partner || Enemy->bProtected) { continue; }
                Body(EngageBody(C, *Enemy));
                return Finish(EMode::Engage, EReason::EngageTarget);
            }
        }
        // 悬赏: a healthy body goes for the bounty target once it is within reach (a box carrier keeps carrying).
        if (Frame.Public.HasDaily(ELDDailyModifier::Bounty) && Frame.Public.Bounty.IsValid() && !State.bRecovering && !CarriedBox)
        {
            for (const auto* Enemy : C.Enemies)
            {
                if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || Enemy->ContenderId != Frame.Public.Bounty
                    || C.Distance(Enemy->FootCm) > C.AcquireRadiusCm) { continue; }
                Body(EngageBody(C, *Enemy));
                return Finish(EMode::Engage, EReason::EngageTarget);
            }
        }
    }

    // The turf opens only in the final (App Spec §2.2), where every decision plays for it: recovery has no place to go and a
    // death only drops the spray to its floor, so the body fights on instead of retreating.
    if (Frame.Public.Timeline.Stage == ELDMatchStage::FinalField)
    {
        FLDOpponentBodyIntent Intent;
        EReason Reason = EReason::NoLegalTarget;
        EndVisit(State, false);
        State.bRecovering = false;
        Body(TurfBody(C, Intent, Reason) ? Intent : Halt(C));
        return Finish(EMode::Contest, Reason);
    }

    if (bInArena)
    {
        EndVisit(State, false);
        State.RetreatPOI = State.PickupPOI = NAME_None;
        State.bEscapingBoss = false;
        const FLDOpponentUnit* Target = nullptr;
        for (const auto* Enemy : C.Enemies)
        {
            if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || !ArenaRow->ContainsFoot(Enemy->FootCm)) { continue; }
            if (IsCurrentTarget(C, *Enemy)) { Target = Enemy; break; }
            if (!Target || UnitBefore(C, *Enemy, *Target)) { Target = Enemy; }
        }
        if (Target) { Body(EngageBody(C, *Target)); }
        else
        {
            ForgetTarget(State);
            FActivationNeed Need;
            Need.bProtect = C.NeedProtection();
            if (auto Guard = PickActivation(C, Need)) { Body(*Guard); }
            else { Body(Halt(C)); }
        }
        return Finish(EMode::Objective, EReason::ContestObjective);
    }

    // Review1-C 押运优先 (F3 telemetry: carriers stopped for a tethered partner, an old target, a recovery retreat or an orb
    // and never reached the dock): the own black box goes to the dock before recovery, the Boss, an old fight, a stronger
    // rival or an orb; only a box that can no longer make it (EscortBody's 死章止损) leaves the body to the rest.
    if (CarriedBox)
    {
        FLDOpponentBodyIntent Intent;
        EReason Reason = EReason::ContestObjective;
        if (EscortBody(C, *CarriedBox, Intent, Reason))
        {
            EndVisit(State, false);
            State.PickupPOI = NAME_None;
            State.bEscapingBoss = false;
            Body(Intent);
            return Finish(EMode::Objective, Reason);
        }
    }

    // Review1-C: a body on its way to the arena is not stopped by a Boss outside the cage that is not upon it (out of the
    // Boss's own attack range).
    const FLDObjectiveView* ArenaTrip = nullptr;
    if (!State.bRecovering && State.Mode == EMode::Objective)
    {
        const FLDObjectiveView* TripView = nullptr;
        if (C.ObjectiveTarget(&TripView) && TripView && TripView->Kind == ELDObjectiveKind::Arena) { ArenaTrip = TripView; }
    }
    const bool bBossBypassed = C.Boss && ArenaTrip && !ArenaTrip->ContainsFoot(C.Boss->FootCm)
        && C.Distance(C.Boss->FootCm) > C.BossReachCm;
    // 恢复中清野: the members of a camp a recovering body chose to farm (nothing hostile in sight) are its errand, not a threat.
    const bool bHostile = !C.Enemies.IsEmpty() || C.Boss != nullptr;
    if (State.bRecovering && (!Smart(C, LDOpponentTactic::RecoverFarm) ? !C.Threats.IsEmpty() : (bHostile || (!State.bRecoverFarm && !C.Threats.IsEmpty()))))
    {
        // 回头拼: a rival already in attack range that the dossier says this body still beats is fought, not run from (the
        // playtests' retreating AIs died 128 times and got away 39: a back turned on a rival in reach only feeds him hits).
        const FLDOpponentUnit* Turn = nullptr;
        for (const FLDOpponentUnit* Enemy : C.Enemies)
        {
            if (Enemy->bProtected || HandleSuppressed(C, *Enemy) || C.Distance(Enemy->FootCm) > C.AttackRangeCm
                || ThreatWin(C, *Enemy) < .5 || Out.Trace.bBailed) { continue; }
            if (!Turn || C.Distance(Enemy->FootCm) < C.Distance(Turn->FootCm)) { Turn = Enemy; }
        }
        if (Turn && !C.Boss && Smart(C, LDOpponentTactic::TurnFight))
        {
            EndVisit(State, false);
            Body(EngageBody(C, *Turn));
            return Finish(EMode::Engage, EReason::EngageTarget);
        }
        State.bRecoverFarm = false;
        Body(DisengageBody(C));
        return Finish(EMode::Disengage, EReason::Recover);
    }
    // D26 (#79): a body inside the Boss's acquire band steps away from it before anything else; out of the
    // band it carries on, and a recovering body has already disengaged above. #160: an escape that has left the band
    // walks on to its place while the Boss stays in sight; turning back at the band's edge sent a new order on every
    // decision, flipping between the escape and the errand that led back toward the Boss.
    const bool bInBossBand = C.Boss && C.Distance(C.Boss->FootCm) <= C.BossBandCm && !bBossBypassed;
    if (C.Boss && !State.bRecovering && C.BossFightReady() && !bBossBypassed)
    {
        EndVisit(State, false);
        State.bEscapingBoss = false;
        Body(EngageBody(C, *C.Boss));
        return Finish(EMode::Engage, EReason::EngageTarget);
    }
    if (C.Boss && (bInBossBand || State.bEscapingBoss))
    {
        EndVisit(State, false);
        const FLDOpponentPOI* Kept = bInBossBand ? nullptr : C.FindPOI(State.RetreatPOI);
        Body(Kept ? MoveTo(C, *Kept) : DisengageBody(C));
        State.bEscapingBoss = !State.RetreatPOI.IsNone() && Out.Body.POI == State.RetreatPOI
            && (Out.Body.Kind == EBody::MoveGround || Out.Body.Kind == EBody::Keep);
        return Finish(EMode::Disengage, EReason::AvoidBoss);
    }
    State.bEscapingBoss = false;
    FErrand Errand;
    if (!State.bRecovering)
    {
        if (const FLDOpponentUnit* Target = ContinuedTarget(C))
        {
            EndVisit(State, false);
            Body(EngageBody(C, *Target));
            return Finish(EMode::Engage, EReason::EngageTarget);
        }
        Errand = ChooseErrand(C);
        if (Errand.Kind == EErrand::Engage)
        {
            EndVisit(State, false);
            Body(EngageBody(C, *Errand.Unit));
            return Finish(EMode::Engage, EReason::EngageTarget);
        }
        // A rival it would not fight that is stronger on both health bars is stepped away from, also out of a camp
        // fight: staying in its reach only feeds it a kill. Review1-C: a nearly finished camp member is left only for one
        // already in attack range.
        if (StrongerRival(C, FinishingCamp(C) ? C.AttackRangeCm : -1.))
        {
            EndVisit(State);
            Body(DisengageBody(C));
            return Finish(EMode::Disengage, EReason::AvoidStronger);
        }
    }
    if (State.bRecovering)
    {
        // §6.1 P2: an escape under way finishes its walk, also once the pursuer has dropped out of sight. Otherwise
        // every glimpse at the edge of sight flips the body between its errand and the escape, and it never reaches
        // either (#79).
        const auto& Order = Frame.Order;
        const FLDOpponentPOI* Retreat = State.RetreatPOI.IsNone() ? nullptr : C.FindPOI(State.RetreatPOI);
        if (Retreat && Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == Retreat->Id)
        {
            Body(MoveTo(C, *Retreat));
            return Finish(EMode::Disengage, EReason::Recover);
        }
        // After escaping a threat, continue to recovery instead of turning back toward a charm at the sight edge.
        const FLDOpponentPOI* Drop = !State.RetreatPOI.IsNone() ? nullptr : C.AirdropTarget();
        // A visible recovery pack takes priority during retreat, even beyond the ordinary objective reach.
        const FLDOpponentPOI* Orb = C.RecoveryOrbTarget(false);
        if (Orb && DropUnreachableOrb(C, *Orb)) { Orb = C.RecoveryOrbTarget(false); }
        if (Orb)
        {
            Body(ApproachPickup(C, *Orb, C.RecoveryRadiusCm));
            return Finish(EMode::Disengage, EReason::Recover);
        }
        if (Drop && (C.Self.HpP2 < C.Self.MaxHpP2 || C.Self.MomentumP2 < C.Self.MaxMomentumP2))
        {
            Body(ApproachPickup(C, *Drop, C.AirdropRadiusCm));
            return Finish(EMode::Airdrop, EReason::ContestAirdrop);
        }
        FActivationNeed Need;
        if (auto Activation = PickActivation(C, Need))
        {
            Body(Activation.GetValue());
            return Finish(EMode::Disengage, EReason::Recover);
        }
        // 恢复中清野: nothing hostile in sight, so a camp the cost model still clears above its reserve from this health is
        // farmed instead of standing still for the regeneration (the playtests' AIs spent 17% of the first field minutes so).
        // Below the retreat line itself the body still waits: only the climb from AI.RetreatHPRatio back to
        // AI.ResumeFarmHPRatio is farmed.
        FLDOpponentBodyIntent Farm;
        if (Smart(C, LDOpponentTactic::RecoverFarm) && !bHostile && RatioAtLeast(Self.HpP2, Self.MaxHpP2, C.AI.RetreatHPBp) && FarmBody(C, Farm)
            && Farm.Kind != EBody::Stop && Farm.Kind != EBody::None)
        {
            State.bRecoverFarm = true;
            Body(Farm);
            return Finish(EMode::Farm, EReason::FarmCamp);
        }
        State.bRecoverFarm = false;
        EndVisit(State);
        Body(Halt(C));
        return Finish(EMode::Disengage, EReason::Recover);
    }
    // D26 (#79): a healthy body goes for a public airdrop that is announced or on the ground; first come, first served.
    // It does not leave a camp fight it began.
    // On the point it waits for the landing instead of re-ordering the same walk.
    // B01 T04-03: a recovery orb in sight is picked up first by a body missing at least AI.OrbDetourMissingRatio of its health
    // or momentum, out of a camp fight.
    // The pickup already chosen holds while it is still wanted, and its live walk holds while the point is out of sight
    // (an orb above a ledge drops out of sight as the body walks under it); otherwise the body turned back to the other
    // pickup at every decision and stood still between the two.
    if (!State.PickupPOI.IsNone() && State.VisitEngagedAtMs == 0)
    {
        const FLDOpponentPOI* Kept = C.FindPOI(State.PickupPOI);
        // Idle momentum drifts back to MOMENTUM.Start, so a body at that resting bar and full health no longer wants the orb.
        const int64 RestMomentumP2 = FMath::Min(C.Catalog.Get().Parameters.Momentum.StartP2, C.Self.MaxMomentumP2);
        const bool bOrb = Kept && Kept->Kind == ELDOpponentPOIKind::RecoveryOrb
            && (C.Self.HpP2 < C.Self.MaxHpP2 || C.Self.MomentumP2 < RestMomentumP2)
            && !DropUnreachableOrb(C, *Kept) && C.CanAttempt(FContext::PathKey(Kept->Id));
        const bool bDrop = Kept && Kept->Kind == ELDOpponentPOIKind::Airdrop && C.AirdropTarget() == Kept;
        if (bOrb || bDrop)
        {
            EndVisit(State, false);
            Body(ApproachPickup(C, *Kept, bOrb ? C.RecoveryRadiusCm : C.AirdropRadiusCm));
            return bOrb ? Finish(EMode::Disengage, EReason::Recover) : Finish(EMode::Airdrop, EReason::ContestAirdrop);
        }
        const auto& Order = Frame.Order;
        if (!Kept && Order.IsLive() && Order.Kind == ELDOpponentOrderKind::MoveGround && Order.POI == State.PickupPOI)
        {
            EndVisit(State, false);
            Body(Hold(C));
            return Finish(EMode::Disengage, EReason::Recover);
        }
        State.PickupPOI = NAME_None;
    }
    if (const FLDOpponentPOI* Orb = State.VisitEngagedAtMs == 0 ? C.RecoveryOrbTarget() : nullptr)
    {
        EndVisit(State, false);
        State.PickupPOI = Orb->Id;
        Body(ApproachPickup(C, *Orb, C.RecoveryRadiusCm));
        return Finish(EMode::Disengage, EReason::Recover);
    }
    if (const FLDOpponentPOI* Drop = Errand.Kind == EErrand::Airdrop ? Errand.POI : nullptr)
    {
        EndVisit(State, false);
        State.PickupPOI = Drop->Id;
        Body(ApproachPickup(C, *Drop, C.AirdropRadiusCm));
        return Finish(EMode::Airdrop, EReason::ContestAirdrop);
    }
    // P6 spec §10.3 / #305 spec §11.3 / D27: the mini flag or arena, the dealer, a locker and the leader hunt are taken by
    // ChooseErrand, with the arena the exception that can interrupt a camp fight. On the objective's point the body
    // waits (well inside the circle) for the opening; a contender seen there or on the hunt is weighed as a fight above.
    if (const FLDOpponentPOI* Goal = Errand.Kind == EErrand::Objective ? Errand.POI : nullptr)
    {
        EndVisit(State, false);
        Body(Errand.View && C.Distance(Goal->FootCm) * 2. <= double(Errand.View->RadiusCm) ? Halt(C) : MoveTo(C, *Goal));
        return Finish(EMode::Objective, EReason::ContestObjective);
    }
    // Phase 2B F3: the black box: carried to the dock, taken while loose, or its carrier cut off (EscortBody).
    if (const FLDObjectiveView* Box = Errand.Kind == EErrand::Escort ? Errand.View : nullptr)
    {
        EndVisit(State, false);
        FLDOpponentBodyIntent Intent;
        EReason Reason = EReason::ContestObjective;
        Body(EscortBody(C, *Box, Intent, Reason) ? Intent : Halt(C));
        return Finish(EMode::Objective, Reason);
    }
    if (const FLDOpponentUnit* Dealer = Errand.Kind == EErrand::Dealer ? Errand.Unit : nullptr)
    {
        EndVisit(State, false);
        Body(AttackBody(C, *Dealer));
        return Finish(EMode::Objective, EReason::ChaseDealer);
    }
    if (const FLDOpponentPOI* Locker = Errand.Kind == EErrand::Locker ? Errand.POI : nullptr)
    {
        EndVisit(State, false);
        Body(ApproachPickup(C, *Locker, C.LockerStandCm * 2.));
        return Finish(EMode::Objective, EReason::OpenLocker);
    }
    if (const FLDOpponentPOI* Hunt = Errand.Kind == EErrand::Hunt ? Errand.POI : nullptr)
    {
        EndVisit(State, false);
        Body(MoveTo(C, *Hunt));
        return Finish(EMode::Explore, EReason::HuntLeader);
    }
    if (const FLDOpponentPOI* Orb = Errand.Kind == EErrand::Orb ? Errand.POI : nullptr)
    {
        // Standing on it without a pick means the event's limit (or a faster hand): leave it for the revisit interval.
        if (C.Distance(Orb->FootCm) <= C.RecoveryRadiusCm * .5) { C.RecordVisit(Orb->Id); }
        EndVisit(State, false);
        Body(ApproachPickup(C, *Orb, C.RecoveryRadiusCm));
        return Finish(EMode::Objective, EReason::TakeOrb);
    }
    FLDOpponentBodyIntent Intent;
    // Playtest 0.17.0: the camp on the way to a quiet errand is the visit FarmBody walks to and clears (ChooseErrand).
    if (const FLDOpponentPOI* Camp = Errand.Kind == EErrand::Wayside ? Errand.POI : nullptr; Camp && State.VisitPOI != Camp->Id)
    {
        EndVisit(State);
        State.VisitPOI = Camp->Id;
    }
    if (FarmBody(C, Intent))
    {
        Body(Intent);
        return Finish(EMode::Farm, EReason::FarmCamp);
    }
    if (ExploreBody(C, Intent))
    {
        Body(Intent);
        return Finish(EMode::Explore, EReason::Explore);
    }
    Body(Halt(C));
    return Finish(EMode::Explore, EReason::NoLegalTarget);
}

void RecordOutcome(FLDOpponentPolicyState& State, const FLDOpponentRetryKey& Key, ELDOpponentOutcome Outcome,
    const FLDOpponentSelf& Self, int64 NowMs, const FLDDemoAIParameters& AI)
{
    using namespace Detail;
    switch (Outcome)
    {
    case ELDOpponentOutcome::Succeeded:
        State.Failures.RecordSuccess(Key);
        return;
    case ELDOpponentOutcome::TargetLost:
        State.Failures.Suppress(Key, Fingerprint(Key.Category, Self));
        if (Key.Target.IsValid()
            && (Key.Category == ELDOpponentFailure::Engagement || Key.Category == ELDOpponentFailure::Activation))
        {
            // Hidden, destroyed, expired or another life are indistinguishable: stop pursuing this handle.
            State.Failures.Suppress(FContext::EngagementKey(NAME_None, Key.Target), Fingerprint(ELDOpponentFailure::Engagement, Self));
            if (State.TargetHandle == Key.Target) { ForgetTarget(State); }
        }
        return;
    default:
        State.Failures.RecordFailure(Key, Fingerprint(Key.Category, Self), NowMs, AI);
        return;
    }
}

void RecordWalkAdmission(FLDOpponentPolicyState& State, const FLDOpponentRetryKey& Goal, bool bRefusedForGround,
    const FLDOpponentSelf& Self, int64 NowMs, const FLDDemoAIParameters& AI)
{
    using namespace Detail;
    const FLDOpponentRetryKey Walk = FContext::WalkKey();
    if (!bRefusedForGround)
    {
        State.Failures.RecordSuccess(Walk);
        State.bHasRefusedWalk = false;
        return;
    }
    // The same goal refused again is that goal's own failure memory; only a different goal points at the body.
    const bool bOtherGoal = !State.bHasRefusedWalk || !(State.LastRefusedWalk == Goal);
    State.LastRefusedWalk = Goal;
    State.bHasRefusedWalk = true;
    if (bOtherGoal) { State.Failures.RecordFailure(Walk, Fingerprint(ELDOpponentFailure::Walk, Self), NowMs, AI); }
}

bool DecideFollowUpBuild(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentPolicyState& State, FLDOpponentBuildIntent& Out)
{
    const ScoreMemo::FScope Memo;
    return Detail::DecideBuild(Frame, Catalog, State, Out);
}

bool WarningCovers(const FLDOpponentWarning& Warning, const FVector& FootCm, FVector* OutAway)
{
    const FVector Centre(Warning.CentreCm.X, Warning.CentreCm.Y, 0);
    const FVector Heading = FVector(Warning.Heading.X, Warning.Heading.Y, 0).GetSafeNormal();
    const FVector Offset = FVector(FootCm.X, FootCm.Y, 0) - Centre;
    bool bInside = false;
    FVector Away = Offset.GetSafeNormal();
    if (Warning.LengthCm > 0 && !Heading.IsNearlyZero())
    {
        const double Ahead = FVector::DotProduct(Offset, Heading);
        const FVector Side = FVector::CrossProduct(FVector::UpVector, Heading);
        const double Across = FVector::DotProduct(Offset, Side);
        bInside = Warning.AngleDegrees > 0
            ? Offset.Size() <= Warning.LengthCm && (Offset.IsNearlyZero()
                || FVector::DotProduct(Offset.GetSafeNormal(), Heading) >= FMath::Cos(FMath::DegreesToRadians(Warning.AngleDegrees * .5)))
            : Ahead >= 0 && Ahead <= Warning.LengthCm && FMath::Abs(Across) <= Warning.RadiusCm;
        // Out of a line or a cone sideways.
        Away = Across >= 0 ? Side : -Side;
    }
    else
    {
        bInside = Offset.Size() <= Warning.RadiusCm;
    }
    if (Away.IsNearlyZero()) { Away = Heading.IsNearlyZero() ? FVector::ForwardVector : FVector::CrossProduct(FVector::UpVector, Heading); }
    if (OutAway) { *OutAway = Away.GetSafeNormal2D(); }
    return bInside;
}

int32 DuelAnswerBp(int32 Feints) { return FMath::Max(10000 - 2500 * FMath::Max(Feints, 0), 4000); }

bool DuelHoldsLock(int32 ParriesFirst, int64 ParryAgoMs)
{
    return ParriesFirst > 0 && (ParryAgoMs < 0 || ParryAgoMs >= DuelParryBackMs);
}

int64 DuelPunishDelayMs(const FLDOpponentDuel& Duel)
{
    return FMath::Max<int64>(Duel.ReactionMeanMs / 2 - Duel.TickMs / 2, 60);
}

int64 DuelReactionMs(const FLDOpponentDuel& Duel, const FGuid& Threat, const FGuid& Self)
{
    const double Mean = double(Duel.ReactionMeanMs), Sd = double(FMath::Max<int64>(Duel.ReactionSdMs, 0));
    double Ms = Mean;
    if (Duel.Flaw != ELDOpponentDuelFlaw::FixedParry && Sd > 0)
    {
        // Box-Muller over two stable 16-bit draws of the attack and the own body.
        const uint32 Hash = HashCombine(GetTypeHash(Threat), GetTypeHash(Self) ^ 0x2e4c1u);
        const double U1 = (double(Hash & 0xffffu) + .5) / 65536.;
        const double U2 = (double(Hash >> 16) + .5) / 65536.;
        const double Z = FMath::Sqrt(-2. * FMath::Loge(U1)) * FMath::Cos(2. * UE_DOUBLE_PI * U2);
        Ms = FMath::Clamp(Mean + Sd * Z, Mean - 2. * Sd, Mean + 3. * Sd);
    }
    Ms = FMath::Max(Ms, 120.);
    return FMath::Max<int64>(FMath::RoundToInt64(Ms) - FMath::Max<int64>(Duel.TickMs, 0) / 2, 0);
}

bool DuelThreatCovers(const FLDOpponentDuelThreat& Threat, const FVector& FootCm, FVector* OutAway, double* OutExitCm)
{
    const FVector Foot(FootCm.X, FootCm.Y, 0);
    const FVector Origin(Threat.OriginCm.X, Threat.OriginCm.Y, 0);
    FVector Away = FVector::ZeroVector;
    double Exit = 0;
    bool bInside = false;
    switch (Threat.Kind)
    {
    case ELDOpponentDuelThreatKind::Lock:
    case ELDOpponentDuelThreatKind::Basic:
    {
        const double Gap = FVector::Dist2D(Foot, Origin);
        bInside = Gap <= Threat.ReachCm;
        Away = (Foot - Origin).GetSafeNormal2D();
        if (Away.IsNearlyZero()) { Away = -Threat.Heading.GetSafeNormal2D(); }
        Exit = Threat.ReachCm - Gap;
        break;
    }
    case ELDOpponentDuelThreatKind::Line:
    case ELDOpponentDuelThreatKind::Flight:
    {
        const FVector Way = Threat.Heading.GetSafeNormal2D();
        const FVector Side = FVector::CrossProduct(FVector::UpVector, Way);
        const double Along = FVector::DotProduct(Foot - Origin, Way);
        const double Across = FVector::DotProduct(Foot - Origin, Side);
        bInside = Along >= -Threat.WidthCm && Along <= Threat.ReachCm + Threat.WidthCm && FMath::Abs(Across) <= Threat.WidthCm;
        Away = Across >= 0 ? Side : -Side;
        Exit = Threat.WidthCm - FMath::Abs(Across);
        break;
    }
    case ELDOpponentDuelThreatKind::Area:
    {
        bInside = WarningCovers(Threat.Warning, FootCm, &Away);
        // The walk out along Away, sampled, and half a dodge's clearance for the body.
        double Along = 0;
        while (bInside && Along < 1200. && WarningCovers(Threat.Warning, FootCm + Away * Along)) { Along += 20.; }
        Exit = Along + .5 * DodgeClearanceCm;
        break;
    }
    }
    if (OutAway) { *OutAway = Away; }
    if (OutExitCm) { *OutExitCm = FMath::Max(Exit, 0.); }
    return bInside;
}

ELDOpponentDuelFlaw DuelFlawOf(const TCHAR* Name)
{
    if (!Name) { return ELDOpponentDuelFlaw::None; }
    const auto View = [Name](const TCHAR* Id) { return FCString::Strcmp(Name, Id) == 0; };
    if (View(TEXT("edge_chase"))) { return ELDOpponentDuelFlaw::EdgeChase; }
    if (View(TEXT("predictable_route"))) { return ELDOpponentDuelFlaw::PredictableRoute; }
    if (View(TEXT("early_dash"))) { return ELDOpponentDuelFlaw::EarlyDash; }
    if (View(TEXT("stays_home"))) { return ELDOpponentDuelFlaw::StaysHome; }
    if (View(TEXT("fixed_parry"))) { return ELDOpponentDuelFlaw::FixedParry; }
    if (View(TEXT("dry_spell"))) { return ELDOpponentDuelFlaw::DrySpell; }
    return ELDOpponentDuelFlaw::None;
}

#if WITH_DEV_AUTOMATION_TESTS
FLDOpponentBodyIntent EngageUnit(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentPolicyState& State, const FLDOpponentUnit& Target)
{
    using namespace Detail;
    FContext C(Frame, Catalog, State);
    if (!C.Initialize()) { return {}; }
    ObserveMotion(Frame, State);
    return EngageBody(C, Target);
}

FLDOpponentBodyIntent WalkTo(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentPolicyState& State, FName POI)
{
    using namespace Detail;
    FContext C(Frame, Catalog, State);
    const FLDOpponentPOI* Place = C.FindPOI(POI);
    if (!Place || !C.Initialize()) { return {}; }
    return MoveTo(C, *Place);
}

TOptional<FLDOpponentBodyIntent> DodgeWarning(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog,
    FLDOpponentPolicyState& State)
{
    using namespace Detail;
    FContext C(Frame, Catalog, State);
    if (!C.Initialize()) { return {}; }
    return DodgeIntent(C, false);
}

#endif
}

FVector LDOpponentPolicy::LeadPoint(const FVector& From, const FVector& TargetFoot, const FVector& VelocityCm, int64 FixedMs,
    double SpeedCmPerSec)
{
    const FVector Velocity(VelocityCm.X, VelocityCm.Y, 0.);
    FVector Predicted = TargetFoot;
    if (Velocity.IsNearlyZero()) { return Predicted; }
    // A flight's time depends on where it meets the target: two refinements settle it.
    for (int32 Pass = 0; Pass < (SpeedCmPerSec > 0. ? 2 : 1); ++Pass)
    {
        const double FlightMs = SpeedCmPerSec > 0. ? FVector::Dist2D(From, Predicted) / SpeedCmPerSec * 1000. : 0.;
        const double LeadMs = FMath::Min(double(FMath::Max<int64>(FixedMs, 0)) + FlightMs, double(MaxLeadMs));
        Predicted = TargetFoot + Velocity * (LeadMs / 1000.);
    }
    return Predicted;
}

void LDOpponentPolicy::ObserveMotion(const FLDOpponentDecisionFrame& Frame, FLDOpponentPolicyState& State)
{
    const int64 Now = Frame.Public.NowMs;
    TArray<FLDOpponentSighting> Seen;
    Seen.Reserve(Frame.Units.Num());
    for (const FLDOpponentUnit& Unit : Frame.Units)
    {
        const FLDOpponentSighting* Last = State.Sightings.FindByPredicate([&Unit](const FLDOpponentSighting& Each)
            { return Each.Handle == Unit.Handle && Each.Epoch == Unit.Epoch; });
        // A second read of the same instant keeps the earlier sighting and its velocity.
        if (Last && Last->AtMs == Now) { Seen.Add(*Last); continue; }
        FLDOpponentSighting& Row = Seen.AddDefaulted_GetRef();
        Row.Handle = Unit.Handle;
        Row.Epoch = Unit.Epoch;
        Row.FootCm = Unit.FootCm;
        Row.AtMs = Now;
        if (Last && Last->AtMs >= 0 && Now > Last->AtMs && Now - Last->AtMs <= MaxLeadSampleGapMs)
        {
            Row.VelocityCm = ((Unit.FootCm - Last->FootCm) * FVector(1, 1, 0) / (double(Now - Last->AtMs) / 1000.))
                .GetClampedToMaxSize2D(MaxLeadSpeedCmPerSec);
        }
    }
    State.Sightings = MoveTemp(Seen);
}

void LDOpponentPolicy::ObserveThreats(const FLDOpponentDecisionFrame& Frame, FLDOpponentPolicyState& State, double AcquireRadiusCm,
    const FString& BossId)
{
    const int64 Now = Frame.Public.NowMs;
    const FLDOpponentSelf& Self = Frame.Self;
    const auto RowOf = [&State](const FGuid& Contender) -> FLDOpponentDossier&
    {
        if (FLDOpponentDossier* Row = State.Dossiers.FindByPredicate([&Contender](const FLDOpponentDossier& Each)
            { return Each.Contender == Contender; })) { return *Row; }
        FLDOpponentDossier& Added = State.Dossiers.AddDefaulted_GetRef();
        Added.Contender = Contender;
        return Added;
    };
    TArray<const FLDOpponentUnit*, TInlineAllocator<8>> Near;
    bool bAmbiguous = false;
    for (const FLDOpponentUnit& Unit : Frame.Units)
    {
        const double Gap = FVector::Dist2D(Unit.FootCm, Self.FootCm);
        if (Unit.Kind == ELDOpponentUnitKind::Contender)
        {
            if (!Unit.ContenderId.IsValid() || Unit.ContenderId == Self.ContenderId) { continue; }
            FLDOpponentDossier& Row = RowOf(Unit.ContenderId);
            Row.LastSeenCm = Unit.FootCm;
            Row.LastSeenMs = Now;
            Row.LastSeenHpP2 = Unit.HpP2.IsSet() ? Unit.HpP2.GetValue() : -1;
            Row.LastSeenMaxHpP2 = Unit.MaxHpP2.IsSet() ? Unit.MaxHpP2.GetValue() : -1;
            if (Gap <= AcquireRadiusCm) { Near.Add(&Unit); }
        }
        else if (Unit.MonsterId.Equals(BossId, ESearchCase::CaseSensitive) || (!Unit.bReturning && Gap <= AcquireRadiusCm))
        {
            bAmbiguous = true;
        }
    }
    const int64 SpanMs = Now - State.ThreatHpAtMs;
    const bool bSampled = State.ThreatHpAtMs >= 0 && SpanMs > 0 && SpanMs <= ThreatSampleGapMs;
    // 预判撤退: the own health lost per ms, whoever took it, smoothed over the last decisions.
    if (bSampled)
    {
        const double Rate = double(FMath::Max<int64>(0, State.ThreatHpP2 - Self.HpP2)) / double(SpanMs);
        State.HurtPerMs = State.HurtPerMs * (1. - HurtSmoothing) + Rate * HurtSmoothing;
    }
    else { State.HurtPerMs = 0; }
    if (bSampled && !Near.IsEmpty() && !bAmbiguous)
    {
        const double Lost = double(FMath::Max<int64>(0, State.ThreatHpP2 - Self.HpP2));
        for (const FLDOpponentUnit* Unit : Near)
        {
            FLDOpponentDossier& Row = RowOf(Unit->ContenderId);
            Row.DamageP2 += Lost / double(Near.Num());
            Row.ExposureMs += double(SpanMs);
            if (Lost > 0)
            {
                if (Row.LastHurtMs < 0 || Now - Row.LastHurtMs > GrudgeStreakGapMs) { Row.StreakStartMs = Now - SpanMs; }
                Row.LastHurtMs = Now;
            }
        }
    }
    State.ThreatHpP2 = Self.HpP2;
    State.ThreatHpAtMs = Now;
}

double LDOpponentPolicy::RivalDamagePerMs(const FLDOpponentPolicyState& State, const FGuid& Rival, double PriorPerMs)
{
    const FLDOpponentDossier* Row = State.Dossiers.FindByPredicate([&Rival](const FLDOpponentDossier& Each)
        { return Each.Contender == Rival; });
    const double Prior = FMath::Max(0., PriorPerMs);
    if (!Row || !(Row->ExposureMs > 0)) { return Prior; }
    // 记仇: never below a share of the rate he has killed the own body at.
    return FMath::Max((Row->DamageP2 + Prior * ThreatPriorWeightMs) / (Row->ExposureMs + ThreatPriorWeightMs),
        Row->KillPerMs * GrudgeWeight);
}

void LDOpponentPolicy::NoteDeath(FLDOpponentPolicyState& State, int64 NowMs, int64 OwnMaxHpP2)
{
    FLDOpponentDossier* Killer = nullptr;
    for (FLDOpponentDossier& Row : State.Dossiers)
    {
        if (Row.LastHurtMs < 0 || NowMs - Row.LastHurtMs > GrudgeBlameMs) { continue; }
        if (!Killer || Row.LastHurtMs > Killer->LastHurtMs) { Killer = &Row; }
    }
    if (!Killer || OwnMaxHpP2 <= 0) { return; }
    ++Killer->Kills;
    const double KillMs = double(FMath::Max<int64>(GrudgeMinKillMs, Killer->LastHurtMs - Killer->StreakStartMs));
    Killer->KillPerMs = FMath::Max(Killer->KillPerMs, double(OwnMaxHpP2) / KillMs);
}

LDOpponentPolicy::FLDOpponentPersonaTerms LDOpponentPolicy::PersonaTerms(ELDOpponentPersona Persona)
{
    switch (Persona)
    {
    // Opens on worse odds, stays in longer, leaves late.
    case ELDOpponentPersona::Berserker: return {2500, 1500, 1500, 6000, ThreatBrawlKillBp, 0};
    // Needs good odds, steps away early, leaves a losing trade first.
    case ELDOpponentPersona::Survivor: return {4500, 3500, 3500, 15000, ThreatBrawlKillBp, 0};
    // Lives off other people's fights: a third contender on the rival is worth far more to it.
    case ELDOpponentPersona::Opportunist: return {4000, ThreatAvoidWinBp, 3000, 10000, 5000, 1000};
    // Goes for the trending leader whenever he is in reach.
    case ELDOpponentPersona::Hunter: return {3000, 2000, 2000, 8000, ThreatBrawlKillBp, 2500};
    default: return {ThreatOpenWinBp, ThreatAvoidWinBp, ThreatAvoidWinBp, 10000, ThreatBrawlKillBp, 0};
    }
}

const TCHAR* LDOpponentPolicy::PersonaName(ELDOpponentPersona Persona)
{
    switch (Persona)
    {
    case ELDOpponentPersona::Berserker: return TEXT("berserker");
    case ELDOpponentPersona::Survivor: return TEXT("survivor");
    case ELDOpponentPersona::Opportunist: return TEXT("opportunist");
    case ELDOpponentPersona::Hunter: return TEXT("hunter");
    default: return TEXT("balanced");
    }
}

double LDOpponentPolicy::DuelWinChance(double OwnKillMs, double HisKillMs)
{
    if (!(OwnKillMs > 0) || !(HisKillMs > 0)) { return 0.; }
    return HisKillMs / (OwnKillMs + HisKillMs);
}

FVector LDOpponentPolicy::SightedVelocity(const FLDOpponentPolicyState& State, const FLDOpponentUnit& Unit)
{
    const FLDOpponentSighting* Row = State.Sightings.FindByPredicate([&Unit](const FLDOpponentSighting& Each)
        { return Each.Handle == Unit.Handle && Each.Epoch == Unit.Epoch; });
    return Row ? Row->VelocityCm : FVector::ZeroVector;
}

LDOpponentPolicy::FLDPushForecast LDOpponentPolicy::ForecastPush(const FLDDemoGrammarParameters& Grammar, const FVector& TargetFootCm,
    const FVector& Direction, double PushCm, TOptional<int64> ResistSumBp, TOptional<double> WallCm, int64 UpgradeStunMs,
    const FVector& CircleCentreCm, double CircleRadiusCm)
{
    FLDPushForecast Out;
    const FVector Way = Direction.GetSafeNormal2D();
    const int64 KeepBp = ResistSumBp.IsSet() ? LDCombatSourceRules::PassivePushKeepBp(ResistSumBp.GetValue(), Grammar.PushKeepFloorBp)
        : FMath::Clamp<int64>(Grammar.PushKeepFloorBp, 0, 10000);
    const double Kept = FMath::Max(0., PushCm) * double(KeepBp) / 10000.;
    Out.TravelCm = WallCm.IsSet() ? FMath::Clamp(WallCm.GetValue(), 0., Kept) : Kept;
    Out.LandCm = TargetFootCm + Way * Out.TravelCm;
    Out.bLeavesCircle = FVector::Dist2D(Out.LandCm, CircleCentreCm) > CircleRadiusCm;
    if (WallCm.IsSet() && WallCm.GetValue() < Kept)
    {
        const LDCombatSourceRules::FLDWallImpactOutcome Wall = LDCombatSourceRules::WallImpactOutcome(Grammar, Kept - Out.TravelCm, UpgradeStunMs);
        Out.bPinned = Wall.bPinned;
        Out.PinMs = Wall.PinMs;
        Out.StunMs = Wall.StunMs;
    }
    return Out;
}

int32 LDOpponentPolicy::InterceptRespawn(TConstArrayView<FVector> RespawnsCm, TConstArrayView<FVector> RouteCm, const FVector& MarkerCm,
    int64 MarkerAgeMs, double SpeedCmPerSec, double LeadCm)
{
    if (RespawnsCm.IsEmpty() || RouteCm.Num() < 2) { return INDEX_NONE; }
    const double Aim = LDFieldEscort::ProjectAlongCm(RouteCm, MarkerCm)
        + FMath::Max(0., SpeedCmPerSec) * double(FMath::Max<int64>(0, MarkerAgeMs)) / 1000. + FMath::Max(0., LeadCm);
    int32 Ahead = INDEX_NONE, Last = INDEX_NONE;
    double AheadAlong = MAX_dbl, LastAlong = -MAX_dbl;
    for (int32 Index = 0; Index < RespawnsCm.Num(); ++Index)
    {
        const double Along = LDFieldEscort::ProjectAlongCm(RouteCm, RespawnsCm[Index]);
        if (Along >= Aim && Along < AheadAlong) { Ahead = Index; AheadAlong = Along; }
        if (Along > LastAlong) { Last = Index; LastAlong = Along; }
    }
    return Ahead != INDEX_NONE ? Ahead : Last;
}

double LDOpponentPolicy::GroundWeightedCm(TConstArrayView<FVector> Points, TConstArrayView<FLDOpponentGround> Grounds, int64 CostBp)
{
    TArray<FLDGroundState, TInlineAllocator<8>> Enemy;
    for (const FLDOpponentGround& Ground : Grounds)
    {
        if (Ground.bEnemy) { Enemy.Add(Detail::GroundShape(Ground.View)); }
    }
    const double Cost = FMath::Max<int64>(CostBp, 10000) / 10000.;
    double Total = 0;
    for (int32 I = 1; I < Points.Num(); ++I)
    {
        const FVector A = Points[I - 1], B = Points[I];
        const double Length = FVector::Dist2D(A, B);
        if (Length <= 0) { continue; }
        const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / GroundPathSampleCm));
        for (int32 Step = 0; Step < Steps; ++Step)
        {
            const FVector At = FMath::Lerp(A, B, (Step + .5) / Steps);
            const bool bInside = Enemy.ContainsByPredicate([&At](const FLDGroundState& Shape) { return LDCombatElements::GroundContains(Shape, At); });
            Total += Length / Steps * (bInside ? Cost : 1.);
        }
    }
    return Total;
}

void LDOpponentPolicy::GroundDetours(const FVector& From, const FVector& To, TConstArrayView<FLDOpponentGround> Grounds,
    TArray<FVector>& Out)
{
    Out.Reset();
    const FVector Along = (To - From).GetSafeNormal2D();
    if (Along.IsNearlyZero()) { return; }
    const FVector Side(-Along.Y, Along.X, 0);
    for (const FLDOpponentGround& Ground : Grounds)
    {
        if (!Ground.bEnemy) { continue; }
        // The footprint's bounding circle: a band reaches its half length beyond its radius.
        const double Bound = Ground.View.RadiusCm
            + (Ground.View.Shape == ELDObservedGroundShape::Band ? Ground.View.ExtentCm : 0.);
        const FVector Centre(Ground.View.CentreCm.X, Ground.View.CentreCm.Y, From.Z);
        const FVector Closest = FMath::ClosestPointOnSegment(Centre, FVector(From.X, From.Y, From.Z), FVector(To.X, To.Y, From.Z));
        if (FVector::Dist2D(Closest, Centre) >= Bound) { continue; }
        for (const double Sign : {1., -1.}) { Out.Add(Centre + Side * Sign * (Bound + GroundDetourMarginCm)); }
    }
}

int32 LDOpponentPolicy::BlockingBody(TConstArrayView<FVector> Points, TConstArrayView<FBodyDisc> Bodies, double WalkerRadiusCm,
    double LookaheadCm, FVector& OutAlong)
{
    OutAlong = FVector::ZeroVector;
    if (Points.Num() < 2) { return INDEX_NONE; }
    const FVector2D End(Points.Last());
    double Walked = 0;
    int32 Best = INDEX_NONE;
    double BestAt = TNumericLimits<double>::Max();
    for (int32 I = 1; I < Points.Num() && Walked < LookaheadCm; ++I)
    {
        const FVector2D A(Points[I - 1]), B(Points[I]);
        const double Length = FVector2D::Distance(A, B);
        if (Length <= 0) { continue; }
        // Only the part of this segment inside the lookahead is judged.
        const FVector2D Cut = Walked + Length > LookaheadCm ? A + (B - A) * ((LookaheadCm - Walked) / Length) : B;
        for (int32 Index = 0; Index < Bodies.Num(); ++Index)
        {
            const FBodyDisc& Body = Bodies[Index];
            const FVector2D Centre(Body.CentreCm);
            const double Clearance = Body.RadiusCm + WalkerRadiusCm;
            if (FVector2D::DistSquared(Centre, End) <= FMath::Square(Clearance)) { continue; }
            const FVector2D Closest = FMath::ClosestPointOnSegment2D(Centre, A, Cut);
            if (FVector2D::DistSquared(Closest, Centre) >= FMath::Square(Clearance)) { continue; }
            // A walker already touching a body is not blocked by a first leg that slides past it rather than into it.
            if (I == 1 && FVector2D::Distance(Closest, Centre) >= FVector2D::Distance(A, Centre) - BodyGrazeCm) { continue; }
            const double At = Walked + FVector2D::Distance(A, Closest);
            if (At < BestAt)
            {
                BestAt = At;
                Best = Index;
                OutAlong = FVector(B - A, 0).GetSafeNormal2D();
            }
        }
        if (Best != INDEX_NONE) { return Best; }
        Walked += Length;
    }
    return Best;
}

int32 LDOpponentPolicy::StalledAgainstBody(const FVector& FootCm, const FVector& PreviousFootCm, const FVector& TowardCm,
    TConstArrayView<FBodyDisc> Bodies, double WalkerRadiusCm, double WalkerHeightCm)
{
    if (FVector::Dist2D(FootCm, PreviousFootCm) > BodyGrazeCm) { return INDEX_NONE; }
    const FVector2D Foot(FootCm);
    const FVector2D Toward = FVector2D(TowardCm) - Foot;
    int32 Best = INDEX_NONE;
    double BestGap = TNumericLimits<double>::Max();
    for (int32 Index = 0; Index < Bodies.Num(); ++Index)
    {
        const FVector2D Offset = FVector2D(Bodies[Index].CentreCm) - Foot;
        const double Gap = Offset.Size() - Bodies[Index].RadiusCm - WalkerRadiusCm;
        if (Gap > BodyPressedCm || FVector2D::DotProduct(Offset, Toward) <= 0 || Gap >= BestGap
            || FMath::Abs(Bodies[Index].CentreCm.Z - FootCm.Z) >= WalkerHeightCm) { continue; }
        BestGap = Gap;
        Best = Index;
    }
    return Best;
}

void LDOpponentPolicy::BodyDetours(const FBodyDisc& Body, const FVector& Along, double WalkerRadiusCm, TArray<FVector>& Out)
{
    Out.Reset();
    const FVector Heading = Along.GetSafeNormal2D();
    if (Heading.IsNearlyZero()) { return; }
    const FVector Side(-Heading.Y, Heading.X, 0);
    const double Clearance = Body.RadiusCm + WalkerRadiusCm;
    for (int32 Step = 1; Step <= 3; ++Step)
    {
        for (const double Sign : {1., -1.}) { Out.Add(Body.CentreCm + Side * Sign * (Clearance + GroundDetourMarginCm * Step)); }
    }
}

const FLDOpponentUnit* LDOpponentPolicy::WallingUnit(const FLDOpponentDecisionFrame& Frame)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_P_WallingUnit);
    if (!Frame.WallingHandle.IsValid()) { return nullptr; }
    return Frame.Units.FindByPredicate([&Frame](const FLDOpponentUnit& Unit)
    {
        return Unit.Kind == ELDOpponentUnitKind::CampMember && Unit.Handle == Frame.WallingHandle && Unit.Epoch == Frame.WallingEpoch;
    });
}