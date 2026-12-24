#include "Vision/LDWorldViewRelay.h"
#include "Character/LDMechanicFeel.h"
#include "Net/UnrealNetwork.h"
#include "Audio/LDAudioSubsystem.h"
#include "Audio/LDAudioFeel.h"
#include "UI/LDBroadcastStyle.h"
#include "World/LDRecoveryOrbMarker.h"
#include "Art/LDArtSubsystem.h"
#include "Art/LDArtCatalog.h"
#include "Art/LDLocalArt.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Character/LDImpactFx.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEmitterInstance.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDCombatElements.h"
#include "Vision/LDFogDistanceField.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Misc/App.h"
#include "Core/LDLog.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDModelPicking.h"
#include "Character/LDBodyPuppet.h"
#include "Character/LDFlightTrailComponent.h"
#include "Vision/LDTetherRope.h"
#include "Vision/LDThrownProps.h"
#include "Character/LDCharacter.h"
#include "Character/LDCameraSettings.h"
#include "Components/CapsuleComponent.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "World/LDCaptureMarker.h"
#include "UI/LDAimDecals.h"
#include "UI/LDHUDNext.h"
#include "UI/LDHUD.h"
#include "Components/DecalComponent.h"
#include "UObject/UObjectIterator.h"
#include "Navigation/LDNavigationComponent.h"
#include "Framework/LDDemoEntry.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Region/LDMapRegistry.h"
#include "Vision/LDVisionDirector.h"
#include "Region/LDMapGeometry.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/Level.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "SceneView.h"
#include "RenderingThread.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"

static_assert(LDObservedPresentation::HistorySamples * ALDVisionDirector::PublishPeriodMs
    >= LDObservedPresentation::MaxDelaySeconds * 1000 + 2 * ALDVisionDirector::PublishPeriodMs,
    "A proxy history must span the longest presentation delay plus two publish intervals.");

struct FLDLocalGroundFog
{
    FLDSightGeometry Sight;
    FLDWorldRevision BuildRevision;
    FLDSightGeometry::FCoverageScan Pending;
    TWeakObjectPtr<const ALDCharacter> Pawn;
    uint32 Match = 0;
    uint32 Life = 0;
    bool bScanning = false;
    double NextScanAt = 0.;
    FVector Source = FVector::ZeroVector;
    TArray<uint8> OwnCoverage;
    TArray<uint8> DisplayCoverage;
};

namespace
{
bool IsObservedFlight(ELDObservedProjectileLook Look)
{
    return Look==ELDObservedProjectileLook::Chalk || Look==ELDObservedProjectileLook::Sock
        || Look==ELDObservedProjectileLook::ChalkReturn || Look==ELDObservedProjectileLook::SockReturn
        || Look==ELDObservedProjectileLook::FistWind || Look==ELDObservedProjectileLook::SkillProjectile;
}

bool IsObservedReturn(ELDObservedProjectileLook Look)
{
    return Look==ELDObservedProjectileLook::ChalkReturn || Look==ELDObservedProjectileLook::SockReturn;
}

bool IsObservedArea(ELDObservedProjectileLook Look)
{
    return Look==ELDObservedProjectileLook::AreaPlain || Look==ELDObservedProjectileLook::AreaMagic
        || Look==ELDObservedProjectileLook::AreaFire || Look==ELDObservedProjectileLook::AreaWater
        || Look==ELDObservedProjectileLook::AreaElectric || Look==ELDObservedProjectileLook::AreaChill
        || Look==ELDObservedProjectileLook::AreaRot || Look==ELDObservedProjectileLook::SlipperDrop
        || Look==ELDObservedProjectileLook::ShardBurst || Look==ELDObservedProjectileLook::CreationBurst;
}

// A zone a skill leaves on the ground (LDCombatObservation's zones and a hit's release areas), apart from a creation's burst.
bool IsObservedZone(ELDObservedProjectileLook Look)
{
    return Look==ELDObservedProjectileLook::AreaPlain || Look==ELDObservedProjectileLook::AreaMagic
        || Look==ELDObservedProjectileLook::AreaFire || Look==ELDObservedProjectileLook::AreaWater
        || Look==ELDObservedProjectileLook::AreaElectric || Look==ELDObservedProjectileLook::AreaChill
        || Look==ELDObservedProjectileLook::AreaRot;
}

bool UsesSlateIndicator(ELDObservedProjectileLook Look)
{
    using ELook = ELDObservedProjectileLook;
    return Look == ELook::BookShadow || Look == ELook::SlipperDrop || Look == ELook::Road
        || Look == ELook::LineWarning || Look == ELook::ConeWarning || Look == ELook::CordonTape;
}

FLinearColor ObservedEffectColor(ELDObservedProjectileLook Look)
{
    switch (Look)
    {
    case ELDObservedProjectileLook::Chalk:
    case ELDObservedProjectileLook::ChalkReturn: return FLinearColor(.95f,.95f,.9f);
    case ELDObservedProjectileLook::Sock:
    case ELDObservedProjectileLook::SockReturn: return FLinearColor(.86f,.88f,.76f);
    case ELDObservedProjectileLook::FistWind: return FLinearColor(1.f,.42f,.18f);
    case ELDObservedProjectileLook::SlipperDrop: return FLinearColor(.25f,.95f,1.f);
    case ELDObservedProjectileLook::CordonTape: return FLinearColor(1.f,.84f,.08f);
    case ELDObservedProjectileLook::ShardBurst: return FLinearColor(.2f,.92f,1.f);
    case ELDObservedProjectileLook::CreationBurst: return FLinearColor(.95f,.55f,.2f);
    case ELDObservedProjectileLook::AreaMagic: return FLinearColor(.65f,.2f,1.f);
    case ELDObservedProjectileLook::AreaFire: return FLinearColor(1.f,.18f,.015f);
    case ELDObservedProjectileLook::AreaWater: return FLinearColor(.02f,.62f,1.f);
    case ELDObservedProjectileLook::AreaElectric: return FLinearColor(1.f,.78f,.02f);
    case ELDObservedProjectileLook::AreaChill: return FLinearColor(.55f,.85f,1.f);
    case ELDObservedProjectileLook::AreaRot: return FLinearColor(.55f,.75f,.2f);
    case ELDObservedProjectileLook::AreaPlain: return FLinearColor(.95f,.48f,.12f);
    case ELDObservedProjectileLook::Road: return FLinearColor(1.f,.68f,.08f);
    case ELDObservedProjectileLook::Bag:
    case ELDObservedProjectileLook::BagWall: return FLinearColor(.5f,.32f,.14f);
    case ELDObservedProjectileLook::ConeWarning:
    case ELDObservedProjectileLook::LineWarning: return FLinearColor(1.f,.24f,.08f);
    case ELDObservedProjectileLook::FlyerArming:
    case ELDObservedProjectileLook::FlyerArmed: return FLinearColor(.9f,.88f,.8f);
    case ELDObservedProjectileLook::BookShadow: return FLinearColor(.62f,.23f,.13f);
    case ELDObservedProjectileLook::SpeechCone: return FLinearColor(1.f,.38f,.16f);
    default: return FLinearColor(.92f,.9f,.98f);
    }
}
}

bool FLDObservedCatalog::Build(const FLDDemoContentSnapshot& Content, FString& Error)
{
    *this = FLDObservedCatalog();
    const FLDDemoContentDefinitions& Definitions = Content.Get();
    const auto& Radius = Definitions.Parameters.CampClearOrbRadiusCm;
    RecoveryPackRadiusCm = Radius.Denominator > 0 ? double(Radius.Numerator) / double(Radius.Denominator) : 0.;
    if (Definitions.Progression.MaxLevel < 1 || Definitions.Progression.MaxLevel > MAX_uint8)
    {
        Error = TEXT("Observed level validation requires the approved progression maximum.");
        return false;
    }
    MaxLevel = uint8(Definitions.Progression.MaxLevel);
    for (const FLDDemoMonsterDefinition& Monster : Definitions.Monsters)
    {
        Creatures.Add(Monster.NativeId);
        if (Monster.Tier == ELDDemoCampTier::Boss) { BossCreatures.Add(Monster.NativeId); }
    }
    for (const FLDDemoAbilityDefinition& Ability : Definitions.Abilities) { Abilities.Add(Ability.NativeId); }
    Error.Reset();
    return true;
}

bool FLDObservedCatalog::Accepts(const FLDObservedUnitView& Unit, FString& Error) const
{
    if ((Unit.AuthorizedFieldMask & LDObservation::Level) && (Unit.Level < 1 || Unit.Level > MaxLevel))
    {
        Error = TEXT("Observed level is outside the approved progression range.");
        return false;
    }
    if (Unit.ActionAbility != 0 && !Abilities.Contains(Unit.ActionAbility))
    {
        Error = TEXT("Observed cast source is not an approved public definition.");
        return false;
    }
    for (int32 Slot = 0; Slot < 3; ++Slot)
    {
        if (Unit.Actives.Abilities[Slot] != 0 && !Abilities.Contains(Unit.Actives.Abilities[Slot]))
        {
            Error = TEXT("Observed Q/W/E active is not an approved active ability.");
            return false;
        }
    }
    if (Unit.Kind == ELDObservedUnitKind::CampMember && !Creatures.Contains(Unit.CreatureId))
    {
        Error = TEXT("Observed creature is not an approved public definition.");
        return false;
    }
    Error.Reset();
    return true;
}

bool FLDObservedFrameReceiver::Advance(uint32 InMatch, uint32 InGeneration, uint32 InRevision, TArray<FLDObservedClear>& Cleared)
{
    const bool bNewer = InMatch > Match
        || (InMatch == Match && (InGeneration > Generation || (InGeneration == Generation && InRevision > Revision)));
    if (!bNewer) { return false; }
    if (InMatch != Match || InGeneration != Generation)
    {
        ClearUnits(Match != 0 && InMatch != Match ? ELDObservedClearReason::MatchReset : ELDObservedClearReason::ObserverReset, Cleared);
        Frame = FLDWorldView();
        if (Status == ELDObservedViewStatus::Current) { Status = ELDObservedViewStatus::Stale; }
        LastTermination = 0;
    }
    Match = InMatch;
    Generation = InGeneration;
    Revision = InRevision;
    return true;
}

void FLDObservedFrameReceiver::ClearUnits(ELDObservedClearReason Reason, TArray<FLDObservedClear>& Cleared)
{
    for (const FLDObservedUnitView& Unit : Frame.Units)
    {
        FLDObservedClear Clear;
        Clear.Handle = Unit.Handle;
        Clear.ObservationEpoch = Unit.ObservationEpoch;
        Clear.Reason = Reason;
        Cleared.Add(Clear);
    }
    Frame.Units.Reset();
    // Flights are presentation only: they have no epoch or clear record, they simply stop being drawn.
    Frame.Projectiles.Reset();
}

void FLDObservedFrameReceiver::ApplyTermination(const FLDObservedUnitTermination& Termination, TArray<FLDObservedClear>& Cleared)
{
    const int32 Index = Frame.Units.IndexOfByPredicate([&Termination](const FLDObservedUnitView& Unit)
    { return Unit.Handle == Termination.Handle && Unit.ObservationEpoch == Termination.ObservationEpoch; });
    if (Index == INDEX_NONE) { return; }
    FLDObservedClear Clear;
    Clear.Handle = Termination.Handle;
    Clear.ObservationEpoch = Termination.ObservationEpoch;
    Clear.Reason = ELDObservedClearReason::ObservedDeath;
    Clear.Reaction = Termination.RecentReaction;
    Clear.ReactionElement = Termination.RecentReactionElement;
    Clear.ReactionAgeSeconds = float(Termination.RecentReactionAgeMs) / 1000.f;
    Clear.ReactionAtServerSec = double(Termination.OccurredAtServerMs - Termination.RecentReactionAgeMs) / 1000.;
    Cleared.Add(Clear);
    Frame.Units.RemoveAt(Index);
}

FLDObservedFrameReceiver::EResult FLDObservedFrameReceiver::AcceptFull(const FLDWorldView& View, const FLDWorldRevision& ExpectedWorld,
    const FLDObservedCatalog& Catalog, double NowSeconds, TArray<FLDObservedClear>& Cleared, FString& Error)
{
    if (!LDObservation::ValidateView(View, Error)) { return EResult::Rejected; }
    if (!ExpectedWorld.IsValid() || View.WorldMapId != ExpectedWorld.MapId
        || View.WorldLayoutRevision != ExpectedWorld.LayoutRevision || View.WorldGeometryRevision != ExpectedWorld.GeometryRevision)
    {
        Error = TEXT("The observation frame belongs to a different world revision.");
        return EResult::Rejected;
    }
    for (const FLDObservedUnitView& Unit : View.Units)
    {
        if (!Catalog.Accepts(Unit, Error)) { return EResult::Rejected; }
    }
    if (!Advance(View.MatchGeneration, View.Generation, View.Revision, Cleared)) { return EResult::Stale; }
    for (const FLDObservedUnitTermination& Termination : View.RecentTerminations)
    {
        if (Termination.TerminationSequence <= LastTermination) { continue; }
        ApplyTermination(Termination, Cleared);
        LastTermination = Termination.TerminationSequence;
    }
    for (const FLDObservedUnitView& Previous : Frame.Units)
    {
        if (View.Units.ContainsByPredicate([&Previous](const FLDObservedUnitView& Unit)
            { return Unit.Handle == Previous.Handle && Unit.ObservationEpoch == Previous.ObservationEpoch; })) { continue; }
        FLDObservedClear Clear;
        Clear.Handle = Previous.Handle;
        Clear.ObservationEpoch = Previous.ObservationEpoch;
        Clear.Reason = ELDObservedClearReason::FullSetRemoved;
        Cleared.Add(Clear);
    }
    Frame = View;
    Status = ELDObservedViewStatus::Current;
    LastFullAt = NowSeconds;
    ++Serial;
    Error.Reset();
    return EResult::Applied;
}

FLDObservedFrameReceiver::EResult FLDObservedFrameReceiver::AcceptConceal(const FLDObservedConceal& Notice,
    TArray<FLDObservedClear>& Cleared, FString& Error)
{
    if (!LDObservation::ValidateConceal(Notice, Error)) { return EResult::Rejected; }
    if (!Advance(Notice.MatchGeneration, Notice.Generation, Notice.Revision, Cleared)) { return EResult::Stale; }
    for (const FGuid& Handle : Notice.Removed)
    {
        Frame.Projectiles.RemoveAll([&Handle](const FLDObservedProjectileView& Projectile) { return Projectile.Handle == Handle; });
        const int32 Index = Frame.Units.IndexOfByPredicate([&Handle](const FLDObservedUnitView& Unit) { return Unit.Handle == Handle; });
        if (Index == INDEX_NONE) { continue; }
        FLDObservedClear Clear;
        Clear.Handle = Handle;
        Clear.ObservationEpoch = Frame.Units[Index].ObservationEpoch;
        Clear.Reason = ELDObservedClearReason::Conceal;
        Cleared.Add(Clear);
        Frame.Units.RemoveAt(Index);
    }
    ++Serial;
    Error.Reset();
    return EResult::Applied;
}

FLDObservedFrameReceiver::EResult FLDObservedFrameReceiver::AcceptTermination(const FLDObservedTerminationNotice& Notice,
    TArray<FLDObservedClear>& Cleared, FString& Error)
{
    if (!LDObservation::ValidateNotice(Notice, Error)) { return EResult::Rejected; }
    const FLDObservedUnitTermination& Termination = Notice.Termination;
    if (Notice.MatchGeneration == Match && Termination.Generation == Generation && Termination.TerminationSequence <= LastTermination)
    { return EResult::Stale; }
    if (!Advance(Notice.MatchGeneration, Termination.Generation, Notice.Revision, Cleared)) { return EResult::Stale; }
    ApplyTermination(Termination, Cleared);
    LastTermination = FMath::Max(LastTermination, Termination.TerminationSequence);
    Frame.RecentTerminations.Add(Termination);
    if (Frame.RecentTerminations.Num() > LDObservation::MaxTerminations) { Frame.RecentTerminations.RemoveAt(0); }
    ++Serial;
    Error.Reset();
    return EResult::Applied;
}

bool FLDObservedFrameReceiver::Tick(double NowSeconds, TArray<FLDObservedClear>& Cleared)
{
    if (Status != ELDObservedViewStatus::Current || LastFullAt < 0 || NowSeconds - LastFullAt <= StaleAfter) { return false; }
    // Never extrapolate a hidden or late unit; no LastSeen record survives the timeout.
    ClearUnits(ELDObservedClearReason::Timeout, Cleared);
    Frame.Footprint.CurrentBits.Reset();
    Status = ELDObservedViewStatus::Stale;
    ++Serial;
    return true;
}

void FLDObservedFrameReceiver::Reset(ELDObservedClearReason Reason, TArray<FLDObservedClear>& Cleared)
{
    ClearUnits(Reason, Cleared);
    Frame = FLDWorldView();
    Status = ELDObservedViewStatus::Unavailable;
    LastFullAt = -1;
    ++Serial;
}

FLDObservedFrameRead FLDObservedFrameReceiver::Read() const
{
    FLDObservedFrameRead Out;
    Out.Frame = Status == ELDObservedViewStatus::Unavailable ? nullptr : &Frame;
    Out.Status = Status;
    Out.LocalSerial = Serial;
    return Out;
}

bool FLDObservedFrameReceiver::FindUnit(const FGuid& Handle, uint32 ObservationEpoch, FLDObservedUnitView& Out) const
{
    if (Status != ELDObservedViewStatus::Current) { return false; }
    const FLDObservedUnitView* Unit = Frame.Units.FindByPredicate([&Handle, ObservationEpoch](const FLDObservedUnitView& Candidate)
    { return Candidate.Handle == Handle && Candidate.ObservationEpoch == ObservationEpoch; });
    if (!Unit) { return false; }
    Out = *Unit;
    return true;
}
LDObservedPresentation::FPose LDObservedPresentation::Sample(TConstArrayView<FPoint> Points, double At)
{
    FPose Pose;
    if (Points.IsEmpty()) { return Pose; }
    for (int32 Index = 0; Index < Points.Num() && Points[Index].At <= At; ++Index) { Pose.Reached = Index; }
    const FPoint& From = Points[FMath::Max(Pose.Reached, 0)];
    Pose.Location = From.Location;
    Pose.Yaw = From.Yaw;
    if (Pose.Reached == INDEX_NONE || Pose.Reached + 1 >= Points.Num()) { return Pose; }
    const FPoint& To = Points[Pose.Reached + 1];
    if (To.bSnap || To.At <= From.At) { return Pose; }
    const double Alpha = FMath::Clamp((At - From.At) / (To.At - From.At), 0.0, 1.0);
    Pose.Location = FMath::Lerp(From.Location, To.Location, Alpha);
    Pose.Yaw = From.Yaw + float(Alpha) * FMath::FindDeltaAngleDegrees(From.Yaw, To.Yaw);
    Pose.Velocity = (To.Location - From.Location) / (To.At - From.At);
    return Pose;
}

LDObservedPresentation::FPose LDObservedPresentation::SampleBody(TConstArrayView<FPoint> Points, double At)
{
    FPose Pose = Sample(Points, At);
    const int32 From = Pose.Reached;
    if (From == INDEX_NONE || From + 1 >= Points.Num() || Points[From + 1].bSnap || Points[From + 1].At <= Points[From].At) { return Pose; }
    const FPoint& P0 = Points[From];
    const FPoint& P1 = Points[From + 1];
    const double H = P1.At - P0.At;
    const FVector Mid = (P1.Location - P0.Location) / H;
    // A neighbouring segment's velocity; the middle one where there is none (first sight, newest sample) or it is a jump.
    const auto Segment = [&Points, &Mid](int32 A, int32 B)
    {
        if (A < 0 || B >= Points.Num() || Points[B].bSnap || Points[B].At <= Points[A].At) { return Mid; }
        return (Points[B].Location - Points[A].Location) / (Points[B].At - Points[A].At);
    };
    const auto Tangent = [](const FVector& Before, const FVector& After, double BeforeSeconds, double AfterSeconds)
    {
        if (FVector::DotProduct(Before, After) <= 0.) { return FVector::ZeroVector; }
        const FVector Mean = (Before * BeforeSeconds + After * AfterSeconds) / (BeforeSeconds + AfterSeconds);
        return Mean.GetClampedToMaxSize(3. * FMath::Min(Before.Size(), After.Size()));
    };
    const double BeforeSeconds = From > 0 ? FMath::Max(P0.At - Points[From - 1].At, UE_SMALL_NUMBER) : H;
    const double AfterSeconds = From + 2 < Points.Num() ? FMath::Max(Points[From + 2].At - P1.At, UE_SMALL_NUMBER) : H;
    const FVector M0 = Tangent(P0.bSnap ? Mid : Segment(From - 1, From), Mid, BeforeSeconds, H);
    const FVector M1 = Tangent(Mid, Segment(From + 1, From + 2), H, AfterSeconds);
    const double T = FMath::Clamp((At - P0.At) / H, 0.0, 1.0);
    const double T2 = T * T, T3 = T2 * T;
    Pose.Location = P0.Location * (2. * T3 - 3. * T2 + 1.) + M0 * (H * (T3 - 2. * T2 + T)) + P1.Location * (3. * T2 - 2. * T3)
        + M1 * (H * (T3 - T2));
    Pose.Velocity = (P0.Location * (6. * T2 - 6. * T) + M0 * (H * (3. * T2 - 4. * T + 1.)) + P1.Location * (6. * T - 6. * T2)
        + M1 * (H * (3. * T2 - 2. * T))) / H;
    return Pose;
}

float LDObservedPresentation::HitAgeSeconds(uint16 AgePlusOneMs, double ElapsedSinceSample)
{
    return AgePlusOneMs ? float(double(AgePlusOneMs - 1) / 1000.0 + FMath::Max(0.0, ElapsedSinceSample)) : -1.f;
}

bool LDObservedPresentation::ImmediateHitAge(const FLDObservedFrameRead& Read, const FLDObservedHitReceipt& Hit,
    double AuthorityNowSeconds, float& OutAgeSeconds)
{
    const FLDWorldView* Frame = Read.Frame;
    if (Read.Status != ELDObservedViewStatus::Current || !Frame || Frame->MatchGeneration != Hit.MatchGeneration
        || Frame->ObserverLife != Hit.ObserverLife || Frame->Generation != Hit.Generation
        || !Hit.Handle.IsValid() || Hit.ObservationEpoch == 0 || !Hit.HitId.IsValid() || Hit.OccurredAtMs <= 0
        || uint8(Hit.HitLook) > uint8(ELDObservedHitLook::Electric)
        || (Hit.HitFlags & ~LDObservation::HitFlagsMask) != 0
        || ((Hit.HitFlags & LDObservation::ShieldBroken) && !(Hit.HitFlags & LDObservation::ShieldAbsorbed))
        || !FMath::IsFinite(AuthorityNowSeconds))
    { return false; }
    if (!Frame->Units.ContainsByPredicate([&Hit](const FLDObservedUnitView& Unit)
        { return Unit.Handle == Hit.Handle && Unit.ObservationEpoch == Hit.ObservationEpoch; }))
    { return false; }
    const double Age = AuthorityNowSeconds - double(Hit.OccurredAtMs) / 1000.0;
    if (Age < -.05 || Age >= (Hit.bIncoming ? AttackerMarkSeconds : .3)) { return false; }
    OutAgeSeconds = float(FMath::Max(Age, 0.0));
    return true;
}

double LDObservedPresentation::TrackOffset(bool bHasOffset, double Offset, double SecondsSinceUpdate, double ArrivalLocalSeconds, double SampledAtServerSeconds)
{
    const double Candidate = ArrivalLocalSeconds - SampledAtServerSeconds;
    if (!bHasOffset || Candidate <= Offset || Candidate - Offset > ReseedSeconds) { return Candidate; }
    return FMath::Min(Candidate, Offset + FMath::Max(0.0, SecondsSinceUpdate) * OffsetGrowthPerSecond);
}

double LDObservedPresentation::TrackLateness(double Envelope, double SecondsSinceUpdate, double Lateness)
{
    const double Late = FMath::IsFinite(Lateness) ? FMath::Max(0.0, Lateness) : 0.0;
    const double Held = FMath::IsFinite(Envelope) ? FMath::Max(0.0, Envelope) : 0.0;
    if (Late >= Held) { return Late; }
    return Late + (Held - Late) * FMath::Exp(-FMath::Max(0.0, SecondsSinceUpdate) / LatenessReleaseSeconds);
}

LDObservedPresentation::FTiming LDObservedPresentation::Timing(double LatenessEnvelope, double PublishIntervalSeconds)
{
    FTiming Out;
    const double Late = FMath::IsFinite(LatenessEnvelope) ? FMath::Max(0.0, LatenessEnvelope) : 0.0;
    const double Interval = FMath::IsFinite(PublishIntervalSeconds) ? FMath::Max(0.0, PublishIntervalSeconds) : 0.0;
    Out.DelaySeconds = FMath::Clamp(Interval + DelayMarginSeconds + Late, MinDelaySeconds, MaxDelaySeconds);
    Out.StaleAfterSeconds = FMath::Max(FLDObservedFrameReceiver::StaleAfterSeconds, Out.DelaySeconds + StaleOverDelaySeconds);
    return Out;
}

double LDObservedPresentation::SlewDelay(double Applied, double Target, double DeltaSeconds)
{
    const double Step = FMath::Max(0.0, DeltaSeconds);
    return Target > Applied ? FMath::Min(Target, Applied + Step * DelayGrowthPerSecond)
        : FMath::Max(Target, Applied - Step * DelayShrinkPerSecond);
}

double LDObservedPresentation::TrackTimeout(double Applied, double Target, double DeltaSeconds)
{
    return Target >= Applied ? Target : FMath::Max(Target, Applied - FMath::Max(0.0, DeltaSeconds) * TimeoutShrinkPerSecond);
}

bool LDObservedPresentation::LeavesSilhouette(ELDObservedClearReason Reason)
{
    return Reason == ELDObservedClearReason::Conceal || Reason == ELDObservedClearReason::FullSetRemoved;
}

bool LDPropFade::Occludes(const FBox& Bounds, const FVector& Camera, const FVector& Target)
{
    if (!Bounds.IsValid) { return false; }
    // Decorations have no collision, so a body can stand inside or against the prop: the pole then runs through the body
    // on screen even though the body is not behind it.
    if (Target.Z >= Bounds.Min.Z && Target.Z <= Bounds.Max.Z)
    {
        const double OutX = FMath::Max3(Bounds.Min.X - Target.X, 0., Target.X - Bounds.Max.X);
        const double OutY = FMath::Max3(Bounds.Min.Y - Target.Y, 0., Target.Y - Bounds.Max.Y);
        if (OutX * OutX + OutY * OutY <= PierceRadiusCm * PierceRadiusCm) { return true; }
    }
    const FVector Span = Target - Camera;
    const double Length = Span.Size();
    if (Length <= TargetClearCm) { return false; }
    const FVector Direction = Span / Length;
    const FVector End = Target - Direction * TargetClearCm;
    return FMath::LineBoxIntersection(Bounds.ExpandBy(BoundsSlackCm), Camera, End, End - Camera);
}

