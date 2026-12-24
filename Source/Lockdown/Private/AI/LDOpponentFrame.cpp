#include "AI/LDOpponentFrame.h"
#include "Framework/LDDemoEntry.h"
#include "Core/LDLog.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "Navigation/LDOrderTypes.h"
#include "Region/LDMapGeometry.h"
#include "Vision/LDViewTypes.h"
#include "World/LDCampLifecycle.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace LDOpponentFrame
{
namespace Detail
{
bool Fail(FString& Error, const FString& Message)
{
    Error = Message;
    return false;
}

bool SameName(FName A, FName B) { return A.IsEqual(B, ENameCase::CaseSensitive); }

bool SameBonuses(const TArray<FLDDemoStatBonus>& A, const TArray<FLDDemoStatBonus>& B)
{
    if (A.Num() != B.Num()) { return false; }
    for (int32 Index = 0; Index < A.Num(); ++Index)
    {
        if (A[Index].Stat != B[Index].Stat || A[Index].Amount != B[Index].Amount || A[Index].Cm.Numerator != B[Index].Cm.Numerator
            || A[Index].Cm.Denominator != B[Index].Cm.Denominator) { return false; }
    }
    return true;
}

// Every input LDAttributeProjection::Project reads, compared exactly.
bool SameProjectionInputs(const FLDAttributeBuildValues& A, const FLDAttributeBuildValues& B)
{
    if (A.Level != B.Level || A.StatPoints.Num() != B.StatPoints.Num() || A.Cards.Num() != B.Cards.Num()
        || A.NonAttackActives.Num() != B.NonAttackActives.Num() || !SameBonuses(A.CardGrowth, B.CardGrowth)
        || !SameBonuses(A.DevBonuses, B.DevBonuses)) { return false; }
    for (int32 Index = 0; Index < A.StatPoints.Num(); ++Index)
    {
        if (A.StatPoints[Index].Points != B.StatPoints[Index].Points
            || !A.StatPoints[Index].StatId.Equals(B.StatPoints[Index].StatId, ESearchCase::CaseSensitive)) { return false; }
    }
    for (int32 Index = 0; Index < A.Cards.Num(); ++Index)
    {
        const FLDInstalledCardValue& X = A.Cards[Index];
        const FLDInstalledCardValue& Y = B.Cards[Index];
        if (X.Serial != Y.Serial || X.TargetKind != Y.TargetKind || X.Element != Y.Element || !SameName(X.CardId, Y.CardId)
            || !SameName(X.Active, Y.Active)) { return false; }
    }
    for (int32 Index = 0; Index < A.NonAttackActives.Num(); ++Index)
    {
        if (!SameName(A.NonAttackActives[Index], B.NonAttackActives[Index])) { return false; }
    }
    return true;
}

bool SourceSlot(ELDCombatEntry Entry, ELDOpponentSourceSlot& Out)
{
    switch (Entry)
    {
    case ELDCombatEntry::Q: Out = ELDOpponentSourceSlot::Q; return true;
    case ELDCombatEntry::W: Out = ELDOpponentSourceSlot::W; return true;
    case ELDCombatEntry::E: Out = ELDOpponentSourceSlot::E; return true;
    case ELDCombatEntry::Dash: Out = ELDOpponentSourceSlot::Dash; return true;
    default: return false;
    }
}
}

bool ReadPublicPOIs(const FLDDemoWorldGeometry& World, const FLDDemoContentSnapshot& Catalog,
    TArray<FLDOpponentPOI>& Out, FString& Error)
{
    using namespace Detail;
    Out.Reset();
    const auto& References = Catalog.Get().World;
    // Camps come from the camp domain's single read-only roster of the validated roots.
    // The brawl arena has no camp anchors and no classic camp roster. Keyed on that world alone: the classic map's own geometry
    // is a scene layout too (LDStaticScene) and needs its roster.
    FLDCampRoster Roster;
    if (World.MapId != LDDemoEntry::BrawlWorldId && !LDCamp::BuildRoster(Catalog.Get(), World, Roster, Error)) { return false; }
    for (const auto& Camp : Roster.Camps)
    {
        FLDOpponentPOI POI;
        POI.Id = Camp.CampId;
        POI.Kind = ELDOpponentPOIKind::Camp;
        POI.SurfaceId = Camp.SurfaceId;
        POI.FootCm = Camp.AnchorCm;
        POI.MonsterId = CanonicalId(Camp.MonsterId);
        POI.Tier = Camp.Tier;
        Out.Add(MoveTemp(POI));
    }
    int32 Captures = 0;
    for (const auto& Anchor : World.Anchors)
    {
        if (Anchor.Kind == ELDDemoWorldAnchorKind::Camp)
        {
            if (Roster.FindCamp(FName(*Anchor.Id)) == INDEX_NONE)
            {
                Out.Reset();
                return Fail(Error, FString::Printf(TEXT("Camp anchor '%s' is not an approved camp."), *Anchor.Id));
            }
            continue;
        }
        // D26: a Boss patrol point is the Boss's route, not a place a body goes; the visible Boss is a unit.
        if (Anchor.Kind == ELDDemoWorldAnchorKind::BossWaypoint || Anchor.Kind == ELDDemoWorldAnchorKind::Dorm) { continue; }
        // P6 spec §11.3: a locker is a place only while it is out (the public match view).
        if (Anchor.Kind == ELDDemoWorldAnchorKind::Locker) { continue; }
        // Rest-only places are supplied separately and never considered by field decisions.
        if (Anchor.Kind == ELDDemoWorldAnchorKind::RestSpawn || Anchor.Kind == ELDDemoWorldAnchorKind::RestService
            || Anchor.Kind == ELDDemoWorldAnchorKind::FinalSpawn || Anchor.Kind == ELDDemoWorldAnchorKind::FinalDelivery
            || Anchor.Kind == ELDDemoWorldAnchorKind::FinalRespawn || Anchor.Kind == ELDDemoWorldAnchorKind::FinalBoost) { continue; }
        FLDOpponentPOI POI;
        POI.Id = FName(*Anchor.Id);
        POI.SurfaceId = FName(*Anchor.SurfaceId);
        bool bApproved = false;
        switch (Anchor.Kind)
        {
        case ELDDemoWorldAnchorKind::Spawn:
            POI.Kind = ELDOpponentPOIKind::Spawn;
            bApproved = World.bSceneLayout || References.SpawnIds.Contains(Anchor.Id);
            break;
        case ELDDemoWorldAnchorKind::Capture:
            POI.Kind = ELDOpponentPOIKind::Capture;
            bApproved = Anchor.Id.Equals(References.CaptureId, ESearchCase::CaseSensitive);
            ++Captures;
            break;
        case ELDDemoWorldAnchorKind::Airdrop:
            // D26: a public drop point; whether it holds the current drop is the public match view's business.
            POI.Kind = ELDOpponentPOIKind::Airdrop;
            bApproved = true;
            break;
        case ELDDemoWorldAnchorKind::MiniFlag:
            // P6 spec §10.3: a public mini flag point; whether it holds the live objective is the public view's business.
            POI.Kind = ELDOpponentPOIKind::MiniFlag;
            bApproved = true;
            break;
        default:
            break;
        }
        if (!bApproved || POI.Id.IsNone() || POI.SurfaceId.IsNone()
            || Out.ContainsByPredicate([&POI](const FLDOpponentPOI& Existing) { return Existing.Id == POI.Id; }))
        {
            Out.Reset();
            return Fail(Error, FString::Printf(TEXT("Public anchor '%s' is not a unique approved place with a registered surface."), *Anchor.Id));
        }
        if (!Anchor.PositionCm.ToVector(POI.FootCm, Error))
        {
            Out.Reset();
            return false;
        }
        Out.Add(MoveTemp(POI));
    }
    if (Captures != 1)
    {
        Out.Reset();
        return Fail(Error, TEXT("The public world must expose one capture place."));
    }
    Error.Reset();
    return true;
}

void ReadGrounds(const FLDWorldView& View, uint8 OwnSeat, TArray<FLDOpponentGround>& Out)
{
    Out.Reset();
    for (const FLDObservedGroundState& Seen : View.GroundStates)
    {
        FLDOpponentGround& Ground = Out.AddDefaulted_GetRef();
        Ground.Kind = Seen.Kind;
        Ground.View = Seen;
        Ground.bEnemy = Seen.OwnerSeat != OwnSeat;
    }
}

void ReadWarnings(const FLDWorldView& View, TArray<FLDOpponentWarning>& Out)
{
    Out.Reset();
    // An enemy warning still pending (ground point, trap, cone, camp telegraph); the AI reads its public outline only.
    for (const FLDObservedProjectileView& Seen : View.Projectiles)
    {
        if (Seen.bOwn || Seen.WarningRemainingMs == 0) { continue; }
        FLDOpponentWarning& Warning = Out.AddDefaulted_GetRef();
        Warning.Handle = Seen.Handle;
        Warning.CentreCm = Seen.PositionCm;
        Warning.Heading = FRotator(0, double(Seen.Heading) * 360. / 65536., 0).Vector();
        Warning.RadiusCm = Seen.RadiusCm;
        Warning.LengthCm = Seen.LengthCm;
        Warning.AngleDegrees = Seen.AngleDegrees;
        // A public cone carries its reach as RadiusCm; the dodge test reads a cone's reach from LengthCm.
        if (Seen.AngleDegrees > 0 && Seen.LengthCm <= 0) { Warning.LengthCm = Seen.RadiusCm; }
        Warning.RemainingMs = Seen.WarningRemainingMs;
        Warning.Source = FName(LDLog::EnumName(Seen.Look));
    }
}

void ReadCastWarnings(const FLDWorldView& View, const FGuid& OwnContender, const FLDDemoContentSnapshot& Catalog,
    TArray<FLDOpponentWarning>& Out)
{
    for (const FLDObservedUnitView& Unit : View.Units)
    {
        if (Unit.Kind != ELDObservedUnitKind::Contender || Unit.ContenderId == OwnContender
            || Unit.ActionCue != ELDObservedActionCue::Cast || Unit.ActionAbility == 0
            || Unit.ActionCueImpactDelayMs <= Unit.ActionCueAgeMs) { continue; }
        const FLDDemoAbilityDefinition* Ability = Catalog.Get().Abilities.FindByPredicate(
            [&Unit](const FLDDemoAbilityDefinition& Row) { return Row.NativeId == Unit.ActionAbility; });
        if (!Ability) { continue; }
        const auto& Target = Ability->Target;
        const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
        const double Reach = Cm(Target.RangeCm);
        if (!(Reach > 0)) { continue; }
        FLDOpponentWarning Warning;
        if (Target.Mode == ELDDemoTargetMode::DirectionLine)
        {
            Warning.RadiusCm = Cm(Target.LineHalfWidthCm);
        }
        else if (Target.Mode == ELDDemoTargetMode::DirectionCone)
        {
            Warning.AngleDegrees = Cm(Target.AngleDegrees);
        }
        else
        {
            continue;
        }
        if (!(Warning.RadiusCm > 0) && !(Warning.AngleDegrees > 0)) { continue; }
        const uint64 StartMs = uint64(View.SampledAtAuthorityMs - int64(Unit.ActionCueAgeMs));
        Warning.Handle = FGuid(Unit.Handle.A ^ uint32(StartMs), Unit.Handle.B ^ uint32(StartMs >> 32),
            Unit.Handle.C ^ uint32(Unit.ActionAbility), Unit.Handle.D);
        Warning.CentreCm = Unit.FeetCm;
        Warning.Heading = FRotator(0, double(Unit.Facing) * 360. / 65536., 0).Vector();
        Warning.LengthCm = Reach;
        Warning.RemainingMs = int64(Unit.ActionCueImpactDelayMs) - int64(Unit.ActionCueAgeMs);
        Warning.Source = FName(TEXT("cast_") + Ability->Id);
        Out.Add(Warning);
    }
}

void ReadDuelThreats(const FLDWorldView& View, const FGuid& OwnContender, const FVector& OwnFoot,
    const FLDDemoContentSnapshot& Catalog, const TArray<FLDOpponentWarning>& Warnings, TArray<FLDOpponentDuelThreat>& Out)
{
    const FLDDemoContentDefinitions& Content = Catalog.Get();
    const FLDBrawlCombat& Rules = Content.Combat;
    if (!Rules.bBrain) { return; }
    const auto Cm = [](const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; };
    const double BodyCm = Cm(Content.Parameters.CollisionRadiusCm);
    const double FlightSpeed = Rules.bProjectile ? Rules.ProjectileSpeedCmPerSec : 1400.;
    const FVector Foot(OwnFoot.X, OwnFoot.Y, 0);
    // Along / across a ray from Origin on Heading: whether Foot lies within Length and HalfWidth of it, and how far along.
    const auto OnRay = [&Foot](const FVector& Origin, const FVector& Heading, double Length, double HalfWidth, double& OutAlong)
    {
        const FVector From(Origin.X, Origin.Y, 0);
        const FVector Way = Heading.GetSafeNormal2D();
        OutAlong = FVector::DotProduct(Foot - From, Way);
        const double Across = FMath::Abs(FVector::CrossProduct(Way, Foot - From).Z);
        return OutAlong >= -HalfWidth && OutAlong <= Length + HalfWidth && Across <= HalfWidth;
    };
    for (const FLDObservedUnitView& Unit : View.Units)
    {
        if (Unit.Kind != ELDObservedUnitKind::Contender || Unit.ContenderId == OwnContender || Unit.bRestDummy) { continue; }
        if (Unit.ActionCue == ELDObservedActionCue::None || Unit.ActionCueImpactDelayMs <= Unit.ActionCueAgeMs) { continue; }
        const int64 StartMs = View.SampledAtAuthorityMs - int64(Unit.ActionCueAgeMs);
        const int64 WindupLeftMs = int64(Unit.ActionCueImpactDelayMs) - int64(Unit.ActionCueAgeMs);
        FLDOpponentDuelThreat Threat;
        Threat.Handle = FGuid(Unit.Handle.A ^ uint32(StartMs), Unit.Handle.B ^ uint32(uint64(StartMs) >> 32),
            Unit.Handle.C ^ (uint32(Unit.ActionCue) << 8 | Unit.ActionAbility), Unit.Handle.D ^ 0x5d0e1u);
        Threat.OriginCm = Unit.FeetCm;
        Threat.Heading = FRotator(0, double(Unit.Facing) * 360. / 65536., 0).Vector();
        Threat.StartAtMs = StartMs;
        Threat.ImpactInMs = WindupLeftMs;
        const double Gap = FVector::Dist2D(Foot, Unit.FeetCm);
        if (Unit.ActionCue == ELDObservedActionCue::Attack)
        {
            Threat.Kind = ELDOpponentDuelThreatKind::Basic;
            Threat.ReachCm = Cm(Content.Parameters.AttackRangeCm.Base) + (Rules.bBasicReach ? Rules.BasicSlackCm : 0.) + BodyCm;
            Threat.bHeavy = Unit.ActionComboStep >= 3;
            if (Gap > Threat.ReachCm) { continue; }
            Out.Add(Threat);
            continue;
        }
        const FLDObservedCastView& Cast = Unit.ActionCast;
        if (Cast.Delivery == 0) { continue; }
        const ELDDemoTargetMode Mode = static_cast<ELDDemoTargetMode>(Cast.Delivery - 1);
        const double Reach = double(Cast.ReachCm);
        const double Width = double(Cast.WidthCm) + BodyCm;
        Threat.bHeavy = (Unit.CueFlags & LDObservation::CommitWindup) != 0;
        Threat.Ability = Unit.ActionAbility;
        double Along = 0;
        switch (Mode)
        {
        case ELDDemoTargetMode::Unit:
            // A lock-on in a duel is on the one rival in the ring: it lands unless the own body leaves its reach and slack.
            Threat.Kind = ELDOpponentDuelThreatKind::Lock;
            Threat.ReachCm = Reach + (Rules.bLock ? Rules.LockSlackCm : 0.) + BodyCm;
            if (Gap > Threat.ReachCm) { continue; }
            break;
        case ELDDemoTargetMode::DirectionProjectile:
            Threat.Kind = ELDOpponentDuelThreatKind::Flight;
            Threat.ReachCm = Reach;
            Threat.WidthCm = Width;
            if (!OnRay(Unit.FeetCm, Threat.Heading, Reach, Width, Along)) { continue; }
            Threat.ImpactInMs += int64(FMath::Max(Along, 0.) / FlightSpeed * 1000.);
            break;
        case ELDDemoTargetMode::DirectionLine:
            Threat.Kind = ELDOpponentDuelThreatKind::Line;
            Threat.ReachCm = Reach;
            Threat.WidthCm = Width;
            if (!OnRay(Unit.FeetCm, Threat.Heading, Reach, Width, Along)) { continue; }
            break;
        case ELDDemoTargetMode::Self:
            // A self area around the caster.
            Threat.Kind = ELDOpponentDuelThreatKind::Lock;
            Threat.ReachCm = Reach + BodyCm;
            if (!(Reach > 0) || Gap > Threat.ReachCm) { continue; }
            break;
        default:
            // Cones are read as warnings (ReadCastWarnings); a ground throw's landing is known only from its release on.
            continue;
        }
        Out.Add(Threat);
    }
    // A skill flight on its way toward the own body.
    for (const FLDObservedProjectileView& Seen : View.Projectiles)
    {
        if (Seen.bOwn || Seen.WarningRemainingMs != 0 || (Seen.FlightVisual & LDObservation::OngoingSkillFlight) == 0
            || (Seen.FlightVisual & LDObservation::ReturningSkillFlight) != 0) { continue; }
        FLDOpponentDuelThreat Threat;
        Threat.Kind = ELDOpponentDuelThreatKind::Flight;
        Threat.Handle = Seen.Handle;
        Threat.OriginCm = Seen.PositionCm;
        Threat.Heading = FRotator(0, double(Seen.Heading) * 360. / 65536., 0).Vector();
        Threat.ReachCm = 1500.;
        Threat.WidthCm = FMath::Max<double>(Seen.RadiusCm, 0.) + BodyCm;
        double Along = 0;
        if (!OnRay(Seen.PositionCm, Threat.Heading, Threat.ReachCm, Threat.WidthCm, Along) || Along < 0) { continue; }
        Threat.ImpactInMs = int64(Along / FlightSpeed * 1000.);
        Out.Add(Threat);
    }
    // The pending warnings on the own foot (ground throws, traps, cones).
    for (const FLDOpponentWarning& Warning : Warnings)
    {
        if (!LDOpponentPolicy::WarningCovers(Warning, OwnFoot)) { continue; }
        FLDOpponentDuelThreat Threat;
        Threat.Kind = ELDOpponentDuelThreatKind::Area;
        Threat.Handle = Warning.Handle;
        Threat.OriginCm = Warning.CentreCm;
        Threat.Heading = Warning.Heading;
        Threat.ImpactInMs = Warning.RemainingMs;
        Threat.Warning = Warning;
        Out.Add(Threat);
    }
}

void ReadRecoveryOrbs(const FLDWorldView& View, FName Surface, TArray<FLDOpponentPOI>& InOut)
{
    if (Surface.IsNone()) { return; }
    for (const FLDObservedRecoveryOrb& Orb : View.RecoveryOrbs)
    {
        // Phase 2D: a point orb (属性回血球) is a place of its own kind; runes are not walked to.
        const bool bPoint = Orb.Kind == ELDFieldPickupKind::PointOrb;
        if (Orb.Kind != ELDFieldPickupKind::Recovery && !bPoint) { continue; }
        FLDOpponentPOI& Place = InOut.AddDefaulted_GetRef();
        Place.Id = FName(*FString::Printf(TEXT("%s_orb_%llu"), bPoint ? TEXT("point") : TEXT("recovery"), Orb.Serial));
        Place.Kind = bPoint ? ELDOpponentPOIKind::PointOrb : ELDOpponentPOIKind::RecoveryOrb;
        Place.SurfaceId = Surface;
        Place.FootCm = Orb.PositionCm;
    }
}

bool ReadObservedUnits(const FLDWorldView& View, uint32 MatchGeneration, const FLDDemoContentSnapshot& Catalog,
    TArray<FLDOpponentUnit>& Out, FString& Error)
{
    using namespace Detail;
    Out.Reset();
    if (!LDObservation::ValidateView(View, Error)) { return false; }
    if (!MatchGeneration || View.MatchGeneration != MatchGeneration)
    {
        return Fail(Error, TEXT("The observation frame belongs to another match."));
    }
    for (const auto& Unit : View.Units)
    {
        // Phase 2B: a rest sandbag (弹簧假人) is no one to fight, train on or avoid.
        if (Unit.bRestDummy) { continue; }
        FLDOpponentUnit Mapped;
        Mapped.Handle = Unit.Handle;
        Mapped.Epoch = Unit.ObservationEpoch;
        Mapped.FootCm = Unit.FeetCm;
        Mapped.bPeddler = Unit.bPeddler;
        // P4-B 脱战保护: a parked reconnecting contender can be neither targeted nor hurt.
        Mapped.bProtected |= (Unit.CueFlags & LDObservation::Reconnecting) != 0;
        Mapped.bDuelStance = (Unit.CueFlags & LDObservation::ReflectWindow) != 0;
        Mapped.bDuelOpen = (Unit.CueFlags & LDObservation::DuelOpen) != 0;
        Mapped.bShoved = (Unit.CueFlags & LDObservation::Shoved) != 0;
        if (Unit.ActionCast.Delivery != 0 && Unit.ActionCueImpactDelayMs > Unit.ActionCueAgeMs)
        {
            Mapped.DuelCast = Unit.ActionAbility;
            Mapped.DuelCastLeftMs = int64(Unit.ActionCueImpactDelayMs) - int64(Unit.ActionCueAgeMs);
        }
        if (Unit.AuthorizedFieldMask & LDObservation::Health)
        {
            Mapped.HpP2 = Unit.Health.CurrentP2;
            Mapped.MaxHpP2 = Unit.Health.MaxP2;
        }
        if (Unit.AuthorizedFieldMask & LDObservation::Statuses)
        {
            for (const auto& Status : Unit.Statuses)
            {
                Mapped.bReturning |= Status.StatusId == uint8(ELDDemoStatusId::CampReturning);
                Mapped.bProtected |= Status.StatusId == uint8(ELDDemoStatusId::RespawnProtection);
                Mapped.bDuelControlled |= Status.StatusId == uint8(ELDDemoStatusId::Stun) || Status.StatusId == uint8(ELDDemoStatusId::Root);
                // Spec §13: the AI reads a visible enemy's element from its public statuses.
                switch (static_cast<ELDDemoStatusId>(Status.StatusId))
                {
                case ELDDemoStatusId::Burn: Mapped.HeldElement = 1; break;
                case ELDDemoStatusId::Wet: Mapped.HeldElement = 2; break;
                case ELDDemoStatusId::Electrified: Mapped.HeldElement = 3; break;
                case ELDDemoStatusId::Chilled: Mapped.HeldElement = 4; break;
                case ELDDemoStatusId::Rotten: Mapped.HeldElement = 5; break;
                default: break;
                }
            }
        }
        if (Unit.Kind == ELDObservedUnitKind::Contender)
        {
            Mapped.Kind = ELDOpponentUnitKind::Contender;
            Mapped.ContenderId = Unit.ContenderId;
        }
        else
        {
            Mapped.Kind = ELDOpponentUnitKind::CampMember;
            const auto* Monster = Catalog.Get().Monsters.FindByPredicate([&Unit](const FLDDemoMonsterDefinition& Definition)
            { return Definition.NativeId == Unit.CreatureId; });
            if (!Monster)
            {
                Out.Reset();
                return Fail(Error, TEXT("An observed camp member references an unknown public creature."));
            }
            Mapped.MonsterId = Monster->Id;
        }
        Out.Add(MoveTemp(Mapped));
    }
    Error.Reset();
    return true;
}

bool ReadOwnBuild(const FLDProgressionView& Progression, const TArray<FLDDemoStatBonus>& CardGrowth,
    const FLDDemoContentSnapshot& Catalog, FLDOpponentSelf& Out, FString& Error, FOwnProjectionCache* Cache)
{
    using namespace Detail;
    if (!Progression.bValid || Progression.Level == 0)
    {
        return Fail(Error, TEXT("The own progression view must be a valid publication of this match."));
    }
    Out.Actives.Reset();
    TArray<FName> NonAttack;
    Out.StatPoints.Reset();
    Out.Cards.Reset();
    Out.CardOffer.Reset();
    Out.CardCapacity = Progression.CardCapacity;
    for (const FLDActiveSlotView& Active : Progression.Actives)
    {
        if (Active.Slot > 2 || Active.DefinitionId.IsNone()) { return Fail(Error, TEXT("An own active is outside the Q/W/E slots.")); }
        Out.Actives.Add({CanonicalId(Active.DefinitionId), Active.Slot, Active.bNonAttack});
        if (Active.bNonAttack) { NonAttack.Add(Active.DefinitionId); }
    }
    TArray<FLDStatPointsValue> Points;
    for (const FLDStatPointsView& Stat : Progression.StatPoints)
    {
        Out.StatPoints.Add({CanonicalId(Stat.StatId), Stat.Points});
        if (Stat.Points > 0) { Points.Emplace(CanonicalId(Stat.StatId), Stat.Points); }
    }
    // Owned cards; the installed ones also feed the own attribute projection.
    TArray<FLDInstalledCardValue> Installed;
    for (const FLDCardInstanceView& Owned : Progression.Cards)
    {
        if (Owned.DefinitionId.IsNone() || Owned.Serial == 0) { return Fail(Error, TEXT("An own card has no definition or serial.")); }
        FLDOpponentCard& Card = Out.Cards.AddDefaulted_GetRef();
        Card.Serial = Owned.Serial;
        Card.DefinitionId = CanonicalId(Owned.DefinitionId);
        if (!Owned.IsInstalled()) { continue; }
        Card.TargetKind = Owned.Target.Kind;
        Card.TargetActive = Owned.Target.Active.IsNone() ? FString() : CanonicalId(Owned.Target.Active);
        Card.Element = Owned.Target.Element;
        FLDInstalledCardValue& Value = Installed.AddDefaulted_GetRef();
        Value.CardId = Owned.DefinitionId;
        Value.Serial = Owned.Serial;
        Value.TargetKind = Owned.Target.Kind;
        Value.Active = Owned.Target.Active;
        Value.Element = Owned.Target.Element;
    }
    if (Progression.bHasCardOffer)
    {
        FLDOpponentCardOffer Offer;
        Offer.OfferId = Progression.CardOffer.OfferId;
        Offer.OfferRevision = Progression.CardOffer.OfferRevision;
        for (const FName& Option : Progression.CardOffer.Options) { Offer.Options.Add(CanonicalId(Option)); }
        if (Offer.Options.IsEmpty()) { return Fail(Error, TEXT("The own card offer has no option.")); }
        Out.CardOffer = MoveTemp(Offer);
    }
    FLDAttributeBuildValues Values(Progression.Level, MoveTemp(Points));
    Values.Cards = MoveTemp(Installed);
    Values.NonAttackActives = MoveTemp(NonAttack);
    Values.CardGrowth = CardGrowth;
    if (Cache && Cache->Catalog == &Catalog && Cache->Values.IsSet() && Detail::SameProjectionInputs(*Cache->Values, Values))
    {
        Out.Attributes = Cache->Final;
    }
    else
    {
        const auto Projection = [&]()
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDAI_Project);
            return LDAttributeProjection::Project(Values, Catalog);
        }();
        if (!Projection.IsSuccess()) { return Fail(Error, Projection.Error.Message); }
        Out.Attributes = Projection.Value->Final;
        if (Cache)
        {
            Cache->Catalog = &Catalog;
            Cache->Values = MoveTemp(Values);
            Cache->Final = Out.Attributes;
        }
    }
    Out.BuildRevision = Progression.BuildRevision;
    Out.Level = Progression.Level;
    Out.UnspentPoints = Progression.UnspentPoints;
    Out.Shop = Progression.Shop;
    Error.Reset();
    return true;
}