FBox LDPropFade::Reach(const FVector& Camera, TConstArrayView<FVector> Targets)
{
    if (Targets.IsEmpty()) { return FBox(ForceInit); }
    FBox Box(Camera, Camera);
    for (const FVector& Target : Targets) { Box += Target; }
    return Box.ExpandBy(FMath::Max(BoundsSlackCm, PierceRadiusCm));
}

int32 LDPropFade::FSweep::Budget(int32 Total, float DeltaSeconds) const
{
    if (!bComplete) { return Total + 1; }
    return FMath::Max(32, FMath::CeilToInt32(Total * FMath::Max(DeltaSeconds, 0.f) / SweepSeconds));
}

bool LDPropFade::FSweep::Next(TConstArrayView<int32> Counts, int32& OutLevel, int32& OutIndex)
{
    while (Counts.IsValidIndex(Level) && Index >= Counts[Level]) { ++Level; Index = 0; }
    if (!Counts.IsValidIndex(Level)) { Level = Index = 0; bComplete = true; return false; }
    OutLevel = Level;
    OutIndex = Index++;
    return true;
}

float LDPropFade::Step(float Current, bool bOccluding, float DeltaSeconds)
{
    const float Move = FadePerSecond * FMath::Max(DeltaSeconds, 0.f);
    return bOccluding ? FMath::Min(1.f, Current + Move) : FMath::Max(0.f, Current - Move);
}

ALDObservedEntityProxy::ALDObservedEntityProxy()
{
    bReplicates = false;
    // The relay poses every proxy from its one presentation clock.
    PrimaryActorTick.bCanEverTick = false;
    SetActorEnableCollision(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    Body = CreateDefaultSubobject<ULDHumanoidVisualComponent>(TEXT("ObservedBody"));
    Body->SetupAttachment(RootComponent);
    RestDummy = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ObservedRestDummy"));
    RestDummy->SetupAttachment(RootComponent);
    RestDummy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    RestDummy->SetGenerateOverlapEvents(false);
    RestDummy->SetCanEverAffectNavigation(false);
    RestDummy->SetVisibility(false);
    Blocker = CreateDefaultSubobject<UCapsuleComponent>(TEXT("BodyBlocker"));
    Blocker->SetupAttachment(RootComponent);
    Blocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Blocker->SetGenerateOverlapEvents(false);
    Blocker->SetCanEverAffectNavigation(false);
    Blocker->SetHiddenInGame(true);
}

void ALDObservedEntityProxy::EnableBodyBlocking(float RadiusCm, float HalfHeightCm)
{
    // The root sits at the body's capsule centre (feet + half height), so the capsule centres on it.
    Blocker->SetCapsuleSize(RadiusCm, HalfHeightCm);
    Blocker->SetCollisionObjectType(ECC_Pawn);
    Blocker->SetCollisionResponseToAllChannels(ECR_Ignore);
    Blocker->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Blocker->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    SetActorEnableCollision(true);
}

bool ALDObservedEntityProxy::IsBodyBlocking() const
{
    return Blocker && Blocker->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
}

void ALDObservedEntityProxy::Apply(const FLDObservedUnitView& Unit, double VisualHalfHeightCm, double SampledAtServerSec)
{
    LDObservedPresentation::FPoint Point;
    Point.At = SampledAtServerSec;
    Point.Location = FVector(Unit.FeetCm) + FVector(0, 0, VisualHalfHeightCm);
    Point.Yaw = float(Unit.Facing) / 65536.f * 360.f;
    if (!bPlaced || ObservedHandle != Unit.Handle || ObservedEpoch != Unit.ObservationEpoch)
    {
        // A new visibility interval starts from its own first sample; nothing of an earlier interval is kept.
        AttackerMarkUntil = 0.;
        Points.Reset();
        Facts.Reset();
        ShownAt = -1;
        ShownVelocity = FVector::ZeroVector;
        Body->SetLevel(0);
        SetActorLocationAndRotation(Point.Location, FRotator(0, Point.Yaw, 0));
        bPlaced = true;
    }
    else if (!Points.IsEmpty() && SampledAtServerSec <= Points.Last().At) { return; }
    Point.bSnap = Points.IsEmpty() || FVector::DistSquared(Points.Last().Location, Point.Location) > FMath::Square(LDObservedPresentation::SnapCm);
    Points.Add(Point);
    LDObservedPresentation::FFacts& Shown = Facts.AddDefaulted_GetRef();
    Shown.Cue = Unit.ActionCue;
    Shown.CueAgeMs = Unit.ActionCueAgeMs;
    Shown.CueImpactDelayMs = Unit.ActionCueImpactDelayMs;
    Shown.ActionAbility = Unit.ActionAbility;
    Shown.ActionCast = Unit.ActionCast;
    Shown.ActionComboStep = Unit.ActionComboStep;
    Shown.RecentReaction = Unit.RecentReaction;
    Shown.RecentReactionElement = Unit.RecentReactionElement;
    Shown.RecentReactionAgePlusOneMs = Unit.RecentReactionAgePlusOneMs;
    Shown.HitLook = Unit.HitLook;
    Shown.RecentHitAgePlusOneMs = Unit.RecentHitAgePlusOneMs;
    Shown.RecentHitId = Unit.RecentHitId;
    Shown.HitFlags = Unit.HitFlags;
    Shown.CueFlags = Unit.CueFlags;
    Shown.EventCue = Unit.EventCue;
    Shown.EventCueAgePlusOneMs = Unit.EventCueAgePlusOneMs;
    Shown.RecentCleanseAgePlusOneMs = Unit.RecentCleanseAgePlusOneMs;
    Shown.Statuses = Unit.Statuses;
    // A presentation clock that stalls keeps only a bounded queue: the oldest samples are dropped first.
    while (Points.Num() > LDObservedPresentation::HistorySamples) { Points.RemoveAt(0); Facts.RemoveAt(0); }
    // A level seen to rise on a body that stays in sight plays its level-up; a body first seen shows none.
    if (Unit.AuthorizedFieldMask & LDObservation::Level) { Body->SetLevel(Unit.Level); }
    ObservedHandle = Unit.Handle;
    ObservedEpoch = Unit.ObservationEpoch;
    const bool bCamp = Unit.Kind == ELDObservedUnitKind::CampMember;
    Body->SetCampBody(bCamp);
    // Contenders wear their stable roster-slot tint; camp NPCs have their own look and never a contender colour.
    const uint16 NextLook = bCamp ? uint16(0x100 | Unit.CreatureId) : uint16(Unit.Presentation);
    const bool bNewLook = Look != NextLook;
    if (bNewLook)
    {
        Look = NextLook;
        if (bCamp) { Body->ApplyMonsterLook(Unit.CreatureId, Unit.LookVariant); }
        else { Body->ApplyPalette(Unit.Presentation); }
    }
    // A new look rebuilds the body's parts, which the stand-in hides again.
    const bool bDummy = bCamp && Unit.bRestDummy;
    if (bNewLook || bDummy != bRestDummy) { ShowRestDummy(bDummy); }
    if (!bCamp) { Body->SetGrowPct((Unit.AuthorizedFieldMask & LDObservation::Level) ? Unit.GrowPct : 0); }
    // Body height comes from the art catalog's mesh transform (Combat's visual); the proxy never rescales it.
}

void ALDObservedEntityProxy::Present(double AtServerSec, float Delta)
{
    if (Points.IsEmpty()) { return; }
    const LDObservedPresentation::FPose Pose = LDObservedPresentation::SampleBody(Points, AtServerSec);
    SetActorLocationAndRotation(Pose.Location, FRotator(0, Pose.Yaw, 0));
    if (Pose.Reached != INDEX_NONE && Points[Pose.Reached].At > ShownAt)
    {
        // The same cue byte as the owner's own body: action pose plus one marker shape per public status, shown when
        // the clock reaches the sample that carried them. An action's age is its age in that sample plus the time the
        // clock has run past it, so its timeline stays in step with the delayed pose.
        const LDObservedPresentation::FFacts& Reached = Facts[Pose.Reached];
        const float Age = Reached.Cue == ELDObservedActionCue::None ? -1.f
            : float(double(Reached.CueAgeMs) / 1000.0 + FMath::Max(0.0, AtServerSec - Points[Pose.Reached].At));
        Body->SetCue(ALDCharacter::PresentationCue(Reached.Cue, Reached.Statuses), Age,
            float(Reached.CueImpactDelayMs) / 1000.f, ALDCharacter::PresentationKnockback(Reached.Statuses)
                || (Reached.CueFlags & LDObservation::Shoved) != 0);
        Body->SetElementStates(Reached.Statuses);
        Body->SetCast(Reached.Cue == ELDObservedActionCue::Cast ? Reached.ActionCast : FLDObservedCastView());
        Body->SetComboStep(Reached.Cue == ELDObservedActionCue::Attack ? Reached.ActionComboStep : 0);
        Body->SetCommitTell((Reached.CueFlags & LDObservation::CommitWindup) != 0);
        Body->SetCardAuras(Reached.CueFlags);
        Body->SetControlImmune(LDObservation::HoldsControlImmunity(Reached.CueFlags));
        if (Reached.RecentReactionAgePlusOneMs)
        {
            const double ReactionAge = double(Reached.RecentReactionAgePlusOneMs - 1) / 1000.0;
            Body->SetReaction(Reached.RecentReaction, Reached.RecentReactionElement,
                float(ReactionAge + FMath::Max(0.0, AtServerSec - Points[Pose.Reached].At)), Points[Pose.Reached].At - ReactionAge);
        }
        if (Reached.RecentCleanseAgePlusOneMs)
        {
            const double CleanseAge = double(Reached.RecentCleanseAgePlusOneMs - 1) / 1000.0;
            Body->SetBodyEvent(LDObservation::EventCleansed, float(CleanseAge + FMath::Max(0.0, AtServerSec - Points[Pose.Reached].At)),
                Points[Pose.Reached].At - CleanseAge);
        }
        if (Reached.EventCueAgePlusOneMs)
        {
            const double EventAge = double(Reached.EventCueAgePlusOneMs - 1) / 1000.0;
            Body->SetBodyEvent(Reached.EventCue, float(EventAge + FMath::Max(0.0, AtServerSec - Points[Pose.Reached].At)),
                Points[Pose.Reached].At - EventAge);
        }
        if (Reached.RecentHitAgePlusOneMs)
        {
            const float HitAge = LDObservedPresentation::HitAgeSeconds(Reached.RecentHitAgePlusOneMs, AtServerSec-Points[Pose.Reached].At);
            if (Body->SetHitReaction(HitAge, Reached.HitLook, Reached.HitFlags, Reached.RecentHitId,
                FMath::RoundToInt64(Points[Pose.Reached].At * 1000.0) - (Reached.RecentHitAgePlusOneMs - 1))) { NoteRestDummyHit(HitAge); }
        }
        ShownAt = Points[Pose.Reached].At;
    }
    // One point before the reached one stays: SampleBody's velocity at the reached point reads the segment into it.
    if (Pose.Reached > 1)
    {
        Points.RemoveAt(0, Pose.Reached - 1);
        Facts.RemoveAt(0, Pose.Reached - 1);
    }
    // A pushed body flies at its push's own speed (its lift, lean and wake read it); otherwise a walking pace's ceiling.
    ShownVelocity = Pose.Velocity.GetClampedToMaxSize(Body->IsInKnockback() && !LDMechanicFeel::Legacy() ? 3000.0 : 1000.0);
    Body->Animate(ShownVelocity, Delta);
    PresentRestDummy();
}

namespace LDRestDummyDetail
{
    constexpr const TCHAR* PropId = TEXT("p5a_rest_dummy");
    // A hit rocks the dummy on its base: RockDegrees at first, ringing at RockHz and dying away within RockSeconds.
    constexpr double RockDegrees = 6., RockHz = 3.5, RockSeconds = .6;
    float RockPitch(double AgeSeconds)
    {
        if (!(AgeSeconds >= 0.) || AgeSeconds >= RockSeconds) { return 0.f; }
        const double Fade = 1. - AgeSeconds / RockSeconds;
        return float(RockDegrees * Fade * Fade * FMath::Sin(2. * UE_DOUBLE_PI * RockHz * AgeSeconds));
    }
}

void ALDObservedEntityProxy::ShowRestDummy(bool bDummy)
{
    bRestDummy = bDummy;
    RestDummyHitAt = -1.;
    const FLDArtResolved* Art = bDummy ? ULDArtSubsystem::Get(this) : nullptr;
    const FLDArtProp* Prop = Art ? Art->FindProp(LDRestDummyDetail::PropId) : nullptr;
    if (bDummy && (!Prop || !Prop->Mesh))
    {
        static bool bLogged = false;
        if (!bLogged)
        {
            bLogged = true;
            UE_LOG(LogLDContent, Display, TEXT("LD_REST_DUMMY_PROP_MISSING %s is not in the art catalog; rest dummies keep their camp body."),
                LDRestDummyDetail::PropId);
        }
    }
    if (!Prop || !Prop->Mesh)
    {
        Body->SetStandIn(nullptr);
        RestDummy->SetVisibility(false);
        RestDummy->SetStaticMesh(nullptr);
        return;
    }
    RestDummy->SetStaticMesh(Prop->Mesh);
    RestDummy->EmptyOverrideMaterials();
    RestDummy->SetRelativeRotation(FRotator::ZeroRotator);
    RestDummy->SetVisibility(true);
    Body->SetStandIn(RestDummy);
}

void ALDObservedEntityProxy::NoteRestDummyHit(float AgeSeconds)
{
    if (const UWorld* World = GetWorld(); World && Body->HasStandIn()) { RestDummyHitAt = World->GetTimeSeconds() - AgeSeconds; }
}

void ALDObservedEntityProxy::PresentRestDummy()
{
    const UWorld* World = GetWorld();
    if (RestDummyHitAt < 0. || !World || !Body->HasStandIn()) { return; }
    const double Age = World->GetTimeSeconds() - RestDummyHitAt;
    if (Age >= LDRestDummyDetail::RockSeconds) { RestDummyHitAt = -1.; }
    RestDummy->SetRelativeRotation(FRotator(LDRestDummyDetail::RockPitch(Age), 0.f, 0.f));
}

void ALDObservedEntityProxy::PlayDeathFall(const FLDObservedClear& Clear) const
{
    // A rest dummy's falling copy would be its hidden camp body; the dummy just goes.
    if (IsValid(Body) && Body->HasStandIn()) { return; }
    if (!IsValid(Body) || Body->PaletteSlot() != MAX_uint8) { return; }
    ALDBodyPuppet* Puppet = ALDBodyPuppet::SpawnFall(*Body);
    if (!Puppet)
    {
        UE_LOG(LogLDWorld, Warning, TEXT("LD_OBSERVATION_DEATH_FALL_UNAVAILABLE The observed death is shown without a falling body."));
        return;
    }
    // The killing blow's reaction never reaches this proxy in a frame: the falling copy shows it.
    if (Clear.Reaction != 0) { Puppet->FallingBody()->SetReaction(Clear.Reaction, Clear.ReactionElement, Clear.ReactionAgeSeconds, Clear.ReactionAtServerSec); }
}

void ALDObservedEntityProxy::LeaveSilhouette() const
{
    // The fog silhouette is the body's pose; a rest dummy's would be its hidden camp body.
    if (bPlaced && IsValid(Body) && !IsHidden() && !Body->HasStandIn()) { Body->LeaveFogSilhouette(ShownVelocity); }
}

bool ALDObservedEntityProxy::PresentImmediateHit(float AgeSeconds, ELDObservedHitLook HitLook, uint8 HitFlags,
    const FGuid& HitId, int64 HitAtMs)
{
    if (bPlaced && IsValid(Body) && !IsHidden())
    {
        if (Body->SetHitReaction(AgeSeconds, HitLook, HitFlags, HitId, HitAtMs)) { NoteRestDummyHit(AgeSeconds); }
        return true;
    }
    return false;
}

bool ALDObservedEntityProxy::TracePresentedModel(const FVector& Start, const FVector& End, double& OutFraction) const
{
    return bPlaced && IsValid(Body) && Body->TracePresentedModel(Start, End, OutFraction);
}

bool ALDObservedEntityProxy::PresentedPickVolume(FVector& OutFoot, FVector& OutTop, double& OutRadiusCm) const
{
    return bPlaced && IsValid(Body) && Body->PresentedPickVolume(OutFoot, OutTop, OutRadiusCm);
}

ALDObservedGroundProxy::ALDObservedGroundProxy()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
    SetActorEnableCollision(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube"));
    Rim = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("GroundRim"));
    Rim->SetupAttachment(RootComponent);
    Rim->SetStaticMesh(Box.Object);
    Rim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Rim->SetCanEverAffectNavigation(false);
    Rim->SetCastShadow(false);
    Skirt = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("GroundSkirt"));
    Skirt->SetupAttachment(RootComponent);
    Skirt->SetStaticMesh(Box.Object);
    Skirt->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Skirt->SetCanEverAffectNavigation(false);
    Skirt->SetCastShadow(false);
}

namespace LDGroundProxyDetail
{
    // The local body's roster seat (its palette slot), MAX_uint8 without one.
    uint8 LocalSeat(const UWorld* World)
    {
        for (TObjectIterator<ULDHumanoidVisualComponent> It; It && World; ++It)
        {
            if (It->GetWorld() == World && It->IsOwnBody()) { return It->PaletteSlot(); }
        }
        return MAX_uint8;
    }
}

int32 ALDObservedGroundProxy::SkirtShown() const
{
    return Skirt ? Skirt->GetInstanceCount() : 0;
}

void ALDObservedGroundProxy::LaySkirt()
{
    // P3-C (FFA): another contender's field wears the danger-red skirt just outside its rim; the own one does not.
    Skirt->ClearInstances();
    if (!bShown || RimPoints.Num() < 2 || !LDGroundRing::IsEnemyField(Shown.OwnerSeat, LDGroundProxyDetail::LocalSeat(GetWorld()))) { return; }
    if (!SkirtTint)
    {
        UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
        if (!Material) { return; }
        SkirtTint = UMaterialInstanceDynamic::Create(Material, this);
        SkirtTint->SetVectorParameterValue(TEXT("Tint"), LDGroundRing::SkirtRed());
        Skirt->SetMaterial(0, SkirtTint);
    }
    TArray<FVector> Line;
    LDGroundRing::SkirtOutline(RimPoints, Line);
    for (int32 Index = 0; Index + 1 < Line.Num(); ++Index)
    {
        Skirt->AddInstance(LDGroundRing::StrokeTransform(Line[Index], Line[Index + 1], LDGroundRing::SkirtWidthCm, 2., 2.));
    }
}

void ALDObservedGroundProxy::ShowRimFlames()
{
    ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    const bool bFire = bShown && Shown.Kind == uint8(ELDGroundStateKind::Fire) && RimPoints.Num() >= 2;
    double RimCm = 0.;
    for (int32 Index = 0; bFire && Index + 1 < RimPoints.Num(); ++Index) { RimCm += FVector::Dist2D(RimPoints[Index], RimPoints[Index + 1]); }
    const int32 Count = Impacts && bFire ? LDImpactFx::FireRimFlames(float(RimCm), Impacts->LocalEffectScale()) : 0;
    for (int32 Index = Count; Index < RimFlames.Num(); ++Index)
    {
        if (IsValid(RimFlames[Index])) { RimFlames[Index]->DestroyComponent(); }
    }
    RimFlames.SetNum(Count);
    // Evenly round the rim: the point a (Index + 1/2) / Count share of its length along the outline.
    for (int32 Index = 0; Index < Count; ++Index)
    {
        double Left = RimCm * (double(Index) + .5) / double(Count);
        FVector Local = RimPoints[0];
        for (int32 Step = 0; Step + 1 < RimPoints.Num(); ++Step)
        {
            const double Span = FVector::Dist2D(RimPoints[Step], RimPoints[Step + 1]);
            if (Left <= Span || Step + 2 == RimPoints.Num())
            {
                Local = FMath::Lerp(RimPoints[Step], RimPoints[Step + 1], Span > 0. ? FMath::Clamp(Left / Span, 0., 1.) : 0.);
                break;
            }
            Left -= Span;
        }
        RimFlames[Index] = Impacts->ShowFireRim(*RootComponent, RimFlames[Index], GetActorTransform().TransformPosition(Local), Shown.RadiusCm);
    }
}

void ALDObservedGroundProxy::Outline(const FLDObservedGroundState& Ground, TArray<FVector>& Out)
{
    Out.Reset();
    const double R = Ground.RadiusCm;
    const auto Arc = [&Out](const FVector& Centre, double Radius, double From, double To, int32 Steps)
    {
        for (int32 Step = 0; Step <= Steps; ++Step)
        {
            const double Angle = FMath::DegreesToRadians(FMath::Lerp(From, To, double(Step) / Steps));
            Out.Add(Centre + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 0));
        }
    };
    if (Ground.Shape == ELDObservedGroundShape::Band)
    {
        const double H = Ground.ExtentCm;
        Arc(FVector(H, 0, 0), R, -90., 90., 16);
        Arc(FVector(-H, 0, 0), R, 90., 270., 16);
        // A copy: adding an element of the array to itself may reallocate under the reference.
        const FVector First = Out[0];
        Out.Add(First);
    }
    else if (Ground.Shape == ELDObservedGroundShape::Sector)
    {
        const double Half = Ground.ExtentCm * .5;
        Out.Add(FVector::ZeroVector);
        Arc(FVector::ZeroVector, R, -Half, Half, 32);
        Out.Add(FVector::ZeroVector);
    }
    // Enough segments that the outline reads as a curve at gameplay zoom (no visible corners).
    else { Arc(FVector::ZeroVector, R, 0., 360., 64); }
}

FTransform ALDObservedGroundProxy::SegmentTransform(const FVector& A, const FVector& B, double Thickness)
{
    const FVector Delta = B - A;
    return FTransform(Delta.Rotation(), (A + B) * .5 + FVector(0, 0, 3), FVector(FMath::Max(Delta.Size(), 1.) / 100., Thickness / 100., .02));
}

void ALDObservedGroundProxy::Apply(const FLDObservedGroundState& Ground, double SampledAtServerSec)
{
    const bool bShape = !bShown || Ground.Kind != Shown.Kind || Ground.Shape != Shown.Shape || Ground.RadiusCm != Shown.RadiusCm
        || Ground.ExtentCm != Shown.ExtentCm || Ground.OwnerSeat != Shown.OwnerSeat;
    SetActorLocationAndRotation(Ground.CentreCm, FRotator(0, float(Ground.Heading) / 256.f * 360.f, 0));
    ExpiresAtServerSec = SampledAtServerSec + double(Ground.RemainingMs) / 1000.;
    LifeSeconds = FMath::Max(double(Ground.TotalMs) / 1000., .05);
    if (bShape)
    {
        if (!SeatTint)
        {
            UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
            if (!ensureMsgf(Material, TEXT("Character material missing; rerun asset bootstrap"))) { return; }
            SeatTint = UMaterialInstanceDynamic::Create(Material, this);
            Rim->SetMaterial(0, SeatTint);
        }
        SeatTint->SetVectorParameterValue(TEXT("Tint"), Ground.OwnerSeat < LDObservation::MaxPresentations
            ? ULDHumanoidVisualComponent::ContenderTint(Ground.OwnerSeat) : FLinearColor(.6f, .6f, .6f));
        Outline(Ground, RimPoints);
        ShownOutline = -1;
    }
    // A freshly laid state (not one walked into sight) appears with its burst; the burst leaves with the proxy.
    const bool bFresh = !bShown && Ground.TotalMs >= Ground.RemainingMs && Ground.TotalMs - Ground.RemainingMs < 400;
    const bool bNewKind = !bShown || Ground.Kind != Shown.Kind;
    if (bShown && bNewKind && Shown.Kind == uint8(ELDGroundStateKind::Miasma))
    {
        if (auto* Fx = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>()) { Fx->FinishMiasma(*this); }
    }
    Shown = Ground;
    bShown = true;
    if (bShape)
    {
        ShowParticles();
        LaySkirt();
    }
    // Its sound: one quiet loop at its centre while it is shown (AUDIO_AND_FEEL).
    if (ULDAudioSubsystem* Audio = bNewKind && GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr)
    { Audio->StartGroundLoop(*this, Ground.Kind, GetActorLocation()); }
    if (bFresh)
    {
        if (ULDAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr)
        { Audio->PlayAt(LDAudio::GroundEdgeCue(Ground.Kind, true), GetActorLocation(), LDAudioFeel::OtherStateGain); }
        LDHitVfx::EBurst Kind;
        FLinearColor Tint;
        ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
        if (Impacts && ULDImpactFxSubsystem::GroundSystem(Ground.Kind) == LDSliceVfx::ESystem::Count && LDHitVfx::GroundAppearBurstOf(Ground.Kind, Kind, Tint))
        { Impacts->Kit(GetActorLocation() + FVector(0, 0, 20.f), LDHitVfx::BurstOf(Kind, Tint, Impacts->LocalEffectScale()), *this); }
    }
    Present(SampledAtServerSec);
}

void ALDObservedGroundProxy::ShowParticles()
{
    ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
    if (!Impacts || !bShown) { return; }
    ParticleScale = Impacts->LocalEffectScale();
    ShowRimFlames();
    // A kind with its own designed effect (ULDImpactFxSubsystem::ShowGround, laid in Present) has no kit particles.
    if (ULDImpactFxSubsystem::GroundSystem(Shown.Kind) != LDSliceVfx::ESystem::Count)
    {
        if (IsValid(Particles)) { Particles->DestroyComponent(); }
        Particles = nullptr;
        return;
    }
    // A circle fills its radius and a band keeps the particles inside its narrower half-extent. A sector starts at its
    // apex and ExtentCm is its angle: the particles fill the disc inscribed between its two edges and its arc.
    float Radius = Shown.RadiusCm * .9f;
    FVector Offset = FVector::ZeroVector;
    if (Shown.Shape == ELDObservedGroundShape::Sector)
    {
        const float Sine = FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(Shown.ExtentCm * .5f, 5.f, 90.f)));
        Offset = FVector(Shown.RadiusCm / (1.f + Sine), 0, 0);
        Radius = FMath::Max(Offset.X * Sine * .9f, 40.f);
    }
    else if (Shown.Shape != ELDObservedGroundShape::Circle)
    { Radius = FMath::Max(FMath::Min(Shown.RadiusCm, Shown.ExtentCm > 0.f ? Shown.ExtentCm : Shown.RadiusCm), 40.f); }
    const LDHitVfx::FZone Zone = LDHitVfx::GroundZoneOf(Shown.Kind, Radius, ParticleScale);
    Particles = Impacts->ShowZone(*RootComponent, Particles, Zone, Radius, GetActorRotation().RotateVector(Zone.Velocity), Offset);
}

void ALDObservedGroundProxy::EndPlay(const EEndPlayReason::Type Reason)
{
    if (ULDAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr) { Audio->StopGroundLoop(*this); }
    if (ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr) { Impacts->ClearForActor(*this); }
    Super::EndPlay(Reason);
}

void ALDObservedGroundProxy::SoundExpiry()
{
    // Its last sample had it about to run out: it expired in sight. A state walked out of sight leaves silently.
    ULDAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr;
    if (Audio && bShown && Shown.RemainingMs <= ExpiryWindowMs)
    { Audio->PlayAt(LDAudio::GroundEdgeCue(Shown.Kind, false), GetActorLocation(), LDAudioFeel::OtherStateGain); }
}

void ALDObservedGroundProxy::Park(bool bFinishGround)
{
    if (bFinishGround && GetWorld())
    {
        if (auto* Fx = GetWorld()->GetSubsystem<ULDImpactFxSubsystem>()) { Fx->FinishMiasma(*this); }
    }
    if (ULDAudioSubsystem* Audio = GetGameInstance() ? GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr) { Audio->StopGroundLoop(*this); }
    if (ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr) { Impacts->ClearForActor(*this); }
    if (IsValid(Particles)) { Particles->DeactivateImmediate(); }
    for (UNiagaraComponent* Flame : RimFlames) { if (IsValid(Flame)) { Flame->DestroyComponent(); } }
    RimFlames.Reset();
    SetActorHiddenInGame(true);
    Rim->ClearInstances();
    Skirt->ClearInstances();
    RimPoints.Reset();
    ShownOutline = -1;
    bShown = false;
    ParticleScale = -1.f;
}

void ALDObservedGroundProxy::Wake()
{
    SetActorHiddenInGame(false);
}

void ALDObservedGroundProxy::Present(double AtServerSec)
{
    // The reduced-effects setting changed: rebuild the particles at the new density.
    if (const ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
        Impacts && bShown && ParticleScale >= 0.f && Impacts->LocalEffectScale() != ParticleScale) { ShowParticles(); }
    if (!bShown) { return; }
    const double Left = FMath::Clamp((ExpiresAtServerSec - AtServerSec) / LifeSeconds, 0., 1.);
    // Miasma uses the observed footprint. Fire uses its centre. Other systems use an inscribed disc for shaped ground.
    if (ULDImpactFxSubsystem* Impacts = GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr;
        Impacts && ULDImpactFxSubsystem::GroundSystem(Shown.Kind) != LDSliceVfx::ESystem::Count)
    {
        float Radius = Shown.RadiusCm;
        FVector Offset = FVector::ZeroVector;
        FVector4 Layout(0, 0, 0, 0);
        const bool bMiasma = Shown.Kind == uint8(ELDGroundStateKind::Miasma);
        if (bMiasma || Shown.Kind == uint8(ELDGroundStateKind::Fire))
        {
            if (bMiasma && Left <= 0.) { Impacts->FinishMiasma(*this); }
            const FVector Axis = Shown.Shape == ELDObservedGroundShape::Band ? GetActorForwardVector() * Shown.ExtentCm : FVector::ZeroVector;
            Layout = FVector4(Axis.X, Axis.Y, Shown.Shape == ELDObservedGroundShape::Sector ? FMath::DegreesToRadians(.5 * Shown.ExtentCm) : 0.,
                FMath::DegreesToRadians(GetActorRotation().Yaw));
        }
        else if (Shown.Shape == ELDObservedGroundShape::Sector)
        {
            const float Sine = FMath::Sin(FMath::DegreesToRadians(FMath::Clamp(Shown.ExtentCm * .5f, 5.f, 90.f)));
            Offset = FVector(Shown.RadiusCm / (1.f + Sine), 0, 0);
            Radius = FMath::Max(Offset.X * Sine, 40.f);
        }
        else if (Shown.Shape != ELDObservedGroundShape::Circle)
        { Radius = FMath::Max(FMath::Min(Shown.RadiusCm, Shown.ExtentCm > 0.f ? Shown.ExtentCm : Shown.RadiusCm), 40.f); }
        Impacts->ShowGround(*this, Shown.Kind, GetActorLocation() + GetActorRotation().RotateVector(Offset), Radius,
            bMiasma && Left > 0. ? 1.f : float(FMath::Min(Left * 3., 1.)), Shown.OwnerSeat, Layout);
    }
    if (RimPoints.Num() < 2) { return; }
    // The outline drains with the remaining life (spec §12): the first Remaining/Life of its segments stay.
    const int32 Segments = RimPoints.Num() - 1;
    const int32 Keep = FMath::Clamp(FMath::CeilToInt(Left * Segments), 0, Segments);
    if (Keep == ShownOutline) { return; }
    ShownOutline = Keep;
    Rim->ClearInstances();
    for (int32 Index = 0; Index < Keep; ++Index) { Rim->AddInstance(SegmentTransform(RimPoints[Index], RimPoints[Index + 1], 5.)); }
}

namespace LDThrownPropDetail
{
    // The catalog's thrown prop for a flight (LDThrownProps::PropOf); null without one, which is logged once per prop and
    // keeps the flight's plain look.
    const FLDArtProp* Find(const UObject& Context, ELDObservedProjectileLook Look, uint8 Elements)
    {
        const TCHAR* Id = LDThrownProps::PropOf(Look, Elements);
        if (!Id) { return nullptr; }
        const FLDArtResolved* Art = ULDArtSubsystem::Get(&Context);
        const FLDArtProp* Prop = Art ? Art->FindProp(Id) : nullptr;
        if (Prop && Prop->Mesh) { return Prop; }
        static TSet<FString> Logged;
        if (!Logged.Contains(Id))
        {
            Logged.Add(Id);
            UE_LOG(LogLDContent, Display, TEXT("LD_THROWN_PROP_MISSING %s is not in the art catalog; its flights keep their plain look."), Id);
        }
        return nullptr;
    }
}

namespace LDCreationArtDetail
{
    // The project's creation props (art_assets.json pack lockdown-creations); null when the catalog lacks one (the plain look).
    UStaticMesh* Mesh(const UObject& Context, const TCHAR* Id)
    {
        const FLDArtResolved* Art=ULDArtSubsystem::Get(&Context);
        const FLDArtProp* Found=Art ? Art->FindProp(Id) : nullptr;
        return Found ? Found->Mesh.Get() : nullptr;
    }
    int32 SlotOf(const UStaticMesh& Mesh, const TCHAR* Name)
    {
        const int32 Exact=Mesh.GetMaterialIndex(FName(Name));
        if (Exact!=INDEX_NONE) { return Exact; }
        const TArray<FStaticMaterial>& Slots=Mesh.GetStaticMaterials();
        for (int32 Index=0; Index<Slots.Num(); ++Index)
        { if (Slots[Index].MaterialSlotName.ToString().Contains(Name) || Slots[Index].ImportedMaterialSlotName.ToString().Contains(Name)) { return Index; } }
        return INDEX_NONE;
    }
    // Own creations wear the own blue, another's the threat red.
    FLinearColor SideInk(bool bOwn) { return bOwn ? FLinearColor(.16f,.58f,1.f) : FLinearColor(1.f,.2f,.08f); }
    const FLinearColor LinkInk(.62f,.36f,1.f);
    // creation_board's whole width (its steel frame, 124 cm); the authority's board is 2 x its body radius wide.
    constexpr double BoardMeshWidthCm = 124.;
    // Emissive shares (ULDArtCatalog::FlashParameter) of an accent's ink, so it reads from the gameplay camera on a sunlit
    // street: a board's sheeting, any other side-ink accent, and a tape's posts (which carry the side alone).
    constexpr float BoardGlow = .32f;
    constexpr float AccentGlow = .16f;
    constexpr float SideTrimGlow = .12f;
    // The stake drawn this much larger than authored (its pole and pennant read at gameplay zoom); the rope ties on at its
    // lashing (stake local space: the 2.5 degree lean puts it 4.4 cm toward +Y at 99.9 cm), scaled with it.
    constexpr double StakeScale = 1.25;
    const FVector StakeTie(0.,4.4,99.9);
    // A tape's strip turned to face the camera and this much taller (its 9 cm print), and a rope this much thicker.
    constexpr double TapeFaceScale = 1.6;
    constexpr double RopeThickScale = 1.8;
    // The local yaw that turns creation_board (sheeting +X, width along Y) to lie along a proxy facing ActorYaw with its
    // sheeting toward the gameplay camera's side of the face line (the camera looks north from the south: world +Y).
    float BoardFaceYaw(float ActorYaw)
    {
        return FMath::Cos(FMath::DegreesToRadians(ActorYaw))>=0.f ? 90.f : -90.f;
    }
}

ALDObservedProjectileProxy::ALDObservedProjectileProxy()
{
    bReplicates = false;
    // Posed by the relay on the same presentation clock as the units.
    PrimaryActorTick.bCanEverTick = false;
    SetActorEnableCollision(false);
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube"));
    BoxMesh=Box.Object;
    CylinderMesh=Cylinder.Object;
    Chalk = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ObservedChalk"));
    Chalk->SetupAttachment(RootComponent);
    Chalk->SetStaticMesh(Cylinder.Object);
    Chalk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Chalk->SetCanEverAffectNavigation(false);
    // An exaggerated chalk stub lying along the flight direction (+X), readable from the gameplay camera at 720p.
    Chalk->SetRelativeRotation(FRotator(90, 0, 0));
    Chalk->SetRelativeScale3D(FVector(.22, .22, .5));
    Accent=CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ObservedSkillAccent"));
    Accent->SetupAttachment(RootComponent);
    Accent->SetStaticMesh(Box.Object);
    Accent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Accent->SetCanEverAffectNavigation(false);
    Accent->SetVisibility(false);
    // Chalk dust strung out behind the flight from the chalk's tail (its 50 cm stub is centred on the root); the proxy
    // faces +X along its heading.
    Trail = CreateDefaultSubobject<ULDFlightTrailComponent>(TEXT("Trail"));
    Trail->SetupAttachment(RootComponent);
    Trail->SetRelativeLocation(FVector(-25, 0, 0));
    Shape = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("ObservedShape"));
    Shape->SetupAttachment(RootComponent);
    Shape->SetStaticMesh(Box.Object);
    Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Shape->SetCanEverAffectNavigation(false);
    for (TObjectPtr<UInstancedStaticMeshComponent>* Part : {&Skirt, &Fence})
    {
        *Part = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Part == &Skirt ? TEXT("ObservedSkirt") : TEXT("ObservedFence"));
        (*Part)->SetupAttachment(RootComponent);
        (*Part)->SetStaticMesh(Box.Object);
        (*Part)->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        (*Part)->SetCanEverAffectNavigation(false);
        (*Part)->SetCastShadow(false);
    }
}