bool ReadOwnCombat(const FLDCombatOwnerView& Combat, int64 NowMs, FLDOpponentSelf& Out, FString& Error)
{
    using namespace Detail;
    if (!Combat.bHasBody || Combat.MaxHPP2 <= 0 || Combat.HPP2 < 0 || Combat.HPP2 > Combat.MaxHPP2
        || Combat.MomentumP2 < 0 || Combat.MaxMomentumP2 < 0 || Combat.MomentumP2 > Combat.MaxMomentumP2)
    {
        return Fail(Error, TEXT("The own combat view has no consistent living body."));
    }
    Out.HpP2 = Combat.HPP2;
    Out.MaxHpP2 = Combat.MaxHPP2;
    Out.MomentumP2 = Combat.MomentumP2;
    Out.MaxMomentumP2 = Combat.MaxMomentumP2;
    Out.EmpowerThresholdP2 = Combat.bEmpowerEnabled ? Combat.EmpowerThresholdP2 : 0;
    Out.EmpowerHost = Combat.bEmpowerEnabled ? Combat.EmpowerHost : ELDCombatEntry::None;
    Out.BasicReadyAtMs = Combat.NextAttackAtMs;
    Out.MoveBlockedUntilMs = 0;
    Out.bChanneling = Combat.Cues.bActing && !Combat.Cues.bActingBasic && Combat.ActionPhase == ELDCombatPhase::Finished;
    int64 SilencedUntilMs = 0;
    for (const auto& Status : Combat.Statuses)
    {
        // Root and Stun both hold the body in place; the policy plans no movement until they end.
        if (Status.StatusId == uint8(ELDDemoStatusId::Root) || Status.StatusId == uint8(ELDDemoStatusId::Stun))
        { Out.MoveBlockedUntilMs = FMath::Max(Out.MoveBlockedUntilMs, Status.ExpiresAtMs); }
        // #147: a silence keeps the learned Q/W unready until it ends; the dash stays available.
        if (Status.StatusId == uint8(ELDDemoStatusId::Silence)) { SilencedUntilMs = FMath::Max(SilencedUntilMs, Status.ExpiresAtMs); }
    }
    // Rooted without a timed status still blocks movement now; the policy never assumes it has ended.
    if (Combat.bRooted && Out.MoveBlockedUntilMs <= NowMs) { Out.MoveBlockedUntilMs = NowMs + 1; }
    Out.Sources.Reset();
    for (const auto& Entry : Combat.Entries)
    {
        ELDOpponentSourceSlot Slot;
        if (!SourceSlot(Entry.Entry, Slot) || Entry.DefinitionId.IsNone()) { continue; }
        const bool bActiveSource = Entry.SourceKind == ELDCombatSourceKind::Learned || Entry.SourceKind == ELDCombatSourceKind::Innate;
        if (!bActiveSource) { continue; }
        FLDOpponentSource Source;
        Source.Slot = Slot;
        Source.DefinitionId = CanonicalId(Entry.DefinitionId);
        // Ready while a charge is (a single-charge skill: at its track end).
        const bool bCharged = LDCombatSourceRules::ChargesReady(Entry.ReadyAtMs, NowMs, Entry.Charges, Entry.CooldownMs) > 0;
        const bool bSilenced = Entry.SourceKind == ELDCombatSourceKind::Learned && SilencedUntilMs > NowMs;
        Source.bReady = Entry.Unavailable == ELDCombatReject::None && bCharged && !bSilenced;
        // The view keeps a cooling learned skill pressable inside its blink_back window.
        Source.bBlinkBack = Entry.SourceKind == ELDCombatSourceKind::Learned && Entry.Unavailable == ELDCombatReject::None
            && !bCharged && !bSilenced;
        Source.RangeCm = Entry.RangeCm;
        // The price the authority would take now (ALDCombatDirector::EffectiveMomentumCostP2: 脑子转得快's cut included), the one
        // every affordability check of the policy reads.
        Source.MomentumCostP2 = Entry.MomentumCostP2;
        Out.Sources.Add(MoveTemp(Source));
    }
    Error.Reset();
    return true;
}

ELDOpponentOrderStatus OrderStatus(ELDOrderStatus Status)
{
    switch (Status)
    {
    case ELDOrderStatus::Queued: return ELDOpponentOrderStatus::Pending;
    case ELDOrderStatus::Activated:
    case ELDOrderStatus::Progress: return ELDOpponentOrderStatus::Active;
    case ELDOrderStatus::Completed: return ELDOpponentOrderStatus::Completed;
    case ELDOrderStatus::Cancelled: return ELDOpponentOrderStatus::Cancelled;
    default: return ELDOpponentOrderStatus::Failed;
    }
}

FString CanonicalId(FName Id)
{
    return Id.IsNone() ? FString() : Id.ToString().ToLower();
}
}