void ALDObservedProjectileProxy::ApplyLook(const FLDObservedProjectileView& Effect)
{
    using ELook=ELDObservedProjectileLook;
    const bool bFlight=IsObservedFlight(Effect.Look);
    const bool bSkillFlight=Effect.Look==ELook::SkillProjectile;
    const bool bCone=Effect.Look==ELook::SpeechCone;
    const bool bBag=Effect.Look==ELook::Bag;
    const bool bWall=Effect.Look==ELook::BagWall;
    // An own effect leans to the skill's one colour (LDHudNext::OwnSkillInk: its element's, else the plain aim cyan), never green.
    uint8 OwnElement=LDObservation::MainElementOf(Effect.Elements);
    if (Effect.bOwn && OwnElement==0)
    {
        const auto* Local=GetWorld() ? Cast<ALDPlayerController>(GetWorld()->GetFirstPlayerController()) : nullptr;
        OwnElement=Local&&Local->HUDUI ? Local->HUDUI->RecentOwnCastElement() : 0;
    }
    FLinearColor Color=Effect.bOwn ? FMath::Lerp(ObservedEffectColor(Effect.Look),LDHudNext::OwnSkillInk(OwnElement),.5f)
        : ObservedEffectColor(Effect.Look);
    // Someone else's wall leans to the hostile red, so a wall that is in the way reads apart from the own.
    if (bWall && !Effect.bOwn && !LDMechanicFeel::Legacy()) { Color=FMath::Lerp(Color,FLinearColor(.85f,.12f,.08f),.45f); }
    // Someone else's spring trap wears the hostile side ink (its rings and pulse), as the other enemy creations do; the
    // trap's own neutral cream read pale blue through the cobalt ring art, the same as the owner's own trap.
    if ((Effect.Look==ELook::FlyerArming || Effect.Look==ELook::FlyerArmed) && !Effect.bOwn && !LDMechanicFeel::Legacy())
    { Color=LDCreationArtDetail::SideInk(false); }
    if (ShownLook==ELook::SkillProjectile && !bSkillFlight) { Trail->Restart(bFlight); }
    if (!bSkillFlight) { ClearFlightWake(); }
    ShownLook=Effect.Look;
    ShownRadius=Effect.RadiusCm; ShownInnerRadius=Effect.InnerRadiusCm; ShownAngle=Effect.AngleDegrees;
    ShownLength=Effect.LengthCm;bShownOwn=Effect.bOwn;ShownElements=Effect.Elements;
    ShownCreation=Effect.Creation;
    bShownReturning=(Effect.FlightVisual & LDObservation::ReturningSkillFlight)!=0;
    bShownBasicBall=(Effect.FlightVisual & LDObservation::BasicFlight)!=0;
    ShownColor=Color;
    ShownHeading=FRotator(0,float(Effect.Heading)/65536.f*360.f,0);
    // The prop parts painted below (and by LayLine, LayStrings) take their inks afresh; the instances themselves are kept.
    AccentPaints.Reset();
    SidePaints.Reset();
    bBoardArt=false;
    // A tape or a link line stands as its posts, strip or rope (LayStrings, laid where it is presented); nothing else does.
    if (Effect.Look!=ELook::CordonTape || LDMechanicFeel::Legacy()) { HidePropArt(); }
    else { LaidAt=FVector(TNumericLimits<double>::Max()); }
    if (UsesSlateIndicator(Effect.Look) || bAreaWarning || bSkillFlight)
    {
        Chalk->SetVisibility(false);
        Accent->SetVisibility(false);
        Shape->ClearInstances();
        Skirt->ClearInstances();
        Trail->SetVisibility(false, true);
        ParticleScale = -1.f;
        ShowCoreOrb(false);
        if (IsValid(OutlineArt)) { OutlineArt->SetVisibility(false); }
        if (IsValid(InnerArt)) { InnerArt->SetVisibility(false); }
        if (bSkillFlight)
        {
            // The proxy is the flight body. Its heading is +X; the authored projectile faces +Y.
            Trail->Restart(false);
            const ULDImpactFxSubsystem* Impacts=GetWorld()->GetSubsystem<ULDImpactFxSubsystem>();
            UNiagaraSystem* Flight=Impacts ? Impacts->GetSkillProjectileFlight() : nullptr;
            // A change of owner or heading on an already visible reflected flight must not relaunch its emitters.
            if (IsValid(Particles) && Particles->GetAsset()!=Flight && ObservedHandle!=Effect.Handle)
            { Particles->DestroyComponent(); Particles=nullptr; }
            if (Flight && !IsValid(Particles))
            {
                // P3-F: the flight component this proxy parked (same system) serves the next flight, reset by Activate(true)
                // with every parameter set again below; only a first flight or another system builds a component.
                if (IsValid(SpareFlight) && SpareFlight->GetAsset()==Flight)
                {
                    Particles=SpareFlight;
                    SpareFlight=nullptr;
                    Particles->SetComponentTickEnabled(true);
                    Particles->SetVisibility(true);
                }
                else
                {
                    if (IsValid(SpareFlight)) { SpareFlight->DestroyComponent(); }
                    SpareFlight=nullptr;
                    Particles=NewObject<UNiagaraComponent>(this,NAME_None,RF_Transient);
                    Particles->SetAutoActivate(false);
                    Particles->SetAsset(Flight);
                    Particles->SetupAttachment(RootComponent);
                    // Its core travels in local +Y at the artist's speed. Present() positions the source, not the mesh.
                    Particles->SetAbsolute(true,true,false);
                    Particles->SetForceSolo(true);
                    Particles->RegisterComponent();
                }
                // The pack's Core_Light emitter lights the street on the flight's first frames with a light 500 times its
                // particles' radius: a white wash over the paving for one or two frames at the release, cut off only by
                // the wall shadows (round 5, VFX.md). The flight is seen by its core meshes, glows, sparks and smoke; this
                // emitter (its light and its birth glow sprite) stays off. The asset itself is not changed.
                Particles->SetEmitterEnable(TEXT("Core_Light"),false);
                Particles->SetVariableBool(TEXT("User.ExtendFlightCore"),(Effect.FlightVisual & LDObservation::ExtendedSkillFlight)!=0);
                FlightCoreSpeedCmPerSec=Impacts->GetSkillProjectileSpeedCmPerSec();
                Particles->SetVariableFloat(TEXT("User.ProjectileSpeedCmPerSec"),float(FlightCoreSpeedCmPerSec));
                // The speed look fattens or thins the body across its local +Y heading only, so its core keeps its travel.
                ShownFlightTier=LDObservation::FlightTierOf(Effect.FlightVisual);
                const float Width=LDSliceVfx::FlightTierLookOf(ShownFlightTier).WidthScale;
                Particles->SetRelativeScale3D(FVector(Width,1.f,Width));
                Particles->SetWorldLocationAndRotation(GetActorLocation(),FRotator(0,ShownHeading.Yaw-90,0));
                Particles->SetAgeUpdateMode(ENiagaraAgeUpdateMode::DesiredAge);
                Particles->SetSeekDelta(1.f/120.f);
                Particles->SetLockDesiredAgeDeltaTimeToSeekDelta(false);
                // A reused component must not seek to its last flight's age.
                Particles->SetDesiredAge(0.f);
                Particles->Activate(true);
                // A cold Niagara system ticks itself while it waits for compilation. Present takes over as soon as the
                // activated instance exists. Disabling that pending tick would prevent activation altogether.
                const auto Controller=Particles->GetSystemInstanceController();
                if (Controller && Controller->IsValid() && Particles->IsActive()) { Particles->SetComponentTickEnabled(false); }
            }
        }
        else if (IsValid(Particles)) { Particles->DestroyComponent(); Particles=nullptr; }
        for (UNiagaraComponent* Loop : ElementLoops) { if (IsValid(Loop)) { Loop->DestroyComponent(); } }
        ElementLoops.Reset();
        return;
    }
    const bool bArea=IsObservedArea(Effect.Look);
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    if (Impacts)
    {
        USceneComponent* Anchor=bFlight ? static_cast<USceneComponent*>(Trail) : RootComponent.Get();
        ParticleScale=Impacts->LocalEffectScale();
        Particles=Impacts->ShowEffect(*Anchor,Particles,Effect.Look,Effect.RadiusCm,ShownHeading,Effect.Elements);
    }
    if (EffectTint) { EffectTint->SetVectorParameterValue(TEXT("Tint"),Color); }
    if (AccentTint) { AccentTint->SetVectorParameterValue(TEXT("Tint"),Color); }
    Trail->SetReturning(IsObservedReturn(Effect.Look) || (Effect.FlightVisual & LDObservation::ReturningSkillFlight) != 0);
    // The body: the look's prop where it has one (a missing asset leaves the plain shape), sized to its real radius.
    const auto Prop=[Impacts](bool bWanted,LDSliceVfx::EMesh Mesh) { return bWanted&&Impacts ? Impacts->PropMesh(Mesh) : nullptr; };
    UStaticMesh* const Takeout=Prop(Effect.Look==ELook::Sock || Effect.Look==ELook::SockReturn,LDSliceVfx::EMesh::PropTakeout);
    UStaticMesh* const BagBody=Prop(bBag,LDSliceVfx::EMesh::PropBag);
    UStaticMesh* const Flyer=Prop(Effect.Look==ELook::FlyerArming || Effect.Look==ELook::FlyerArmed,LDSliceVfx::EMesh::PropFlyer);
    UStaticMesh* const BodyProp=Takeout ? Takeout : Flyer;
    // The prop's trim: the takeout label, the bag's pocket and straps, or the flyer's print.
    TrimColor=Takeout ? FLinearColor(.8f,.26f,.12f) : bBag ? FLinearColor(.28f,.17f,.07f) : Flyer ? FLinearColor(.85f,.16f,.08f) : FLinearColor(.05f,.05f,.05f);
    if (BodyTint) { BodyTint->SetVectorParameterValue(TEXT("Tint"),Color); }
    if (TrimTint) { TrimTint->SetVectorParameterValue(TEXT("Tint"),TrimColor); }
    Chalk->SetMaterial(0,BodyProp&&BodyTint ? BodyTint.Get() : EffectTint.Get());
    Chalk->SetMaterial(1,TrimTint);
    Chalk->SetStaticMesh(BodyProp ? BodyProp : bFlight ? CylinderMesh.Get() : BoxMesh.Get());
    Chalk->SetRelativeLocation(FVector::ZeroVector);
    Chalk->SetRelativeRotation(bFlight&&!Takeout ? FRotator(90,0,0) : FRotator::ZeroRotator);
    Chalk->SetRelativeScale3D(Takeout ? FVector(FMath::Clamp(Effect.RadiusCm/22.f,1.f,2.f)) : bFlight ? FVector(.22,.22,.5)
        : bCone ? FVector(.4,.75,.04) : bArea ? FVector(.38,.38,.04)
        : Flyer ? FVector(1.25) : FVector(1.1,.85,.025));
    if (Flyer) { Chalk->SetRelativeLocation(FVector(0,0,-3)); Chalk->SetRelativeRotation(FRotator(0,20,0)); }
    // Mechanics phase 2: a spring trap is its armed plate (lockdown-creations creation_trap_armed), hinged at -X so it throws
    // toward +X, the launch it faces.
    UStaticMesh* const Plate=(Effect.Look==ELook::FlyerArming || Effect.Look==ELook::FlyerArmed) && !LDMechanicFeel::Legacy()
        ? LDCreationArtDetail::Mesh(*this,TEXT("creation_trap_armed")) : nullptr;
    if (Plate)
    {
        Chalk->SetStaticMesh(Plate);
        Chalk->EmptyOverrideMaterials();
        Chalk->SetRelativeLocation(FVector(0,0,-4.));
        Chalk->SetRelativeRotation(FRotator::ZeroRotator);
        Chalk->SetRelativeScale3D(FVector::OneVector);
    }
    if (bCone) { Chalk->SetRelativeLocation(FVector(Effect.RadiusCm*.35,0,100)); }
    if (bArea) { Chalk->SetRelativeLocation(FVector(0,0,7)); }
    // Phase 5A: a thrown flight whose catalog prop exists draws it in its own materials at its own size along the heading.
    if (const FLDArtProp* Thrown=bFlight ? LDThrownPropDetail::Find(*this,Effect.Look,Effect.Elements) : nullptr)
    {
        Chalk->SetStaticMesh(Thrown->Mesh);
        Chalk->EmptyOverrideMaterials();
        Chalk->SetRelativeLocation(FVector::ZeroVector);
        Chalk->SetRelativeRotation(FRotator::ZeroRotator);
        Chalk->SetRelativeScale3D(FVector::OneVector);
    }
    // 2026-12-20 playtest: a basic attack's flight is the basketball (24 cm, its own materials) with the flight's trail; a
    // checkout without the local store keeps the thrown chalk above.
    if (bFlight && (Effect.FlightVisual & LDObservation::BasicFlight)!=0)
    {
        if (UStaticMesh* Ball=LDLocalArt::LoadMesh(LDLocalArt::BasketballMesh,TEXT("the basic attack's flight (thrown chalk)")))
        {
            Chalk->SetStaticMesh(Ball);
            Chalk->EmptyOverrideMaterials();
            Chalk->SetRelativeLocation(FVector::ZeroVector);
            Chalk->SetRelativeRotation(FRotator::ZeroRotator);
            Chalk->SetRelativeScale3D(FVector(1.15));
        }
    }
    Shape->ClearInstances();
    Skirt->ClearInstances();
    const auto Piece=[&](const FVector& At,const FRotator& Turn,const FVector& Scale)
    {
        Shape->AddInstance(FTransform(Turn,At,Scale));
    };
    const auto Line=[&](const FVector& A,const FVector& B)
    {
        const FVector Delta=B-A;
        Piece((A+B)*.5,Delta.Rotation(),FVector(Delta.Size()/100.,.04,.02));
    };
    // N4: a bag or a wall blocks bodies with a box like the server's blocker (a remote owner's prediction agrees with the
    // authority while the obstacle is seen; the authority's own view leaves that to its blockers); every other look never
    // collides. A bag shows its backpack over the hidden box; a wall shows its segments, strapped along its length and each
    // standing on the ground under it (LayLine).
    Chalk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    bCollides=false;
    SetActorEnableCollision(false);
    Accent->SetStaticMesh(BoxMesh);
    Accent->SetMaterial(0,BagBody&&BodyTint ? BodyTint.Get() : AccentTint.Get());
    Accent->SetMaterial(1,TrimTint);
    LaidAt=FVector(TNumericLimits<double>::Max());
    if (bBag || bWall)
    {
        const double Height=ALDCombatBagBlocker::HeightCm;
        // A board (挡板) or a stake (桩) is a creation bodies walk through on the authority (no blocker): its proxy neither
        // blocks the local body nor steers paths (LDPathSteering reads CollidesLocally). Legacy keeps the old box.
        const bool bPassable=bBag && Effect.Creation!=uint8(LDObservation::CreationPlain) && !LDMechanicFeel::Legacy();
        bCollides=GetNetMode()==NM_Client && !bPassable;
        SetActorEnableCollision(bCollides);
        const auto Collide=[this](UPrimitiveComponent& Part)
        {
            if (!bCollides) { return; }
            Part.SetCollisionObjectType(ECC_WorldDynamic);
            Part.SetCollisionResponseToAllChannels(ECR_Ignore);
            Part.SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
            Part.SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        };
        Chalk->SetStaticMesh(BoxMesh);
        Chalk->SetRelativeRotation(FRotator::ZeroRotator);
        Chalk->SetRelativeLocation(FVector(0,0,Height*.5));
        Chalk->SetRelativeScale3D(FVector(Effect.RadiusCm*2./100.,Effect.RadiusCm*2./100.,Height/100.));
        Collide(bWall ? static_cast<UPrimitiveComponent&>(*Shape) : static_cast<UPrimitiveComponent&>(*Chalk));
        Chalk->SetVisibility(bBag && !BagBody);
        Accent->SetVisibility(BagBody!=nullptr);
        if (BagBody)
        {
            Accent->SetStaticMesh(BagBody);
            Accent->SetRelativeRotation(FRotator::ZeroRotator);
            Accent->SetRelativeLocation(FVector(0,0,-4));
            Accent->SetRelativeScale3D(FVector(Effect.RadiusCm*2./100.,Effect.RadiusCm*2./100.,Height/120.));
        }
        // Mechanics phase 2: a standing board (creation_board, its reflecting face +X turned to the face line's normal) and a
        // stake (creation_stake, its pennant in the own or enemy ink), from the lockdown-creations pack.
        const bool bBoard=bBag && Effect.Creation==uint8(LDObservation::CreationBoard);
        const bool bStakeLook=bBag && Effect.Creation==uint8(LDObservation::CreationStake);
        if (UStaticMesh* Creation=(bBoard || bStakeLook) && !LDMechanicFeel::Legacy()
            ? LDCreationArtDetail::Mesh(*this,bBoard ? TEXT("creation_board") : TEXT("creation_stake")) : nullptr)
        {
            Chalk->SetVisibility(false);
            Accent->SetHiddenInGame(false);
            Accent->SetVisibility(true);
            Accent->SetStaticMesh(Creation);
            Accent->EmptyOverrideMaterials();
            Accent->SetRelativeLocation(FVector(0,0,-4.));
            // The board's mesh faces +X with its width along Y: turned a quarter so its width runs along the face line (the
            // heading), its sheeting toward the camera's side (Present keeps it so as the escort turns); as wide as
            // the authority's board (2 x radius) and as tall as authored.
            if (bBoard)
            {
                bBoardArt=true;
                Accent->SetRelativeRotation(FRotator(0,LDCreationArtDetail::BoardFaceYaw(GetActorRotation().Yaw),0));
                Accent->SetRelativeScale3D(FVector(1.,FMath::Max(double(Effect.RadiusCm)*2./LDCreationArtDetail::BoardMeshWidthCm,.2),1.));
            }
            else
            {
                Accent->SetRelativeRotation(FRotator::ZeroRotator);
                Accent->SetRelativeScale3D(FVector(LDCreationArtDetail::StakeScale));
            }
            PaintSlot(*Accent,*Creation,bBoard ? TEXT("Accent") : TEXT("BannerCloth"),true);
            PaintSlot(*Accent,*Creation,bBoard ? TEXT("Board") : TEXT("Stake"),false);
            RefreshPaints();
        }
        Trail->SetVisibility(false,true);
        LayLine();
        return;
    }
    for (UNiagaraComponent* Loop : ElementLoops) { if (IsValid(Loop)) { Loop->DestroyComponent(); } }
    ElementLoops.Reset();
    // A look whose designed system is its whole picture (an area's floor, the fist wind's front, a
    // speech cone's voice, the armour's shards) draws no shape of its own; its outline below stays.
    FLinearColor DesignedInk;
    const bool bDesigned=LDSliceVfx::EffectSystemOf(uint8(Effect.Look),DesignedInk)!=LDSliceVfx::ESystem::Count;
    const bool bBodyless=(bDesigned&&!bFlight) || Effect.Look==ELook::FistWind || Effect.Look==ELook::SpeechCone
        || Effect.Look==ELook::ShardBurst || Effect.Look==ELook::CreationBurst;
    Chalk->SetVisibility(!bBodyless);
    // A plain flight (no prop of its own) is an energy orb, not a cylinder.
    const bool bPlainFlight=bFlight&&Chalk->GetStaticMesh()==CylinderMesh;
    if (bPlainFlight) { Chalk->SetVisibility(false); }
    ShowCoreOrb(bPlainFlight);
    // The accent is a trap's marking while its paper is missing.
    Accent->SetVisibility((Effect.Look==ELook::FlyerArming || Effect.Look==ELook::FlyerArmed) && !Flyer && !Plate);
    Accent->SetRelativeRotation(FRotator::ZeroRotator);
    Accent->SetRelativeLocation(bCone ? FVector(Effect.RadiusCm*.65,0,110) : FVector(0,0,3));
    Accent->SetRelativeScale3D(bCone ? FVector(.5,.95,.04) : FVector(.8,.12,.02));
    // A flight with its own designed wake (LDSliceVfx::EffectSystemOf) shows that, not the mesh streak.
    // (The streak is the trail's children, and so are the wake's particles: those stay shown.)
    Trail->SetVisibility(bFlight&&!bDesigned,true);
    if (IsValid(Particles)) { Particles->SetVisibility(true); }
    if (bFlight)
    {
        if (IsValid(OutlineArt)) { OutlineArt->SetVisibility(false); }
        if (IsValid(InnerArt)) { InnerArt->SetVisibility(false); }
        return;
    }
    // The outline as art decals on the ground (the rim on its radius, the inner ring, a cone's sector with its lit sides); the
    // cube chords below remain only where the art is missing.
    bool bOutlineArt=false;
    {
        UTexture* Cobalt=LDAimDecal::CobaltRingTexture();
        LDAimDecal::FDecalArt Rim;
        Rim.Texture=Cobalt ? Cobalt : LDAimDecal::TrackedTexture(TEXT("T_Vfx_Center_Ring02"));
        Rim.Tile=Cobalt ? .5f : 1.f;
        Rim.Ink=LDAimDecal::LitInk(Color.CopyWithNewOpacity(1.f));
        Rim.Opacity=.9f;
        Rim.Sort=2;
        const double RimShare=Cobalt ? LDAimDecal::CobaltRingRim : LDAimDecal::RingRimFraction;
        if (bCone)
        {
            Rim.ConeCos=float(FMath::Cos(FMath::DegreesToRadians(double(Effect.AngleDegrees)*.5)));
            Rim.ConeEdge=1.f;
        }
        bOutlineArt=Effect.RadiusCm>1.f&&LDAimDecal::LayDecal(*RootComponent,OutlineArt,Effect.RadiusCm/RimShare,FVector(0,0,2),Rim);
        const bool bInner=bOutlineArt&&!bCone&&Effect.InnerRadiusCm>1.f
            &&LDAimDecal::LayDecal(*RootComponent,InnerArt,Effect.InnerRadiusCm/RimShare,FVector(0,0,2),Rim);
        if (IsValid(OutlineArt)) { OutlineArt->SetVisibility(bOutlineArt); }
        if (IsValid(InnerArt)) { InnerArt->SetVisibility(bInner); }
    }
    // Enough segments that a boundary reads as a curve at gameplay zoom.
    constexpr int32 Segments=32;
    const auto Arc=[&](double Radius,double Begin,double Span)
    {
        FVector Previous(Radius*FMath::Cos(Begin),Radius*FMath::Sin(Begin),2);
        for (int32 Index=1; Index<=Segments; ++Index)
        {
            const double Angle=Begin+Span*Index/Segments;
            const FVector Next(Radius*FMath::Cos(Angle),Radius*FMath::Sin(Angle),2);
            Line(Previous,Next);
            Previous=Next;
        }
    };
    if (bOutlineArt) {}
    else if (bCone)
    {
        const double Half=FMath::DegreesToRadians(double(Effect.AngleDegrees)*.5);
        Arc(Effect.RadiusCm,-Half,Half*2);
        Line(FVector(0,0,2),FVector(Effect.RadiusCm*FMath::Cos(Half),Effect.RadiusCm*FMath::Sin(Half),2));
        Line(FVector(0,0,2),FVector(Effect.RadiusCm*FMath::Cos(Half),-Effect.RadiusCm*FMath::Sin(Half),2));
    }
    else
    {
        Arc(Effect.RadiusCm,0,2.*PI);
        if (Effect.InnerRadiusCm>0) { Arc(Effect.InnerRadiusCm,0,2.*PI); }
    }
    // P3-C (FFA): another contender's zone wears the danger-red dark-flame skirt just outside its outline.
    if (IsObservedZone(Effect.Look) && !Effect.bOwn && Effect.RadiusCm>0.f)
    {
        if (!SkirtTint)
        {
            if (UMaterialInterface* Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character")))
            {
                SkirtTint=UMaterialInstanceDynamic::Create(Material,this);
                SkirtTint->SetVectorParameterValue(TEXT("Tint"),LDGroundRing::SkirtRed());
                Skirt->SetMaterial(0,SkirtTint);
            }
        }
        // The outline's 4 cm line sits on the radius; the skirt runs SkirtGapCm beyond its outer face.
        const double SkirtCm=Effect.RadiusCm+2.+LDGroundRing::SkirtGapCm+LDGroundRing::SkirtWidthCm*.5;
        FVector Previous(SkirtCm,0.,0.);
        for (int32 Index=1; Index<=Segments; ++Index)
        {
            const double Angle=2.*PI*Index/Segments;
            const FVector Next(SkirtCm*FMath::Cos(Angle),SkirtCm*FMath::Sin(Angle),0.);
            Skirt->AddInstance(LDGroundRing::StrokeTransform(Previous,Next,LDGroundRing::SkirtWidthCm,2.,1.));
            Previous=Next;
        }
    }
}

namespace LDProjectileProxyDetail
{
    // The element state a body wears (ULDHumanoidVisualComponent::UpdateStates), worn along a creation instead.
    LDSliceVfx::ESystem ElementStateSystem(uint8 Element)
    {
        switch (static_cast<ELDCombatElement>(Element))
        {
        case ELDCombatElement::Fire: return LDSliceVfx::ESystem::BurnState;
        case ELDCombatElement::Water: return LDSliceVfx::ESystem::WetState;
        case ELDCombatElement::Shock: return LDSliceVfx::ESystem::ShockState;
        case ELDCombatElement::Chill: return LDSliceVfx::ESystem::ChillState;
        case ELDCombatElement::Rot: return LDSliceVfx::ESystem::RotState;
        default: return LDSliceVfx::ESystem::Count;
        }
    }
    ACharacter* LocalBody(const UWorld& World)
    {
        for (FConstPlayerControllerIterator It=World.GetPlayerControllerIterator(); It; ++It)
        {
            if (const APlayerController* Local=It->Get(); Local && Local->IsLocalController()) { return Cast<ACharacter>(Local->GetPawn()); }
        }
        return nullptr;
    }
    FVector FootOf(const ACharacter& Body)
    { return Body.GetActorLocation()-FVector(0,0,Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()); }
    // Apply lifts a still effect this far over its published ground position.
    constexpr double Lift=4.;
}

bool ALDObservedProjectileProxy::ReadFootprint(FLDCreationFootprint& Out) const
{
    const bool bWall=ShownLook==ELDObservedProjectileLook::BagWall, bBag=ShownLook==ELDObservedProjectileLook::Bag;
    if ((!bWall && !bBag) || !bPlaced || IsHidden()) { return false; }
    const double Yaw=FMath::DegreesToRadians(double(GetActorRotation().Yaw));
    Out.Centre=GetActorLocation()-FVector(0,0,LDProjectileProxyDetail::Lift);
    Out.Along=FVector2D(FMath::Cos(Yaw),FMath::Sin(Yaw));
    Out.HalfLengthCm=bWall ? ShownLength*.5 : ShownRadius;
    Out.HalfWidthCm=ShownRadius;
    if (bWall && FVector::Dist(LaidAt,GetActorLocation())<1.) { Out.FeetZ=LaidFeetZ; }
    return true;
}

bool ALDObservedProjectileProxy::ReadShownCreation(FLDShownCreation& Out) const
{
    using ELook=ELDObservedProjectileLook;
    const bool bWall=ShownLook==ELook::BagWall, bBag=ShownLook==ELook::Bag, bLine=ShownLook==ELook::CordonTape;
    const bool bTrap=ShownLook==ELook::FlyerArming || ShownLook==ELook::FlyerArmed;
    if ((!bWall && !bBag && !bLine && !bTrap) || !bPlaced || IsHidden() || EndedAt>=0. || ShownRadius<0.f) { return false; }
    const double Yaw=FMath::DegreesToRadians(double(GetActorRotation().Yaw));
    Out.Look=ShownLook;
    Out.Creation=ShownCreation;
    Out.bOwn=bShownOwn;
    Out.bStanding=!bWall || WarningAtServerSec<=PresentedAtServerSec;
    Out.Centre=GetActorLocation()-FVector(0,0,LDProjectileProxyDetail::Lift);
    Out.Along=FVector2D(FMath::Cos(Yaw),FMath::Sin(Yaw));
    // A wall's published length holds its two end caps (the authority's (HalfLength + BodyRadius) x 2).
    Out.HalfLengthCm=bWall ? FMath::Max(double(ShownLength)*.5-double(ShownRadius),0.) : bLine ? double(ShownLength)*.5 : 0.;
    Out.RadiusCm=bTrap && ShownInnerRadius>0.f ? double(ShownInnerRadius) : double(ShownRadius);
    return true;
}

void ALDObservedProjectileProxy::ReleaseGhost()
{
    if (ACharacter* Body=Ghost.Get()) { Body->GetCapsuleComponent()->IgnoreActorWhenMoving(this,false); }
    Ghost.Reset();
}

void ALDObservedProjectileProxy::LayElements(const TArray<FVector>& Feet, double TopCm, float WidthCm)
{
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    const float Scale=Impacts ? Impacts->LocalEffectScale() : 0.f;
    TArray<uint8,TInlineAllocator<5>> Held;
    const uint8 Main=LDObservation::MainElementOf(ShownElements);
    if (Main!=0) { Held.Add(Main); }
    for (uint8 Element=1; Element<=5; ++Element)
    {
        if (Element!=Main && (ShownElements&(1<<(2+Element)))!=0) { Held.Add(Element); }
    }
    const int32 Wanted=Held.IsEmpty() || !Impacts || Scale<=0.f || !FApp::CanEverRender() ? 0 : Feet.Num();
    while (ElementLoops.Num()>Wanted)
    {
        if (UNiagaraComponent* Loop=ElementLoops.Pop(); IsValid(Loop)) { Loop->DestroyComponent(); }
    }
    ElementLoops.SetNum(Wanted);
    // Others' creations a little dimmer, as a body's states are; the elements alternate along a line that holds several.
    const float Strength=2.2f*(bShownOwn ? 1.f : .75f)*FMath::Clamp(Scale,.45f,1.f);
    for (int32 Index=0; Index<Wanted; ++Index)
    {
        const uint8 Element=Held[Index%Held.Num()];
        ElementLoops[Index]=Impacts->ShowLoop(*RootComponent,ElementLoops[Index],LDProjectileProxyDetail::ElementStateSystem(Element),
            Feet[Index],Feet[Index]+FVector(0,0,TopCm),LDSliceVfx::ElementInk(Element),WidthCm,Strength,1.e4f,bShownOwn);
        // A loop laid while the relay's budget holds the decoration back stays hidden until ShowDecor lets it in.
        if (IsValid(ElementLoops[Index]) && ElementLoops[Index]->IsVisible()!=bDecorShown) { ElementLoops[Index]->SetVisibility(bDecorShown); }
    }
}

UInstancedStaticMeshComponent* ALDObservedProjectileProxy::PropPart(TObjectPtr<UInstancedStaticMeshComponent>& Part, UStaticMesh* Mesh)
{
    if (!IsValid(Part))
    {
        Part=NewObject<UInstancedStaticMeshComponent>(this,NAME_None,RF_Transient);
        Part->SetupAttachment(RootComponent);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetCanEverAffectNavigation(false);
        Part->SetCastShadow(true);
        Part->RegisterComponent();
    }
    // Its paint (PaintSlot's instances) stays while it shows the same mesh, so a line laid again as it moves makes none.
    if (Part->GetStaticMesh()!=Mesh) { Part->SetStaticMesh(Mesh); Part->EmptyOverrideMaterials(); }
    Part->ClearInstances();
    Part->SetRelativeLocation(FVector::ZeroVector);
    Part->SetRelativeRotation(FRotator::ZeroRotator);
    Part->SetRelativeScale3D(FVector::OneVector);
    Part->SetVisibility(true);
    return Part;
}

void ALDObservedProjectileProxy::HidePropArt()
{
    for (UInstancedStaticMeshComponent* Part : {PropArt.Get(),PropArtB.Get()})
    { if (IsValid(Part)) { Part->ClearInstances(); Part->SetVisibility(false); } }
    bWallArt=false;
}

UMaterialInstanceDynamic* ALDObservedProjectileProxy::PaintSlot(UMeshComponent& Part, const UStaticMesh& Mesh, const TCHAR* Name, bool bAccent)
{
    const int32 Index=LDCreationArtDetail::SlotOf(Mesh,Name);
    UMaterialInterface* Parent=Index!=INDEX_NONE ? Mesh.GetMaterial(Index) : nullptr;
    if (!Parent) { return nullptr; }
    TObjectPtr<UMaterialInstanceDynamic>& Paint=SlotPaints.FindOrAdd(TObjectPtr<UMaterialInterface>(Parent));
    if (!IsValid(Paint)) { Paint=UMaterialInstanceDynamic::Create(Parent,this); }
    UMaterialInstanceDynamic* Made=Paint.Get();
    if (!Made) { return nullptr; }
    if (Part.GetMaterial(Index)!=Made) { Part.SetMaterial(Index,Made); }
    if (bAccent) { AccentPaints.AddUnique(Made); }
    else { SidePaints.AddUnique(Made); }
    return Made;
}

void ALDObservedProjectileProxy::RefreshPaints()
{
    if (AccentPaints.IsEmpty() && SidePaints.IsEmpty()) { return; }
    const FLinearColor Side=LDCreationArtDetail::SideInk(bShownOwn);
    const bool bLink=ShownLook==ELDObservedProjectileLook::CordonTape && ShownCreation==uint8(LDObservation::CreationLinkLine);
    const bool bBoard=ShownLook==ELDObservedProjectileLook::Bag && ShownCreation==uint8(LDObservation::CreationBoard);
    const FLinearColor AccentInk=bLink ? LDCreationArtDetail::LinkInk : Side;
    const FLinearColor AccentGlowInk=AccentInk*(bBoard ? LDCreationArtDetail::BoardGlow : LDCreationArtDetail::AccentGlow);
    for (UMaterialInstanceDynamic* Paint : AccentPaints)
    {
        if (!IsValid(Paint)) { continue; }
        Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter,AccentInk.CopyWithNewOpacity(1.f));
        Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter,AccentGlowInk.CopyWithNewOpacity(1.f));
    }
    for (UMaterialInstanceDynamic* Paint : SidePaints)
    {
        if (!IsValid(Paint)) { continue; }
        Paint->SetVectorParameterValue(ULDArtCatalog::TintParameter,FLinearColor::White);
        Paint->SetVectorParameterValue(ULDArtCatalog::FlashParameter,(Side*LDCreationArtDetail::SideTrimGlow).CopyWithNewOpacity(1.f));
    }
}

UInstancedStaticMeshComponent* ALDObservedProjectileProxy::WallBody() const
{
    return bWallArt && IsValid(PropArt) ? PropArt.Get() : Shape.Get();
}

void ALDObservedProjectileProxy::LayStrings()
{
    UWorld* World=GetWorld();
    if (!World || ShownLook!=ELDObservedProjectileLook::CordonTape || ShownLength<=1.f) { HidePropArt(); return; }
    LaidAt=GetActorLocation();
    LaidYaw=GetActorRotation().Yaw;
    const bool bLink=ShownCreation==uint8(LDObservation::CreationLinkLine);
    UStaticMesh* Strip=LDCreationArtDetail::Mesh(*this,bLink ? TEXT("creation_rope") : TEXT("creation_tape_strip"));
    UStaticMesh* Post=bLink ? nullptr : LDCreationArtDetail::Mesh(*this,TEXT("creation_tape_post"));
    if (!Strip) { HidePropArt(); return; }
    const FTransform Space=GetActorTransform();
    const FVector Way=GetActorForwardVector().GetSafeNormal2D();
    const double Half=double(ShownLength)*.5;
    // Each end on the ground under it; the tape hangs at the posts' clips (90 cm, 5.7 cm in from each post's centre), the rope
    // at its ends' ties (below).
    FVector Ends[2]={LaidAt-Way*Half,LaidAt+Way*Half};
    for (FVector& End : Ends)
    {
        FVector Ground;
        End.Z=LDCreationGround::GroundNear(*World,End,Ground) ? Ground.Z : End.Z-LDProjectileProxyDetail::Lift;
    }
    UInstancedStaticMeshComponent* Posts=Post ? PropPart(PropArtB,Post) : nullptr;
    if (!Post && IsValid(PropArtB)) { PropArtB->ClearInstances(); PropArtB->SetVisibility(false); }
    if (Posts)
    {
        for (const FVector& End : Ends) { Posts->AddInstance(FTransform(FRotator::ZeroRotator,Space.InverseTransformPosition(End))); }
    }
    // A rope ties on at a stake's lashing (LDCreationArtDetail::StakeTie: the stake stands world-aligned, scaled) where a
    // shown stake stands at its end, else 100 cm up (another creation of its owner, or the owner itself).
    FVector Ties[2]={FVector(0,0,90.),FVector(0,0,90.)};
    if (bLink)
    {
        Ties[0]=Ties[1]=FVector(0,0,100.);
        for (TActorIterator<ALDObservedProjectileProxy> It(World); It; ++It)
        {
            FLDShownCreation Stake;
            if (*It==this || !It->ReadShownCreation(Stake) || Stake.Look!=ELDObservedProjectileLook::Bag
                || Stake.Creation!=uint8(LDObservation::CreationStake)) { continue; }
            for (int32 Side=0; Side<2; ++Side)
            { if (FVector::Dist2D(Stake.Centre,Ends[Side])<20.) { Ties[Side]=LDCreationArtDetail::StakeTie*LDCreationArtDetail::StakeScale; } }
        }
    }
    const double Hang=FMath::Max(Ties[0].Z,Ties[1].Z), Inset=bLink ? 0. : 5.7;
    const FVector From=Ends[0]+Way*Inset+Ties[0], To=Ends[1]-Way*Inset+Ties[1];
    const FVector Run=To-From;
    const double Length=Run.Size();
    UInstancedStaticMeshComponent* Line=PropPart(PropArt,Strip);
    if (Length<=1.) { return; }
    // A tape's strip turns about its own length to face the gameplay camera (its 9 cm print reads from above whichever way
    // it runs), drawn TapeFaceScale taller; a rope is round and only thicker.
    const FVector Axis=Run/Length;
    const FVector View=FRotator(LDCamera::Pitch,LDCamera::Yaw,0.f).Vector();
    const FVector Toward=-(View-Axis*FVector::DotProduct(View,Axis));
    const FQuat Turn=!bLink && !Toward.IsNearlyZero() ? FRotationMatrix::MakeFromXY(Axis,Toward).ToQuat() : Run.Rotation().Quaternion();
    const FRotator Local=Space.InverseTransformRotation(Turn).Rotator();
    const FVector PieceScale=bLink ? FVector(1.,LDCreationArtDetail::RopeThickScale,LDCreationArtDetail::RopeThickScale)
        : FVector(1.,1.,LDCreationArtDetail::TapeFaceScale);
    // Tiled a metre at a time (stretching smears the print); only the last piece is shortened.
    const int32 Pieces=FMath::CeilToInt32(Length/100.);
    for (int32 Piece=0; Piece<Pieces; ++Piece)
    {
        const double PieceCm=FMath::Min(100.,Length-100.*Piece);
        const FVector At=Space.InverseTransformPosition(From+Axis*(100.*Piece));
        Line->AddInstance(FTransform(Local,At,FVector(PieceCm/100.,PieceScale.Y,PieceScale.Z)));
    }
    if (bLink) { PaintSlot(*Line,*Strip,TEXT("Rope"),true); }
    if (Posts) { PaintSlot(*Posts,*Post,TEXT("TapePost"),false); }
    RefreshPaints();
}

void ALDObservedProjectileProxy::LayLine()
{
    const bool bWall=ShownLook==ELDObservedProjectileLook::BagWall;
    const bool bBag=ShownLook==ELDObservedProjectileLook::Bag;
    UWorld* World=GetWorld();
    if ((!bWall && !bBag) || !World) { return; }
    LaidAt=GetActorLocation();
    LaidYaw=GetActorRotation().Yaw;
    const FTransform Space=GetActorTransform();
    const FVector Foot=LaidAt-FVector(0,0,LDProjectileProxyDetail::Lift);
    const double Yaw=FMath::DegreesToRadians(double(LaidYaw));
    const FVector2D Along(FMath::Cos(Yaw),FMath::Sin(Yaw));
    const double Height=ALDCombatBagBlocker::HeightCm;
    const double Half=ShownLength*.5;
    if (bBag)
    {
        LayElements({Foot},Height*.8,ShownRadius);
    }
    else
    {
        // The authority's segments (ALDCombatBagBlocker::Shape): each on the ground under it, a little sunk, overlapping its
        // neighbours; two straps run along each, just proud of its faces.
        const int32 Count=LDCreationGround::SegmentsFor(Half);
        TArray<FVector> Feet;
        LDCreationGround::LineFeet(*World,Foot,Along,Half,Count,Feet);
        LaidFeetZ.Reset();
        for (const FVector& Each : Feet) { LaidFeetZ.Add(Each.Z); }
        const double Part=Half*2./Count+8., Sink=ALDCombatBagBlocker::SinkCm, Thick=ShownRadius*2.;
        Shape->ClearInstances();
        for (const FVector& Each : Feet)
        {
            const FVector Local=Space.InverseTransformPosition(Each);
            Shape->AddInstance(FTransform(FRotator::ZeroRotator,Local+FVector(0,0,(Height-Sink)*.5),
                FVector(Part/100.,Thick/100.,(Height+Sink)/100.)));
            for (const double Strap : {46.,88.})
            { Shape->AddInstance(FTransform(FRotator::ZeroRotator,Local+FVector(0,0,Strap),FVector(Part/100.,(Thick+3.)/100.,.04))); }
        }
        TArray<FVector> Slots;
        LDCreationGround::LineFeet(*World,Foot,Along,Half,FMath::Clamp(FMath::RoundToInt32(ShownLength/100.),1,8),Slots);
        LayElements(Slots,Height-10.,ShownRadius+8.f);
        // Mechanics phase 2: the street barrier modules (lockdown-creations creation_barrier, 100 cm each, laid nose to tail)
        // draw the wall, each on the ground under it, its Accent band in the own or the enemy ink; Shape keeps the collision.
        if (UStaticMesh* Barrier=LDCreationArtDetail::Mesh(*this,TEXT("creation_barrier")); Barrier && !LDMechanicFeel::Legacy())
        {
            const int32 Modules=FMath::Clamp(FMath::RoundToInt32(double(ShownLength)/100.),1,16);
            const double ModuleCm=double(ShownLength)/Modules;
            TArray<FVector> ModuleFeet;
            LDCreationGround::LineFeet(*World,Foot,Along,Half,Modules,ModuleFeet);
            UInstancedStaticMeshComponent* Art=PropPart(PropArt,Barrier);
            for (const FVector& Each : ModuleFeet)
            {
                Art->AddInstance(FTransform(FRotator::ZeroRotator,Space.InverseTransformPosition(Each)-FVector(0,0,1.),
                    FVector(ModuleCm/100.,double(ShownRadius)*2./60.,Height/122.5)));
            }
            PaintSlot(*Art,*Barrier,TEXT("Accent"),true);
            PaintSlot(*Art,*Barrier,TEXT("Barrier"),false);
            RefreshPaints();
            bWallArt=true;
            Shape->SetVisibility(false);
        }
        if (bRiseDue) { bRiseDue=false; RiseStartSec=FPlatformTime::Seconds(); }
        if (RiseStartSec>=0.) { CopyRiseArt(); }
    }
    // A body this obstacle appears, slides or rides on walks out of it, then collides with it again (as the authority's blocker
    // lets it).
    if (bCollides && (bWall || bBag) && !Ghost.IsValid())
    {
        FLDCreationFootprint Print;
        ACharacter* Local=LDProjectileProxyDetail::LocalBody(*World);
        if (Local && ReadFootprint(Print) && Print.Holds(LDProjectileProxyDetail::FootOf(*Local),Local->GetCapsuleComponent()->GetScaledCapsuleRadius()+1.))
        {
            Local->GetCapsuleComponent()->IgnoreActorWhenMoving(this,true);
            Ghost=Local;
        }
    }
}

void ALDObservedProjectileProxy::Apply(const FLDObservedProjectileView& Projectile, double SampledAtServerSec)
{
    const bool bFlight=IsObservedFlight(Projectile.Look);
    LDObservedPresentation::FPoint Point;
    Point.At = SampledAtServerSec;
    const double Height = Projectile.Look==ELDObservedProjectileLook::SkillProjectile
        ? LDObservation::SkillFlightHeightAboveFeetCm : (bFlight ? 100. : 4.);
    Point.Location = FVector(Projectile.PositionCm) + FVector(0, 0, Height);
    Point.Yaw = float(Projectile.Heading) / 65536.f * 360.f;
    bool bAppear = false;
    if (Projectile.Look==ELDObservedProjectileLook::SkillProjectile && IsHidden()) { SetActorHiddenInGame(false); }
    if (!bPlaced || ObservedHandle != Projectile.Handle)
    {
        if (bPlaced && ShownLook==ELDObservedProjectileLook::SkillProjectile && IsValid(Particles))
        {
            StashFlightParticles();
        }
        Points.Reset();
        FlightPresentationOffset=-1.;
        FlightSimulatedAge=0.f;
        ClearFlightWake();
        ShownFlightTier=0;
        NextFlightDustAtSec=-1.;
        FlightVisualStartSec=SampledAtServerSec - ((Projectile.FlightVisual & LDObservation::OngoingSkillFlight)
            ? LDObservation::SkillFlightEntryAgeSeconds : 0.);
        SetActorLocationAndRotation(Point.Location, FRotator(0, Point.Yaw, 0));
        bPlaced = true;
        // A new effect on this proxy builds its look afresh; its appear burst plays once that look (radius, ink) is known.
        ShownRadius = -1;
        ShownLook = Projectile.Look;
        bAppear = true;
        bRiseDue = Projectile.Look==ELDObservedProjectileLook::BagWall && !LDMechanicFeel::Legacy();
        // Its inks are made once and serve every effect a pooled proxy shows (ApplyLook sets their colours).
        if (!EffectTint && !UsesSlateIndicator(Projectile.Look))
        {
            if (UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character")))
            {
                EffectTint = UMaterialInstanceDynamic::Create(Material, this);
                Chalk->SetMaterial(0, EffectTint);
                Shape->SetMaterial(0, EffectTint);
                AccentTint = UMaterialInstanceDynamic::Create(Material, this);
                AccentTint->SetVectorParameterValue(TEXT("Tint"),FLinearColor(.95f,.95f,.9f));
                Accent->SetMaterial(0,AccentTint);
                BodyTint = UMaterialInstanceDynamic::Create(Material, this);
                TrimTint = UMaterialInstanceDynamic::Create(Material, this);
            }
            else { ensureMsgf(false, TEXT("Character material missing; rerun asset bootstrap")); }
        }
    }
    else if (!Points.IsEmpty() && SampledAtServerSec <= Points.Last().At) { return; }
    const bool bSameEffect = ObservedHandle == Projectile.Handle && ShownLook == Projectile.Look;
    if (Projectile.WarningRemainingMs > 0)
    {
        if (!bSameEffect || WarningAtServerSec <= 0. || WarningSpanSec <= 0.) { WarningSpanSec = double(Projectile.WarningRemainingMs) / 1000.; }
        WarningAtServerSec = SampledAtServerSec + double(Projectile.WarningRemainingMs) / 1000.;
    }
    else if (!bSameEffect) { WarningAtServerSec = -1.; WarningSpanSec = -1.; }
    const bool bWasAreaWarning = bAreaWarning;
    bAreaWarning = IsObservedArea(Projectile.Look) && !UsesSlateIndicator(Projectile.Look)
        && WarningAtServerSec > 0. && (Projectile.WarningRemainingMs > 0 || bWasAreaWarning)
        && PresentedAtServerSec < WarningAtServerSec;
    if (bWasAreaWarning != bAreaWarning || ShownRadius<0 || ShownLook!=Projectile.Look || ShownRadius!=Projectile.RadiusCm
        || (Projectile.Look==ELDObservedProjectileLook::SkillProjectile && !IsValid(Particles))
        || ShownInnerRadius!=Projectile.InnerRadiusCm || ShownAngle!=Projectile.AngleDegrees
        || ShownLength!=Projectile.LengthCm || bShownOwn!=Projectile.bOwn || ShownElements!=Projectile.Elements
        || ShownCreation!=Projectile.Creation
        || bShownReturning!=((Projectile.FlightVisual & LDObservation::ReturningSkillFlight)!=0)
        || bShownBasicBall!=((Projectile.FlightVisual & LDObservation::BasicFlight)!=0)) { ApplyLook(Projectile); }
    if ((bAppear || bWasAreaWarning) && !bAreaWarning) { PlayBurst(false); }
    // A tape or link line being laid: it unrolls along its length with a snap of tape and a puff at each end.
    if (bAppear && Projectile.Look==ELDObservedProjectileLook::CordonTape && !LDMechanicFeel::Legacy())
    {
        UnrollStartSec=FPlatformTime::Seconds();
        if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr; Impacts && !IsHidden())
        {
            const float Yaw=float(Projectile.Heading)/65536.f*360.f;
            const FVector Way=FRotator(0,Yaw,0).Vector().GetSafeNormal2D()*(Projectile.LengthCm*.5);
            for (const FVector& End : {FVector(Projectile.PositionCm)-Way,FVector(Projectile.PositionCm)+Way})
            { Impacts->PlayPack(LDSliceVfx::EPack::DustRing,Impacts->FloorUnder(End)+FVector(0,0,4),.3f); }
            if (ULDAudioSubsystem* Audio=GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr)
            { Audio->PlayAt(ELDAudioCue::TapeCatch,FVector(Projectile.PositionCm)+FVector(0,0,40),.7f,1.25f); }
        }
    }
    if (bAppear && Projectile.Look==ELDObservedProjectileLook::SkillProjectile) { PlayFlightTier(Projectile, Point.Location); }
    if (ObservedHandle != Projectile.Handle) { ShownCue=0; ShownCueAtServerSec=-1; ShownHealthQ=0; }
    // A wall or bag losing health is struck: chips off it where it stands and the bag's thud.
    if (bSameEffect && (Projectile.Look==ELDObservedProjectileLook::BagWall || Projectile.Look==ELDObservedProjectileLook::Bag)
        && ShownHealthQ>0 && Projectile.HealthQ>0 && Projectile.HealthQ<ShownHealthQ && !LDMechanicFeel::Legacy() && !IsHidden())
    {
        if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr)
        {
            LDSliceVfx::FLook Look;
            Look.EffectScale=Impacts->LocalEffectScale();
            const FVector At=Impacts->FloorUnder(FVector(Projectile.PositionCm))+FVector(0,0,70);
            // Grey grit and dust off the face (the ice-shard burst is the chill element's).
            Impacts->PlayFree(LDSliceVfx::ESystem::HitBasic,At+FVector(0,0,40),At,FLinearColor(.2f,.195f,.185f),60.f,.35f,Look);
            Impacts->PlayPack(LDSliceVfx::EPack::DustRing,At+FVector(0,0,-30),.35f);
            LDAudioFeel::WorldCue(*this,ELDAudioCue::BagLand,At,.6f);
        }
    }
    ShownHealthQ=Projectile.HealthQ;
    PlayCue(Projectile, SampledAtServerSec);
    ObservedHandle = Projectile.Handle;
    EndedAt = -1;
    Point.bSnap = Points.IsEmpty();
    Points.Add(Point);
    while (Points.Num() > LDObservedPresentation::HistorySamples) { Points.RemoveAt(0); }
}

void ALDObservedProjectileProxy::Present(double AtServerSec)
{
    if (Points.IsEmpty()) { return; }
    PresentedAtServerSec = AtServerSec;
    if (bAreaWarning && AtServerSec >= WarningAtServerSec)
    {
        FLDObservedProjectileView Effect;
        double Remaining;
        FLinearColor Color;
        if (ReadGroundIndicator(Effect, Remaining, Color))
        {
            bAreaWarning = false;
            ApplyLook(Effect);
            PlayBurst(false);
        }
    }
    // The reduced-effects setting changed: rebuild the particles at the new density and width.
    if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
        Impacts && ParticleScale>=0.f && Impacts->LocalEffectScale()!=ParticleScale)
    {
        USceneComponent* Anchor=IsObservedFlight(ShownLook) ? static_cast<USceneComponent*>(Trail) : RootComponent.Get();
        ParticleScale=Impacts->LocalEffectScale();
        Particles=Impacts->ShowEffect(*Anchor,Particles,ShownLook,ShownRadius,ShownHeading,ShownElements);
    }
    // A short shot can finish inside the remote-unit interpolation delay. Start its 1x visual clock as soon as it
    // is visible. Sample() clamps to the last authorized point, including when only one point has arrived.
    double PoseAt=AtServerSec;
    if (ShownLook==ELDObservedProjectileLook::SkillProjectile)
    {
        if (FlightPresentationOffset<0.) { FlightPresentationOffset=FMath::Max(0.,Points[0].At-AtServerSec); }
        // Show a sub-period second sample while the flight is still visible. Both points passed this observer's sight check.
        if (Points.Num()==2 && Points.Last().At-Points[0].At < ALDVisionDirector::SamplePeriodMs/1000.)
        {
            FlightPresentationOffset=FMath::Max(FlightPresentationOffset,Points.Last().At-AtServerSec);
        }
        PoseAt+=FlightPresentationOffset;
    }
    const LDObservedPresentation::FPose Pose = LDObservedPresentation::Sample(Points, PoseAt);
    SetActorLocationAndRotation(Pose.Location, FRotator(0, Pose.Yaw, 0));
    // An escort board turning with its keeper keeps its sheeting toward the camera's side of its face line.
    if (bBoardArt && ShownLook==ELDObservedProjectileLook::Bag && Accent->IsVisible())
    {
        const float FaceYaw=LDCreationArtDetail::BoardFaceYaw(Pose.Yaw);
        if (FMath::Abs(FRotator::NormalizeAxis(Accent->GetRelativeRotation().Yaw-FaceYaw))>1.f) { Accent->SetRelativeRotation(FRotator(0,FaceYaw,0)); }
    }
    PresentFuse(AtServerSec);
    PresentRise();
    // A tape or link line: laid again where it now stands (a lone stake's rope follows its owner), its strip unrolling from the
    // middle as its ground line does.
    if (ShownLook==ELDObservedProjectileLook::CordonTape && !LDMechanicFeel::Legacy())
    {
        if (!GetActorLocation().Equals(LaidAt,1.) || FMath::Abs(FRotator::NormalizeAxis(GetActorRotation().Yaw-LaidYaw))>.5f) { LayStrings(); }
        if (IsValid(PropArt))
        {
            const double Unrolled=UnrollStartSec>=0. ? FMath::Clamp((FPlatformTime::Seconds()-UnrollStartSec)/UnrollSeconds,0.,1.) : 1.;
            PropArt->SetRelativeScale3D(FVector(FMath::Max(.02,1.-FMath::Pow(1.-Unrolled,2.)),1.,1.));
        }
    }
    // A directional zone (a cone) points along the presented heading as it turns.
    ShownHeading=FRotator(0, Pose.Yaw, 0);
    // A look with its own designed system follows the proxy (the flight's body, or the area's centre).
    if (ShownLook==ELDObservedProjectileLook::SkillProjectile && IsValid(Particles))
    {
        // Both position and simulation follow the same sampled clock. An ordinary straight shot consequently keeps a
        // fixed world origin. A turn or a speed modifier moves only that reference, keeping the authored tip on the path.
        const float Age=FMath::Max(FlightSimulatedAge,float(FMath::Max(1./120.,PoseAt-FlightVisualStartSec)));
        const FVector Source=Pose.Location-ShownHeading.Vector()*(FlightCoreSpeedCmPerSec*Age);
        Particles->SetWorldLocationAndRotation(Source,FRotator(0,Pose.Yaw-90,0));
        const auto Controller=Particles->GetSystemInstanceController();
        if (Controller && Controller->IsValid() && Particles->IsActive())
        {
            Particles->SetComponentTickEnabled(false);
            // The native activation tick may already have simulated a frame. Catch up from its real age exactly once.
            // P3-F: after a long frame the catch-up takes at most MaxFlightCatchUpSteps coarser steps, never up to 60
            // full simulations in one frame.
            const float Delta=Age-Controller->GetAge();
            if (Delta>UE_SMALL_NUMBER)
            {
                const int32 Steps=FMath::Clamp(FMath::CeilToInt(Delta*60.f-1.e-4f),1,MaxFlightCatchUpSteps);
                Particles->AdvanceSimulation(Steps,Delta/float(Steps));
            }
            FlightSimulatedAge=FMath::Max(Age,Controller->GetAge());
            Particles->SetDesiredAge(FlightSimulatedAge);
            // A cold first tick can already be ahead of the presentation clock; keep its real head on the known pose.
            if (FlightSimulatedAge>Age+UE_SMALL_NUMBER)
            { Particles->SetWorldLocation(Pose.Location-ShownHeading.Vector()*(FlightCoreSpeedCmPerSec*FlightSimulatedAge)); }
        }
        PresentFlightTier(Pose.Location, AtServerSec);
    }
    else if (const ULDImpactFxSubsystem* Follow=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr; Follow && IsValid(Particles))
    { Follow->MoveEffect(Particles,IsObservedFlight(ShownLook)&&Trail ? Trail->GetComponentLocation() : GetActorLocation(),ShownHeading); }
    if (IsValid(Particles) && ParticleScale>0.f && !IsObservedFlight(ShownLook))
    {
        const LDHitVfx::FZone Zone=LDHitVfx::ZoneOf(ShownLook,ShownRadius,ParticleScale);
        if (Zone.bShow && !FVector2D(Zone.Velocity).IsNearlyZero())
        { Particles->SetVariableVec3(TEXT("User.Velocity"),ShownHeading.RotateVector(Zone.Velocity)); }
    }
    const double Remaining=WarningAtServerSec>AtServerSec ? WarningAtServerSec-AtServerSec : 0.;
    const float Pulse=Remaining>0. ? .3f+.55f*(.5f+.5f*FMath::Sin(float(AtServerSec)*(Remaining<1. ? 14.f : 7.f))) : 0.f;
    // A trap is a sheet of paper; its marking is the warning ink.
    const bool bFlyer=ShownLook==ELDObservedProjectileLook::FlyerArming || ShownLook==ELDObservedProjectileLook::FlyerArmed;
    if (AccentTint) { AccentTint->SetVectorParameterValue(TEXT("Tint"),FMath::Lerp(bFlyer ? FLinearColor(.85f,.16f,.08f) : ShownColor,FLinearColor::White,Pulse)); }
    // Without the accent the outline carries the warning's pulse, and a trap's print with it.
    if (EffectTint && !Accent->IsVisible()) { EffectTint->SetVectorParameterValue(TEXT("Tint"),FMath::Lerp(ShownColor,FLinearColor::White,Pulse*.6f)); }
    if (TrimTint && bFlyer) { TrimTint->SetVectorParameterValue(TEXT("Tint"),FMath::Lerp(TrimColor,FLinearColor::White,Pulse)); }
    // A wall or a bag that moved stands again on the ground under its new place.
    if (LaidAt.X!=TNumericLimits<double>::Max()
        && (!GetActorLocation().Equals(LaidAt,1.) || FMath::Abs(FRotator::NormalizeAxis(GetActorRotation().Yaw-LaidYaw))>.5f)) { LayLine(); }
    // The local body it appeared on collides with it again once it stands clear.
    if (ACharacter* Body=Ghost.Get())
    {
        FLDCreationFootprint Print;
        if (!ReadFootprint(Print) || !Print.Holds(LDProjectileProxyDetail::FootOf(*Body),Body->GetCapsuleComponent()->GetScaledCapsuleRadius()+2.))
        { ReleaseGhost(); }
    }
    PresentFence();
    if (Pose.Reached > 0) { Points.RemoveAt(0, Pose.Reached); }
}

void ALDObservedProjectileProxy::PresentFence()
{
    // P3-C 画地为牢: a zone holding a contested read (from the public match only) stands its low fence on its edge.
    const UWorld* World=GetWorld();
    const ALDGameState* State=World ? World->GetGameState<ALDGameState>() : nullptr;
    const bool bHold=State && Fence && !IsHidden() && !bAreaWarning && IsObservedZone(ShownLook) && ShownRadius>0.f
        && LDGroundRing::HoldsRead(GetActorLocation(),ShownRadius,State->PublicMatch);
    if (bHold==bFenceShown && (!bHold || FenceRadius==ShownRadius)) { return; }
    bFenceShown=bHold;
    FenceRadius=bHold ? ShownRadius : -1.f;
    Fence->ClearInstances();
    if (!bHold) { return; }
    if (!FenceTint)
    {
        UMaterialInterface* Material=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Lockdown/Generated/Materials/M_Character.M_Character"));
        if (!Material) { return; }
        FenceTint=UMaterialInstanceDynamic::Create(Material,this);
        Fence->SetMaterial(0,FenceTint);
    }
    FenceTint->SetVectorParameterValue(TEXT("Tint"),ShownColor);
    TArray<FTransform> Parts;
    if (!LDGroundRing::FenceTransforms(ShownRadius,Parts)) { return; }
    // The proxy stands Lift over the ground; the fence stands on it.
    for (FTransform& Part : Parts)
    {
        Part.AddToTranslation(FVector(0.,0.,-LDProjectileProxyDetail::Lift));
        Fence->AddInstance(Part);
    }
}

bool ALDObservedProjectileProxy::ReadGroundIndicator(FLDObservedProjectileView& Out, double& RemainingSeconds, FLinearColor& Color, double* OutSpanSeconds) const
{
    // Mechanics phase 2: a wall still rising on the authority shows where it will stand (its warning) until it stands.
    const bool bRising=ShownLook==ELDObservedProjectileLook::BagWall && WarningAtServerSec>PresentedAtServerSec;
    if (IsHidden() || Points.IsEmpty() || (!bAreaWarning && !bRising && !UsesSlateIndicator(ShownLook))) { return false; }
    Out.Handle = ObservedHandle;
    Out.Look = ShownLook;
    Out.PositionCm = GetActorLocation();
    Out.Heading = FRotator::CompressAxisToShort(ShownHeading.Yaw);
    Out.RadiusCm = ShownRadius;
    Out.InnerRadiusCm = ShownInnerRadius;
    Out.AngleDegrees = ShownAngle;
    Out.LengthCm = ShownLength;
    if (ShownLook==ELDObservedProjectileLook::CordonTape && UnrollStartSec>=0.)
    {
        const double Share=FMath::Clamp((FPlatformTime::Seconds()-UnrollStartSec)/UnrollSeconds,0.,1.);
        Out.LengthCm = float(double(ShownLength)*(1.-FMath::Pow(1.-Share,2.)));
        if (Share>=1.) { UnrollStartSec=-1.; }
    }
    Out.bOwn = bShownOwn;
    Out.Elements = ShownElements;
    Out.Creation = ShownCreation;
    RemainingSeconds = FMath::Max(0., WarningAtServerSec - PresentedAtServerSec);
    if (OutSpanSeconds) { *OutSpanSeconds = WarningSpanSec > 0. ? WarningSpanSec : 0.; }
    Color = ShownColor;
    return true;
}

bool ALDObservedProjectileProxy::HasDecor(uint8& OutLook, bool& bOutFlight) const
{
    OutLook = uint8(ShownLook);
    bOutFlight = IsObservedFlight(ShownLook);
    FLinearColor Ink;
    // The authored projectile is the only visible flight body; keep it under a crowded decoration budget.
    if (ShownLook==ELDObservedProjectileLook::SkillProjectile) { return false; }
    // A wall's or tape's element loops are its interior decoration too.
    return (IsValid(Particles) && (bOutFlight || LDSliceVfx::EffectSystemOf(uint8(ShownLook), Ink) != LDSliceVfx::ESystem::Count))
        || !ElementLoops.IsEmpty();
}

void ALDObservedProjectileProxy::ShowDecor(bool bShow)
{
    bDecorShown = bShow;
    if (IsValid(Particles) && Particles->IsVisible() != bShow) { Particles->SetVisibility(bShow); }
    for (UNiagaraComponent* Loop : ElementLoops)
    {
        if (IsValid(Loop) && Loop->IsVisible() != bShow) { Loop->SetVisibility(bShow); }
    }
}

void ALDObservedProjectileProxy::PlayBurst(bool bEnd)
{
    if (ShownLook==ELDObservedProjectileLook::SkillProjectile || UsesSlateIndicator(ShownLook) || bAreaWarning
        || (bEnd && (!bPlaced || !bNaturalEnd))) { return; }
    LDHitVfx::EBurst Kind;
    FLinearColor Tint;
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    if (!Impacts || (!bEnd && IsHidden())) { return; }
    // Its sound plays whatever the effect strength.
    LDAudioFeel::CreationEdge(*this, bShownOwn, ShownLook, bEnd, Impacts->FloorUnder(GetActorLocation()) + FVector(0, 0, 40));
    // Looks with a designed appear or end of their own: the armour's shards, the decoy going off, the brick and the bag
    // landing in dust. A slipper, a tape and a bag wall simply stand there.
    {
        const FVector Floor=Impacts->FloorUnder(GetActorLocation()),Chest=Floor+FVector(0,0,95);
        LDSliceVfx::FLook Look;
        Look.EffectScale=Impacts->LocalEffectScale();
        switch (ShownLook)
        {
        case ELDObservedProjectileLook::ShardBurst:
            if (!bEnd) { Impacts->PlayFree(LDSliceVfx::ESystem::ShardBurst,Floor,Chest,FLinearColor::White,FMath::Max(ShownRadius,80.f),1.2f,Look); }
            return;
        case ELDObservedProjectileLook::CreationBurst:
            // A bag or a trap going off: its element's own hit at the blast's radius, a plain one in dust. A wall blows along its
            // line: the same blast at points spread over it.
            if (!bEnd)
            {
                const uint8 Main=LDObservation::MainElementOf(ShownElements);
                const float Radius=FMath::Max(ShownRadius,80.f);
                const LDSliceVfx::ESystem Hit=Main==uint8(ELDCombatElement::Fire) ? LDSliceVfx::ESystem::FireHit
                    : Main==uint8(ELDCombatElement::Water) ? LDSliceVfx::ESystem::WaterHit
                    : Main==uint8(ELDCombatElement::Chill) ? LDSliceVfx::ESystem::ChillHit
                    : Main==uint8(ELDCombatElement::Rot) ? LDSliceVfx::ESystem::RotHit : LDSliceVfx::ESystem::Count;
                const FVector Way=ShownHeading.Vector().GetSafeNormal2D();
                const int32 Spots=ShownLength>1.f ? FMath::Clamp(FMath::CeilToInt32(ShownLength/Radius)+1,2,5) : 1;
                for (int32 Index=0; Index<Spots; ++Index)
                {
                    const double Along=Spots>1 ? (double(Index)/double(Spots-1)-.5)*double(ShownLength) : 0.;
                    const FVector At=Spots>1 ? Impacts->FloorUnder(GetActorLocation()+Way*Along) : Floor;
                    if (Hit!=LDSliceVfx::ESystem::Count) { Impacts->PlayFree(Hit,At,At+FVector(0,0,95),LDSliceVfx::ElementInk(Main),Radius,.8f,Look); }
                    else if (Main==uint8(ELDCombatElement::Shock)) { Impacts->PlayPack(LDSliceVfx::EPack::LightningHit,At+FVector(0,0,40),.6f); }
                    else { Impacts->PlayFree(LDSliceVfx::ESystem::AreaPlain,At,At,FLinearColor(.95f,.55f,.2f),Radius,.5f,Look); }
                    Impacts->PlayPack(LDSliceVfx::EPack::DustRing,At+FVector(0,0,4),FMath::Clamp(Radius/300.f,.4f,.9f));
                }
                LDAudioFeel::CreationBurst(*this,bShownOwn,ShownElements,Floor+FVector(0,0,40));
            }
            return;
        case ELDObservedProjectileLook::Bag:
            if (!bEnd) { Impacts->PlayPack(LDSliceVfx::EPack::DustRing,Floor+FVector(0,0,4),.4f); }
            return;
        case ELDObservedProjectileLook::FlyerArming:
        case ELDObservedProjectileLook::FlyerArmed:
            // A spring trap's end is its plate snapping (End); it never bursts.
            if (bEnd && !LDMechanicFeel::Legacy()) { return; }
            break;
        case ELDObservedProjectileLook::AreaFire:
            // A fire area catches: the flame wall of a seethe at the area's own radius, once.
            if (!bEnd)
            {
                Impacts->PlayFree(LDSliceVfx::ESystem::SeetheBurst,Floor,Floor,LDSliceVfx::ElementInk(uint8(ELDCombatElement::Fire)),
                    FMath::Max(ShownRadius,80.f),.7f,Look);
            }
            return;
        case ELDObservedProjectileLook::BagWall:
            // A wall going up throws dust off its foot along its length, and leaves in a spill of chips and dust.
            if (!LDMechanicFeel::Legacy())
            {
                const FVector Way=ShownHeading.Vector().GetSafeNormal2D();
                const int32 Spots=FMath::Clamp(FMath::CeilToInt32(ShownLength/150.f)+1,2,5);
                for (int32 Index=0; Index<Spots; ++Index)
                {
                    const double Along=(double(Index)/double(Spots-1)-.5)*double(ShownLength);
                    const FVector At=Impacts->FloorUnder(GetActorLocation()+Way*Along);
                    Impacts->PlayPack(LDSliceVfx::EPack::DustRing,At+FVector(0,0,4),bEnd ? .55f : .4f);
                    if (bEnd) { Impacts->PlayFree(LDSliceVfx::ESystem::HitBasic,At+FVector(0,0,110),At+FVector(0,0,50),
                        FLinearColor(.2f,.195f,.185f),70.f,.5f,Look); }
                }
            }
            return;
        default: break;
        }
    }
    // A look with its own designed system has no particle-kit burst.
    if (FLinearColor Ink; LDSliceVfx::EffectSystemOf(uint8(ShownLook),Ink)!=LDSliceVfx::ESystem::Count) { return; }
    if (!Impacts || (!bEnd && IsHidden()) || !(bEnd ? LDHitVfx::EndBurstOf(ShownLook,Kind,Tint) : LDHitVfx::AppearBurstOf(ShownLook,Kind,Tint))) { return; }
    const LDHitVfx::FBurst Burst=LDHitVfx::BurstOf(Kind,Tint,Impacts->LocalEffectScale());
    if (bEnd) { Impacts->Kit(GetActorLocation(),Burst); }
    else { Impacts->Kit(GetActorLocation(),Burst,*this); }
}

void ALDObservedProjectileProxy::CopyRiseArt()
{
    if (!IsValid(RiseArt))
    {
        RiseArt=NewObject<UInstancedStaticMeshComponent>(this,NAME_None,RF_Transient);
        RiseArt->SetupAttachment(RootComponent);
        RiseArt->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        RiseArt->SetCanEverAffectNavigation(false);
        RiseArt->SetCastShadow(true);
        RiseArt->RegisterComponent();
    }
    const UInstancedStaticMeshComponent* Body=WallBody();
    RiseArt->SetStaticMesh(Body->GetStaticMesh());
    RiseArt->EmptyOverrideMaterials();
    for (int32 Index=0; Index<Body->GetNumMaterials(); ++Index) { RiseArt->SetMaterial(Index,Body->GetMaterial(Index)); }
    RiseArt->ClearInstances();
    for (int32 Index=0; Index<Body->GetInstanceCount(); ++Index)
    {
        FTransform Each;
        if (Body->GetInstanceTransform(Index,Each,false)) { RiseArt->AddInstance(Each); }
    }
    RiseArt->SetVisibility(true);
    if (bWallArt && IsValid(PropArt)) { PropArt->SetVisibility(false); }
    // The real segments keep their collision (visibility never changes it) and only stop drawing while the copy moves.
    Shape->SetVisibility(false);
}

void ALDObservedProjectileProxy::PresentRise()
{
    const double Now=FPlatformTime::Seconds();
    const double Height=ALDCombatBagBlocker::HeightCm;
    if (SinkStartSec>=0.)
    {
        // Ending of its own: the segments (collision already off) settle into the ground.
        const double Share=FMath::Clamp((Now-SinkStartSec)/SinkSeconds,0.,1.);
        const double Eased=Share*Share;
        WallBody()->SetRelativeLocation(FVector(0,0,-Height*.9*Eased));
        WallBody()->SetRelativeScale3D(FVector(1.,1.,FMath::Max(.05,1.-.6*Eased)));
        return;
    }
    if (RiseStartSec<0. || !IsValid(RiseArt)) { return; }
    const double Share=FMath::Clamp((Now-RiseStartSec)/RiseSeconds,0.,1.);
    // Out of the ground fast, a small overshoot, then still.
    const double Eased=1.-FMath::Pow(1.-Share,3.);
    const double Over=Share<1. ? FMath::Sin(Share*UE_DOUBLE_PI)*.06 : 0.;
    RiseArt->SetRelativeLocation(FVector(0,0,-Height*(1.-Eased)));
    RiseArt->SetRelativeScale3D(FVector(1.,1.,FMath::Max(.05,Eased+Over)));
    if (Share>=1.)
    {
        RiseStartSec=-1.;
        RiseArt->SetVisibility(false);
        RiseArt->ClearInstances();
        WallBody()->SetVisibility(true);
    }
}

void ALDObservedProjectileProxy::PresentFuse(double AtServerSec)
{
    // A trap stepped on (FlyerArmed -> FlyerArming): a click where it lies, then a fuse beeping and flashing faster to the blast.
    if (ShownLook!=ELDObservedProjectileLook::FlyerArming || WarningAtServerSec<=0. || LDMechanicFeel::Legacy())
    { FuseBeepAtServerSec=-1.; return; }
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    if (!Impacts || IsHidden()) { return; }
    const double Left=FMath::Max(0.,WarningAtServerSec-AtServerSec);
    const FVector At=Impacts->FloorUnder(GetActorLocation())+FVector(0,0,12);
    const bool bFirst=FuseBeepAtServerSec<0.;
    // Every beep comes sooner, from a third of a second to a twelfth over the fuse's last moment.
    const double Gap=FMath::Clamp(Left*.3,.08,.33);
    if (!bFirst && AtServerSec<FuseBeepAtServerSec+Gap) { return; }
    FuseBeepAtServerSec=AtServerSec;
    LDSliceVfx::FLook Look;
    Look.EffectScale=Impacts->LocalEffectScale();
    Look.bFocus=bShownOwn;
    const float Urgency=float(1.-FMath::Clamp(Left/FMath::Max(WarningSpanSec,.1),0.,1.));
    Impacts->PlayFree(LDSliceVfx::ESystem::CritBurst,At,At+FVector(0,0,30),FLinearColor(1.f,.22f,.08f),28.f+30.f*Urgency,.16f,Look);
    if (bFirst) { LDAudioFeel::WorldCue(*this,ELDAudioCue::UIClick,At,1.f); }
    if (ULDAudioSubsystem* Audio=GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr)
    { Audio->PlayAt(ELDAudioCue::CountdownTick,At,.75f,1.25f+.55f*Urgency); }
}

void ALDObservedProjectileProxy::ClearFlightWake()
{
    if (IsValid(FlightWake)) { FlightWake->DestroyComponent(); }
    FlightWake=nullptr;
}

void ALDObservedProjectileProxy::PlayFlightTier(const FLDObservedProjectileView& Projectile, const FVector& At)
{
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    if (!Impacts || IsHidden()) { return; }
    const uint8 Tier=LDObservation::FlightTierOf(Projectile.FlightVisual);
    // Its whistle and boom play whatever the effect strength, as a creation's sound does.
    LDAudioFeel::FlightTier(*this, Projectile.bOwn, Tier, At);
    // The sonic ring only at a launch seen from its start, across the path (its ring plane faces the heading).
    const LDSliceVfx::FFlightTierLook Look=LDSliceVfx::FlightTierLookOf(Tier);
    if (Look.BoomRingScale>0.f && (Projectile.FlightVisual & LDObservation::OngoingSkillFlight)==0)
    {
        const float Yaw=float(Projectile.Heading)/65536.f*360.f;
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing, At, Look.BoomRingScale, FRotator(90.f, Yaw, 0.f));
    }
}

void ALDObservedProjectileProxy::PresentFlightTier(const FVector& At, double AtServerSec)
{
    const LDSliceVfx::FFlightTierLook Look=LDSliceVfx::FlightTierLookOf(ShownFlightTier);
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    // Decoration under the relay's budget (ShowDecor): dropped first in a crowded fight, never the flight's body.
    if (!Impacts || IsHidden() || !bDecorShown || Impacts->LocalEffectScale()<=0.f) { ClearFlightWake(); return; }
    // A flight on its way back trails the return look (the sock's violet) whatever its speed tier.
    const bool bReturnWake=bShownReturning && !LDMechanicFeel::Legacy();
    if (Look.WakeWidth>0.f || bReturnWake)
    {
        const FVector Behind=At-ShownHeading.Vector().GetSafeNormal2D()*FlightWakeLengthCm;
        FlightWake=Impacts->ShowLoop(*RootComponent, FlightWake, LDSliceVfx::ESystem::DashWake, Behind, At,
            bReturnWake ? FLinearColor(.72f,.42f,1.f) : Look.WakeTint, FMath::Max(Look.WakeWidth, bReturnWake ? 26.f : 0.f),
            1.f, .4f, bShownOwn);
    }
    if (Look.DustEverySeconds>0.f && AtServerSec>=NextFlightDustAtSec)
    {
        NextFlightDustAtSec=AtServerSec+Look.DustEverySeconds;
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing, Impacts->FloorUnder(At)+FVector(0,0,4), Look.DustScale);
    }
}

void ALDObservedProjectileProxy::PlayCue(const FLDObservedProjectileView& Effect, double SampledAtServerSec)
{
    // A tape or link line is drawn by the slate indicator and its props: its cues still play at the line.
    const bool bLineCue=Effect.Look==ELDObservedProjectileLook::CordonTape && !LDMechanicFeel::Legacy();
    if ((UsesSlateIndicator(Effect.Look) && !bLineCue) || bAreaWarning || Effect.Cue==0 || Effect.CueAgePlusOneMs==0) { return; }
    // Identity is the authority time of the cue: the same cue in later samples is the one already shown.
    const double At=SampledAtServerSec-double(Effect.CueAgePlusOneMs-1)/1000.;
    if (ShownCue==Effect.Cue && FMath::Abs(At-ShownCueAtServerSec)<.002) { return; }
    ShownCue=Effect.Cue;
    ShownCueAtServerSec=At;
    ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr;
    if (!Impacts || IsHidden()) { return; }
    const FVector Here=Impacts->FloorUnder(FVector(Effect.PositionCm)+FVector(0,0,40));
    const FVector From=Impacts->FloorUnder(FVector(Effect.CueFromCm)+FVector(0,0,40));
    const float Radius=FMath::Max(Effect.RadiusCm,40.f);
    LDSliceVfx::FLook Look;
    Look.EffectScale=Impacts->LocalEffectScale();
    Look.bFocus=Effect.bOwn;
    switch (Effect.Cue)
    {
    case LDObservation::CueMoved:
        // Dust where it left, a wake along the way; a creation that is already there (a swap, a relocation) lands too.
        Impacts->PlayPack(LDSliceVfx::EPack::DustRing,From+FVector(0,0,4),.4f);
        if (FVector::Dist2D(From,Here)>20.) { Impacts->PlayFree(LDSliceVfx::ESystem::DashWake,From,Here,FLinearColor(.9f,.85f,.75f),Radius,.5f,Look); }
        if (FVector::Dist2D(From,Here)>=100.)
        { Impacts->PlayFree(LDSliceVfx::ESystem::SwapArrive,Here,Here+FVector(0,0,60),FLinearColor(.85f,.9f,1.f),Radius,.6f,Look); }
        break;
    case LDObservation::CueRebound:
        Impacts->PlayFree(LDSliceVfx::ESystem::BraceBurst,Here,Here+FVector(0,0,50),FLinearColor(.45f,.95f,1.f),Radius,.5f,Look);
        break;
    case LDObservation::CueAttached:
        Impacts->PlayFree(LDSliceVfx::ESystem::OwnMark,Here,Here,ShownColor,Radius,.6f,Look);
        break;
    case LDObservation::CueZapped:
        // The bounce reaches it as it reaches a body (the approved chain), from the bolt's previous point; a point out of
        // this observer's sight comes as the creation itself, and the strike shows there alone.
        if (FVector::Dist2D(From,Here)>20.)
        {
            Impacts->PlayFree(LDSliceVfx::ESystem::Chain,From+FVector(0,0,60),Here+FVector(0,0,30),
                LDSliceVfx::ElementInk(uint8(ELDCombatElement::Shock)),Effect.bOwn ? 56.f : 45.f,.26f,Look);
        }
        else { Impacts->PlayPack(LDSliceVfx::EPack::LightningHit,Here+FVector(0,0,30),.45f); }
        break;
    default: return;
    }
    LDAudioFeel::CreationCue(*this,Effect.bOwn,Effect.Cue,Here+FVector(0,0,40));
}

void ALDObservedProjectileProxy::EndPlay(const EEndPlayReason::Type Reason)
{
    ReleaseGhost();
    // Its launch or landing burst leaves with it; only a natural end's burst (PlayBurst(true)) plays on alone.
    if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr) { Impacts->ClearForActor(*this); }
    // P3-F: the parked flight component leaves with the view.
    if (IsValid(SpareFlight)) { SpareFlight->DestroyComponent(); }
    SpareFlight=nullptr;
    Super::EndPlay(Reason);
}

void ALDObservedProjectileProxy::StashFlightParticles()
{
    UNiagaraComponent* Parked=Particles;
    Particles=nullptr;
    if (!IsValid(Parked)) { return; }
    // Nothing of this flight survives into the next one: no finish callback, no simulation, nothing drawn.
    Parked->OnSystemFinished.RemoveDynamic(this,&ALDObservedProjectileProxy::OnFlightParticlesFinished);
    Parked->DeactivateImmediate();
    Parked->SetVisibility(false);
    Parked->SetComponentTickEnabled(false);
    if (IsValid(SpareFlight) && SpareFlight!=Parked) { SpareFlight->DestroyComponent(); }
    SpareFlight=Parked;
}

bool ALDObservedProjectileProxy::FinishSkillFlightParticles()
{
    if (ShownLook!=ELDObservedProjectileLook::SkillProjectile || !bDecorShown || !IsValid(Particles) || !Particles->IsActive()) { return false; }
    const auto Controller=Particles->GetSystemInstanceController();
    if (!Controller || !Controller->IsValid()) { return false; }
    Controller->WaitForConcurrentTickAndFinalize();
    FNiagaraSystemInstance* Instance=Controller->GetSystemInstance_Unsafe();
    if (!Instance || Instance->IsComplete()) { return false; }

    // Retire the gameplay handle now. The same emitter instances keep their existing particles and world transform.
    ObservedHandle.Invalidate();
    ClearFlightWake();
    SetActorHiddenInGame(false);
    for (const auto& Emitter : Instance->GetEmitters())
    {
        const FName Name=Emitter->GetEmitterHandle().GetName();
        if (Name==TEXT("Core_Mesh") || Name==TEXT("Core_Mesh001") || Name==TEXT("Core_Mesh002") || Name==TEXT("Core_Light"))
        {
            Emitter->HandleCompletion(true);
        }
    }
    Particles->OnSystemFinished.AddUniqueDynamic(this,&ALDObservedProjectileProxy::OnFlightParticlesFinished);
    SetLifeSpan(6.f);
    Particles->SetAgeUpdateMode(ENiagaraAgeUpdateMode::TickDeltaTime);
    Particles->SetComponentTickEnabled(true);
    Particles->Deactivate();
    return true;
}

void ALDObservedProjectileProxy::OnFlightParticlesFinished(UNiagaraComponent* Component)
{
    // P3-F: the relay parks the finished tail back into its idle pool (ALDWorldViewRelay::SyncProxies).
    bFlightFadeDone=true;
}

void ALDObservedProjectileProxy::Park()
{
    // As EndPlay: its launch or landing burst leaves with it.
    if (ULDImpactFxSubsystem* Impacts=GetWorld()?GetWorld()->GetSubsystem<ULDImpactFxSubsystem>():nullptr) { Impacts->ClearForActor(*this); }
    if (IsValid(Particles))
    {
        Particles->DeactivateImmediate();
        if (ShownLook==ELDObservedProjectileLook::SkillProjectile) { StashFlightParticles(); }
    }
    // A finished fading tail comes back here: its safety lifespan and fade state end with it.
    SetLifeSpan(0.f);
    bFlightFadeDone=false;
    SetActorHiddenInGame(true);
    Chalk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetActorEnableCollision(false);
    bCollides=false;
    ReleaseGhost();
    for (UNiagaraComponent* Loop : ElementLoops) { if (IsValid(Loop)) { Loop->DestroyComponent(); } }
    ElementLoops.Reset();
    ClearFlightWake();
    ShownFlightTier=0;
    NextFlightDustAtSec=-1.;
    bDecorShown=true;
    LaidAt=FVector(TNumericLimits<double>::Max());
    Shape->ClearInstances();
    Shape->SetVisibility(true);
    Shape->SetRelativeLocation(FVector::ZeroVector);
    Shape->SetRelativeScale3D(FVector::OneVector);
    if (IsValid(RiseArt)) { RiseArt->ClearInstances(); RiseArt->SetVisibility(false); }
    HidePropArt();
    SpringStartSec=-1.;
    bBoardArt=false;
    bRiseDue=false;
    RiseStartSec=-1.;
    SinkStartSec=-1.;
    UnrollStartSec=-1.;
    Skirt->ClearInstances();
    Fence->ClearInstances();
    bFenceShown=false;
    FenceRadius=-1.f;
    ShowCoreOrb(false);
    if (IsValid(OutlineArt)) { OutlineArt->SetVisibility(false); }
    if (IsValid(InnerArt)) { InnerArt->SetVisibility(false); }
    Trail->Restart(false);
    Points.Reset();
    bPlaced=false;
    ObservedHandle.Invalidate();
    EndedAt=-1;
    bNaturalEnd=false;
    ShownCue=0;
    ShownCueAtServerSec=-1;
    WarningAtServerSec=-1;
    WarningSpanSec=-1;
    PresentedAtServerSec=-1.;
    bAreaWarning=false;
    ShownRadius=-1;
    ParticleScale=-1.f;
}

void ALDObservedProjectileProxy::ShowCoreOrb(bool bShow)
{
    if (!bShow)
    {
        if (IsValid(CoreOrb)) { CoreOrb->DeactivateImmediate(); }
        return;
    }
    if (!FApp::CanEverRender()) { return; }
    if (!IsValid(CoreOrb))
    {
        static TWeakObjectPtr<UNiagaraSystem> Orb;
        if (!Orb.IsValid()) { Orb=LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/ElectricFX/Niagara/Electric/NS_Electric_Orb.NS_Electric_Orb")); }
        if (!Orb.IsValid()) { return; }
        CoreOrb=NewObject<UNiagaraComponent>(this,NAME_None,RF_Transient);
        CoreOrb->SetAutoActivate(false);
        CoreOrb->SetAsset(Orb.Get());
        CoreOrb->SetupAttachment(RootComponent);
        CoreOrb->SetRelativeScale3D(FVector(.32));
        CoreOrb->RegisterComponent();
    }
    if (!CoreOrb->IsActive()) { CoreOrb->Activate(true); }
}

void ALDObservedProjectileProxy::Wake(const FVector& At)
{
    SetActorLocation(At);
    SetActorHiddenInGame(false);
    Trail->Restart(true);
}

bool ALDObservedProjectileProxy::LastPath(FVector& Last, FVector& Next) const
{
    if (Points.IsEmpty()) { return false; }
    Last=Points.Last().Location;
    Next=Points.Num()>1 ? Last+(Last-Points[Points.Num()-2].Location) : Last;
    return true;
}

void ALDObservedProjectileProxy::End(double LocalSeconds, bool bInNaturalEnd)
{
    if (EndedAt < 0)
    {
        EndedAt = LocalSeconds; bNaturalEnd = bInNaturalEnd;
        // A wall that ran out where it was seen sinks into the ground (its blocker is already gone on the authority).
        if (ShownLook==ELDObservedProjectileLook::BagWall && bInNaturalEnd && !IsHidden() && !LDMechanicFeel::Legacy())
        {
            Shape->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            SetActorEnableCollision(false);
            bCollides=false;
            ReleaseGhost();
            if (IsValid(RiseArt)) { RiseArt->SetVisibility(false); }
            WallBody()->SetVisibility(true);
            RiseStartSec=-1.;
            SinkStartSec=LocalSeconds;
            return;
        }
        // A spring trap going off where it was seen: its plate snaps up toward the launch with a metallic clack and stands
        // sprung a moment (Mechanics phase 2).
        // Its 0.1 s fuse can fall between two samples: an armed plate ending where it was seen went off too.
        if ((ShownLook==ELDObservedProjectileLook::FlyerArming || ShownLook==ELDObservedProjectileLook::FlyerArmed) && bInNaturalEnd
            && !IsHidden() && !LDMechanicFeel::Legacy())
        {
            if (UStaticMesh* Sprung=LDCreationArtDetail::Mesh(*this,TEXT("creation_trap_sprung")))
            {
                Chalk->SetStaticMesh(Sprung);
                Chalk->EmptyOverrideMaterials();
                Chalk->SetVisibility(true);
            }
            if (ULDImpactFxSubsystem* Impacts=GetWorld() ? GetWorld()->GetSubsystem<ULDImpactFxSubsystem>() : nullptr)
            {
                LDSliceVfx::FLook Look;
                Look.EffectScale=Impacts->LocalEffectScale();
                const FVector Floor=Impacts->FloorUnder(GetActorLocation());
                const FVector Edge=Floor+ShownHeading.Vector().GetSafeNormal2D()*30.+FVector(0,0,30);
                Impacts->PlayFree(LDSliceVfx::ESystem::CritBurst,Edge,Edge+FVector(0,0,40),FLinearColor(1.f,.72f,.28f),46.f,.22f,Look);
                Impacts->PlayFree(LDSliceVfx::ESystem::HitBasic,Edge,Edge+ShownHeading.Vector().GetSafeNormal2D()*60.,FLinearColor(1.f,.72f,.28f)*.4f,55.f,.3f,Look);
                Impacts->PlayPack(LDSliceVfx::EPack::DustRing,Floor+FVector(0,0,4),.45f);
                if (ULDAudioSubsystem* Audio=GetWorld()->GetGameInstance() ? GetWorld()->GetGameInstance()->GetSubsystem<ULDAudioSubsystem>() : nullptr)
                {
                    Audio->PlayAt(ELDAudioCue::HitFinisher,Edge,.85f,1.75f);
                    Audio->PlayAt(ELDAudioCue::UIClick,Edge,1.f,.7f);
                }
            }
            SpringStartSec=LocalSeconds;
            return;
        }
    }
    if (SinkStartSec>=0. || SpringStartSec>=0.) { return; }
    if (!IsObservedFlight(ShownLook) || ShownLook==ELDObservedProjectileLook::SkillProjectile)
    { SetActorHiddenInGame(true); }
}

bool ALDObservedProjectileProxy::IsFinished(double AtServerSec, double LocalSeconds) const
{
    if (SinkStartSec>=0. && LocalSeconds-SinkStartSec<SinkSeconds) { return false; }
    if (SpringStartSec>=0. && LocalSeconds-SpringStartSec<SpringShowSeconds) { return false; }
    return EndedAt >= 0 && (!IsObservedFlight(ShownLook) || ShownLook==ELDObservedProjectileLook::SkillProjectile
        || Points.IsEmpty() || AtServerSec >= Points.Last().At || LocalSeconds - EndedAt >= EndSeconds);
}

ALDWorldViewRelay::ALDWorldViewRelay()
{
    bReplicates = true;
    bOnlyRelevantToOwner = true;
    bAlwaysRelevant = false;
    SetNetUpdateFrequency(10);
    PrimaryActorTick.bCanEverTick = true;
}

void ALDWorldViewRelay::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(ALDWorldViewRelay, BossMusic, COND_OwnerOnly);
}

void ALDWorldViewRelay::PublishBossMusic(const FLDBossMusicView& View)
{
    check(HasAuthority());
    BossMusic = View;
}

void ALDWorldViewRelay::FreezeForWorldTeardown()
{
    bFrozenForTeardown = true;
    bFogBlending = false;
    SetActorTickEnabled(false);
    if (FogTexture && FogTexture->GetResource())
    {
        FlushRenderingCommands();
    }
}

bool ALDWorldViewRelay::IsShuttingDown() const
{
    const UWorld* World = GetWorld();
    const auto* GI = World ? World->GetGameInstance<ULDGameInstance>() : nullptr;
    return bFrozenForTeardown || !World || World->bIsTearingDown || (GI && GI->IsLeavingWorld(World));
}

void ALDWorldViewRelay::EndPlay(const EEndPlayReason::Type Reason)
{
    if (FogMaterial) { FogMaterial->SetScalarParameterValue(TEXT("CoverageActive"), 0); }
    GroundFog.Reset();
    FreezeForWorldTeardown();
    TArray<FLDObservedClear> Cleared;
    Receiver.Reset(ELDObservedClearReason::Disconnected, Cleared);
    LastClears = Cleared;
    for (auto& Pair : Proxies) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    Proxies.Empty();
    for (auto& Pair : ProjectileProxies) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    ProjectileProxies.Empty();
    for (auto& Pair : GroundProxies) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    GroundProxies.Empty();
    for (ALDObservedProjectileProxy* Idle : IdleProjectileProxies) { if (IsValid(Idle)) { Idle->Destroy(); } }
    IdleProjectileProxies.Empty();
    for (const auto& Tail : FadingFlights) { if (Tail.IsValid()) { Tail->Destroy(); } }
    FadingFlights.Empty();
    for (ALDObservedGroundProxy* Idle : IdleGroundProxies) { if (IsValid(Idle)) { Idle->Destroy(); } }
    IdleGroundProxies.Empty();
    if (IsValid(TetherRopes)) { TetherRopes->Destroy(); }
    TetherRopes = nullptr;
    for (auto& Pair : RecoveryOrbProxies) { if (IsValid(Pair.Value)) { Pair.Value->Destroy(); } }
    RecoveryOrbProxies.Empty();
    Super::EndPlay(Reason);
}

bool ALDWorldViewRelay::EnsureCatalog(FString& Error)
{
    if (bCatalogReady) { Error.Reset(); return true; }
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    if (!LDDemoEntry::LoadRuntimeContent(Content, Error) || !Content || !Catalog.Build(*Content, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("Observation requires the approved Demo content on this connection."); }
        return false;
    }
    bCatalogReady = true;
    return true;
}

bool ALDWorldViewRelay::ExpectedWorld(FLDWorldRevision& Out) const
{
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Registry || !Registry->Enabled()) { return false; }
    Out = Registry->Revision();
    return Out.IsValid();
}

void ALDWorldViewRelay::Refuse(const FString& Error)
{
    UE_LOG(LogLDWorld, Error, TEXT("LD_OBSERVATION_PROTOCOL_REJECTED %s"), *Error);
    TArray<FLDObservedClear> Cleared;
    Receiver.Reset(ELDObservedClearReason::ProtocolRejected, Cleared);
    Present(Cleared);
}

void ALDWorldViewRelay::ClientFullView_Implementation(const FLDWorldView& View)
{
    if (IsShuttingDown()) { return; }
    PeakViewWireBytes = FMath::Max(PeakViewWireBytes, View.ReceivedWireBytes);
    FString Error;
    FLDWorldRevision ExpectedRevision;
    if (!EnsureCatalog(Error) || !ExpectedWorld(ExpectedRevision))
    {
        Refuse(Error.IsEmpty() ? FString(TEXT("The Demo world registry is unavailable for observation.")) : Error);
        return;
    }
    TArray<FLDObservedClear> Cleared;
    const double Arrival = FPlatformTime::Seconds();
    const FLDObservedFrameReceiver::EResult Result = Receiver.AcceptFull(View, ExpectedRevision, Catalog, Arrival, Cleared, Error);
    if (Result == FLDObservedFrameReceiver::EResult::Rejected)
    {
        Refuse(Error);
        return;
    }
    if (Result == FLDObservedFrameReceiver::EResult::Applied)
    {
        // Only an accepted frame advances the presentation clock and measures arrival lateness.
        using namespace LDObservedPresentation;
        const double SinceUpdate = bClock ? Arrival - ClockUpdatedAt : 0.0;
        ClockOffset = TrackOffset(bClock, ClockOffset, SinceUpdate, Arrival, View.SampledAtServerSec);
        Lateness = bClock ? TrackLateness(Lateness, SinceUpdate, Arrival - View.SampledAtServerSec - ClockOffset) : 0.0;
        bClock = true;
        ClockUpdatedAt = Arrival;
        const FTiming Target = Timing(Lateness, double(ALDVisionDirector::PublishPeriodMs) / 1000.0);
        TargetDelay = Target.DelaySeconds;
        Receiver.SetStaleAfter(TrackTimeout(Receiver.GetStaleAfter(), Target.StaleAfterSeconds, SinceUpdate));
    }
    Present(Cleared);
}

void ALDWorldViewRelay::ClientConsumedImpact_Implementation(const FGuid& Flight, FVector_NetQuantize Centre, const FGuid& Body, uint32 Epoch, uint32 OwnLife)
{
    if (IsShuttingDown()) { return; }
    // Full views and consumption share this actor channel. Discard the last interpolation sample before showing the burst.
    Receiver.RemoveConsumedFlight(Flight);
    TObjectPtr<ALDObservedProjectileProxy> Proxy;
    if (ProjectileProxies.RemoveAndCopyValue(Flight, Proxy) && IsValid(Proxy)) { ParkProjectileProxy(Proxy,true); }
#if WITH_DEV_AUTOMATION_TESTS
    if (FParse::Param(FCommandLine::Get(), TEXT("LDFanDuel")))
    {
        UE_LOG(LogLDWorld, Log, TEXT("LD_FAN_RETIRE frame=%llu handle=%s existed=%d hidden=%d"), GFrameCounter, *Flight.ToString(), int32(IsValid(Proxy)), int32(!IsValid(Proxy) || !Proxy->ObservedHandle.IsValid() || Proxy->IsHidden()));
    }
#endif
    if (ALDPlayerController* Viewer = Cast<ALDPlayerController>(GetOwner()))
    {
        Viewer->PresentBodyHitFx(ELDObservedBodyHitFx::SkillProjectileImpact, Centre, Body, Epoch, OwnLife);
    }
}

void ALDWorldViewRelay::ClientPresentedHit_Implementation(const FLDObservedHitReceipt& Hit)
{
    if (IsShuttingDown() || !bClock) { return; }
    const double Arrival = FPlatformTime::Seconds();
    TArray<FLDObservedClear> Cleared;
    if (Receiver.Tick(Arrival, Cleared))
    {
        ++Timeouts;
        Present(Cleared);
    }
    float Age = 0.f;
    if (!LDObservedPresentation::ImmediateHitAge(Receiver.Read(), Hit, Arrival - ClockOffset, Age)) { return; }
    const TObjectPtr<ALDObservedEntityProxy>* Found = Proxies.Find(Hit.Handle);
    ALDObservedEntityProxy* Proxy = Found ? Found->Get() : nullptr;
    if (IsValid(Proxy) && Proxy->ObservedHandle == Hit.Handle && Proxy->ObservedEpoch == Hit.ObservationEpoch)
    {
        if (Hit.bIncoming)
        {
            Proxy->AttackerMarkUntil = FMath::Max(Proxy->AttackerMarkUntil, Arrival + LDObservedPresentation::AttackerMarkSeconds - Age);
            IncomingBlows.RemoveAll([&Hit, Arrival](const FIncomingBlow& Each) { return Each.Handle == Hit.Handle || Arrival - Each.AtSeconds > LDObservedPresentation::AttackerMarkSeconds; });
            IncomingBlows.Add({Hit.Handle, Arrival - Age, Proxy->GetActorLocation()});
        }
        else if (Proxy->PresentImmediateHit(Age, Hit.HitLook, Hit.HitFlags, Hit.HitId, Hit.OccurredAtMs)) { ++AcceptedImmediateHits; }
    }
}

void ALDWorldViewRelay::ClientConceal_Implementation(const FLDObservedConceal& Notice)
{
    if (IsShuttingDown()) { return; }
    FString Error;
    TArray<FLDObservedClear> Cleared;
    if (Receiver.AcceptConceal(Notice, Cleared, Error) == FLDObservedFrameReceiver::EResult::Rejected)
    {
        Refuse(Error);
        return;
    }
    Present(Cleared);
}

void ALDWorldViewRelay::ClientTermination_Implementation(const FLDObservedTerminationNotice& Notice)
{
    if (IsShuttingDown()) { return; }
    FString Error;
    TArray<FLDObservedClear> Cleared;
    if (Receiver.AcceptTermination(Notice, Cleared, Error) == FLDObservedFrameReceiver::EResult::Rejected)
    {
        Refuse(Error);
        return;
    }
    Present(Cleared);
}

void ALDWorldViewRelay::Present(const TArray<FLDObservedClear>& Cleared)
{
    LastClears = Cleared;
    for (const FLDObservedClear& Clear : Cleared)
    {
        TObjectPtr<ALDObservedEntityProxy> Proxy;
        if (!Proxies.RemoveAndCopyValue(Clear.Handle, Proxy) || !IsValid(Proxy)) { continue; }
        // Only an authorized observed death falls; leaving sight leaves a fog silhouette that belongs to no body (P1-D: the
        // label, ring and pick volume go with the proxy this frame); timeouts and resets simply remove the body.
        if (Clear.Reason == ELDObservedClearReason::ObservedDeath) { Proxy->PlayDeathFall(Clear); }
        else if (LDObservedPresentation::LeavesSilhouette(Clear.Reason)) { Proxy->LeaveSilhouette(); }
        Proxy->Destroy();
    }
    SyncProxies();
}

int32 ALDWorldViewRelay::TetherRopeCount() const
{
    return IsValid(TetherRopes) ? TetherRopes->ShownRopes() : 0;
}

void ALDWorldViewRelay::PresentTetherRopes(const ALDPlayerController& Owning)
{
    // 连体婴: each public rope between its two bodies as this viewer presents them (the own pawn, or a body in its current
    // frame). A rope with an end out of sight is not drawn, so it never shows where a hidden body stands.
    TArray<ALDTetherRopeView::FEnds> Wanted;
    const UWorld* World = GetWorld();
    const ALDGameState* Public = World ? World->GetGameState<ALDGameState>() : nullptr;
    const FLDObservedFrameRead Read = Receiver.Read();
    const FLDWorldView* Frame = Read.Status == ELDObservedViewStatus::Current ? Read.Frame : nullptr;
    if (Public && FApp::CanEverRender() && Public->PublicMatch.Daily.Has(ELDDailyModifier::Tether))
    {
        const FGuid Own = Owning.OwnerState.ContenderId;
        const APawn* OwnBody = Owning.GetPawn();
        const auto Where = [&](const FGuid& Contender, FVector& Out)
        {
            if (Contender == Own) { if (!OwnBody) { return false; } Out = OwnBody->GetActorLocation(); return true; }
            if (!Frame) { return false; }
            for (const FLDObservedUnitView& Unit : Frame->Units)
            {
                if (Unit.Kind == ELDObservedUnitKind::Contender && Unit.ContenderId == Contender)
                { return ReadPresentedLocation(Unit.Handle, Unit.ObservationEpoch, Out); }
            }
            return false;
        };
        // Tied at the hips: a little under the body centre.
        const FVector Hip(0, 0, -15);
        for (const FLDDailyTetherView& Tie : Public->PublicMatch.Daily.Tethers)
        {
            ALDTetherRopeView::FEnds Ends;
            if (!Where(Tie.A, Ends.A) || !Where(Tie.B, Ends.B)) { continue; }
            Ends.A += Hip;
            Ends.B += Hip;
            Ends.LengthCm = Tie.LengthCm;
            Wanted.Add(Ends);
        }
    }
    if (Wanted.IsEmpty() && !IsValid(TetherRopes)) { return; }
    if (!IsValid(TetherRopes))
    {
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags |= RF_Transient;
        Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        TetherRopes = GetWorld()->SpawnActor<ALDTetherRopeView>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
        if (!TetherRopes) { return; }
    }
    TetherRopes->Show(Wanted);
}

bool ALDWorldViewRelay::ReadPresentedLocation(const FGuid& Handle, uint32 ObservationEpoch, FVector& OutWorld, bool* bRecentAttacker) const
{
    if (bRecentAttacker) { *bRecentAttacker = false; }
    const TObjectPtr<ALDObservedEntityProxy>* Proxy = Proxies.Find(Handle);
    if (!ReadPresentedBody(Handle, ObservationEpoch) || !Proxy) { return false; }
    OutWorld = (*Proxy)->GetActorLocation();
    if (bRecentAttacker) { *bRecentAttacker = FPlatformTime::Seconds() < (*Proxy)->AttackerMarkUntil; }
    return true;
}

const ULDHumanoidVisualComponent* ALDWorldViewRelay::ReadPresentedBody(const FGuid& Handle, uint32 ObservationEpoch) const
{
    FLDObservedUnitView Unit;
    const TObjectPtr<ALDObservedEntityProxy>* Proxy = Proxies.Find(Handle);
    return Proxy && IsValid(*Proxy) && (*Proxy)->ObservedEpoch == ObservationEpoch && Receiver.FindUnit(Handle, ObservationEpoch, Unit)
        ? (*Proxy)->PresentedBody() : nullptr;
}

bool ALDWorldViewRelay::ReadGroundIndicator(const FGuid& Handle, FLDObservedProjectileView& Out, double& RemainingSeconds, FLinearColor& Color, double* OutSpanSeconds) const
{
    // The caller enumerates only handles in its current authorized observer frame.
    const TObjectPtr<ALDObservedProjectileProxy>* Proxy = ProjectileProxies.Find(Handle);
    return Proxy && IsValid(*Proxy) && (*Proxy)->ReadGroundIndicator(Out, RemainingSeconds, Color, OutSpanSeconds);
}

bool ALDWorldViewRelay::PickPresentedUnit(const FVector& RayStart, const FVector& RayDirection, double AngleTolerance,
    FGuid& OutHandle, uint32& OutEpoch) const
{
    OutHandle.Invalidate();
    OutEpoch = 0;
    const FLDObservedFrameRead Read = Receiver.Read();
    if (!Read.Frame || Read.Status != ELDObservedViewStatus::Current
        || RayStart.ContainsNaN() || RayDirection.ContainsNaN() || RayDirection.IsNearlyZero()) { return false; }
    const FVector End = RayStart + RayDirection.GetSafeNormal() * 2000000.;
    double Closest = 1.;
    FHitResult Obstruction;
    if (GetWorld()->LineTraceSingleByChannel(Obstruction,RayStart,End,ECC_GameTraceChannel2))
    { Closest=Obstruction.Time; }
    const auto* Viewer=Cast<ALDPlayerController>(GetOwner());
    const auto* OwnBody=Viewer ? Cast<ALDCharacter>(Viewer->GetPawn()) : nullptr;
    double OwnFraction=1.;
    const bool bOwnModelHit = OwnBody && OwnBody->Body->TracePresentedModel(RayStart,End,OwnFraction);
    const bool bOwnModelFirst = bOwnModelHit && OwnFraction <= Closest;
    if (bOwnModelHit)
    { Closest=FMath::Min(Closest,OwnFraction); }
    for (const FLDObservedUnitView& Unit : Read.Frame->Units)
    {
        const auto* Proxy = Proxies.Find(Unit.Handle);
        if (!Proxy || !IsValid(*Proxy) || (*Proxy)->ObservedEpoch != Unit.ObservationEpoch) { continue; }
        double Fraction = 1.;
        if ((*Proxy)->TracePresentedModel(RayStart, End, Fraction)
            && (Fraction < Closest || (Fraction == Closest && OutHandle.IsValid() && Unit.Handle < OutHandle)))
        {
            Closest = Fraction;
            OutHandle = Unit.Handle;
            OutEpoch = Unit.ObservationEpoch;
        }
    }
    if (OutHandle.IsValid()) { return true; }
    if (bOwnModelFirst) { return false; }
    // No model surface under the pointer: the nearest pick volume around it on screen, never through a sight blocker; among
    // volumes nearly as near, the most urgent public threat (P1-B, LDModelPicking::PickSnapCandidate).
    const double Reach = (End - RayStart).Size() * (Obstruction.bBlockingHit ? Obstruction.Time : 1.);
    TArray<FGuid, TInlineAllocator<4>> Carriers;
    const ALDGameState* Public = GetWorld()->GetGameState<ALDGameState>();
    if (Public && Public->PublicMatch.Generation == Read.Frame->MatchGeneration)
    {
        for (const FLDEmblemView& Emblem : Public->PublicMatch.Emblems) { if (Emblem.Carrier.IsValid()) { Carriers.Add(Emblem.Carrier); } }
        for (const FLDObjectiveView& Goal : Public->PublicMatch.Objectives)
        { if (Goal.Kind == ELDObjectiveKind::Escort && Goal.Carrier.IsValid()) { Carriers.Add(Goal.Carrier); } }
    }
    TArray<LDModelPicking::FSnapCandidate, TInlineAllocator<8>> Candidates;
    TArray<uint32, TInlineAllocator<8>> Epochs;
    for (const FLDObservedUnitView& Unit : Read.Frame->Units)
    {
        const auto* Proxy = Proxies.Find(Unit.Handle);
        if (!Proxy || !IsValid(*Proxy) || (*Proxy)->ObservedEpoch != Unit.ObservationEpoch) { continue; }
        FVector Foot, Top;
        double Radius = 0., Angle = 0., Along = 0.;
        if (!(*Proxy)->PresentedPickVolume(Foot, Top, Radius)
            || !LDModelPicking::NearVolume(RayStart, RayDirection, Reach, Foot, Top, Radius, AngleTolerance, Angle, Along))
        { continue; }
        LDModelPicking::FSnapCandidate& Candidate = Candidates.AddDefaulted_GetRef();
        Candidate.Angle = Angle;
        Candidate.Handle = Unit.Handle;
        Candidate.Threat = Unit.Kind == ELDObservedUnitKind::Contender
            ? (Unit.ContenderId.IsValid() && Carriers.Contains(Unit.ContenderId) ? LDModelPicking::ESnapThreat::Carrier
                : LDModelPicking::ESnapThreat::Contender)
            : Catalog.BossCreatures.Contains(Unit.CreatureId) ? LDModelPicking::ESnapThreat::Boss : LDModelPicking::ESnapThreat::Camp;
        Epochs.Add(Unit.ObservationEpoch);
    }
    const int32 Picked = LDModelPicking::PickSnapCandidate(Candidates);
    if (Picked != INDEX_NONE)
    {
        OutHandle = Candidates[Picked].Handle;
        OutEpoch = Epochs[Picked];
    }
    return OutHandle.IsValid();
}

bool ALDWorldViewRelay::ReadPresentationTime(double& OutAtServerSec) const
{
    if (!bClock) { return false; }
    OutAtServerSec = PresentationAt(FPlatformTime::Seconds());
    return true;
}

void ALDWorldViewRelay::SyncProxies()
{
    const FLDObservedFrameRead Snapshot = Receiver.Read();
    const bool bCurrent = Snapshot.Frame && Snapshot.Status == ELDObservedViewStatus::Current;
    FadingFlights.RemoveAllSwap([&](const TWeakObjectPtr<ALDObservedProjectileProxy>& Tail)
    {
        if (!Tail.IsValid()) { return true; }
        if (!Tail->IsFlightFadeDone() && bCurrent && CoversPoint(*Snapshot.Frame,Tail->GetActorLocation())) { return false; }
        // P3-F: a finished tail, or one that left sight, goes back to the idle pool with its flight component parked.
        ParkProjectileProxy(Tail.Get());
        return true;
    });
    TSet<FGuid> Shown;
    if (bCurrent)
    {
        const double HalfHeight = GetDefault<ALDCharacter>()->GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight();
        for (const FLDObservedUnitView& Unit : Snapshot.Frame->Units)
        {
            Shown.Add(Unit.Handle);
            TObjectPtr<ALDObservedEntityProxy>& Proxy = Proxies.FindOrAdd(Unit.Handle);
            if (!IsValid(Proxy))
            {
                FActorSpawnParameters Params;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                Proxy = GetWorld()->SpawnActor<ALDObservedEntityProxy>(ALDObservedEntityProxy::StaticClass(),
                    FTransform(FVector(Unit.FeetCm) + FVector(0, 0, HalfHeight)), Params);
            }
            if (IsValid(Proxy)) { Proxy->Apply(Unit, HalfHeight, Snapshot.Frame->SampledAtServerSec); }
            // #97: on a remote client the presented body blocks the own predicted body; every body shares the own body's
            // approved capsule. The Host's world has the authority bodies themselves, so its proxies never collide.
            if (IsValid(Proxy) && GetNetMode() == NM_Client && !Proxy->IsBodyBlocking())
            {
                const APlayerController* Local = GetWorld()->GetFirstPlayerController();
                const auto* Own = Local ? Cast<ACharacter>(Local->GetPawn()) : nullptr;
                if (Own && Own->GetCapsuleComponent())
                {
                    Proxy->EnableBodyBlocking(Own->GetCapsuleComponent()->GetUnscaledCapsuleRadius(), float(HalfHeight));
                }
            }
        }
    }
    for (auto It = Proxies.CreateIterator(); It; ++It)
    {
        if (Shown.Contains(It.Key())) { continue; }
        if (IsValid(It.Value())) { It.Value()->Destroy(); }
        It.RemoveCurrent();
    }
    TSet<FGuid> Flying;
    if (bCurrent)
    {
        for (const FLDObservedProjectileView& Projectile : Snapshot.Frame->Projectiles)
        {
            Flying.Add(Projectile.Handle);
            TObjectPtr<ALDObservedProjectileProxy>& Proxy = ProjectileProxies.FindOrAdd(Projectile.Handle);
            if (!IsValid(Proxy)) { Proxy = TakeProjectileProxy(FVector(Projectile.PositionCm)); }
            if (IsValid(Proxy)) { Proxy->Apply(Projectile, Snapshot.Frame->SampledAtServerSec); }
        }
    }
    // Ground states are public facts of the current frame only: any other view removes them.
    TSet<uint8> Grounds;
    if (bCurrent)
    {
        for (const FLDObservedGroundState& Ground : Snapshot.Frame->GroundStates)
        {
            Grounds.Add(Ground.Id);
            TObjectPtr<ALDObservedGroundProxy>& Proxy = GroundProxies.FindOrAdd(Ground.Id);
            if (!IsValid(Proxy)) { Proxy = TakeGroundProxy(Ground.CentreCm); }
            if (IsValid(Proxy)) { Proxy->Apply(Ground, Snapshot.Frame->SampledAtServerSec); }
        }
    }
    for (auto It = GroundProxies.CreateIterator(); It; ++It)
    {
        if (Grounds.Contains(It.Key())) { continue; }
        const bool bFinish = bCurrent && IsValid(It.Value()) && (It.Value()->ExpiredAt(Snapshot.Frame->SampledAtServerSec)
            || CoversPoint(*Snapshot.Frame, It.Value()->GetActorLocation()));
        ParkGroundProxy(It.Value(), bFinish);
        It.RemoveCurrent();
    }
    TSet<uint64> Orbs;
    if (bCurrent)
    {
        // Health packs and runes share the cross model; a rune is tinted by its kind.
        const bool bHasPickup = !Snapshot.Frame->RecoveryOrbs.IsEmpty();
        const auto PackClass = bHasPickup ? ALDRecoveryOrbMarker::PresentationClass() : TSubclassOf<ALDRecoveryOrbMarker>();
        if (bHasPickup && !PackClass)
        {
            UE_CLOG(RecoveryOrbProxies.IsEmpty(), LogLDWorld, Error, TEXT("LD_HEALTH_PACK_BLUEPRINT_MISSING"));
        }
        FString OrbError;
        for (const FLDObservedRecoveryOrb& Orb : Snapshot.Frame->RecoveryOrbs)
        {
            if (!PackClass) { break; }
            Orbs.Add(Orb.Serial);
            TObjectPtr<ALDRecoveryOrbMarker>& Marker = RecoveryOrbProxies.FindOrAdd(Orb.Serial);
            if (IsValid(Marker) && (Marker->GetGeneration() != Snapshot.Frame->MatchGeneration || Marker->GetKind() != Orb.Kind))
            {
                Marker->Destroy();
                Marker = nullptr;
            }
            if (!IsValid(Marker))
            {
                FActorSpawnParameters Params;
                Params.ObjectFlags |= RF_Transient;
                Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
                Marker = GetWorld()->SpawnActor<ALDRecoveryOrbMarker>(PackClass, FTransform(FVector(Orb.PositionCm)), Params);
                if (!Marker || !Marker->Build(FVector(Orb.PositionCm), Orb.Kind, Orb.Serial, Snapshot.Frame->MatchGeneration, OrbError))
                {
                    if (Marker) { Marker->Destroy(); }
                    Marker = nullptr;
                    UE_LOG(LogLDWorld, Warning, TEXT("LD_RECOVERY_ORB_MARKER_FAILED serial=%llu %s"), Orb.Serial, *OrbError);
                    Orbs.Remove(Orb.Serial);
                }
            }
        }
    }
    for (auto It = RecoveryOrbProxies.CreateIterator(); It; ++It)
    {
        if (Orbs.Contains(It.Key()) && IsValid(It.Value())) { continue; }
        if (IsValid(It.Value())) { It.Value()->Destroy(); }
        It.RemoveCurrent();
    }
    const double Local = FPlatformTime::Seconds();
    for (auto It = ProjectileProxies.CreateIterator(); It; ++It)
    {
        if (Flying.Contains(It.Key())) { continue; }
        // A current frame that no longer lists a flight lets it finish its authorized samples; any other view ends it now.
        // It ended in plain sight (and may show its end burst) only when its last position and the next step of its
        // path lie in the observer's current coverage, so leaving sight is never shown as a hit or a landing; a warning
        // (a dropped book) also needs its landing time to have come.
        if (bCurrent && IsValid(It.Value()))
        {
            FVector Last, Next;
            const bool bSeen=It.Value()->LastPath(Last,Next) && CoversPoint(*Snapshot.Frame,Last) && CoversPoint(*Snapshot.Frame,Next)
                && (It.Value()->WarningDue(Snapshot.Frame->SampledAtServerSec) || !It.Value()->HasWarning());
            It.Value()->End(Local,bSeen);
            continue;
        }
        ParkProjectileProxy(It.Value());
        It.RemoveCurrent();
    }
}

ALDObservedProjectileProxy* ALDWorldViewRelay::TakeProjectileProxy(const FVector& At)
{
    while (!IdleProjectileProxies.IsEmpty())
    {
        ALDObservedProjectileProxy* Idle = IdleProjectileProxies.Pop(EAllowShrinking::No);
        if (IsValid(Idle)) { Idle->Wake(At); return Idle; }
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    return GetWorld()->SpawnActor<ALDObservedProjectileProxy>(ALDObservedProjectileProxy::StaticClass(), FTransform(At), Params);
}

void ALDWorldViewRelay::ParkProjectileProxy(ALDObservedProjectileProxy* Proxy, bool bFinishParticles)
{
    if (!IsValid(Proxy)) { return; }
    if (bFinishParticles && Proxy->FinishSkillFlightParticles())
    {
        if (IsValid(Proxy)) { FadingFlights.Add(Proxy); }
        return;
    }
    if (IdleProjectileProxies.Num() >= IdleProxyCap) { Proxy->Destroy(); return; }
    Proxy->Park();
    IdleProjectileProxies.Add(Proxy);
}

ALDObservedGroundProxy* ALDWorldViewRelay::TakeGroundProxy(const FVector& At)
{
    while (!IdleGroundProxies.IsEmpty())
    {
        ALDObservedGroundProxy* Idle = IdleGroundProxies.Pop(EAllowShrinking::No);
        if (IsValid(Idle)) { Idle->Wake(); return Idle; }
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    return GetWorld()->SpawnActor<ALDObservedGroundProxy>(ALDObservedGroundProxy::StaticClass(), FTransform(At), Params);
}

void ALDWorldViewRelay::ParkGroundProxy(ALDObservedGroundProxy* Proxy, bool bFinishGround)
{
    if (!IsValid(Proxy)) { return; }
    if (bFinishGround) { Proxy->SoundExpiry(); }
    Proxy->Park(bFinishGround);
    if (IdleGroundProxies.Num() >= IdleProxyCap) { Proxy->Destroy(); return; }
    IdleGroundProxies.Add(Proxy);
}

bool ALDWorldViewRelay::CoversAuthoredPoint(const FVector& Point) const
{
    const FLDObservedFrameRead View = Receiver.Read();
    return View.Frame && View.Status == ELDObservedViewStatus::Current && CoversPoint(*View.Frame, Point);
}

bool ALDWorldViewRelay::CoversPoint(const FLDWorldView& Frame, const FVector& Point) const
{
    if (Frame.Footprint.SourceStatus != ELDObservationSource::ActiveBody) { return false; }
    const int32 Index=LDObservation::CoverageIndex(LDObservation::MapCoverageBounds(GetWorld()),FVector2D(Point));
    return LDObservation::CoverageBit(Frame.Footprint.CurrentBits,Index);
}

void ALDWorldViewRelay::PresentProxies(float Delta)
{
    const double Local = FPlatformTime::Seconds();
    const double At = PresentationAt(Local);
    for (auto& Pair : Proxies) { if (IsValid(Pair.Value)) { Pair.Value->Present(At, Delta); } }
    for (auto& Pair : GroundProxies) { if (IsValid(Pair.Value)) { Pair.Value->Present(At); } }
    for (auto It = ProjectileProxies.CreateIterator(); It; ++It)
    {
        ALDObservedProjectileProxy* Flight = It.Value();
        if (IsValid(Flight)) { Flight->Present(At); }
        if (IsValid(Flight) && !Flight->IsFinished(At, Local)) { continue; }
        // A naturally finished effect ends with its burst (a flight's hit, a dropped book's landing).
        if (IsValid(Flight)) { Flight->PlayBurst(true); ParkProjectileProxy(Flight,Flight->HasNaturalEnd()); }
        It.RemoveCurrent();
    }
    // Decoration under the mixed-fight budget, nearest the view first (LDImpactFx::DecorShown).
    const auto* Viewer = Cast<ALDPlayerController>(GetOwner());
    const FVector View = Viewer && Viewer->PlayerCameraManager ? Viewer->PlayerCameraManager->GetCameraLocation() : FVector::ZeroVector;
    TArray<ALDObservedProjectileProxy*, TInlineAllocator<48>> Decorated;
    TArray<LDImpactFx::FDecorCandidate, TInlineAllocator<48>> Candidates;
    for (const auto& Pair : ProjectileProxies)
    {
        ALDObservedProjectileProxy* Effect = Pair.Value;
        LDImpactFx::FDecorCandidate Candidate;
        if (!IsValid(Effect) || !Effect->HasDecor(Candidate.Look, Candidate.bFlight)) { continue; }
        Candidate.DistanceSq = FVector::DistSquared(View, Effect->GetActorLocation());
        Decorated.Add(Effect);
        Candidates.Add(Candidate);
    }
    const TArray<bool> Shown = LDImpactFx::DecorShown(Candidates);
    for (int32 Index = 0; Index < Decorated.Num(); ++Index) { Decorated[Index]->ShowDecor(Shown[Index]); }
}
void ALDWorldViewRelay::AttachFog()
{
    const auto* Owning = Cast<ALDPlayerController>(GetOwner());
    AActor* Target = Owning ? Owning->GetViewTarget() : nullptr;
    UCameraComponent* Camera = Target ? Target->FindComponentByClass<UCameraComponent>() : nullptr;
    if (!Owning || !Owning->GetLocalPlayer() || !Camera || CameraOwner == Target) { return; }
    const int32 Width = LDObservation::CoverageWidth, Height = LDObservation::CoverageHeight;
    if (!FogMaterial)
    {
        UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Lockdown/Art/Fog/MI_FogMist.MI_FogMist"));
        if (!ensureMsgf(Base, TEXT("Missing fog material instance /Game/Lockdown/Art/Fog/MI_FogMist"))) { return; }
        FogTexture = UTexture2D::CreateTransient(Width, Height, PF_B8G8R8A8);
        FogTexture->SRGB = false;
        // Bilinear sampling softens the coverage cell edges; with the blend the lit area glides instead of stepping.
        FogTexture->Filter = TF_Bilinear;
        FogTexture->AddressX = TA_Clamp;
        FogTexture->AddressY = TA_Clamp;
        FogTexture->NeverStream = true;
        void* Pixels = FogTexture->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE);
        FMemory::Memzero(Pixels, Width * Height * 4);
        FogTexture->GetPlatformData()->Mips[0].BulkData.Unlock();
        FogTexture->UpdateResource();
        FogMaterial = UMaterialInstanceDynamic::Create(Base, this);
        FogMaterial->SetTextureParameterValue(TEXT("OcclusionDistance"), FogTexture);
        FogMaterial->SetScalarParameterValue(TEXT("CoverageOnly"), 1);
        FogMaterial->SetScalarParameterValue(TEXT("CoverageActive"), 0);
    }
        LDCamera::ApplyFixedExposure(Camera->PostProcessSettings);
        Camera->PostProcessSettings.AddBlendable(FogMaterial, 1);
    CameraOwner = Target;
    FogUploadSerial = MAX_uint64;
    UploadFog();
}

const FLDSightGeometry* ALDWorldViewRelay::ReadLocalSight() const
{
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    return GroundFog && GroundFog->Sight.IsValid() && Registry && GroundFog->BuildRevision == Registry->Revision()
        ? &GroundFog->Sight : nullptr;
}

const TArray<uint8>* ALDWorldViewRelay::ReadGroundFog(uint64& OutSerial) const
{
    OutSerial = GroundFogSerial;
    if (!GroundFog || GroundFog->DisplayCoverage.IsEmpty()) { return nullptr; }
    const auto* Owning = Cast<ALDPlayerController>(GetOwner());
    // P4-B: a bench spectator has no body; its fog is the followed focus's legal coverage from the current frame.
    if (Owning && Owning->IsWatching()) { return &GroundFog->DisplayCoverage; }
    return Owning && Owning->OwnerState.LifePhase == ELDLifePhase::Alive
        && Owning->OwnerState.Match == GroundFog->Match && Owning->OwnerState.Life == GroundFog->Life
        && Owning->GetPawn() == GroundFog->Pawn.Get() ? &GroundFog->DisplayCoverage : nullptr;
}

void ALDWorldViewRelay::UpdateBenchFog()
{
    const auto Clear = [this]()
    {
        if (!GroundFog || GroundFog->DisplayCoverage.IsEmpty()) { return; }
        GroundFog->DisplayCoverage.Reset();
        ++GroundFogSerial;
    };
    UWorld* World = GetWorld();
    const auto* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
    const auto Snapshot = ReadObservedFrame();
    if (!Registry || !Registry->Enabled() || Snapshot.Status != ELDObservedViewStatus::Current || !Snapshot.Frame
        || Snapshot.Frame->Footprint.SourceStatus != ELDObservationSource::ActiveBody
        || Snapshot.Frame->Footprint.CurrentBits.Num() != LDObservation::CoverageBytes)
    { Clear(); return; }
    if (!GroundFog) { GroundFog = MakeShared<FLDLocalGroundFog>(); }
    auto& Fog = *GroundFog;
    // The coverage raster's bounds come from the same registered sight the frame was sampled against.
    if (Fog.BuildRevision != Registry->Revision() || !Fog.Sight.IsValid())
    {
        Clear();
        Fog.Sight = FLDSightGeometry();
        Fog.BuildRevision = Registry->Revision();
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        FString Error;
        if (!LDDemoEntry::LoadRuntimeContent(Content, Error) || !Content)
        { UE_LOG(LogLDWorld, Warning, TEXT("Bench ground fog: %s"), *Error); return; }
        const auto& Parameters = Content->Get().Parameters;
        if (!Fog.Sight.Build(*Registry->GetGeometry(), Fog.BuildRevision, Parameters.VisionRadiusCm, Parameters.VisionRange,
            Error, World, &Registry->GetTerrain(), true))
        { UE_LOG(LogLDWorld, Warning, TEXT("Bench ground fog: %s"), *Error); return; }
    }
    if (Fog.DisplayCoverage != Snapshot.Frame->Footprint.CurrentBits)
    {
        Fog.DisplayCoverage = Snapshot.Frame->Footprint.CurrentBits;
        ++GroundFogSerial;
    }
}

void ALDWorldViewRelay::UpdateGroundFog(const ALDPlayerController& Owning, double Now)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDLocalGroundFog);
    if (Owning.IsWatching()) { UpdateBenchFog(); return; }
    UWorld* World = GetWorld();
    const auto* Registry = World->GetSubsystem<ULDMapRegistry>();
    const auto* Game = World->GetGameState<ALDGameState>();
    const auto* Pawn = Cast<ALDCharacter>(Owning.GetPawn());
    const FLDOwnerState& Own = Owning.OwnerState;
    const FLDPublicMatchView* Public = Game && Game->PublicMatch.Generation == Own.Match ? &Game->PublicMatch : nullptr;
    const auto Clear = [this]()
    {
        if (!GroundFog) { return; }
        auto& Fog = *GroundFog;
        Fog.bScanning = false;
        Fog.NextScanAt = 0.;
        Fog.OwnCoverage.Reset();
        if (Fog.DisplayCoverage.IsEmpty()) { return; }
        Fog.DisplayCoverage.Reset();
        ++GroundFogSerial;
    };
    if (!Registry || !Registry->Enabled() || !Public || !Pawn || !Own.BodyRef.IsValid()
        || Own.LifePhase != ELDLifePhase::Alive || Own.Life == 0
        || (Public->Phase != ELDMatchPhase::Rest && Public->Phase != ELDMatchPhase::Development
            && Public->Phase != ELDMatchPhase::CaptureOpen))
    { Clear(); return; }

    if (!GroundFog) { GroundFog = MakeShared<FLDLocalGroundFog>(); }
    auto& Fog = *GroundFog;
    if (Fog.Match != Own.Match || Fog.Life != Own.Life || Fog.Pawn.Get() != Pawn)
    {
        Clear();
        Fog.Match = Own.Match;
        Fog.Life = Own.Life;
        Fog.Pawn = Pawn;
    }
    if (Fog.BuildRevision != Registry->Revision())
    {
        Clear();
        Fog.Sight = FLDSightGeometry();
        Fog.BuildRevision = Registry->Revision();
        TSharedPtr<const FLDDemoContentSnapshot> Content;
        FString Error;
        if (!LDDemoEntry::LoadRuntimeContent(Content, Error) || !Content)
        { UE_LOG(LogLDWorld, Warning, TEXT("Local ground fog: %s"), *Error); return; }
        const auto& Parameters = Content->Get().Parameters;
        if (!Fog.Sight.Build(*Registry->GetGeometry(), Fog.BuildRevision, Parameters.VisionRadiusCm, Parameters.VisionRange,
            Error, World, &Registry->GetTerrain(), true))
        { UE_LOG(LogLDWorld, Warning, TEXT("Local ground fog: %s"), *Error); return; }
    }
    if (!Fog.Sight.IsValid()) { return; }

    const FVector Source = Pawn->GetActorLocation() - FVector(0, 0, Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    if (!Fog.Sight.InBounds(Source)) { Clear(); return; }
    if ((Fog.bScanning || !Fog.OwnCoverage.IsEmpty()) && FVector::Dist2D(Source, Fog.Source) > Fog.Sight.MaximumRadius())
    { Clear(); }

    const double QuarterCell = Fog.Sight.CoverageBounds().GetSize().X / LDObservation::CoverageWidth * .25;
    if (!Fog.bScanning && Now >= Fog.NextScanAt
        && (Fog.OwnCoverage.IsEmpty() || !Source.Equals(Fog.Source, QuarterCell)))
    {
        Fog.Source = Source;
        Fog.NextScanAt = Now + .05;
        Fog.bScanning = Fog.Sight.BeginCoverage(Source, Fog.Pending);
    }
    const bool bCompleted = Fog.bScanning && Fog.Sight.ContinueCoverage(Fog.Pending, FPlatformTime::Seconds() + .002);
    if (bCompleted)
    {
        Fog.bScanning = false;
        Swap(Fog.OwnCoverage, Fog.Pending.Bits);
    }

    const auto Snapshot = ReadObservedFrame();
    if (Snapshot.Status == ELDObservedViewStatus::Current && Snapshot.Frame
        && Snapshot.Frame->MatchGeneration == Own.Match && Snapshot.Frame->ObserverLife == Own.Life
        && (Snapshot.Frame->OwnRuneFlags & LDObservation::RuneSightFlag))
    {
        if (Fog.DisplayCoverage.Num() != LDObservation::CoverageBytes
            || Fog.DisplayCoverage.ContainsByPredicate([](uint8 Byte) { return Byte != 0xFF; }))
        {
            Fog.DisplayCoverage.Init(0xFF, LDObservation::CoverageBytes);
            ++GroundFogSerial;
        }
        return;
    }
    const TArray<uint8>& Next = Fog.OwnCoverage;
    if (Next != Fog.DisplayCoverage)
    {
        Fog.DisplayCoverage = Next;
        ++GroundFogSerial;
    }
}

void ALDWorldViewRelay::UploadFog()
{
    if (!FogTexture || !FogTexture->GetResource() || !FogMaterial) { return; }
    uint64 Serial;
    const TArray<uint8>* Bits = ReadGroundFog(Serial);
    if (Serial == FogUploadSerial) { return; }
    FogUploadSerial = Serial;
    const bool bCurrent = Bits != nullptr;
    FogMaterial->SetScalarParameterValue(TEXT("CoverageActive"), bCurrent ? 1.f : 0.f);
    if (!bCurrent)
    {
        FogShown.Reset();
        FogTarget.Reset();
        FogBlendRegion = FIntRect();
        bFogBlending = false;
        return;
    }
    const FBox2D& Bounds = GroundFog->Sight.CoverageBounds();
    const FVector2D Span=Bounds.GetSize();
    FogMaterial->SetVectorParameterValue(TEXT("FieldWorldMin"), FLinearColor(Bounds.Min.X, Bounds.Min.Y, 0, 0));
    FogMaterial->SetVectorParameterValue(TEXT("FieldWorldSpan"), FLinearColor(Span.X, Span.Y, 0, 0));
    LDFogDistanceField::Build(*Bits, Span.X / LDObservation::CoverageWidth, Span.Y / LDObservation::CoverageHeight, FogTarget);
    if (FogShown.Num() != FogTarget.Num())
    {
        // Nothing was shown yet: the whole texture takes the target once.
        FogShown = FogTarget;
        FogBlendRegion = FIntRect(0, 0, LDObservation::CoverageWidth, LDObservation::CoverageHeight);
    }
    else
    {
        // Cells already at the new target keep their pixel; the blend covers the ones this walk changed and the ones
        // still easing from the walk before.
        const FIntRect Changed = LDFogDistanceField::Difference(FogShown, FogTarget);
        if (Changed.Area() > 0)
        {
            if (FogBlendRegion.Area() > 0) { FogBlendRegion.Union(Changed); } else { FogBlendRegion = Changed; }
        }
    }
    bFogBlending = FogBlendRegion.Area() > 0;
}

void ALDWorldViewRelay::BlendFog(float Delta)
{
    if (!bFogBlending || !FogTexture || !FogTexture->GetResource() || FogShown.Num() != LDObservation::CoverageCells
        || FogTarget.Num() != LDObservation::CoverageCells) { return; }
    const float Alpha = 1.f - FMath::Exp(-FMath::Max(Delta, 0.f) / .06f);
    // A walking viewer changes the field around the body many times a second and the blend runs on every frame between:
    // only the rectangle still in motion is recomputed and uploaded, never the whole map-sized texture.
    const FIntRect Region = FogBlendRegion;
    if (Region.Area() <= 0) { bFogBlending = false; return; }
    if (!FogUploads) { FogUploads = MakeShared<LDFogDistanceField::FUploadBuffers, ESPMode::ThreadSafe>(); }
    const int32 Bytes = Region.Area() * 4;
    uint8* Pixels = FogUploads->Take(Bytes);
    FogBlendRegion = LDFogDistanceField::Blend(FogTarget, FogShown, Region, Alpha, Pixels);
    FogTexture->UpdateTextureRegions(0, 1,
        new FUpdateTextureRegion2D(Region.Min.X, Region.Min.Y, 0, 0, Region.Width(), Region.Height()), Region.Width() * 4, 4, Pixels,
        [Uploads = FogUploads, Bytes](uint8* Data, const FUpdateTextureRegion2D* Regions) { Uploads->Give(Data, Bytes); delete Regions; });
    bFogBlending = FogBlendRegion.Area() > 0;
}

void ALDWorldViewRelay::Tick(float Delta)
{
    Super::Tick(Delta);
    const UWorld* World = GetWorld();
    if (bFrozenForTeardown || !World || World->bIsTearingDown) { return; }
    const auto* Owning = Cast<ALDPlayerController>(GetOwner());
    // Present only for this machine's real viewer: never for a server-side opponent or a remote client's server copy.
    if (!Owning || !Owning->GetLocalPlayer()) { return; }
    AttachFog();
    TArray<FLDObservedClear> Cleared;
    const uint32 OwnerMatch = Owning->OwnerState.Match;
    bool bReset = false;
    if (OwnerMatch != 0 && Receiver.CursorMatch() != 0 && OwnerMatch != Receiver.CursorMatch()
        && Receiver.Read().Status != ELDObservedViewStatus::Unavailable)
    {
        Receiver.Reset(ELDObservedClearReason::MatchReset, Cleared);
        bReset = true;
    }
    const double Now = FPlatformTime::Seconds();
    ShownDelay = LDObservedPresentation::SlewDelay(ShownDelay, TargetDelay, DelaySlewedAt < 0 ? 0.0 : Now - DelaySlewedAt);
    DelaySlewedAt = Now;
    // A reset or timeout clears units and flights alike, even when no unit was presented.
    const bool bTimedOut = Receiver.Tick(Now, Cleared);
    if (bTimedOut) { ++Timeouts; }
    if (bReset || bTimedOut || Cleared.Num() > 0) { Present(Cleared); }
    UpdateGroundFog(*Owning, Now);
    UploadFog();
    PresentProxies(Delta);
    PresentTetherRopes(*Owning);
    BlendFog(Delta);
    FadeOccludingProps(*Owning, Delta);
}

void ALDWorldViewRelay::FadeOccludingProps(const ALDPlayerController& Owning, float Delta)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDPropFade);
    // A world that never draws (a headless host's own viewer) has nothing to fade.
    if (!FApp::CanEverRender()) { return; }
    UWorld* World = GetWorld();
    const double Now = FPlatformTime::Seconds();
    auto SupportsFade = [](const UMaterialInterface* Material)
    {
        float Value = 0;
        return Material && Material->GetScalarParameterValue(FHashedMaterialParameterInfo(LDPropFade::Parameter), Value);
    };
    // Known props that are gone or left this world are forgotten; this reads only the known list.
    if (FadeablesScannedAt < 0 || Now - FadeablesScannedAt > LDPropFade::SweepSeconds)
    {
        FadeablesScannedAt = Now;
        const int32 Known = FadeableProps.Num();
        FadeableProps.RemoveAll([World](const FFadeableProp& Prop)
        {
            const UPrimitiveComponent* Primitive = Prop.Primitive.Get();
            return !Primitive || Primitive->GetWorld() != World;
        });
        if (FadeableProps.Num() != Known)
        {
            bFadeGridDirty = true;
            FadeableKnown.Reset();
            for (const FFadeableProp& Prop : FadeableProps) { FadeableKnown.Add(FObjectKey(Prop.Primitive.Get())); }
        }
    }
    // Rebuilt tagged scene components are found by walking the level actors a slice per frame: a whole sweep takes
    // about SweepSeconds and never lands in one frame. Only the first sweep runs at once, so the list is complete
    // from the start.
    const TArray<ULevel*>& Levels = World->GetLevels();
    TArray<int32, TInlineAllocator<8>> Counts;
    int32 Total = 0;
    for (const ULevel* Level : Levels) { Counts.Add(Level ? Level->Actors.Num() : 0); Total += Counts.Last(); }
    for (int32 Budget = FadeSweep.Budget(Total, Delta); Budget > 0; --Budget)
    {
        int32 LevelIndex = 0, ActorIndex = 0;
        if (!FadeSweep.Next(Counts, LevelIndex, ActorIndex)) { break; }
        const AActor* Actor = Levels[LevelIndex]->Actors[ActorIndex];
        if (!IsValid(Actor) || Actor->IsEditorOnly()) { continue; }
        Actor->ForEachComponent<UStaticMeshComponent>(false, [this, &SupportsFade](UStaticMeshComponent* Primitive)
        {
            const FVector Extent = Primitive->Bounds.BoxExtent;
            const bool bTagged = Primitive->ComponentHasTag(LDPropFade::Tag);
            const bool bOccluderSize = Extent.Z >= 140. && FMath::Min(Extent.X, Extent.Y) >= 55.;
            if ((bTagged || bOccluderSize)
                && Primitive->GetMaterials().ContainsByPredicate(SupportsFade)
                && !FadeableKnown.Contains(FObjectKey(Primitive)))
            {
                FFadeableProp& Prop = FadeableProps.AddDefaulted_GetRef();
                Prop.Primitive = Primitive;
                FadeableKnown.Add(FObjectKey(Primitive));
                // A new prop takes the next index, so it joins the grid as it is; only removals renumber it.
                if (!bFadeGridDirty) { AddToFadeGrid(FadeableProps.Num() - 1); }
            }
        });
    }
    if (FadeableProps.IsEmpty()) { return; }
    TArray<FVector, TInlineAllocator<3>> Targets;
    const auto* Own = Owning.OwnerState.LifePhase == ELDLifePhase::Alive ? Cast<ALDCharacter>(Owning.GetPawn()) : nullptr;
    const auto* CameraManager = Owning.PlayerCameraManager.Get();
    const ULocalPlayer* Player = Owning.GetLocalPlayer();
    FSceneViewProjectionData Projection;
    const FVector Camera = CameraManager ? CameraManager->GetCameraLocation() : FVector::ZeroVector;
    if (Own && CameraManager && Player && Player->ViewportClient
        && Player->GetProjectionData(Player->ViewportClient->Viewport, Projection))
    {
        const FVector Body = Own->PresentedLocation();
        const FIntRect Rect = Projection.GetConstrainedViewRect();
        const FMatrix ViewProjection = Projection.ComputeViewProjectionMatrix();
        const FRotationMatrix ViewAxes(CameraManager->GetCameraRotation());
        FVector2D Centre, Right, Up;
        if (Rect.Width() > 0 && Rect.Height() > 0
            && FSceneView::ProjectWorldToScreen(Body, Rect, ViewProjection, Centre)
            && FSceneView::ProjectWorldToScreen(Body + ViewAxes.GetUnitAxis(EAxis::Y) * 105., Rect, ViewProjection, Right)
            && FSceneView::ProjectWorldToScreen(Body + ViewAxes.GetUnitAxis(EAxis::Z) * 130., Rect, ViewProjection, Up))
        {
            constexpr double FadeRadiusScale = 4.;
            FadeWindow = FLinearColor((Centre.X - Rect.Min.X) / Rect.Width(), (Centre.Y - Rect.Min.Y) / Rect.Height(),
                FadeRadiusScale * FMath::Max(FMath::Abs(Right.X - Centre.X), 1.) / Rect.Width(),
                FadeRadiusScale * FMath::Max(FMath::Abs(Up.Y - Centre.Y), 1.) / Rect.Height());
            Targets.Add(Body);
            Targets.Add(Body + FVector(0, 0, 70));
            Targets.Add(Body - FVector(0, 0, 65));
        }
    }
    const FBox Reach = LDPropFade::Reach(Camera, Targets);
    auto Hides = [&](const FBox& Bounds)
    {
        if (!Reach.IsValid || !Reach.Intersect(Bounds)) { return false; }
        for (const FVector& Target : Targets) { if (LDPropFade::Occludes(Bounds, Camera, Target)) { return true; } }
        return false;
    };
    // A prop's own material instances are made the first time it fades, not when it is found: most props never hide
    // anything, and the first sweep finds every one of them in the same frame.
    auto EnsureMaterials = [this, &SupportsFade](FFadeableProp& Prop, UPrimitiveComponent& Primitive)
    {
        for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : Prop.Materials)
        {
            if (UMaterialInstanceDynamic* Dynamic = Material.Get())
            { Dynamic->SetVectorParameterValue(LDPropFade::WindowParameter, FadeWindow); }
        }
        UMeshComponent* Mesh = Cast<UMeshComponent>(&Primitive);
        if (!Prop.Materials.IsEmpty() || !Mesh) { return; }
        for (int32 Index = 0; Index < Mesh->GetNumMaterials(); ++Index)
        {
            UMaterialInstanceDynamic* Dynamic = SupportsFade(Mesh->GetMaterial(Index)) ? Mesh->CreateDynamicMaterialInstance(Index) : nullptr;
            if (Dynamic)
            {
                Dynamic->SetScalarParameterValue(LDPropFade::StrengthParameter, 1.f);
                Dynamic->SetVectorParameterValue(LDPropFade::WindowParameter, FadeWindow);
            }
            Prop.Materials.Add(Dynamic);
        }
    };
    const auto FadeOne = [&](FFadeableProp& Prop)
    {
        UPrimitiveComponent* Primitive = Prop.Primitive.Get();
        const AActor* Actor = Primitive ? Primitive->GetOwner() : nullptr;
        if (!Actor || Actor->IsHidden() || Primitive->bHiddenInGame || !Primitive->IsVisible()) { return; }
        if (!Prop.bResolved)
        {
            // Fading is an opt-in material effect. Imported opaque materials keep their authored visibility and shadow.
            Prop.bResolved = true;
            if (UMeshComponent* Mesh = Cast<UMeshComponent>(Primitive))
            {
                const bool bAny = Mesh->GetMaterials().ContainsByPredicate(SupportsFade);
                const auto* Instanced = Cast<UInstancedStaticMeshComponent>(Mesh);
                Prop.bPerInstance = bAny && Instanced && Instanced->NumCustomDataFloats >= 1 && Instanced->GetStaticMesh();
                if (Prop.bPerInstance)
                {
                    const FBox Local = Instanced->GetStaticMesh()->GetBoundingBox();
                    for (int32 Index = 0; Index < Instanced->GetInstanceCount(); ++Index)
                    {
                        FTransform Placement;
                        Instanced->GetInstanceTransform(Index, Placement, true);
                        Prop.InstanceBounds.Add(Local.TransformBy(Placement));
                        Prop.InstanceUnion += Prop.InstanceBounds.Last();
                    }
                    Prop.InstanceFades.SetNumZeroed(Prop.InstanceBounds.Num());
                }
                Prop.bParameter = bAny;
            }
            if (!Prop.bParameter)
            {
                UE_LOG(LogLDWorld, Verbose, TEXT("LD_FADEABLE_PARAMETER_MISSING %s keeps its authored visibility and shadow."),
                    *Primitive->GetPathName());
            }
        }
        if (!Prop.bParameter) { return; }
        if (Prop.bPerInstance)
        {
            if (Prop.InstancesFaded == 0 && (!Reach.IsValid || !Reach.Intersect(Prop.InstanceUnion))) { return; }
            auto* Instanced = Cast<UInstancedStaticMeshComponent>(Primitive);
            if (Prop.InstancesFaded > 0) { EnsureMaterials(Prop, *Primitive); }
            bool bChanged = false;
            for (int32 Index = 0; Instanced && Index < Prop.InstanceBounds.Num(); ++Index)
            {
                const float Was = Prop.InstanceFades[Index];
                const float Next = LDPropFade::Step(Was, Hides(Prop.InstanceBounds[Index]), Delta);
                if (Next == Was) { continue; }
                EnsureMaterials(Prop, *Primitive);
                Prop.InstancesFaded += (Was == 0.f) - (Next == 0.f);
                Prop.InstanceFades[Index] = Next;
                bChanged |= Instanced->SetCustomDataValue(Index, 0, Next, false);
            }
            // SetCustomDataValue already sends the changed instances to the renderer; a hierarchical component keeps the
            // whole refresh it always had.
            if (bChanged && Instanced->IsA<UHierarchicalInstancedStaticMeshComponent>()) { Instanced->MarkRenderStateDirty(); }
            return;
        }
        const bool bOccluding = Hides(Primitive->Bounds.GetBox());
        const float Next = LDPropFade::Step(Prop.Fade, bOccluding, Delta);
        if (Next > 0.f) { EnsureMaterials(Prop, *Primitive); }
        if (Next == Prop.Fade) { return; }
        Prop.Fade = Next;
        for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : Prop.Materials)
        {
            if (UMaterialInstanceDynamic* Dynamic = Material.Get())
            { Dynamic->SetScalarParameterValue(LDPropFade::Parameter, Prop.Fade); }
        }
    };
    // Only props the reach touches can start to fade; faded ones go on until they are clear again. Any other prop would
    // step from unfaded to unfaded and change nothing.
    if (bFadeGridDirty) { RebuildFadeGrid(); }
    TArray<int32, TInlineAllocator<64>> Visit;
    TBitArray<> Marked(false, FadeableProps.Num());
    const auto Mark = [&](int32 Index) { if (FadeableProps.IsValidIndex(Index) && !Marked[Index]) { Marked[Index] = true; Visit.Add(Index); } };
    for (const int32 Index : FadeActive) { Mark(Index); }
    for (const int32 Index : FadeMovable) { Mark(Index); }
    if (Reach.IsValid)
    {
        const int32 X0 = FMath::FloorToInt32(Reach.Min.X / FadeGridCellCm), X1 = FMath::FloorToInt32(Reach.Max.X / FadeGridCellCm);
        const int32 Y0 = FMath::FloorToInt32(Reach.Min.Y / FadeGridCellCm), Y1 = FMath::FloorToInt32(Reach.Max.Y / FadeGridCellCm);
        if (int64(X1 - X0 + 1) * int64(Y1 - Y0 + 1) > FadeGrid.Num())
        {
            for (const auto& Cell : FadeGrid)
            {
                if (Cell.Key.X < X0 || Cell.Key.X > X1 || Cell.Key.Y < Y0 || Cell.Key.Y > Y1) { continue; }
                for (const int32 Index : Cell.Value) { Mark(Index); }
            }
        }
        else
        {
            for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X)
            {
                if (const TArray<int32>* Cell = FadeGrid.Find(FIntPoint(X, Y))) { for (const int32 Index : *Cell) { Mark(Index); } }
            } }
        }
    }
    FadeActive.Reset();
    for (const int32 Index : Visit)
    {
        FFadeableProp& Prop = FadeableProps[Index];
        FadeOne(Prop);
        if (Prop.Fade > 0.f || Prop.InstancesFaded > 0) { FadeActive.Add(Index); }
    }
}

void ALDWorldViewRelay::RebuildFadeGrid()
{
    FadeGrid.Reset();
    FadeMovable.Reset();
    FadeActive.Reset();
    for (int32 Index = 0; Index < FadeableProps.Num(); ++Index)
    {
        const FFadeableProp& Prop = FadeableProps[Index];
        if (Prop.Fade > 0.f || Prop.InstancesFaded > 0) { FadeActive.Add(Index); }
        AddToFadeGrid(Index);
    }
    bFadeGridDirty = false;
}

void ALDWorldViewRelay::AddToFadeGrid(int32 Index)
{
    const UPrimitiveComponent* Primitive = FadeableProps[Index].Primitive.Get();
    if (!Primitive) { return; }
    // A movable prop's bounds may change: it is visited every frame, as every prop was.
    if (Primitive->Mobility == EComponentMobility::Movable) { FadeMovable.Add(Index); return; }
    const FBox Box = Primitive->Bounds.GetBox();
    for (int32 Y = FMath::FloorToInt32(Box.Min.Y / FadeGridCellCm); Y <= FMath::FloorToInt32(Box.Max.Y / FadeGridCellCm); ++Y)
    {
        for (int32 X = FMath::FloorToInt32(Box.Min.X / FadeGridCellCm); X <= FMath::FloorToInt32(Box.Max.X / FadeGridCellCm); ++X)
        { FadeGrid.FindOrAdd(FIntPoint(X, Y)).Add(Index); }
    }
}
