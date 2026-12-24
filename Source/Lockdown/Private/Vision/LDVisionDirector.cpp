#include "Vision/LDVisionDirector.h"
#include "Core/LDLog.h"
#include "World/LDSceneTags.h"
#include "Components/PrimitiveComponent.h"
#include "World/LDNativeGround.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Vision/LDWorldViewRelay.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDDemoEntry.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Region/LDMapRegistry.h"
#include "Region/LDMapGeometry.h"
#include "Art/LDArtCatalog.h"
#include "World/LDCampDirector.h"
#include "World/LDBreakableProp.h"
#include "World/LDFieldEcology.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Engine/Brush.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "Core/LDTrace.h"

// Coverage columns are filled one by one inside scans; these running totals attribute that work without a scope per column.
TRACE_DECLARE_INT_COUNTER(LDVisionCoverageFills, TEXT("LDVision/CoverageFills"));
TRACE_DECLARE_FLOAT_COUNTER(LDVisionCoverageFillMs, TEXT("LDVision/CoverageFillMs"));
TRACE_DECLARE_INT_COUNTER(LDVisionCoverageWireFull, TEXT("LDVision/CoverageWireFullBytes"));
TRACE_DECLARE_INT_COUNTER(LDVisionCoverageWireDelta, TEXT("LDVision/CoverageWireDeltaBytes"));

THIRD_PARTY_INCLUDES_START
#include <openssl/sha.h>
THIRD_PARTY_INCLUDES_END

FGuid LDObservation::ScopedHitId(const FGuid& Handle, const FGuid& HitId)
{
    if (!Handle.IsValid() || !HitId.IsValid()) { return FGuid(); }
    const uint32 Input[] = {Handle.A, Handle.B, Handle.C, Handle.D, HitId.A, HitId.B, HitId.C, HitId.D};
    uint8 Digest[SHA256_DIGEST_LENGTH];
    if (!SHA256(reinterpret_cast<const uint8*>(Input), sizeof(Input), Digest)) { return FGuid(); }
    FGuid Result;
    FMemory::Memcpy(&Result.A, Digest, sizeof(uint32));
    FMemory::Memcpy(&Result.B, Digest + 4, sizeof(uint32));
    FMemory::Memcpy(&Result.C, Digest + 8, sizeof(uint32));
    FMemory::Memcpy(&Result.D, Digest + 12, sizeof(uint32));
    return Result;
}

namespace
{
constexpr double SightCoordinateLimitCm = 1000000.0;
constexpr double SightSurfaceOffsetCm = 0.1;

ELDObservedResolve PresentationSight(const ALDCombatDirector* Combat, const FGuid& Observer, const FVector& Foot,
    const FLDCombatBodyRef& Target, const FVector& TargetFoot, const FLDSightGeometry& Sight, FString& Error)
{
    if (Combat && Combat->IsHiddenFrom(Observer, Target)) { return ELDObservedResolve::TargetUnavailable; }
    const ELDSightResult Result = Sight.Trace(Foot, TargetFoot);
    const ELDObservedResolve Outcome = LDObservation::ResolveFromSight(Result);
    if (Outcome == ELDObservedResolve::AuthorityFault)
    { Error = FString::Printf(TEXT("Observation sight failed at this authority moment (%u)."), uint32(Result)); }
    return Outcome;
}

bool SightRationalValue(const FLDDemoRational& Value, double& Out)
{
    Out = 0;
    if (Value.Denominator <= 0) { return false; }
    Out = double(Value.Numerator) / double(Value.Denominator);
    return FMath::IsFinite(Out);
}

double SightOrientation(const FVector2D& A, const FVector2D& B, const FVector2D& C)
{
    return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
}

bool SightBlockerLevel(double BaseZ, double Step, int32& Out)
{
    Out = Step > 0 ? FMath::RoundToInt32(BaseZ / Step) : -1;
    return Out >= 0 && Out <= LDDemoWorld::MaxLevel && FMath::IsNearlyEqual(Out * Step, BaseZ, 1e-6);
}

uint16 QuantizeObservedYaw(double Yaw)
{
    return uint16(FMath::RoundToInt32(FRotator::ClampAxis(Yaw) / 360.0 * 65536.0) & 0xFFFF);
}

bool SameObservedStatuses(const TArray<FLDObservedStatus>& A, const TArray<FLDObservedStatus>& B)
{
    if (A.Num() != B.Num()) { return false; }
    for (int32 Index = 0; Index < A.Num(); ++Index)
    {
        if (A[Index].StatusId != B[Index].StatusId || A[Index].Stacks != B[Index].Stacks
            || A[Index].ExpiresAtServerMs != B[Index].ExpiresAtServerMs) { return false; }
    }
    return true;
}

// Pose is not presented state; it changes every movement sample without a new revision.
bool SameObservedPresentation(const FLDObservedUnitView& A, const FLDObservedUnitView& B)
{
    return A.AuthorizedFieldMask == B.AuthorizedFieldMask && A.Kind == B.Kind && A.Presentation == B.Presentation
        && A.ActionCue == B.ActionCue && A.ActionAbility == B.ActionAbility && A.ActionCast == B.ActionCast
        && A.HitLook == B.HitLook && A.HitFlags == B.HitFlags
        && (A.RecentHitAgePlusOneMs != 0) == (B.RecentHitAgePlusOneMs != 0) && A.RecentReaction == B.RecentReaction
        && A.RecentHitId == B.RecentHitId && A.CueFlags == B.CueFlags && A.EventCue == B.EventCue
        && (A.EventCueAgePlusOneMs != 0) == (B.EventCueAgePlusOneMs != 0)
        && A.ContenderId == B.ContenderId && A.CreatureId == B.CreatureId && A.LookVariant == B.LookVariant && A.Level == B.Level
        && A.MilestoneTopMask == B.MilestoneTopMask && A.GrowPct == B.GrowPct
        && A.DummyHitDamageP2 == B.DummyHitDamageP2
        && A.Health.CurrentP2 == B.Health.CurrentP2 && A.Health.MaxP2 == B.Health.MaxP2 && A.ShieldBar == B.ShieldBar
        && A.MomentumBar == B.MomentumBar && A.EmpowerReady == B.EmpowerReady
        && A.ActionComboStep == B.ActionComboStep
        && A.Actives.Abilities[0] == B.Actives.Abilities[0] && A.Actives.Abilities[1] == B.Actives.Abilities[1]
        && A.Actives.Abilities[2] == B.Actives.Abilities[2] && A.Actives.Elements[0] == B.Actives.Elements[0]
        && A.Actives.Elements[1] == B.Actives.Elements[1] && A.Actives.Elements[2] == B.Actives.Elements[2]
        && SameObservedStatuses(A.Statuses, B.Statuses);
}
}

bool FLDSightGeometry::Build(const FLDDemoWorldGeometry& Geometry, const FLDWorldRevision& InWorld,
    const FLDDemoRational& InRadius, const FLDDemoVisionRangeParameters& InRangeParameters,
    FString& Error, UWorld* NativeScene, const LDDemoWorld::FTerrain* NativeTerrain, bool bLazyCoverage)
{
    *this = FLDSightGeometry();
    double RadiusValue = 0, SampleHeight = 0;
    if (!InWorld.IsValid() || !SightRationalValue(InRadius, RadiusValue) || RadiusValue <= 0 || RadiusValue > SightCoordinateLimitCm)
    {
        Error = TEXT("Observation requires the approved finite positive VISION.RadiusCm and a valid world revision.");
        return false;
    }
    double Neutral = 0, Full = 0;
    if (!InRangeParameters.IsValid() || !SightRationalValue(InRangeParameters.NeutralHeightCm, Neutral)
        || !SightRationalValue(InRangeParameters.FullHeightCm, Full) || Neutral < 0 || Full <= Neutral
        || InRangeParameters.UphillRadiusBp <= 0 || InRangeParameters.UphillRadiusBp > 10000
        || InRangeParameters.DownhillRadiusBp < 10000
        || RadiusValue * double(InRangeParameters.DownhillRadiusBp) / 10000. > SightCoordinateLimitCm)
    {
        Error = TEXT("Observation requires approved ordered height thresholds and bounded uphill/downhill radius scales.");
        return false;
    }
    if (Geometry.Surfaces.Num() != 1 || !SightRationalValue(Geometry.SightSampleHeightCm, SampleHeight) || SampleHeight <= 0)
    {
        Error = TEXT("Observation requires the single registered ground surface and a positive sight sample height.");
        return false;
    }
    FVector SurfaceMin, SurfaceMax;
    if (!Geometry.Surfaces[0].MinCm.ToVector(SurfaceMin, Error) || !Geometry.Surfaces[0].MaxCm.ToVector(SurfaceMax, Error)) { return false; }
    if (!(SurfaceMin.X < SurfaceMax.X && SurfaceMin.Y < SurfaceMax.Y))
    {
        Error = TEXT("Observation ground bounds are empty.");
        return false;
    }
    LDDemoWorld::FTerrain PreparedTerrain;
    if (!PreparedTerrain.Build(Geometry, Error)) { return false; }
    TArray<TArray<FVector2D>> Prepared;
    TArray<int32> PreparedLevels;
    TArray<double> PreparedHeights;
    TArray<FCircle> PreparedCircles;
    for (const FLDDemoWorldBlocker& Blocker : Geometry.Blockers)
    {
        if (NativeScene) { break; } // Saved native collision supplies sight, including newly placed meshes.
        double Height = 0;
        if (!SightRationalValue(Blocker.HeightCm, Height))
        {
            Error = FString::Printf(TEXT("Blocker %s has an invalid height."), *Blocker.Id);
            return false;
        }
        if (!Blocker.BlocksSight) { continue; }
        if (Height <= SampleHeight)
        {
            Error = FString::Printf(TEXT("Sight blocker %s must be taller than the sight sample."), *Blocker.Id);
            return false;
        }
        if (Blocker.Shape == ELDDemoWorldBlockerShape::Cylinder)
        {
            FVector Centre;
            FCircle Circle;
            if (!Blocker.CenterCm.ToVector(Centre, Error) || !SightRationalValue(Blocker.RadiusCm, Circle.Radius) || Circle.Radius <= 0)
            {
                Error = FString::Printf(TEXT("Sight blocker %s has an invalid cylinder."), *Blocker.Id);
                return false;
            }
            Circle.Centre = FVector2D(Centre.X, Centre.Y);
            Circle.HeightCm = Height;
            if (!SightBlockerLevel(Centre.Z, PreparedTerrain.StepCm, Circle.Level))
            {
                Error = FString::Printf(TEXT("Sight blocker %s does not stand on a flat level."), *Blocker.Id);
                return false;
            }
            PreparedCircles.Add(Circle);
            continue;
        }
        if (Blocker.PolygonCm.Num() < 3)
        {
            Error = FString::Printf(TEXT("Sight blocker %s must be a polygon of at least three vertices."), *Blocker.Id);
            return false;
        }
        TArray<FVector2D> Polygon;
        double BaseZ = 0;
        for (const FLDDemoWorldPoint& Point : Blocker.PolygonCm)
        {
            FVector Vertex;
            if (!Point.ToVector(Vertex, Error)) { return false; }
            Polygon.Add(FVector2D(Vertex.X, Vertex.Y));
            BaseZ = Vertex.Z;
        }
        int32 Level = 0;
        if (!SightBlockerLevel(BaseZ, PreparedTerrain.StepCm, Level))
        {
            Error = FString::Printf(TEXT("Sight blocker %s does not stand on a flat level."), *Blocker.Id);
            return false;
        }
        PreparedLevels.Add(Level);
        PreparedHeights.Add(Height);
        for (int32 Index = 0; Index < Polygon.Num(); ++Index)
        {
            if (SightOrientation(Polygon[Index], Polygon[(Index + 1) % Polygon.Num()], Polygon[(Index + 2) % Polygon.Num()]) <= 0)
            {
                Error = FString::Printf(TEXT("Sight blocker %s is not strictly convex counterclockwise."), *Blocker.Id);
                return false;
            }
        }
        Prepared.Add(MoveTemp(Polygon));
    }
    World = InWorld;
    Min = FVector2D(SurfaceMin.X, SurfaceMin.Y);
    Max = FVector2D(SurfaceMax.X, SurfaceMax.Y);
    RadiusCm = RadiusValue;
    BuiltRadiusCm = RadiusValue;
    this->RangeParameters = InRangeParameters;
    DownhillScale = double(InRangeParameters.DownhillRadiusBp) / 10000.;
    Blockers = MoveTemp(Prepared);
    BlockerLevels = MoveTemp(PreparedLevels);
    BlockerHeights = MoveTemp(PreparedHeights);
    Circles = MoveTemp(PreparedCircles);
    Terrain = MoveTemp(PreparedTerrain);
    Scene = NativeScene;
    NativePropQuery = FCollisionQueryParams(SCENE_QUERY_STAT(DemoNativeSight), false);
    NativeTerrainQuery = FCollisionQueryParams(SCENE_QUERY_STAT(DemoTerrainSight), false);
    NativeTerrainParts.Reset();
    NativePropQueries.Reset();
    NativeTerrainQueries.Reset();NativeTerrainExcludedParts.Reset();NativePropExcludedParts.Reset();
    NativeScopes.Reset();bHasNativeScope=false;
    SampleHeightCm = SampleHeight;
    if (NativeScene)
    {
        const auto* Registry = NativeScene->GetSubsystem<ULDMapRegistry>();
        if (NativeTerrain && NativeTerrain->IsValid()) { Terrain = *NativeTerrain; }
        else if (Registry && Registry->Enabled()) { Terrain = Registry->GetTerrain(); }
        else { Error = TEXT("Native sight requires bound terrain or an enabled map registry."); return false; }
        const FBox& NativeBounds = Terrain.NativeBounds();
        if (NativeBounds.IsValid)
        {
            Min.X = FMath::Min(Min.X, NativeBounds.Min.X); Min.Y = FMath::Min(Min.Y, NativeBounds.Min.Y);
            Max.X = FMath::Max(Max.X, NativeBounds.Max.X); Max.Y = FMath::Max(Max.Y, NativeBounds.Max.Y);
        }
        // Transparency affects occlusion only; the physical support cache keeps NoViewBlock floors.
        NativePropQuery.AddIgnoredActor(NativeScene->GetDefaultBrush());
        NativeTerrainQuery = LDNativeGround::Query(*NativeScene);
        // Terrain keeps its semantic tier, but its footprint comes only from the edited native body.
        // Ordinary obstacles use LDVision independently of Pawn/ground-aim collision.
        for (TActorIterator<AActor> It(NativeScene); It; ++It)
        {
            TInlineComponentArray<UPrimitiveComponent*> Parts(*It);
            for (auto* Part : Parts)
            {
                const auto* Body=Part->GetBodyInstance();
                const FExcludedPart Exclusion{Part,Body&&Body->IsValidBodyInstance()?Body->GetBodyBounds():Part->Bounds.GetBox()};
                if (LDSceneTags::NoCollision(*Part) || LDSceneTags::NoViewBlock(*Part))
                {
                    NativePropQuery.AddIgnoredComponent(Part);
                    NativeTerrainQuery.AddIgnoredComponent(Part);
                    NativeTerrainExcludedParts.Add(Exclusion);NativePropExcludedParts.Add(Exclusion);
                    continue;
                }
                if (!It->ActorHasTag(LDDemoWorld::TerrainTag) || !LDNativeGround::IsSupport(*Part))
                { NativeTerrainQuery.AddIgnoredComponent(Part); NativeTerrainExcludedParts.Add(Exclusion); continue; }
                NativeTerrainParts.Add(FObjectKey(Part));
                NativePropQuery.AddIgnoredComponent(Part);
                NativePropExcludedParts.Add(Exclusion);
            }
        }
        NativePropQuery.GetIgnoredComponents();
        NativeTerrainQuery.GetIgnoredComponents();
        SupportSurfaces.Build(*NativeScene);
    }
    CoverageWorldBounds=LDObservation::SquareCoverageBounds(FBox2D(Min,Max));
    BuildGrid(bLazyCoverage);
    Error.Reset();
    return true;
}

void FLDSightGeometry::CellRange(const FVector2D& Low, const FVector2D& High, int32& X0, int32& Y0, int32& X1, int32& Y1) const
{
    X0 = FMath::Clamp(FMath::FloorToInt32((Low.X - Min.X) / GridCellCm), 0, GridWidth - 1);
    Y0 = FMath::Clamp(FMath::FloorToInt32((Low.Y - Min.Y) / GridCellCm), 0, GridHeight - 1);
    X1 = FMath::Clamp(FMath::FloorToInt32((High.X - Min.X) / GridCellCm), 0, GridWidth - 1);
    Y1 = FMath::Clamp(FMath::FloorToInt32((High.Y - Min.Y) / GridCellCm), 0, GridHeight - 1);
}

void FLDSightGeometry::BuildGrid(bool bLazyCoverage)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDVision_BuildGrid);
    GridWidth = FMath::Max(1, FMath::CeilToInt32((Max.X - Min.X) / GridCellCm));
    GridHeight = FMath::Max(1, FMath::CeilToInt32((Max.Y - Min.Y) / GridCellCm));
    CellPolygons.Empty(); CellPolygons.SetNum(GridWidth * GridHeight);
    CellCircles.Empty(); CellCircles.SetNum(GridWidth * GridHeight);
    CellRegions.Empty(); CellRegions.SetNum(GridWidth * GridHeight);
    int32 X0, Y0, X1, Y1;
    for (int32 Index = 0; !Scene.IsValid() && Index < Terrain.Regions.Num(); ++Index)
    {
        FBox2D Box(ForceInit);
        for (const FVector2D& Point : Terrain.Regions[Index].Polygon) { Box += Point; }
        CellRange(Box.Min, Box.Max, X0, Y0, X1, Y1);
        for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X) { CellRegions[Y * GridWidth + X].Add(Index); } }
    }
    for (int32 Index = 0; Index < Blockers.Num(); ++Index)
    {
        FBox2D Box(ForceInit);
        for (const FVector2D& Point : Blockers[Index]) { Box += Point; }
        CellRange(Box.Min, Box.Max, X0, Y0, X1, Y1);
        for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X) { CellPolygons[Y * GridWidth + X].Add(Index); } }
    }
    for (int32 Index = 0; Index < Circles.Num(); ++Index)
    {
        MaxCircleRadius = FMath::Max(MaxCircleRadius, Circles[Index].Radius);
        CellRange(Circles[Index].Centre, Circles[Index].Centre, X0, Y0, X1, Y1);
        CellCircles[Y0 * GridWidth + X0].Add(Index);
    }
    CoverageGround.SetNum(LDObservation::CoverageCells);
    CachedCoverageColumns.Init(false, CoverageGround.Num());
    if (!bLazyCoverage)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDVision_CoverageFill);
        for (int32 Index = 0; Index < CoverageGround.Num(); ++Index)
        { CacheCoverageGround(Index, CellCentre(Index)); }
        PrefillCursor = CoverageGround.Num();
    }
}

void FLDSightGeometry::CacheCoverageGround(int32 Index, const FVector2D& Centre) const
{
    CachedCoverageColumns[Index] = true;
    if (!Scene.IsValid())
    {
        double Z; FVector Normal; Terrain.Ground(Centre, Z, Normal);
        CoverageGround[Index].Add({FVector(Centre, Z), FHitResult()});
        return;
    }
    // Cache physical columns once per world revision, including separate floors under bridges/roofs.
    const FBox& Bounds = Terrain.NativeBounds();
    double StartZ = Bounds.Max.Z + 1.;
    while (StartZ > Bounds.Min.Z - 1.)
    {
        FHitResult Hit;
        if (!Terrain.TraceScene(FVector(Centre, StartZ), FVector(Centre, Bounds.Min.Z - 1.), Hit)) { break; }
        if (!Hit.bStartPenetrating && Hit.ImpactNormal.Z > .5)
        { CoverageGround[Index].Add({Hit.ImpactPoint, Hit}); }
        double NextZ = Hit.ImpactPoint.Z - SightSurfaceOffsetCm;
        if (Hit.bStartPenetrating)
        {
            const auto* Body = Hit.GetComponent() ? Hit.GetComponent()->GetBodyInstance() : nullptr;
            if (!Body || !Body->IsValidBodyInstance()) { break; }
            NextZ = Body->GetBodyBounds().Min.Z - SightSurfaceOffsetCm;
        }
        if (NextZ >= StartZ) { break; }
        StartZ = NextZ;
    }
}

bool FLDSightGeometry::InBounds(const FVector& FootCm) const
{
    return FMath::IsFinite(FootCm.X) && FMath::IsFinite(FootCm.Y) && FMath::IsFinite(FootCm.Z)
        && FootCm.X >= Min.X && FootCm.X <= Max.X && FootCm.Y >= Min.Y && FootCm.Y <= Max.Y;
}

bool FLDSightGeometry::SetRadiusCut(int64 CutBp)
{
    if (CutBp == RadiusCutBp) { return false; }
    RadiusCutBp = CutBp;
    RadiusCm = BuiltRadiusCm * double(10000 - CutBp) / 10000.;
    return true;
}

double FLDSightGeometry::RadiusForHeights(double SourceGroundZ, double TargetGroundZ) const
{
    return RadiusCm * LDObservation::HeightRadiusScale(RangeParameters, SourceGroundZ, TargetGroundZ);
}

double LDObservation::HeightRadiusScale(const FLDDemoVisionRangeParameters& Parameters, double SourceGroundZ, double TargetGroundZ)
{
    const double NeutralHeightCm = double(Parameters.NeutralHeightCm.Numerator) / Parameters.NeutralHeightCm.Denominator;
    const double FullHeightCm = double(Parameters.FullHeightCm.Numerator) / Parameters.FullHeightCm.Denominator;
    const double Delta = TargetGroundZ - SourceGroundZ;
    const double Alpha = FMath::Clamp((FMath::Abs(Delta) - NeutralHeightCm) / (FullHeightCm - NeutralHeightCm), 0., 1.);
    const double Smooth = Alpha * Alpha * (3. - 2. * Alpha);
    const double Limit = double(Delta > 0 ? Parameters.UphillRadiusBp : Parameters.DownhillRadiusBp) / 10000.;
    return FMath::Lerp(1., Limit, Smooth);
}

namespace
{
// A riser or a face too steep to walk is resolved to pieces this short (a fraction of the body's 40 cm capsule).
constexpr double SightWalkablePieceCm = 2.;

// One WalkableProfile pass along the line, in order from its first foot.
struct FSightWalkableProfile
{
    TFunctionRef<bool(const FVector2D& Point, double LowZ, double HighZ, double& OutZ)> GroundAt;
    LDObservation::FWalkableBreak* OutBreak = nullptr;
    double StepCm = 0, Rise = 0;
    // Signed height of the steep pieces since the last walkable one: a riser, or a slope steeper than the body walks.
    double SteepRun = 0;

    bool Stop(const FVector2D& Point, double PreviousZ, double Z, bool bSupported) const
    {
        if (OutBreak) { OutBreak->Point = Point; OutBreak->PreviousZ = PreviousZ; OutBreak->Z = Z; OutBreak->bSupported = bSupported; }
        return false;
    }

    // A piece is walkable ground when it rises no steeper than the body walks and by at most half a step, so a steep face
    // straddling two such pieces stays under a step. Otherwise it is bisected down to SightWalkablePieceCm, where a steep
    // piece adds to the run; the run may not exceed one step. After a steep run the following ground is also resolved
    // until it turns walkable, so a face continuing into the next piece is counted whole.
    bool Piece(const FVector2D& From, double FromZ, const FVector2D& To, double ToZ)
    {
        const double Length = FVector2D::Distance(From, To), Change = ToZ - FromZ;
        const bool bGentle = FMath::Abs(Change) <= FMath::Min(Length * Rise, StepCm * .5) + UE_KINDA_SMALL_NUMBER;
        if (bGentle && (SteepRun == 0. || Length <= SightWalkablePieceCm)) { SteepRun = 0; return true; }
        if (Length <= SightWalkablePieceCm)
        {
            if (SteepRun * Change < 0.) { SteepRun = 0; }
            SteepRun += Change;
            return FMath::Abs(SteepRun) <= StepCm || Stop(To, FromZ, ToZ, true);
        }
        const FVector2D Middle = (From + To) * .5;
        double MiddleZ = 0;
        if (!GroundAt(Middle, FMath::Min(FromZ, ToZ) - StepCm, FMath::Max(FromZ, ToZ) + StepCm, MiddleZ))
        { return Stop(Middle, FromZ, 0., false); }
        return Piece(From, FromZ, Middle, MiddleZ) && Piece(Middle, MiddleZ, To, ToZ);
    }
};
}

bool LDObservation::WalkableProfile(const FVector& FromGround, const FVector& ToGround,
    TFunctionRef<bool(const FVector2D& Point, double LowZ, double HighZ, double& OutZ)> GroundAt, FWalkableBreak* OutBreak)
{
    const auto& Walk = *GetDefault<ALDCharacter>()->GetCharacterMovement();
    const double WalkableZ = FMath::Max(double(Walk.GetWalkableFloorZ()), .01);
    // A step the body takes, with the floor-distance tolerance its movement also accepts.
    FSightWalkableProfile Profile{GroundAt, OutBreak, Walk.MaxStepHeight + UCharacterMovementComponent::MAX_FLOOR_DIST,
        FMath::Sqrt(FMath::Max(0., 1. - WalkableZ * WalkableZ)) / WalkableZ};
    if (!(Walk.MaxStepHeight > 0.f)) { return Profile.Stop(FVector2D(FromGround), FromGround.Z, FromGround.Z, false); }
    const FVector2D ProfileFrom(FromGround), ProfileTo(ToGround);
    // At this spacing the steepest walkable slope rises at most MaxStepHeight between neighbouring samples; a sample may
    // still stand a step above that (two risers of a short-treaded stair), which Piece then resolves.
    const double ProfileLength = FVector2D::Distance(ProfileFrom, ProfileTo);
    const int32 ProfileIntervals = FMath::Max(1, FMath::CeilToInt32(ProfileLength * Profile.Rise / Walk.MaxStepHeight));
    const double ProfileReach = Profile.StepCm + ProfileLength / ProfileIntervals * Profile.Rise;
    FVector2D PreviousPoint = ProfileFrom;
    double PreviousProfileZ = FromGround.Z;
    for (int32 ProfileIndex = 1; ProfileIndex <= ProfileIntervals; ++ProfileIndex)
    {
        const bool bLast = ProfileIndex == ProfileIntervals;
        const FVector2D ProfilePoint = bLast ? ProfileTo : FMath::Lerp(ProfileFrom, ProfileTo, double(ProfileIndex) / ProfileIntervals);
        double ProfileZ = ToGround.Z;
        if (!bLast && !GroundAt(ProfilePoint, PreviousProfileZ - ProfileReach, PreviousProfileZ + ProfileReach, ProfileZ))
        { return Profile.Stop(ProfilePoint, PreviousProfileZ, 0., false); }
        if (!Profile.Piece(PreviousPoint, PreviousProfileZ, ProfilePoint, ProfileZ)) { return false; }
        PreviousPoint = ProfilePoint;
        PreviousProfileZ = ProfileZ;
    }
    return true;
}

namespace
{
bool SightClipPolygon(const FVector2D& From, const FVector2D& To, const TArray<FVector2D>& Polygon, double& Lo, double& Hi)
{
    Lo = 0.; Hi = 1.;
    for (int32 I = 0; I < Polygon.Num(); ++I)
    {
        const FVector2D Edge = Polygon[(I + 1) % Polygon.Num()] - Polygon[I];
        const double C = FVector2D::CrossProduct(Edge, From - Polygon[I]);
        const double D = FVector2D::CrossProduct(Edge, To - From);
        if (FMath::Abs(D) < UE_DOUBLE_SMALL_NUMBER) { if (C < 0) { return false; } }
        else if (D > 0) { Lo = FMath::Max(Lo, -C / D); }
        else { Hi = FMath::Min(Hi, -C / D); }
    }
    return Lo <= Hi;
}

bool SightHeightOverlap(double Start, double End, double Lo, double Hi, double Base, double Top)
{
    const double A = FMath::Lerp(Start, End, Lo), B = FMath::Lerp(Start, End, Hi);
    return FMath::Max(A, B) >= Base && FMath::Min(A, B) <= Top;
}
}

void FLDSightGeometry::PrepareNativeScope(const FVector2D& From) const
{
    const FIntPoint Cell(FMath::FloorToInt32(From.X/GridCellCm),FMath::FloorToInt32(From.Y/GridCellCm));
    if(bHasNativeScope&&Cell==NativeScopeCell){return;}
    // The wanted cell is taken out of the kept scopes before the current one is kept, so a full set never evicts it.
    FNativeScope Wanted;
    const int32 Found=NativeScopes.IndexOfByPredicate([&Cell](const FNativeScope& Scope){return Scope.Cell==Cell;});
    if(Found!=INDEX_NONE){Wanted=MoveTemp(NativeScopes[Found]);NativeScopes.RemoveAt(Found);}
    if(bHasNativeScope)
    {
        FNativeScope& Kept=NativeScopes.AddDefaulted_GetRef();
        Kept.Cell=NativeScopeCell;Kept.Terrain=MoveTemp(LocalTerrainQuery);Kept.Prop=MoveTemp(LocalPropQuery);
        Kept.TerrainExcluded=MoveTemp(LocalTerrainExcludedParts);
        Kept.TerrainQueries=MoveTemp(NativeTerrainQueries);Kept.PropQueries=MoveTemp(NativePropQueries);
        if(NativeScopes.Num()>KeptNativeScopes){NativeScopes.RemoveAt(0);}
    }
    if(Found!=INDEX_NONE)
    {
        NativeScopeCell=Cell;bHasNativeScope=true;
        LocalTerrainQuery=MoveTemp(Wanted.Terrain);LocalPropQuery=MoveTemp(Wanted.Prop);
        LocalTerrainExcludedParts=MoveTemp(Wanted.TerrainExcluded);
        NativeTerrainQueries=MoveTemp(Wanted.TerrainQueries);NativePropQueries=MoveTemp(Wanted.PropQueries);
        return;
    }
    const double Started=FPlatformTime::Seconds();++Diagnostics.Scopes;
    NativeScopeCell=Cell;bHasNativeScope=true;
    const double Reach=MaximumRadius()+SightSurfaceOffsetCm;
    const FBox2D Bounds(FVector2D(Cell.X*GridCellCm-Reach,Cell.Y*GridCellCm-Reach),
        FVector2D((Cell.X+1)*GridCellCm+Reach,(Cell.Y+1)*GridCellCm+Reach));
    LocalTerrainQuery=NativeTerrainQuery;LocalTerrainQuery.ClearIgnoredComponents();
    LocalPropQuery=NativePropQuery;LocalPropQuery.ClearIgnoredComponents();
    LocalTerrainExcludedParts.Reset();NativeTerrainQueries.Reset();NativePropQueries.Reset();
    // Every allowed ray lies inside this source-cell envelope. Outside components cannot intersect it;
    // excluding only nearby components keeps native physics filters small without changing occlusion.
    const auto InScope=[&](const FExcludedPart& Part)
    {return Part.Bounds.IsValid&&Bounds.Intersect(FBox2D(FVector2D(Part.Bounds.Min),FVector2D(Part.Bounds.Max)));};
    for(const auto& Part:NativeTerrainExcludedParts)
    {
        if(!InScope(Part)){continue;}
        if(auto* Component=Part.Component.Get())
        {LocalTerrainQuery.AddIgnoredComponent(Component);LocalTerrainExcludedParts.Add(Component);}
    }
    for(const auto& Part:NativePropExcludedParts)
    {if(InScope(Part)){if(auto* Component=Part.Component.Get()){LocalPropQuery.AddIgnoredComponent(Component);}}}
    LocalTerrainQuery.GetIgnoredComponents();LocalPropQuery.GetIgnoredComponents();
    Diagnostics.ScopeSeconds+=FPlatformTime::Seconds()-Started;
}

bool FLDSightGeometry::TerrainBlocked(const FVector& Source, const FVector& Target,
    const FHitResult& SourceSupport, const FHitResult& TargetSupport, double DistanceFractionSquared) const
{
    const FVector2D From(Source), To(Target);
    const FVector Eye = Source + FVector(0, 0, SampleHeightCm);
    // A grazing view of a higher platform opens near its lip first. Require progressively
    // more terrain clearance for farther targets while keeping the real eye for prop occlusion.
    const double Rise = FMath::Clamp(Target.Z - Source.Z, 0., SampleHeightCm);
    const FVector TerrainEye = Eye - FVector(0, 0, .5 * Rise * DistanceFractionSquared);
    const FVector GroundEnd = Target + FVector(0, 0, SightSurfaceOffsetCm);
    // This raised guard rejects intervening high terrain; the real ray below exempts only the departure plane.
    const FVector TerrainEnd(To, FMath::Max(Source.Z, Target.Z) + SightSurfaceOffsetCm);
    const FVector2D Low(FMath::Min(From.X, To.X), FMath::Min(From.Y, To.Y));
    const FVector2D High(FMath::Max(From.X, To.X), FMath::Max(From.Y, To.Y));
    int32 X0, Y0, X1, Y1;
    CellRange(Low, High, X0, Y0, X1, Y1);
    if (const UWorld* Native = Scene.Get())
    {
        const bool bDownhill=Target.Z<Source.Z-SightSurfaceOffsetCm;
        auto* SourcePart=SourceSupport.GetComponent();auto* TargetPart=TargetSupport.GetComponent();
        const auto ExtraPart=[&](UPrimitiveComponent* Part)
        {return Part&&!NativeTerrainParts.Contains(FObjectKey(Part))&&!LDSceneTags::NoViewBlock(*Part)&&!LDSceneTags::NoCollision(*Part);};
        const bool bExtraSource=ExtraPart(SourcePart),bExtraTarget=ExtraPart(TargetPart);
        const FCollisionQueryParams* TerrainQuery=&LocalTerrainQuery;
        if(bExtraSource||bExtraTarget)
        {
            const TPair<FObjectKey,FObjectKey> Key(bExtraSource?FObjectKey(SourcePart):FObjectKey(),bExtraTarget?FObjectKey(TargetPart):FObjectKey());
            auto* Prepared=NativeTerrainQueries.Find(Key);
            if(!Prepared)
            {
                const double PreparationStarted=FPlatformTime::Seconds();++Diagnostics.TerrainBuilds;
                if(NativeTerrainQueries.Num()>=256){NativeTerrainQueries.Reset();}
                Prepared=&NativeTerrainQueries.Add(Key,LocalTerrainQuery);Prepared->ClearIgnoredComponents();
                for(const auto& Weak:LocalTerrainExcludedParts)
                {
                    auto* Part=Weak.Get();if(!Part||(bExtraSource&&Part==SourcePart)||(bExtraTarget&&Part==TargetPart)){continue;}
                    Prepared->AddIgnoredComponent(Part);
                }
                Prepared->GetIgnoredComponents();
                Diagnostics.TerrainBuildSeconds+=FPlatformTime::Seconds()-PreparationStarted;
            }
            TerrainQuery=Prepared;
        }
        const auto TraceTerrain = [&](FHitResult& Out, const FVector& Start, const FVector& End)
        {
            const FCollisionQueryParams* Query = TerrainQuery;
            TOptional<FCollisionQueryParams> Filtered;
            while (LDNativeGround::Trace(*Native, Out, Start, End, *Query))
            {
                auto* Part = Out.GetComponent();
                if (!Part) { return true; }
                const bool bTerrain = NativeTerrainParts.Contains(FObjectKey(Part))
                    || Part == SourcePart || Part == TargetPart
                    || (Part->GetOwner() && Part->GetOwner()->ActorHasTag(LDDemoWorld::TerrainTag));
                if (bTerrain && !LDSceneTags::NoViewBlock(*Part) && !LDSceneTags::NoCollision(*Part))
                {
                    return true;
                }
                // Physics-only props can spawn after the scene cache, e.g. a capture fence. They remain
                // movement obstacles; only LDVision may make them sight obstacles. Never cache their visibility.
                if (!Filtered.IsSet()) { Filtered = *TerrainQuery; }
                Filtered->AddIgnoredComponent(Part);
                Query = &Filtered.GetValue();
            }
            return false;
        };
        const auto ClearsRampGrazing = [&](const FHitResult& BlockingHit)
        {
            // A walkable incline can meet the low ground ray long before the viewer reaches the crest.
            // Use a higher terrain sample nearby, falling continuously to the foot at the range edge.
            // Only this first, grazing hit is eligible. The alternate ray still tests every solid surface.
            const double NormalZ=BlockingHit.ImpactNormal.Z;
            const double WalkableZ=GetDefault<ALDCharacter>()->GetCharacterMovement()->GetWalkableFloorZ();
            if (BlockingHit.bStartPenetrating || NormalZ<WalkableZ || NormalZ>=.9995) { return false; }
            const auto* Ramp=BlockingHit.GetComponent();
            const auto SharesRampPlane = [&](const FHitResult& Support, const FVector& Foot)
            {
                return Ramp && Ramp==Support.GetComponent()
                    && BlockingHit.ImpactNormal.Equals(Support.ImpactNormal,.01)
                    && FMath::Abs(FVector::DotProduct(BlockingHit.ImpactPoint-Foot,BlockingHit.ImpactNormal))<=2.;
            };
            const bool bOnRamp=SharesRampPlane(SourceSupport,Source)||SharesRampPlane(TargetSupport,Target);
            const bool bLowShoulder=FMath::Abs(Target.Z-Source.Z)<=SampleHeightCm
                && BlockingHit.ImpactPoint.Z<=FMath::Max(Source.Z,Target.Z)+SampleHeightCm*.5;
            if (!bOnRamp && !bLowShoulder) { return false; }
            const double Lift=SampleHeightCm*(1.-DistanceFractionSquared);
            if (Lift<=SightSurfaceOffsetCm) { return false; }
            FHitResult RaisedBlocker;
            return !TraceTerrain(RaisedBlocker,TerrainEye,GroundEnd+FVector(0,0,Lift));
        };
        FHitResult Hit;
        // A solid deck/roof above the destination is never exempted as a departure edge.
        if(bDownhill&&TraceTerrain(Hit,FVector(To,Source.Z+SightSurfaceOffsetCm),GroundEnd)){return true;}
        if(TraceTerrain(Hit,TerrainEye,TerrainEnd)&&!ClearsRampGrazing(Hit)){return true;}
        if(bDownhill)
        {
            FHitResult First;
            const bool bHit=TraceTerrain(First,Eye,GroundEnd);
            const FVector Direction=GroundEnd-Eye;
            const auto Fraction=[&](const FHitResult& H){return FVector::DotProduct(H.ImpactPoint-Eye,Direction)/Direction.SizeSquared();};
            if(bHit)
            {
                // Follow the observer's contiguous support to its edge. A descending walkable ramp joined there
                // can continue that support, including where the capsule crosses from the ramp to a separate mesh.
                const bool bDeparturePlane=SourceSupport.GetComponent()&&First.ImpactNormal.Equals(SourceSupport.ImpactNormal,.001)
                    &&FMath::Abs(FVector::DotProduct(First.ImpactPoint-Source,SourceSupport.ImpactNormal))<=.15;
                const auto DepartureExit = [&](const FVector& Start,const FHitResult& Support)
                {
                    const double Started=FPlatformTime::Seconds(); ++Diagnostics.DepartureCalls;
                    const double Exit=SupportSurfaces.DepartureExit(Start,Target,Support);
                    Diagnostics.DepartureSeconds+=FPlatformTime::Seconds()-Started;
                    return Exit;
                };
                double Exit=0.;
                if (bDeparturePlane) { Exit=DepartureExit(Source,SourceSupport); }
                else if (SourceSupport.GetComponent() && !First.bStartPenetrating)
                {
                    const auto& Walk=*GetDefault<ALDCharacter>()->GetCharacterMovement();
                    const FVector& Normal=First.ImpactNormal;
                    const FVector2D Across=To-From;
                    if (Normal.Z>=Walk.GetWalkableFloorZ() && Normal.Z<.9995 && FVector2D::DotProduct(FVector2D(Normal),Across)>0.)
                    {
                        const double AcrossLength=Across.Size();
                        double Edge=DepartureExit(Source,SourceSupport);
                        auto* Ramp=First.GetComponent();
                        FVector SupportPoint=Source;
                        FVector SupportNormal=SourceSupport.ImpactNormal;
                        // Scaled ramps can have a short bevel at the landing. Follow each descending
                        // support face on the hit ramp instead of extrapolating a single plane past it.
                        constexpr double SeamProbeCm=2.;
                        constexpr int32 MaxSeamFaces=8;
                        const FCollisionQueryParams SeamQuery(SCENE_QUERY_STAT(DemoRampSeamSupport),false);
                        for (int32 Face=0; Ramp && Face<MaxSeamFaces && Edge<1.; ++Face)
                        {
                            // Probe across the seam even when the ray travels almost along it.
                            const double AcrossSlope=FVector2D::DotProduct(FVector2D(Normal).GetSafeNormal(),Across/AcrossLength);
                            const double SeamTravel=SeamProbeCm/FMath::Max(.1,AcrossSlope);
                            const double Join=FMath::Min(1.,Edge+SeamTravel/AcrossLength);
                            const FVector2D Seam=FMath::Lerp(From,To,Join);
                            const double Height=SupportPoint.Z-FVector2D::DotProduct(Seam-FVector2D(SupportPoint),
                                FVector2D(SupportNormal))/SupportNormal.Z;
                            const double MaxHeightDelta=Face==0?Walk.MaxStepHeight:SeamProbeCm;
                            FHitResult RampSupport;
                            if (!Ramp->LineTraceComponent(RampSupport,
                                FVector(Seam,Height+MaxHeightDelta+SightSurfaceOffsetCm),
                                FVector(Seam,Height-MaxHeightDelta-SightSurfaceOffsetCm),SeamQuery)
                                || RampSupport.bStartPenetrating || RampSupport.ImpactNormal.Z<Walk.GetWalkableFloorZ()
                                || FVector2D::DotProduct(FVector2D(RampSupport.ImpactNormal),Across)<=0.
                                || FMath::Abs(RampSupport.ImpactPoint.Z-Height)>MaxHeightDelta)
                            {
                                break;
                            }
                            const double SupportExit=DepartureExit(RampSupport.ImpactPoint,RampSupport);
                            if (SupportExit<=0.) { break; }
                            Edge=FMath::Lerp(Join,1.,SupportExit);
                            Exit=Edge;
                            SupportPoint=RampSupport.ImpactPoint;
                            SupportNormal=RampSupport.ImpactNormal;
                        }
                    }
                }
                if (Exit+.000001<Fraction(First))
                {
                    if (bDeparturePlane || !ClearsRampGrazing(First)) { return true; }
                }
                else if (Exit<1.)
                {
                    const FVector Start=FMath::Lerp(Eye,GroundEnd,Exit)+Direction.GetSafeNormal()*SightSurfaceOffsetCm;
                    if(TraceTerrain(Hit,FVector(FVector2D(Start),Source.Z+SightSurfaceOffsetCm),Start)){return true;}
                    if(TraceTerrain(Hit,Start,GroundEnd)&&!ClearsRampGrazing(Hit)){return true;}
                }
            }
        }
        return false;
    }

    double Departure=0;
    if(Target.Z<Source.Z)
    {
        double Z;FVector Normal;Terrain.Ground(From,Z,Normal);
        TArray<FVector2D,TInlineAllocator<8>> Intervals;
        for(const auto& Region:Terrain.Regions)
        {
            const FVector2D Up(-Region.Along.Y,Region.Along.X);
            const double Gradient=Region.Rise/Region.Width;
            const FVector N=FVector(-Up.X*Gradient,-Up.Y*Gradient,1).GetSafeNormal();
            const double At=Region.Base+Gradient*FVector2D::CrossProduct(Region.Along,From-Region.Origin);
            double Lo,Hi;
            if(N.Equals(Normal,.001)&&FMath::Abs(At-Source.Z)<.15&&SightClipPolygon(From,To,Region.Polygon,Lo,Hi))
            {Intervals.Add(FVector2D(Lo,Hi));}
        }
        Intervals.Sort([](const FVector2D& L,const FVector2D& R){return L.X<R.X;});
        const double Tolerance=.15/FMath::Max(.001,FVector2D::Distance(From,To));
        for(const auto& Interval:Intervals)
        {if(Interval.X>Departure+Tolerance){break;}Departure=FMath::Max(Departure,Interval.Y);}
    }
    TBitArray<TInlineAllocator<4>> Tested(false, Terrain.Regions.Num());
    for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X)
    {
        for (const int32 I : CellRegions[Y * GridWidth + X])
        {
            if (Tested[I]) { continue; } Tested[I] = true;
            const auto& Region = Terrain.Regions[I];
            double Lo, Hi;
            if (!SightClipPolygon(From, To, Region.Polygon, Lo, Hi)) { continue; }
            const auto Height = [&](double T)
            {
                return Region.Base + Region.Rise * FMath::Clamp(
                    FVector2D::CrossProduct(Region.Along, FMath::Lerp(From, To, T) - Region.Origin), 0., Region.Width) / Region.Width;
            };
            if (Height(Lo) > FMath::Lerp(TerrainEye.Z, TerrainEnd.Z, Lo)
                || Height(Hi) > FMath::Lerp(TerrainEye.Z, TerrainEnd.Z, Hi)) { return true; }
            if(Target.Z<Source.Z&&Hi>Departure)
            {
                const double Begin=FMath::Max(Lo,Departure+.000001);
                if(Begin<=Hi&&(Height(Begin)>FMath::Lerp(Eye.Z,GroundEnd.Z,Begin)
                    ||Height(Hi)>FMath::Lerp(Eye.Z,GroundEnd.Z,Hi))){return true;}
            }
        }
    } }
    return false;
}

bool FLDSightGeometry::PropBlocked(const FVector& Source, const FVector& Target,
    const FHitResult& SourceSupport, const FHitResult& TargetSupport) const
{
    const FVector2D From(Source), To(Target);
    const FVector Eye = Source + FVector(0, 0, SampleHeightCm);
    const FVector GroundEnd = Target + FVector(0, 0, SightSurfaceOffsetCm);
    if (const UWorld* Native = Scene.Get())
    {
        auto* SourcePart=SourceSupport.GetComponent();auto* TargetPart=TargetSupport.GetComponent();
        const auto NeedsIgnore = [&](UPrimitiveComponent* Part)
        {
            return Part && !NativeTerrainParts.Contains(FObjectKey(Part))
                && Part->GetCollisionResponseToChannel(ECC_GameTraceChannel2)==ECR_Block
                && !LDSceneTags::NoViewBlock(*Part) && !LDSceneTags::NoCollision(*Part);
        };
        const bool bIgnoreSource=NeedsIgnore(SourcePart),bIgnoreTarget=NeedsIgnore(TargetPart);
        // Reuse the already-normalized ignore list. Adding duplicate terrain ids per cell re-sorts a large list.
        if (!bIgnoreSource && !bIgnoreTarget)
        { return Native->LineTraceTestByChannel(Eye,GroundEnd,ECC_GameTraceChannel2,LocalPropQuery); }
        const TPair<FObjectKey,FObjectKey> Key(bIgnoreSource?FObjectKey(SourcePart):FObjectKey(),
            bIgnoreTarget?FObjectKey(TargetPart):FObjectKey());
        auto* Query=NativePropQueries.Find(Key);
        if(!Query)
        {
            const double PreparationStarted=FPlatformTime::Seconds();++Diagnostics.PropBuilds;
            // Bound geometry-filter memory; no visibility result or actor state is cached here.
            if(NativePropQueries.Num()>=256){NativePropQueries.Reset();}
            Query=&NativePropQueries.Add(Key,LocalPropQuery);
            if(bIgnoreSource){Query->AddIgnoredComponent(SourcePart);}
            if(bIgnoreTarget){Query->AddIgnoredComponent(TargetPart);}
            Query->GetIgnoredComponents();
            Diagnostics.PropBuildSeconds+=FPlatformTime::Seconds()-PreparationStarted;
        }
        return Native->LineTraceTestByChannel(Eye, GroundEnd, ECC_GameTraceChannel2, *Query);
    }
    const FVector2D Low(FMath::Min(From.X, To.X), FMath::Min(From.Y, To.Y));
    const FVector2D High(FMath::Max(From.X, To.X), FMath::Max(From.Y, To.Y));
    int32 X0, Y0, X1, Y1;
    CellRange(Low, High, X0, Y0, X1, Y1);
    for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X)
    {
        for (const int32 I : CellPolygons[Y * GridWidth + X])
        {
            double Lo, Hi;
            if (SightClipPolygon(From, To, Blockers[I], Lo, Hi)
                && SightHeightOverlap(Eye.Z, GroundEnd.Z, Lo, Hi, BlockerLevels[I] * Terrain.StepCm,
                    BlockerLevels[I] * Terrain.StepCm + BlockerHeights[I])) { return true; }
        }
    } }
    const FVector2D Reach(MaxCircleRadius, MaxCircleRadius);
    CellRange(Low - Reach, High + Reach, X0, Y0, X1, Y1);
    for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X)
    {
        for (const int32 I : CellCircles[Y * GridWidth + X])
        {
            const auto& Circle = Circles[I];
            const FVector2D D = To - From, P = From - Circle.Centre;
            const double A = D.SizeSquared(), B = FVector2D::DotProduct(P, D);
            const double C = P.SizeSquared() - Circle.Radius * Circle.Radius;
            const double Disc = B * B - A * C;
            if (A <= UE_DOUBLE_SMALL_NUMBER)
            { if (C <= 0 && SightHeightOverlap(Eye.Z, GroundEnd.Z, 0, 1, Circle.Level * Terrain.StepCm,
                Circle.Level * Terrain.StepCm + Circle.HeightCm)) { return true; } continue; }
            if (Disc < 0) { continue; }
            const double Root = FMath::Sqrt(Disc);
            const double Lo = FMath::Max(0., (-B - Root) / A), Hi = FMath::Min(1., (-B + Root) / A);
            if (Lo <= Hi && SightHeightOverlap(Eye.Z, GroundEnd.Z, Lo, Hi, Circle.Level * Terrain.StepCm,
                Circle.Level * Terrain.StepCm + Circle.HeightCm)) { return true; }
        }
    } }
    return false;
}

double FLDSightGeometry::GroundZ(const FVector& Foot) const
{
    FVector Ground;
    FHitResult Support;
    ResolveFoot(Foot, Ground, Support);
    return Ground.Z;
}

void FLDSightGeometry::ResolveFoot(const FVector& Foot, FVector& Ground, FHitResult& Support) const
{
    if (const FGroundSample* Cached = FootGround.Find(Foot)) { Ground = Cached->Foot; Support = Cached->Support; return; }
    Ground = Foot;
    int32 IgnoredTier;
    double Z;
    if (Terrain.GroundNear(Foot, Z, IgnoredTier, false, &Support)
        || Terrain.GroundNear(Foot, Z, IgnoredTier, true, &Support)) { Ground.Z = Z; }
    // Moving bodies add a foot per step; the bound keeps the map small and standing bodies re-resolve once after a reset.
    if (FootGround.Num() >= 1024) { FootGround.Reset(); }
    FootGround.Add(Foot, {Ground, Support});
}

ELDSightResult FLDSightGeometry::TracePrepared(const FVector& From, const FVector& To,
    const FHitResult& SourceSupport, const FHitResult& TargetSupport, double FixedRangeCm) const
{
    const double RangeSquared = FMath::Square(FixedRangeCm > 0. ? FixedRangeCm : RadiusForHeights(From.Z, To.Z));
    const double DistanceSquared = FVector::DistSquared2D(From, To);
    if (DistanceSquared > RangeSquared) { return ELDSightResult::OutOfRange; }
    // Every reverse-line query stays on this segment, inside the forward source cell's envelope.
    if (Scene.IsValid()) { PrepareNativeScope(FVector2D(From)); }
    if (TerrainBlocked(From, To, SourceSupport, TargetSupport, DistanceSquared / RangeSquared))
    {
        // P1-D 坡道视线对称: across walkable ground (a ramp, a stair, a slope) terrain hides a line only when it hides it
        // both ways. The reverse eye judges the same segment at its own range fraction, capped at its range edge; the
        // cheaper reverse test runs first, so a mutually hidden line never samples the ground profile.
        const double ReverseRangeSquared = FMath::Square(FixedRangeCm > 0. ? FixedRangeCm : RadiusForHeights(To.Z, From.Z));
        if (TerrainBlocked(To, From, TargetSupport, SourceSupport, FMath::Min(1., DistanceSquared / ReverseRangeSquared))
            || !WalkableGround(From, To)) { return ELDSightResult::Blocked; }
    }
    return PropBlocked(From, To, SourceSupport, TargetSupport) ? ELDSightResult::Blocked : ELDSightResult::Visible;
}

bool FLDSightGeometry::WalkableGround(const FVector& From, const FVector& To, LDObservation::FWalkableBreak* OutBreak) const
{
    const bool bNativeGround = Scene.IsValid();
    return LDObservation::WalkableProfile(From, To,
        [this, bNativeGround](const FVector2D& Point, double LowZ, double HighZ, double& OutZ)
        {
            if (!bNativeGround) { FVector Normal; Terrain.Ground(Point, OutZ, Normal); return true; }
            // The topmost support within the band, so a deck or roof overhead never joins two floors. The sphere rests on
            // the nearer edge of a seam or nosing a ray would fall through; past a real edge it still finds nothing.
            const FVector Lift(0, 0, WalkableProbeRadiusCm);
            FHitResult Floor;
            if (!Terrain.SweepScene(FVector(Point, HighZ + SightSurfaceOffsetCm) + Lift, FVector(Point, LowZ - SightSurfaceOffsetCm) + Lift,
                FCollisionShape::MakeSphere(float(WalkableProbeRadiusCm)), Floor) || Floor.bStartPenetrating) { return false; }
            OutZ = Floor.ImpactPoint.Z;
            return true;
        }, OutBreak);
}

bool FLDSightGeometry::WalkableConnection(const FVector& SourceFootCm, const FVector& TargetFootCm,
    LDObservation::FWalkableBreak* OutBreak) const
{
    if (!IsValid() || !InBounds(SourceFootCm) || !InBounds(TargetFootCm)) { return false; }
    FVector From, To; FHitResult SourceSupport, TargetSupport;
    ResolveFoot(SourceFootCm, From, SourceSupport); ResolveFoot(TargetFootCm, To, TargetSupport);
    return WalkableGround(From, To, OutBreak);
}

ELDSightResult FLDSightGeometry::Trace(const FVector& SourceFootCm, const FVector& TargetFootCm, double FixedRangeCm) const
{
    if (!IsValid()) { return ELDSightResult::StaleWorld; }
    if (!InBounds(SourceFootCm) || !InBounds(TargetFootCm)) { return ELDSightResult::InvalidPoint; }
    if (FVector::DistSquared2D(SourceFootCm, TargetFootCm) > FMath::Square(FixedRangeCm > 0. ? FixedRangeCm : MaximumRadius())) { return ELDSightResult::OutOfRange; }
    FVector From, To; FHitResult SourceSupport, TargetSupport;
    ResolveFoot(SourceFootCm, From, SourceSupport); ResolveFoot(TargetFootCm, To, TargetSupport);
    return TracePrepared(From, To, SourceSupport, TargetSupport, FixedRangeCm);
}

ELDSightResult FLDSightGeometry::TraceReach(const FVector& SourceFootCm, const FVector& TargetFootCm, const AActor* TargetActor,
    bool bFlightEnds) const
{
    if (!IsValid()) { return ELDSightResult::StaleWorld; }
    if (!InBounds(SourceFootCm) || !InBounds(TargetFootCm)) { return ELDSightResult::InvalidPoint; }
    FVector From, To; FHitResult SourceSupport, TargetSupport;
    ResolveFoot(SourceFootCm, From, SourceSupport); ResolveFoot(TargetFootCm, To, TargetSupport);
    if (const UWorld* Native = Scene.Get())
    {
        // Walkable ground is never a wall: the registered floors (tagged terrain, ramps and the untagged models the map
        // registry admits as ground) and the sight's own terrain parts.
        const auto* Registry = Native->GetSubsystem<ULDMapRegistry>();
        const bool bRegistry = Registry && Registry->Enabled();
        const auto IsGround = [&](const UPrimitiveComponent* Part)
        { return Part && (NativeTerrainParts.Contains(FObjectKey(Part)) || (bRegistry && Registry->IsTerrainFloor(Part))); };
        // The line keeps eye height over the ground it crosses, so a wall blocks wherever it stands whatever the two ends'
        // heights: a high caster never clears a low wall, a low flight never passes under one on a platform.
        const FBox& Bounds = Terrain.NativeBounds();
        const auto GroundAt = [&](const FVector2D& At, double Fallback)
        {
            FVector Surface;
            if (bRegistry && Registry->ResolveWalkableGround(At, Surface, nullptr, false)) { return Surface.Z; }
            FHitResult Floor;
            if (Bounds.IsValid && LDNativeGround::Trace(*Native, Floor, FVector(At, Bounds.Max.Z + 1.), FVector(At, Bounds.Min.Z - 1.),
                NativeTerrainQuery) && Floor.ImpactNormal.Z > .5) { return Floor.ImpactPoint.Z; }
            return Fallback;
        };
        // A flight's ends (bFlightEnds) keep its launch height, so up a slope or past a platform's edge they are inside the
        // terrain: they take the walkable ground sampled from above, so even a single short step follows the terrain.
        // A body's or an area's own ground is kept (a body may stand under a roof).
        if (bFlightEnds)
        {
            From.Z = GroundAt(FVector2D(From), From.Z);
            To.Z = GroundAt(FVector2D(To), To.Z);
        }
        // The local prop filter only excludes terrain near the source cell; a longer line takes the whole map's filter.
        const bool bLocal = FVector::DistSquared2D(From, To) <= FMath::Square(MaximumRadius());
        if (bLocal) { PrepareNativeScope(FVector2D(From)); }
        // The shared filter is read in place; only a line that must ignore more (the struck actor, a crossed floor) copies it.
        const FCollisionQueryParams& Shared = bLocal ? LocalPropQuery : NativePropQuery;
        TOptional<FCollisionQueryParams> Own;
        if (TargetActor) { Own.Emplace(Shared); Own->AddIgnoredActor(TargetActor); }
        const int32 Steps = FMath::Max(1, FMath::CeilToInt32(FVector::Dist2D(From, To) / ReachSampleCm));
        FVector Previous = From + FVector(0, 0, SampleHeightCm);
        for (int32 Step = 1; Step <= Steps; ++Step)
        {
            const double T = double(Step) / Steps;
            const FVector2D At = FMath::Lerp(FVector2D(From), FVector2D(To), T);
            const FVector Next = Step == Steps ? To + FVector(0, 0, SampleHeightCm)
                : FVector(At, GroundAt(At, FMath::Lerp(From.Z, To.Z, T)) + SampleHeightCm);
            // A flight meets a building's wall (PO 2026-12-20): a static part the camera fades (LDFadeable: the map's
            // buildings and trees) that is not see-through (NoViewBlock: the trees) and not ground, met on the line at eye
            // height. Sight and a targeted skill's reach keep ignoring buildings; only a flight stops at them.
            if (bFlightEnds)
            {
                FCollisionQueryParams WallQuery(SCENE_QUERY_STAT(LDFlightBuildingWall), false);
                FHitResult Wall;
                for (int32 Retry = 0; Retry < 16
                    && Native->LineTraceSingleByObjectType(Wall, Previous, Next, FCollisionObjectQueryParams(ECC_WorldStatic), WallQuery); ++Retry)
                {
                    UPrimitiveComponent* Part = Wall.GetComponent();
                    if (Part && Part->ComponentHasTag(ULDArtCatalog::FadeableTag) && !LDSceneTags::NoViewBlock(*Part)
                        && !LDSceneTags::NoCollision(*Part) && !IsGround(Part))
                    { return ELDSightResult::Blocked; }
                    if (!Part) { break; }
                    WallQuery.AddIgnoredComponent(Part);
                }
            }
            FHitResult Hit;
            for (int32 Retry = 0; Retry < 16
                && Native->LineTraceSingleByChannel(Hit, Previous, Next, ECC_GameTraceChannel2, Own.IsSet() ? *Own : Shared); ++Retry)
            {
                UPrimitiveComponent* Part = Hit.GetComponent();
                if (!IsGround(Part) && Part != SourceSupport.GetComponent() && Part != TargetSupport.GetComponent())
                { return ELDSightResult::Blocked; }
                if (!Own.IsSet()) { Own.Emplace(Shared); }
                Own->AddIgnoredComponent(Part);
            }
            Previous = Next;
        }
        return ELDSightResult::Visible;
    }
    // Without native collision every registered blocker crossing the line blocks, whatever its height.
    const FVector2D A(From), B(To);
    const FVector2D Low(FMath::Min(A.X, B.X), FMath::Min(A.Y, B.Y)), High(FMath::Max(A.X, B.X), FMath::Max(A.Y, B.Y));
    int32 X0, Y0, X1, Y1;
    CellRange(Low, High, X0, Y0, X1, Y1);
    for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X)
    {
        for (const int32 I : CellPolygons[Y * GridWidth + X])
        {
            double Lo, Hi;
            if (SightClipPolygon(A, B, Blockers[I], Lo, Hi)) { return ELDSightResult::Blocked; }
        }
    } }
    const FVector2D Reach(MaxCircleRadius, MaxCircleRadius);
    CellRange(Low - Reach, High + Reach, X0, Y0, X1, Y1);
    for (int32 Y = Y0; Y <= Y1; ++Y) { for (int32 X = X0; X <= X1; ++X)
    {
        for (const int32 I : CellCircles[Y * GridWidth + X])
        {
            const auto& Circle = Circles[I];
            const FVector2D D = B - A, P = A - Circle.Centre;
            const double DA = D.SizeSquared(), DB = FVector2D::DotProduct(P, D);
            const double DC = P.SizeSquared() - Circle.Radius * Circle.Radius;
            const double Disc = DB * DB - DA * DC;
            if (DA <= UE_DOUBLE_SMALL_NUMBER) { if (DC <= 0) { return ELDSightResult::Blocked; } continue; }
            if (Disc < 0) { continue; }
            const double Root = FMath::Sqrt(Disc);
            const double Lo = FMath::Max(0., (-DB - Root) / DA), Hi = FMath::Min(1., (-DB + Root) / DA);
            if (Lo <= Hi) { return ELDSightResult::Blocked; }
        }
    } }
    return ELDSightResult::Visible;
}

FVector2D FLDSightGeometry::CellCentre(int32 Index) const
{
    const int32 Width = LDObservation::CoverageWidth, Height = LDObservation::CoverageHeight;
    const FVector2D Span=CoverageWorldBounds.GetSize();
    return CoverageWorldBounds.Min+FVector2D(((Index % Width)+.5)*Span.X/Width,((Index / Width)+.5)*Span.Y/Height);
}

bool FLDSightGeometry::BeginCoverage(const FVector& SourceFootCm, FCoverageScan& Scan) const
{
    Scan.Bits.Init(0, LDObservation::CoverageBytes);
    if (!IsValid() || !InBounds(SourceFootCm)) { return false; }
    const int32 Width = LDObservation::CoverageWidth, Height = LDObservation::CoverageHeight;
    const FVector2D Span=CoverageWorldBounds.GetSize(), GridMin=CoverageWorldBounds.Min;
    const double CellX=Span.X/Width, CellY=Span.Y/Height;
    const double Reach = MaximumRadius();
    const int32 X0 = FMath::Clamp(FMath::FloorToInt32((SourceFootCm.X - Reach - GridMin.X) / CellX), 0, Width - 1);
    const int32 X1 = FMath::Clamp(FMath::FloorToInt32((SourceFootCm.X + Reach - GridMin.X) / CellX), 0, Width - 1);
    const int32 Y0 = FMath::Clamp(FMath::FloorToInt32((SourceFootCm.Y - Reach - GridMin.Y) / CellY), 0, Height - 1);
    const int32 Y1 = FMath::Clamp(FMath::FloorToInt32((SourceFootCm.Y + Reach - GridMin.Y) / CellY), 0, Height - 1);
    Scan.Region = FIntRect(X0, Y0, X1 + 1, Y1 + 1);
    Scan.Next = Scan.Region.Min;
    ResolveFoot(SourceFootCm, Scan.Ground, Scan.Support);
    return true;
}

bool FLDSightGeometry::ContinueCoverage(FCoverageScan& Scan, double DeadlineSeconds) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionCoverage);
    const double ReachSquared = FMath::Square(MaximumRadius());
    int32 Visited = 0, Fills = 0;
    uint64 FillCycles = 0;
    ON_SCOPE_EXIT
    {
        if (Fills > 0)
        {
            TRACE_COUNTER_ADD(LDVisionCoverageFills, Fills);
            TRACE_COUNTER_ADD(LDVisionCoverageFillMs, FPlatformTime::ToMilliseconds64(FillCycles));
        }
    };
    while (Scan.Next.Y < Scan.Region.Max.Y)
    {
        if (DeadlineSeconds > 0. && Visited > 0 && Visited >= Scan.MinVisits && (Visited % 16) == 0
            && FPlatformTime::Seconds() >= DeadlineSeconds) { return false; }
        ++Visited;
        const int32 Index = Scan.Next.Y * LDObservation::CoverageWidth + Scan.Next.X;
        if (++Scan.Next.X == Scan.Region.Max.X)
        { Scan.Next.X = Scan.Region.Min.X; ++Scan.Next.Y; }
        const FVector2D Centre = CellCentre(Index);
        if (FVector2D::DistSquared(FVector2D(Scan.Ground), Centre) > ReachSquared) { continue; }
        if (!CachedCoverageColumns[Index])
        {
            const uint64 FillStart = FPlatformTime::Cycles64();
            CacheCoverageGround(Index, Centre);
            FillCycles += FPlatformTime::Cycles64() - FillStart;
            ++Fills;
        }
        for (const auto& Target : CoverageGround[Index])
        {
            if (TracePrepared(Scan.Ground, Target.Foot, Scan.Support, Target.Support) == ELDSightResult::Visible)
            { LDObservation::SetCoverageBit(Scan.Bits, Index); break; }
        }
    }
    return true;
}

void FLDSightGeometry::Coverage(const FVector& SourceFootCm, TArray<uint8>& OutBits) const
{
    FCoverageScan Scan;
    Scan.Bits = MoveTemp(OutBits);
    if (BeginCoverage(SourceFootCm, Scan)) { ContinueCoverage(Scan); }
    OutBits = MoveTemp(Scan.Bits);
}

void FLDSightGeometry::PrefillCoverage(double DeadlineSeconds) const
{
    int32 Fills = 0;
    while (PrefillCursor < CoverageGround.Num())
    {
        const int32 Index = PrefillCursor++;
        if (CachedCoverageColumns[Index]) { continue; }
        CacheCoverageGround(Index, CellCentre(Index));
        if ((++Fills % 8) == 0 && FPlatformTime::Seconds() >= DeadlineSeconds) { break; }
    }
}

void FLDSightGeometry::AddDisk(const FVector& CentreCm, double DiskRadiusCm, TArray<uint8>& InOutBits) const
{
    if (!IsValid() || InOutBits.Num() != LDObservation::CoverageBytes || !FMath::IsFinite(DiskRadiusCm) || DiskRadiusCm <= 0) { return; }
    const FVector2D Centre(CentreCm);
    for (int32 Index = 0; Index < LDObservation::CoverageCells; ++Index)
    {
        if (FVector2D::DistSquared(Centre, CellCentre(Index)) <= DiskRadiusCm * DiskRadiusCm) { LDObservation::SetCoverageBit(InOutBits, Index); }
    }
}

bool FLDObserverCoverage::Sample(const FLDSightGeometry& Sight, const FVector& Foot, double NowSeconds, bool bPublish, bool bHasRelay, TArray<uint8>& OutBits,
    int32* MoveBudget, bool bSliced)
{
    if (!bPublish || !bHasRelay)
    {
        OutBits.Init(0, LDObservation::CoverageBytes);
        return false;
    }
    // A scan of a world that is no longer current never completes.
    if (bScanning && PendingWorld != Sight.Revision()) { bScanning = false; }
    if (Bits.Num() != LDObservation::CoverageBytes || World != Sight.Revision())
    {
        // No bits of this life and world to keep. Unsliced, a fresh scan runs to the end now; sliced, it starts once and
        // Advance completes it within FirstScanFrames frames, with a zero bitmap published meanwhile.
        if (!bSliced || !bScanning)
        {
            NextMoveRefreshAt = NowSeconds + MovingRefreshSeconds;
            bFirstScan = true;
            if (!Begin(Sight, Foot, NowSeconds) || (!bSliced && Advance(Sight, NowSeconds, 0.)))
            {
                OutBits = Bits;
                return true;
            }
        }
        OutBits.Init(0, LDObservation::CoverageBytes);
        return false;
    }
    bool bRecompute = !bScanning && SourceFeet != Foot && NowSeconds >= NextMoveRefreshAt;
    if (bRecompute && MoveBudget)
    {
        if (*MoveBudget <= 0) { bRecompute = false; }
        else { --*MoveBudget; }
    }
    // The refresh period counts from the accepted rescan, however long its slices take.
    if (bRecompute) { NextMoveRefreshAt = NowSeconds + MovingRefreshSeconds; }
    const bool bCompleted = bRecompute && (!Begin(Sight, Foot, NowSeconds) || (!bSliced && Advance(Sight, NowSeconds, 0.)));
    OutBits = Bits;
    return bCompleted;
}

bool FLDObserverCoverage::Begin(const FLDSightGeometry& Sight, const FVector& Foot, double NowSeconds)
{
    bScanning = true;
    PendingFeet = Foot;
    PendingWorld = Sight.Revision();
    PendingBlockers = Sight.BlockerSerial();
    if (Sight.BeginCoverage(Foot, Pending))
    {
        if (bFirstScan) { Pending.MinVisits = FMath::DivideAndRoundUp(Pending.Region.Area(), FirstScanFrames); }
        return true;
    }
    Complete(Sight, NowSeconds);
    return false;
}

bool FLDObserverCoverage::Advance(const FLDSightGeometry& Sight, double NowSeconds, double DeadlineSeconds)
{
    if (!bScanning) { return false; }
    if (PendingWorld != Sight.Revision()) { bScanning = false; return false; }
    // A prop that broke or came back mid-scan: the columns already scanned saw the old blockers, so it starts over.
    if (PendingBlockers != Sight.BlockerSerial() && !Begin(Sight, PendingFeet, NowSeconds)) { return true; }
    if (!Sight.ContinueCoverage(Pending, DeadlineSeconds)) { return false; }
    Complete(Sight, NowSeconds);
    return true;
}

void FLDObserverCoverage::Complete(const FLDSightGeometry& Sight, double NowSeconds)
{
    Bits = MoveTemp(Pending.Bits);
    Pending = FLDSightGeometry::FCoverageScan();
    SourceFeet = PendingFeet;
    World = PendingWorld;
    bScanning = false;
    bFirstScan = false;
}

bool FLDObserverLedger::Begin(uint32 InMatchGeneration, FString& Error)
{
    if (InMatchGeneration == 0)
    {
        Error = TEXT("An observer ledger requires the current match generation.");
        return false;
    }
    *this = FLDObserverLedger();
    Match = InMatchGeneration;
    Gen = 1;
    bBegun = true;
    Error.Reset();
    return true;
}

bool FLDDeathSight::Observe(bool bAlive, uint32 InLife, const FVector& InFootCm, double Now)
{
    if (bAlive)
    {
        Life = InLife;
        FootCm = InFootCm;
        DiedAt = -1.;
        bHasAlive = true;
        return false;
    }
    if (!bHasAlive || InLife != Life) { bHasAlive = false; DiedAt = -1.; return false; }
    if (DiedAt < 0.) { DiedAt = Now; }
    if (Now - DiedAt < Seconds) { return true; }
    // Spent: this life never sees again.
    bHasAlive = false;
    return false;
}

bool FLDObserverLedger::Bind(ELDLifePhase InPhase, uint32 InLife, bool& bReset, FString& Error)
{
    bReset = false;
    if (!bBegun)
    {
        Error = TEXT("The observer ledger has not begun.");
        return false;
    }
    if (InPhase == LifePhase && InLife == Life) { Error.Reset(); return true; }
    if (Gen == MAX_uint32)
    {
        Error = TEXT("Observation generation exhausted.");
        return false;
    }
    ++Gen;
    LifePhase = InPhase;
    Life = InLife;
    Bindings.Reset();
    ProjectileBindings.Reset();
    Terminations.Reset();
    Pin.Reset();
    NextEpoch = 0;
    NextSequence = 0;
    bReset = true;
    Error.Reset();
    return true;
}

bool FLDObserverLedger::NextInterval(FString& Error)
{
    if (!bBegun || LifePhase == ELDLifePhase::Alive || Gen == MAX_uint32)
    {
        Error = TEXT("Only a bodiless observer starts another observation interval.");
        return false;
    }
    ++Gen;
    Error.Reset();
    return true;
}

bool FLDObserverLedger::AllocateRevision(uint32& Out, FString& Error)
{
    if (!bBegun || Rev == MAX_uint32)
    {
        Error = TEXT("Observation revision exhausted.");
        return false;
    }
    Out = ++Rev;
    return true;
}

bool LDObservation::HidesBodyEvent(uint8 Event, const FGuid& Source, const FGuid& Observer,
    TConstArrayView<const FLDObservedTarget*> Visible)
{
    if ((Event != EventResisted && Event != EventImmune) || !Source.IsValid() || Source == Observer) { return false; }
    return !Visible.ContainsByPredicate([&Source](const FLDObservedTarget* Other) { return Other && Other->Body.Victim.EntityId == Source; });
}

bool LDObservation::BenchView(const FLDWorldView& Followed, const FLDObservedUnitView* Focus, uint32 Generation, uint32 Revision,
    double LimitRadiusCm, FLDWorldView& Out, FString& Error)
{
    if (Generation == 0 || Revision == 0 || !FMath::IsFinite(LimitRadiusCm))
    {
        Error = TEXT("A bench frame needs its own generation and revision.");
        return false;
    }
    Out = Followed;
    Out.Generation = Generation;
    Out.Revision = Revision;
    // Its recent deaths belong to the bench's interval now (the client orders them inside one generation).
    for (FLDObservedUnitTermination& Termination : Out.RecentTerminations) { Termination.Generation = Generation; }
    // What only the followed body itself may know: what locks it, its own guards, runes and the own-effect marks.
    Out.IncomingLocks.Reset();
    Out.OwnProtoFlags = 0;
    Out.OwnRuneFlags = 0;
    for (FLDObservedProjectileView& Projectile : Out.Projectiles) { Projectile.bOwn = false; }
    // The followed observer's empty-camp memory outlives its sight (it gathers over the segment, rune sight included): the
    // bench never inherits it, whatever the radius limit or the followed body's state.
    Out.WitnessedEmptyCamps.Reset();
    const bool bActive = Out.Footprint.SourceStatus == ELDObservationSource::ActiveBody;
    if (bActive && LimitRadiusCm > 0.)
    {
        const FVector2D Source(Out.Footprint.SourceFeetCm.X, Out.Footprint.SourceFeetCm.Y);
        const double LimitSquared = FMath::Square(LimitRadiusCm);
        const auto Far = [&Source, LimitSquared](const FVector& At) { return FVector2D::DistSquared(Source, FVector2D(At.X, At.Y)) > LimitSquared; };
        Out.Units.RemoveAll([&Far](const FLDObservedUnitView& Unit) { return Far(Unit.FeetCm); });
        Out.Projectiles.RemoveAll([&Far](const FLDObservedProjectileView& Projectile) { return Far(Projectile.PositionCm); });
        Out.GroundStates.RemoveAll([&Far](const FLDObservedGroundState& Ground) { return Far(Ground.CentreCm); });
        Out.RecoveryOrbs.RemoveAll([&Far](const FLDObservedRecoveryOrb& Orb) { return Far(Orb.PositionCm); });
    }
    if (Focus)
    {
        if (!bActive || Focus->Kind != ELDObservedUnitKind::Contender
            || Out.Units.ContainsByPredicate([Focus](const FLDObservedUnitView& Unit) { return Unit.Handle == Focus->Handle; }))
        {
            Error = TEXT("A bench frame shows its followed body only while that body lives, once.");
            return false;
        }
        Out.Units.Add(*Focus);
    }
    return ValidateView(Out, Error);
}

bool FLDObserverLedger::Sample(const TArray<const FLDObservedTarget*>& Visible, TArray<FGuid>& Removed,
    TArray<FLDObservedUnitView>& Units, FString& Error, const FGuid& ObserverEntity)
{
    Removed.Reset();
    Units.Reset();
    if (!bBegun)
    {
        Error = TEXT("The observer ledger has not begun.");
        return false;
    }
    if (Visible.Num() > LDObservation::MaxUnits)
    {
        Error = FString::Printf(TEXT("CapacityExceeded: %d visible units exceed the %d-unit observation bound."), Visible.Num(), LDObservation::MaxUnits);
        return false;
    }
    if (LifePhase != ELDLifePhase::Alive && Visible.Num() != 0)
    {
        Error = TEXT("An observer without a living body cannot authorize units.");
        return false;
    }
    // Every check runs before any binding changes, so a provider gap or exhausted counter leaves no partial interval.
    // Each target as this observer may see it (P1-D: a resist whose source it does not see is left out, before revisions
    // compare, so it neither shows nor advances the state revision).
    TArray<FLDObservedUnitView> Scoped;
    Scoped.Reserve(Visible.Num());
    int32 Opening = 0;
    for (int32 Index = 0; Index < Visible.Num(); ++Index)
    {
        const FLDObservedTarget* Target = Visible[Index];
        if (!Target || !Target->Body.IsValid()
            || Visible.IndexOfByPredicate([Target](const FLDObservedTarget* Other) { return Other && Other->Body == Target->Body; }) != Index)
        {
            Error = TEXT("Visible observation targets require unique complete body references.");
            return false;
        }
        FLDObservedUnitView& Shown = Scoped.Add_GetRef(Target->Presented);
        if (LDObservation::HidesBodyEvent(Shown.EventCue, Target->EventSourceEntity, ObserverEntity, Visible))
        {
            Shown.EventCue = 0;
            Shown.EventCueAgePlusOneMs = 0;
        }
        FLDObservedUnitView Probe = Shown;
        Probe.Handle = FGuid(1, 1, 1, 1);
        Probe.ObservationEpoch = 1;
        Probe.StateRevision = 1;
        if (!LDObservation::ValidateUnit(Probe, Error)) { return false; }
        const FBinding* Existing = Bindings.FindByPredicate([Target](const FBinding& Binding) { return Binding.Body == Target->Body; });
        if (!Existing) { ++Opening; }
        else if (Existing->StateRevision == MAX_uint32 && (!SameObservedPresentation(Existing->LastPresented, Shown)
            || Existing->LastVisibleCleanseMs != Existing->VisibleCleanse(*Target)))
        {
            Error = TEXT("Observed state revision exhausted.");
            return false;
        }
    }
    if (uint64(NextEpoch) + uint64(Opening) > uint64(MAX_uint32))
    {
        Error = TEXT("Observation epoch exhausted.");
        return false;
    }
    for (int32 Index = 0; Index < Bindings.Num();)
    {
        const FLDCombatBodyRef& Body = Bindings[Index].Body;
        if (Visible.ContainsByPredicate([&Body](const FLDObservedTarget* Target) { return Target->Body == Body; })) { ++Index; continue; }
        Removed.Add(Bindings[Index].Handle);
        Bindings.RemoveAt(Index);
    }
    TArray<int32> Opened;
    for (int32 VisibleIndex = 0; VisibleIndex < Visible.Num(); ++VisibleIndex)
    {
        const FLDObservedTarget* Target = Visible[VisibleIndex];
        const FLDObservedUnitView& Shown = Scoped[VisibleIndex];
        const int32 Index = Bindings.IndexOfByPredicate([Target](const FBinding& Binding) { return Binding.Body == Target->Body; });
        if (Index == INDEX_NONE)
        {
            FBinding Fresh;
            Fresh.Body = Target->Body;
            Fresh.Handle = FGuid::NewGuid();
            Fresh.StateRevision = 1;
            Fresh.LastPresented = Shown;
            // An event already in progress on first sight belongs to the previous visibility interval.
            if (Target->Presented.RecentCleanseAgePlusOneMs > 1) { Fresh.CleanseBeforeSightMs = Target->CleanseAtMs; }
            Fresh.LastVisibleCleanseMs = Fresh.VisibleCleanse(*Target);
            Opened.Add(Bindings.Add(MoveTemp(Fresh)));
        }
        else if (!SameObservedPresentation(Bindings[Index].LastPresented, Shown)
            || Bindings[Index].LastVisibleCleanseMs != Bindings[Index].VisibleCleanse(*Target))
        {
            ++Bindings[Index].StateRevision;
            Bindings[Index].LastPresented = Shown;
            Bindings[Index].LastVisibleCleanseMs = Bindings[Index].VisibleCleanse(*Target);
        }
    }
    // Intervals opened together take epochs in random handle order, never in canonical body order.
    Opened.Sort([this](int32 A, int32 B) { return Bindings[A].Handle < Bindings[B].Handle; });
    for (const int32 Index : Opened) { Bindings[Index].Epoch = ++NextEpoch; }
    for (int32 VisibleIndex = 0; VisibleIndex < Visible.Num(); ++VisibleIndex)
    {
        const FLDObservedTarget* Target = Visible[VisibleIndex];
        const FBinding* Binding = Bindings.FindByPredicate([Target](const FBinding& Candidate) { return Candidate.Body == Target->Body; });
        FLDObservedUnitView Unit = Scoped[VisibleIndex];
        Unit.Handle = Binding->Handle;
        Unit.ObservationEpoch = Binding->Epoch;
        Unit.StateRevision = Binding->StateRevision;
        if (Binding->LastVisibleCleanseMs < 0) { Unit.RecentCleanseAgePlusOneMs = 0; }
        if (Unit.RecentHitId.IsValid())
        {
            Unit.RecentHitId = LDObservation::ScopedHitId(Unit.Handle, Unit.RecentHitId);
            if (!Unit.RecentHitId.IsValid())
            {
                Error = TEXT("Could not scope a visible hit identity to its observation interval.");
                return false;
            }
        }
        Units.Add(MoveTemp(Unit));
    }
    // Output order is observer-local: a frame or concealment never lists units in canonical body order.
    Units.Sort([](const FLDObservedUnitView& A, const FLDObservedUnitView& B) { return A.Handle < B.Handle; });
    Removed.Sort();
    Error.Reset();
    return true;
}

FGuid FLDObserverLedger::ProjectileHandle(const FGuid& Flight) const
{
    const FProjectileBinding* Binding = ProjectileBindings.FindByPredicate([&Flight](const FProjectileBinding& Row) { return Row.Key == Flight; });
    return Binding ? Binding->Handle : FGuid();
}

bool FLDObserverLedger::SampleProjectiles(const TArray<const FLDObservedProjectileFact*>& Visible, TArray<FGuid>& Removed,
    TArray<FLDObservedProjectileView>& Out, FString& Error, const FGuid& ObserverEntity,
    const TSet<const FLDObservedProjectileFact*>* HiddenCueOrigins)
{
    Removed.Reset();
    Out.Reset();
    if (!bBegun)
    {
        Error = TEXT("The observer ledger has not begun.");
        return false;
    }
    if (Visible.Num() > LDObservation::MaxProjectiles)
    {
        Error = FString::Printf(TEXT("CapacityExceeded: %d visible flights exceed the %d-flight observation bound."), Visible.Num(), LDObservation::MaxProjectiles);
        return false;
    }
    if (LifePhase != ELDLifePhase::Alive && Visible.Num() != 0)
    {
        Error = TEXT("An observer without a living body cannot authorize projectiles.");
        return false;
    }
    // Every check runs before any binding changes, as for units.
    TArray<FLDObservedProjectileView> Presented;
    for (int32 Index = 0; Index < Visible.Num(); ++Index)
    {
        const FLDObservedProjectileFact* Fact = Visible[Index];
        if (!Fact || !Fact->Key.IsValid() || !FMath::IsFinite(Fact->Heading.X) || !FMath::IsFinite(Fact->Heading.Y) || Fact->Heading.IsNearlyZero()
            || Visible.IndexOfByPredicate([Fact](const FLDObservedProjectileFact* Other) { return Other && Other->Key == Fact->Key; }) != Index)
        {
            Error = TEXT("Observed skill effects require unique keys and a planar heading.");
            return false;
        }
        FLDObservedProjectileView& View = Presented.AddDefaulted_GetRef();
        View.Handle = FGuid(1, 1, 1, 1);
        View.PositionCm = Fact->PositionCm;
        View.Heading = QuantizeObservedYaw(FMath::RadiansToDegrees(FMath::Atan2(Fact->Heading.Y, Fact->Heading.X)));
        View.Look = Fact->Look;
        View.RadiusCm = Fact->RadiusCm;
        View.InnerRadiusCm = Fact->InnerRadiusCm;
        View.AngleDegrees = Fact->AngleDegrees;
        View.LengthCm=Fact->LengthCm;
        View.bOwn=ObserverEntity.IsValid()&&Fact->SourceEntity==ObserverEntity;
        View.WarningRemainingMs = Fact->WarningRemainingMs;
        View.Elements = Fact->Elements;
        View.FlightVisual = Fact->FlightVisual;
        View.bRecipe = Fact->bRecipe;
        View.Creation = Fact->Creation;
        View.HealthQ = Fact->HealthQ;
        View.TimeQ = Fact->TimeQ;
        View.Cue = Fact->Cue;
        View.CueAgePlusOneMs = Fact->Cue != 0 ? Fact->CueAgePlusOneMs : 0;
        View.CueFromCm = Fact->Cue == 0 ? FVector::ZeroVector
            : HiddenCueOrigins && HiddenCueOrigins->Contains(Fact) ? Fact->PositionCm : Fact->CueFromCm;
        if (!LDObservation::ValidateProjectile(View, Error)) { return false; }
    }
    for (int32 Index = 0; Index < ProjectileBindings.Num();)
    {
        const FGuid& Key = ProjectileBindings[Index].Key;
        if (Visible.ContainsByPredicate([&Key](const FLDObservedProjectileFact* Fact) { return Fact->Key == Key; })) { ++Index; continue; }
        Removed.Add(ProjectileBindings[Index].Handle);
        ProjectileBindings.RemoveAt(Index);
    }
    for (int32 Index = 0; Index < Visible.Num(); ++Index)
    {
        const FGuid& Key = Visible[Index]->Key;
        const FProjectileBinding* Binding = ProjectileBindings.FindByPredicate([&Key](const FProjectileBinding& Candidate) { return Candidate.Key == Key; });
        Presented[Index].Handle = Binding ? Binding->Handle : ProjectileBindings.Add_GetRef({Key, FGuid::NewGuid()}).Handle;
    }
    Out = MoveTemp(Presented);
    Out.Sort([](const FLDObservedProjectileView& A, const FLDObservedProjectileView& B) { return A.Handle < B.Handle; });
    Removed.Sort();
    Error.Reset();
    return true;
}

ELDObservedFlightAccess LDObservation::ClassifyFlight(bool bSourceActs, const FGuid& SourceGroup, bool bObserverGroup,
    const FGuid& ObserverGroup)
{
    // A suspended (frozen) world body's effect is never shown, like the body itself; another isolation group (the rest
    // space) stays hidden, like its bodies.
    if (!bSourceActs || !bObserverGroup || SourceGroup != ObserverGroup) { return ELDObservedFlightAccess::Hidden; }
    return ELDObservedFlightAccess::Sight;
}

bool LDObservation::SelectVisibleProjectiles(const FLDSightGeometry& Sight, const FVector& SourceFootCm,
    const TArray<FLDObservedProjectileFact>& Facts,
    TFunctionRef<ELDObservedFlightAccess(const FLDObservedProjectileFact&)> Access,
    TArray<const FLDObservedProjectileFact*>& Out, FString& Error)
{
    Out.Reset();
    TArray<TPair<double, const FLDObservedProjectileFact*>> InSight;
    const auto Seen = [&Sight, &Error](const FVector& From, const FLDObservedProjectileFact& Fact, bool& bOut)
    {
        const ELDSightResult Result = Sight.Trace(From, Fact.PositionCm);
        if (Result == ELDSightResult::StaleWorld)
        {
            Error = TEXT("StaleWorld: projectile sight has no current world.");
            return false;
        }
        bOut = Result == ELDSightResult::Visible;
        return true;
    };
    for (const FLDObservedProjectileFact& Fact : Facts)
    {
        if (!Fact.Key.IsValid() || !FMath::IsFinite(Fact.PositionCm.X) || !FMath::IsFinite(Fact.PositionCm.Y) || !FMath::IsFinite(Fact.PositionCm.Z))
        {
            Error = TEXT("A Combat flight has no key or no finite position.");
            return false;
        }
        const ELDObservedFlightAccess Rule = Access(Fact);
        bool bVisible = Rule == ELDObservedFlightAccess::Own;
        if (Rule == ELDObservedFlightAccess::Sight && !Seen(SourceFootCm, Fact, bVisible)) { return false; }
        // A wall or a tape lying on the ground is seen wherever either of its ends is (its middle may sit past a crest).
        const bool bLying = Fact.Look == ELDObservedProjectileLook::BagWall || Fact.Look == ELDObservedProjectileLook::CordonTape;
        if (Rule == ELDObservedFlightAccess::Sight && !bVisible && bLying && Fact.LengthCm > 0)
        {
            const FVector Half = FVector(Fact.Heading.X, Fact.Heading.Y, 0.).GetSafeNormal() * (Fact.LengthCm * .5);
            for (const FVector& End : {Fact.PositionCm - Half, Fact.PositionCm + Half})
            {
                FLDObservedProjectileFact AtEnd = Fact;
                AtEnd.PositionCm = End;
                if (!Seen(SourceFootCm, AtEnd, bVisible)) { return false; }
                if (bVisible) { break; }
            }
        }
        if (bVisible)
        { InSight.Emplace(FVector2D::DistSquared(FVector2D(SourceFootCm.X, SourceFootCm.Y), FVector2D(Fact.PositionCm.X, Fact.PositionCm.Y)), &Fact); }
    }
    InSight.Sort([](const TPair<double, const FLDObservedProjectileFact*>& A, const TPair<double, const FLDObservedProjectileFact*>& B)
    { return A.Key < B.Key; });
    for (int32 Index = 0; Index < InSight.Num() && Index < MaxProjectiles; ++Index) { Out.Add(InSight[Index].Value); }
    Error.Reset();
    return true;
}

bool LDObservation::HiddenCueOrigins(const FLDSightGeometry& Sight, const FVector& SourceFootCm,
    const TArray<const FLDObservedProjectileFact*>& Visible,
    TFunctionRef<ELDObservedFlightAccess(const FLDObservedProjectileFact&)> Access,
    TSet<const FLDObservedProjectileFact*>& Out, FString& Error)
{
    Out.Reset();
    for (const FLDObservedProjectileFact* Fact : Visible)
    {
        if (!Fact || Fact->Cue == 0 || Access(*Fact) != ELDObservedFlightAccess::Sight) { continue; }
        const ELDSightResult Origin = Sight.Trace(SourceFootCm, Fact->CueFromCm);
        if (Origin == ELDSightResult::StaleWorld) { Error = TEXT("StaleWorld: a creation cue's origin has no current world."); return false; }
        if (Origin != ELDSightResult::Visible) { Out.Add(Fact); }
    }
    return true;
}

bool FLDObserverLedger::OrderBound(const FLDObservedTerminationFact& Fact) const
{
    return Pin.IsSet() && Pin->Handle == Fact.Wire.Handle && Pin->Epoch == Fact.Wire.ObservationEpoch;
}

bool FLDObserverLedger::Newer(const FLDMoveIdentity& Candidate, const FLDMoveIdentity& Current) const
{
    return Candidate.Match == Current.Match && Candidate.Life == Current.Life
        && (Candidate.Order > Current.Order || (Candidate.Order == Current.Order && Candidate.Epoch > Current.Epoch));
}

FLDObserverLedger::ETerminate FLDObserverLedger::Terminate(const FLDCombatBodyRef& Victim, const FLDMatchContext& InMatch,
    double OccurredAtSeconds, int64 OccurredAtServerMs, FLDObservedTerminationFact& Out, FString& Error)
{
    const int32 Index = Bindings.IndexOfByPredicate([&Victim](const FBinding& Binding) { return Binding.Body == Victim; });
    if (Index == INDEX_NONE) { return ETerminate::NotBound; }
    if (NextSequence == MAX_uint32)
    {
        Error = TEXT("Observed termination sequence exhausted.");
        return ETerminate::Failed;
    }
    if (Terminations.Num() >= LDObservation::MaxTerminations)
    {
        const int32 Tail = Terminations.IndexOfByPredicate([this](const FLDObservedTerminationFact& Fact) { return !OrderBound(Fact); });
        if (Tail == INDEX_NONE)
        {
            Error = TEXT("LD_OBSERVATION_TERMINATION_CAPACITY: every retained ObservedDeath fact is bound to a current order.");
            return ETerminate::Failed;
        }
        Terminations.RemoveAt(Tail);
    }
    FLDObservedTerminationFact Fact;
    Fact.Wire.Handle = Bindings[Index].Handle;
    Fact.Wire.ObservationEpoch = Bindings[Index].Epoch;
    Fact.Wire.Generation = Gen;
    Fact.Wire.TerminationSequence = NextSequence + 1;
    Fact.Wire.OccurredAtServerMs = OccurredAtServerMs;
    Fact.Wire.Kind = ELDObservedTerminationKind::ObservedDeath;
    Fact.Match = InMatch;
    Fact.Victim = Victim.Victim;
    Fact.OccurredAtSeconds = OccurredAtSeconds;
    if (!LDObservation::ValidateTermination(Fact.Wire, Error)) { return ETerminate::Failed; }
    ++NextSequence;
    Terminations.Add(Fact);
    Bindings.RemoveAt(Index);
    Out = MoveTemp(Fact);
    Error.Reset();
    return ETerminate::Terminated;
}

bool FLDObserverLedger::BindOrder(const FLDMoveIdentity& Order, const FGuid& Handle, uint32 ObservationEpoch, FString& Error)
{
    if (!bBegun || LifePhase != ELDLifePhase::Alive)
    {
        Error = TEXT("ObserverUnavailable: an order pin requires an observer with a living body.");
        return false;
    }
    if (Order.Match != Match || Order.Life != Life || Order.Order == 0)
    {
        Error = TEXT("StaleOrder: the order does not belong to this observer match and life.");
        return false;
    }
    if (Pin.IsSet())
    {
        if (Pin->Order == Order)
        {
            if (Pin->Handle == Handle && Pin->Epoch == ObservationEpoch) { Error.Reset(); return true; }
            if (!FindTermination(Pin->Handle, Pin->Epoch))
            {
                Error = TEXT("The current order's pinned target has not ended; it cannot switch targets.");
                return false;
            }
        }
        else if (!Newer(Order, Pin->Order))
        {
            Error = TEXT("StaleOrder: an older order cannot replace the current order pin.");
            return false;
        }
    }
    if (!Bindings.ContainsByPredicate([&Handle, ObservationEpoch](const FBinding& Binding) { return Binding.Handle == Handle && Binding.Epoch == ObservationEpoch; }))
    {
        Error = TEXT("TargetUnavailable: an order can only pin a currently observed unit.");
        return false;
    }
    FOrderPin Next;
    Next.Order = Order;
    Next.Handle = Handle;
    Next.Epoch = ObservationEpoch;
    Pin = Next;
    Error.Reset();
    return true;
}

bool FLDObserverLedger::ReleaseOrder(const FLDMoveIdentity& Order, FString& Error)
{
    if (!Pin.IsSet() || Pin->Order == Order || Newer(Order, Pin->Order))
    {
        Pin.Reset();
        Error.Reset();
        return true;
    }
    Error = TEXT("StaleOrder: an older order cannot release the current order pin.");
    return false;
}

bool FLDObserverLedger::FindBinding(const FGuid& Handle, uint32 ObservationEpoch, FLDCombatBodyRef& Out) const
{
    const FBinding* Binding = Bindings.FindByPredicate([&Handle, ObservationEpoch](const FBinding& Candidate)
    { return Candidate.Handle == Handle && Candidate.Epoch == ObservationEpoch; });
    if (!Binding) { return false; }
    Out = Binding->Body;
    return true;
}

bool FLDObserverLedger::FindHandle(const FLDCombatBodyRef& Body, FGuid& OutHandle, uint32& OutEpoch) const
{
    const FBinding* Binding = Bindings.FindByPredicate([&Body](const FBinding& Candidate) { return Candidate.Body == Body; });
    if (!Binding) { return false; }
    OutHandle = Binding->Handle;
    OutEpoch = Binding->Epoch;
    return true;
}

bool FLDObserverLedger::IsBound(const FLDCombatBodyRef& Body) const
{
    return Bindings.ContainsByPredicate([&Body](const FBinding& Binding) { return Binding.Body == Body; });
}

const FLDObservedTerminationFact* FLDObserverLedger::FindTermination(const FGuid& Handle, uint32 ObservationEpoch) const
{
    return Terminations.FindByPredicate([&Handle, ObservationEpoch](const FLDObservedTerminationFact& Fact)
    { return Fact.Wire.Handle == Handle && Fact.Wire.ObservationEpoch == ObservationEpoch; });
}

void FLDObserverLedger::RecentTerminations(TArray<FLDObservedUnitTermination>& Out) const
{
    Out.Reset();
    for (const FLDObservedTerminationFact& Fact : Terminations) { Out.Add(Fact.Wire); }
}
namespace
{
ELDObservedResolve VisionRefuse(FString* Diagnostic, ELDObservedResolve Result, const FString& Detail)
{ if (Diagnostic) { *Diagnostic = Detail; } return Result; }
bool ObserverHasLiveBinding(const FLDObserverLedger& Ledger, const FLDContenderLifeRead& Life)
{
    return Life.Phase == ELDLifePhase::Alive && Ledger.Phase() == ELDLifePhase::Alive && Ledger.ObserverLife() == Life.Life;
}
}

ALDVisionDirector::ALDVisionDirector()
{
    bReplicates = false;
    PrimaryActorTick.bCanEverTick = false;
}

void ALDVisionDirector::EndPlay(const EEndPlayReason::Type Reason)
{
    EndMatch();
    Super::EndPlay(Reason);
}

ALDGameMode* ALDVisionDirector::AuthorityMode() const
{
    auto* Core = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
    return Core && Core->Vision.Get() == this ? Core : nullptr;
}

FVector ALDVisionDirector::FootOf(const ALDCharacter& Body)
{
    return Body.GetActorLocation() - FVector(0, 0, Body.GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
}

bool ALDVisionDirector::BeginMatch(const FLDMatchContext& InMatch, FString& Error)
{
    auto* Core = AuthorityMode();
    if (!HasAuthority() || !Core || bActive || !InMatch.IsValid() || InMatch != Core->GetMatchContext())
    {
        Error = TEXT("Observation can only begin once for the core's current match.");
        return false;
    }
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Registry || !Registry->Enabled() || !Registry->GetGeometry())
    {
        Error = TEXT("Observation requires the registered Demo world geometry.");
        return false;
    }
    bMeasureCoverageWire = FParse::Param(FCommandLine::Get(), TEXT("LDCoverageWire"));
    TSharedPtr<const FLDDemoContentSnapshot> Loaded;
    if (!LDDemoEntry::LoadRuntimeContent(Loaded, Error) || !Loaded)
    {
        if (Error.IsEmpty()) { Error = TEXT("Observation requires the approved Demo content."); }
        return false;
    }
    FLDSightGeometry Prepared;
    // Coverage columns are sampled on their first scan (CacheCoverageGround), not all at once while the match starts.
    if (!Prepared.Build(*Registry->GetGeometry(), Registry->Revision(), Loaded->Get().Parameters.VisionRadiusCm,
        Loaded->Get().Parameters.VisionRange, Error, GetWorld(),
        nullptr, true)) { return false; }
    int64 CampMembers = 0;
    FLDCampRoster CampRoster;
    if (!LDCamp::BuildMatchRoster(Loaded->Get(), *Registry->GetGeometry(), Core->IsDirectFieldMode(), CampRoster, Error)) { return false; }
    for (int32 Camp = 0; Camp < CampRoster.Camps.Num(); ++Camp) { CampMembers += CampRoster.SlotCount(Camp); }
    // The roaming dealer is independent of the authored camp roster.
    ++CampMembers;
    const int64 Contenders = Core->ReadLobby().Members.Num();
    // An observer sees at most every other contender, every camp member and the Boss.
    if (Contenders < 1 || Contenders + CampMembers > LDObservation::MaxUnits)
    {
        Error = FString::Printf(TEXT("CapacityExceeded: %lld contenders, %lld camp members and the Boss exceed the %d-unit observation bound."),
            Contenders, CampMembers, LDObservation::MaxUnits);
        return false;
    }
    ActiveMatch = InMatch;
    Sight = MoveTemp(Prepared);
    Content = Loaded;
    Observers.Reset();
    NextSampleMs = 0;
    NextPublishMs = 0;
    bSampled = false;
    bPrefillReported = false;
    bActive = true;
    Error.Reset();
    return true;
}

void ALDVisionDirector::EndMatch()
{
    const bool bWorldAlive = GetWorld() && !GetWorld()->bIsTearingDown;
    for (FObserver& Observer : Observers)
    {
        ReportCoverageWire(Observer);
        if (auto* Relay = Observer.Relay.Get(); Relay && bWorldAlive) { Relay->Destroy(); }
    }
    Observers.Reset();
    for (FBenchViewer& Viewer : BenchViewers)
    {
        if (auto* Relay = Viewer.Relay.Get(); Relay && bWorldAlive) { Relay->Destroy(); }
    }
    BenchViewers.Reset();
    Content.Reset();
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDVision_SightRelease);
        Sight = FLDSightGeometry();
    }
    ActiveMatch = FLDMatchContext();
    bSampled = false;
    bActive = false;
}

bool ALDVisionDirector::RegisterObserver(const FGuid& ContenderId, ALDPlayerController* Controller, FString& Error)
{
    auto* Core = AuthorityMode();
    if (!bActive || !Core || !Controller || !ContenderId.IsValid() || Core->ContenderId(Controller) != ContenderId)
    {
        Error = TEXT("An observer must be the core-registered controller of this contender.");
        return false;
    }
    if (Observers.ContainsByPredicate([&ContenderId, Controller](const FObserver& Existing)
        { return Existing.ContenderId == ContenderId || Existing.Controller.Get() == Controller; }))
    {
        Error = TEXT("This contender or controller is already an observer.");
        return false;
    }
    FObserver Observer;
    Observer.ContenderId = ContenderId;
    Observer.Controller = Controller;
    if (!Observer.Ledger.Begin(ActiveMatch.Generation, Error)) { return false; }
    // Only a real local viewer or a remote connection presents a view. IsLocalController() cannot reliably tell
    // server-side opponents apart across net modes, so GetLocalPlayer()/GetNetConnection() decide; opponents read EnumerateVisibleUnits.
    if (Controller->GetLocalPlayer() || Controller->GetNetConnection())
    {
        FActorSpawnParameters Params;
        Params.Owner = Controller;
        Observer.Relay = GetWorld()->SpawnActor<ALDWorldViewRelay>(ALDWorldViewRelay::StaticClass(), FTransform::Identity, Params);
        if (!Observer.Relay.IsValid())
        {
            Error = TEXT("The owner-only observation relay could not be created.");
            return false;
        }
    }
    Observers.Add(MoveTemp(Observer));
    Error.Reset();
    return true;
}

void ALDVisionDirector::UnregisterObserver(const FGuid& ContenderId)
{
    for (int32 Index = Observers.Num() - 1; Index >= 0; --Index)
    {
        if (Observers[Index].ContenderId != ContenderId) { continue; }
        ReportCoverageWire(Observers[Index]);
        if (auto* Relay = Observers[Index].Relay.Get()) { Relay->Destroy(); }
        Observers.RemoveAt(Index);
    }
}

ALDVisionDirector::FObserver* ALDVisionDirector::FindObserver(const ALDPlayerController& Caller)
{
    return Observers.FindByPredicate([&Caller](const FObserver& Observer) { return Observer.Controller.Get() == &Caller; });
}

const ALDVisionDirector::FObserver* ALDVisionDirector::FindObserver(const ALDPlayerController& Caller) const
{
    return Observers.FindByPredicate([&Caller](const FObserver& Observer) { return Observer.Controller.Get() == &Caller; });
}

bool ALDVisionDirector::ReadObserver(const FObserver& Observer, FLDContenderLifeRead& Life, FVector& Foot, FString& Error) const
{
    Foot = FVector::ZeroVector;
    auto* Core = AuthorityMode();
    if (!Core || !Core->ReadContenderLife(ActiveMatch, Observer.ContenderId, Life, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The core has no current life for this observer."); }
        return false;
    }
    if (Life.Phase != ELDLifePhase::Alive) { Error.Reset(); return true; }
    ALDCharacter* Body = nullptr;
    if (Core->ResolveBody(ActiveMatch, Life.Body, Body) != ELDCommitReject::None || !Body)
    {
        Error = TEXT("The observer's living body is not the current registered body.");
        return false;
    }
    Foot = FootOf(*Body);
    Error.Reset();
    return true;
}
bool ALDVisionDirector::GatherTargets(TArray<FLDObservedTarget>& Out, FString& Error) const
{
    Out.Reset();
    auto* Core = AuthorityMode();
    if (!Core || !Core->Combat || !Content)
    {
        Error = TEXT("Observation requires the core, the sole Combat body owner and approved content.");
        return false;
    }
    // Camp members name their creature by native id: one map per gather instead of a search per member.
    TMap<uint8, const FLDDemoMonsterDefinition*> MonsterOf;
    for (const FLDDemoMonsterDefinition& Candidate : Content->Get().Monsters) { MonsterOf.FindOrAdd(Candidate.NativeId, &Candidate); }
    // Combat holds every registered body's resources: its bodies are the gather's, sorted below as before.
    bool bGathered = true;
    Core->Combat->ForEachBodyState([&](ALDCharacter& BodyRef, const FLDBodyCombatState& StateRef)
    {
        ALDCharacter* Body = &BodyRef;
        const FLDBodyCombatState* State = &StateRef;
        FLDCombatBodyRef Ref;
        if (!Core->ReadBodyRef(*Body, Ref)) { return true; }
        FLDObservedPublicFacts Facts;
        if (!Core->ReadObservedPublicFacts(ActiveMatch, Ref, Facts, Error))
        {
            if (Error.IsEmpty()) { Error = TEXT("LD_OBSERVATION_FACTS_UNAVAILABLE"); }
            bGathered = false;
            return false;
        }
        // Camps owns a member's public projection (identity and the untimed Returning cue). Every body the core
        // accepted above is a registered member, so a refusal is a real fault and publication fails closed.
        if (Ref.Victim.Kind == ELDVictimKind::CampMember
            && (!Core->Camps || !Core->Camps->AppendObservedFacts(ActiveMatch, Ref, Facts, Error)))
        {
            if (!Core->Camps || Error.IsEmpty()) { Error = TEXT("LD_OBSERVATION_CAMP_FACTS_UNAVAILABLE"); }
            bGathered = false;
            return false;
        }
        FLDObservedTarget Target;
        Target.Body = Ref;
        Target.FootCm = FootOf(*Body);
        FLDObservedUnitView& Unit = Target.Presented;
        Unit.FeetCm = Target.FootCm;
        Unit.Facing = QuantizeObservedYaw(Body->GetActorRotation().Yaw);
        // Combat's cue began at an authority time no later than now; the wire carries only its age.
        const int64 NowMs = Core->GetAuthorityNowMs();
        if (Facts.ActionCue != ELDObservedActionCue::None && (Facts.ActionCueAtMs <= 0 || Facts.ActionCueAtMs > NowMs))
        {
            Error = TEXT("LD_OBSERVATION_ACTION_CUE_INVALID: a Combat action cue has no begin time at or before now.");
            bGathered = false;
            return false;
        }
        if (Facts.ActionAbility != 0 && Facts.ActionCue != ELDObservedActionCue::Cast)
        {
            Error = TEXT("LD_OBSERVATION_ACTION_CUE_INVALID: a Combat cast source needs a Cast cue and an ability.");
            bGathered = false;
            return false;
        }
        if (Facts.LastHitAtMs != 0 && (Facts.LastHitAtMs < 0 || Facts.LastHitAtMs > NowMs
            || NowMs - Facts.LastHitAtMs >= LDObservation::RecentHitWindowMs))
        {
            Error = TEXT("LD_OBSERVATION_ACTION_CUE_INVALID: a visible hit is outside its presentation window.");
            bGathered = false;
            return false;
        }
        Unit.ActionCue = Facts.ActionCue;
        Unit.ActionAbility = Facts.ActionAbility;
        Unit.ActionCast = Facts.ActionAbility != 0 ? Facts.ActionCast : FLDObservedCastView();
        Unit.ActionComboStep = Facts.ActionCue == ELDObservedActionCue::Attack ? Facts.ActionComboStep : 0;
        Unit.HitLook = Facts.HitLook;
        Unit.HitFlags = Facts.HitFlags;
        Unit.RecentHitId = Facts.LastHitId;
        Unit.RecentHitAgePlusOneMs = Facts.LastHitAtMs > 0
            ? uint16(NowMs - Facts.LastHitAtMs + 1) : 0;
        const bool bReaction = Facts.LastReaction != 0 && Facts.LastReactionAtMs > 0 && Facts.LastReactionAtMs <= NowMs
            && NowMs - Facts.LastReactionAtMs < LDObservation::RecentReactionWindowMs;
        Unit.RecentReaction = bReaction ? Facts.LastReaction : 0;
        Unit.RecentReactionAgePlusOneMs = bReaction ? uint16(NowMs - Facts.LastReactionAtMs + 1) : 0;
        Unit.RecentReactionElement = bReaction ? Facts.LastReactionElement : 0;
        Unit.CueFlags = Facts.CueFlags;
        const bool bEvent = Facts.EventCue != 0 && Facts.EventCueAtMs > 0 && Facts.EventCueAtMs <= NowMs
            && NowMs - Facts.EventCueAtMs < LDObservation::RecentHitWindowMs;
        Unit.EventCue = bEvent ? Facts.EventCue : 0;
        Unit.EventCueAgePlusOneMs = bEvent ? uint16(NowMs - Facts.EventCueAtMs + 1) : 0;
        Target.EventSourceEntity = bEvent ? Facts.EventSourceEntity : FGuid();
        Unit.RecentCleanseAgePlusOneMs = Facts.LastCleanseAtMs >= 0 ? uint16(NowMs - Facts.LastCleanseAtMs + 1) : 0;
        Target.CleanseAtMs = Facts.LastCleanseAtMs;
        Unit.ActionCueAgeMs = Facts.ActionCue == ELDObservedActionCue::None ? 0 : uint16(FMath::Min<int64>(NowMs - Facts.ActionCueAtMs, MAX_uint16));
        if (Facts.ActionCue != ELDObservedActionCue::None)
        {
            if (Facts.ActionCueImpactAtMs < Facts.ActionCueAtMs || Facts.ActionCueImpactAtMs - Facts.ActionCueAtMs > MAX_uint16)
            {
                Error = TEXT("LD_OBSERVATION_ACTION_CUE_INVALID: action release timing is outside the visible action window.");
                bGathered = false;
            return false;
            }
            Unit.ActionCueImpactDelayMs = uint16(Facts.ActionCueImpactAtMs - Facts.ActionCueAtMs);
        }
        else { Unit.ActionCueImpactDelayMs = 0; }
        Unit.Health.CurrentP2 = State->Resources.HpP2;
        Unit.Health.MaxP2 = State->Resources.MaxHpP2;
        Unit.ShieldBar = State->Resources.MaxHpP2 > 0 ? uint8(FMath::Clamp<int64>(FMath::Max<int64>(State->Resources.ShieldP2, 0)
            * LDObservation::ShieldBarFull / State->Resources.MaxHpP2, 0, LDObservation::ShieldBarFull)) : 0;
        Unit.Statuses = Facts.Statuses;
        if (Ref.Victim.Kind == ELDVictimKind::Contender)
        {
            Unit.Kind = ELDObservedUnitKind::Contender;
            Unit.AuthorizedFieldMask = LDObservation::ContenderFields;
            if (Unit.RecentHitId.IsValid() && State->LastDummyHitP2 > 0)
            {
                Unit.AuthorizedFieldMask |= LDObservation::DummyHitDamage;
                Unit.DummyHitDamageP2 = State->LastDummyHitP2;
            }
            // Combat writes the locked roster seat; validation refuses anything outside the eight seats.
            Unit.Presentation = Body->PresentationKey;
            Unit.ContenderId = Ref.Victim.EntityId;
            Unit.Level = Facts.Level;
            // 三档 only: the public counterplay cue (APP_SPEC §7); tiers one and two stay private.
            Unit.MilestoneTopMask = State->BuildProjection.Milestones.TopMask();
            Unit.GrowPct = State->DailyGrowPct;
            Unit.MomentumBar = Facts.MomentumBar;
            Unit.EmpowerReady = Facts.EmpowerReady;
            Unit.Actives = Facts.Actives;
        }
        else
        {
            const uint8 CreatureId = Facts.CreatureId;
            const FLDDemoMonsterDefinition* const* Found = MonsterOf.Find(CreatureId);
            const FLDDemoMonsterDefinition* Monster = Found ? *Found : nullptr;
            if (!Monster)
            {
                Error = TEXT("An observed camp member has no approved creature definition.");
                bGathered = false;
            return false;
            }
            Unit.Kind = ELDObservedUnitKind::CampMember;
            Unit.AuthorizedFieldMask = LDObservation::CampFields;
            // The test field's monster dummies under infinite life show their hit numbers as its contender dummies do.
            if (Unit.RecentHitId.IsValid() && State->LastDummyHitP2 > 0)
            {
                Unit.AuthorizedFieldMask |= LDObservation::DummyHitDamage;
                Unit.DummyHitDamageP2 = State->LastDummyHitP2;
            }
            Unit.CreatureId = CreatureId;
            Unit.CampAffix = Facts.CampAffix;
            Unit.bPeddler = Facts.bPeddler;
    Unit.bRestDummy = Facts.bRestDummy;
            // Cosmetic only: a byte of the member's identity hash, never the identity itself.
            Unit.LookVariant = uint8(1 + GetTypeHash(Ref.Victim.EntityId) % 255);
            Unit.CampCards = Facts.CampCards;
            Unit.CampCardElement = Facts.CampCardElement;
        }
        Out.Add(MoveTemp(Target));
        return true;
    });
    if (!bGathered) { return false; }
    Out.Sort([](const FLDObservedTarget& A, const FLDObservedTarget& B)
    {
        return A.Body.Victim.EntityId != B.Body.Victim.EntityId ? A.Body.Victim.EntityId < B.Body.Victim.EntityId
            : A.Body.Victim.Life < B.Body.Victim.Life;
    });
    Error.Reset();
    return true;
}

bool ALDVisionDirector::SampleObserver(FObserver& Observer, const TArray<FLDObservedTarget>& Targets,
    const TArray<FLDObservedProjectileFact>& Flights, const TArray<FLDObservedGroundFact>& Grounds, bool bPublish, FString& Error)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionSampleObserver);
    if (!Observer.Controller.IsValid())
    {
        Error = TEXT("An observer controller disappeared without leaving the observation registry.");
        return false;
    }
    FLDContenderLifeRead Life;
    FVector Foot;
    if (!ReadObserver(Observer, Life, Foot, Error)) { return false; }
    // 死亡保留视野: a contender that just fell still sees from where it fell for FLDDeathSight::Seconds; its ledger stays bound
    // to the living phase until then, so nothing it saw is concealed early.
    const bool bLiving = Life.Phase == ELDLifePhase::Alive;
    ALDWorldViewRelay* Relay = Observer.Relay.Get();
    // A player its mode lets watch another fight follows that one instead (PublishWatchers), also inside the grace.
    const FGuid Watched = Relay && !bLiving && AuthorityMode() ? AuthorityMode()->ModeWatchFocus(Observer.ContenderId) : FGuid();
    if (Observer.Watch.Focus != Watched)
    {
        Observer.Watch.Focus = Watched;
        Observer.Watch.FocusGeneration = 0;
        Observer.Watch.bSelfShown = false;
        UE_LOG(LogLDNet, Display, TEXT("LD_WATCH_FOCUS contender=%s focus=%s"), *LDLog::Id(Observer.ContenderId), *LDLog::Id(Watched));
    }
    if (Relay && Observer.Controller->BenchFocus != Watched)
    {
        Observer.Controller->BenchFocus = Watched;
        Observer.Controller->ForceNetUpdate();
    }
    const bool bDeathSight = !Watched.IsValid() && Life.Phase == ELDLifePhase::Dead && AuthorityMode()
        && Observer.DeathSight.Observe(false, Life.Life, Foot, AuthorityMode()->GetAuthorityNowSeconds());
    if (bLiving && AuthorityMode()) { Observer.DeathSight.Observe(true, Life.Life, Foot, AuthorityMode()->GetAuthorityNowSeconds()); }
    if (bDeathSight) { Foot = Observer.DeathSight.FootCm; }
    bool bReset = false;
    if (!Observer.Ledger.Bind(bDeathSight ? ELDLifePhase::Alive : Life.Phase, Life.Life, bReset, Error)) { return false; }
    if (bReset) { Observer.Coverage.Reset(); Observer.LastSeen.Reset(); }
    if (bReset && Relay)
    {
        FLDObservedConceal ResetNotice;
        ResetNotice.MatchGeneration = ActiveMatch.Generation;
        ResetNotice.Generation = Observer.Ledger.Generation();
        if (!Observer.Ledger.AllocateRevision(ResetNotice.Revision, Error)) { return false; }
        Relay->ClientConceal(ResetNotice);
    }
    // The fallen body's grace samples its sight as a living one would (no runes: those end with the life).
    const bool bAlive = bLiving || bDeathSight;
    TArray<const FLDObservedTarget*> Visible;
    // #198 rest vision filter: contenders share the rest group, while the frozen field stays hidden.
    const ALDGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ALDGameMode>() : nullptr;
    const ALDCombatDirector* Combat = Mode ? Mode->Combat.Get() : nullptr;
    const uint8 RuneFlags = bLiving && Combat ? Combat->ActiveRunes(Observer.ContenderId, Mode->GetAuthorityNowMs()) : 0;
    const bool bRuneSight = (RuneFlags & LDObservation::RuneSightFlag) != 0;
    if (bAlive)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionObserverTargets);
        // Most of the map is out of sight of any one observer: a target beyond the longest sight is unavailable whatever
        // else is read for it (PresentationSight would answer the same from the range test, after its group lookups).
        const bool bSightOnly = Sight.IsValid() && Sight.InBounds(Foot);
        const double ReachSquared = FMath::Square(Sight.MaximumRadius());
        for (const FLDObservedTarget& Target : Targets)
        {
            if (Target.Body.Victim.EntityId == Observer.ContenderId) { continue; }
            if (Combat && Combat->IsRuneHidden(Target.Body))
            {
                Observer.LastSeen.Remove(Target.Body.Victim.EntityId);
                continue;
            }
            if (bRuneSight)
            {
                if (!Combat->IsHiddenFrom(Observer.ContenderId, Target.Body)) { Visible.Add(&Target); }
                continue;
            }
            const bool bBeyondReach = bSightOnly && FVector::DistSquared2D(Foot, Target.FootCm) > ReachSquared
                && Sight.InBounds(Target.FootCm);
            const ELDObservedResolve Seen = bBeyondReach ? ELDObservedResolve::TargetUnavailable
                : PresentationSight(Combat, Observer.ContenderId, Foot, Target.Body, Target.FootCm, Sight, Error);
            if (Seen == ELDObservedResolve::AuthorityFault) { return false; }
            if (Seen == ELDObservedResolve::Resolved)
            {
                Visible.Add(&Target);
                Observer.LastSeen.Add(Target.Body.Victim.EntityId, {Target.Body.Victim.Life, Mode->GetAuthorityNowSeconds(), Target.FootCm});
            }
            // A thin obstacle that hides it for a moment keeps it in sight (and its lock and windup) for the grace.
            else if (InSightGrace(Observer, Target.Body, Foot, Target.FootCm)) { Visible.Add(&Target); }
        }
    }
    TArray<FGuid> Removed;
    TArray<FLDObservedUnitView> Units;
    if (!LD_TRACED(LDVisionObserverLedger, Observer.Ledger.Sample(Visible, Removed, Units, Error, Observer.ContenderId))) { return false; }
    // #198 R15: a skill effect has its source's body permissions: hidden across isolation groups; a flight that left sight
    // or ended is concealed with the units.
    FGuid ObserverGroup;
    const bool bObserverGroup = Combat && Combat->ActingGroup(Observer.ContenderId, ObserverGroup);
    const auto FlightAccess = [&](const FLDObservedProjectileFact& Fact)
    {
        if (!Combat) { return ELDObservedFlightAccess::Sight; }
        FGuid Group;
        const bool bSourceActs = Combat->ActingGroup(Fact.SourceEntity, Group);
        const ELDObservedFlightAccess Rule = LDObservation::ClassifyFlight(bSourceActs, Group, bObserverGroup, ObserverGroup);
        // The observer's own effects (its walls, tapes, bags and flights) are always its to see, like its own ground states.
        return Rule == ELDObservedFlightAccess::Sight && Fact.SourceEntity.IsValid() && Fact.SourceEntity == Observer.ContenderId
            ? ELDObservedFlightAccess::Own : Rule;
    };
    TArray<const FLDObservedProjectileFact*> VisibleFlights;
    if (bAlive && !LDObservation::SelectVisibleProjectiles(Sight, Foot, Flights, FlightAccess, VisibleFlights, Error))
    {
        return false;
    }
    // A creation cue's origin (where a move or a chain bounce came from) is a point of its own: shown only when this observer
    // sees it too, else the cue shows from the creation itself.
    TSet<const FLDObservedProjectileFact*> HiddenOrigins;
    if (!LDObservation::HiddenCueOrigins(Sight, Foot, VisibleFlights, FlightAccess, HiddenOrigins, Error)) { return false; }
    TArray<FGuid> RemovedFlights;
    TArray<FLDObservedProjectileView> Projectiles;
    if (!Observer.Ledger.SampleProjectiles(VisibleFlights, RemovedFlights, Projectiles, Error, Observer.ContenderId, &HiddenOrigins)) { return false; }
    if (RemovedFlights.Num() > 0)
    {
        Removed.Append(RemovedFlights);
        Removed.Sort();
    }
    if (Removed.Num() > 0 && Relay)
    {
        FLDObservedConceal Conceal;
        Conceal.MatchGeneration = ActiveMatch.Generation;
        Conceal.Generation = Observer.Ledger.Generation();
        Conceal.Removed = MoveTemp(Removed);
        if (!Observer.Ledger.AllocateRevision(Conceal.Revision, Error)) { return false; }
        Relay->ClientConceal(Conceal);
    }
    FLDWorldView View;
    View.Schema = LDObservation::Schema;
    View.MatchGeneration = ActiveMatch.Generation;
    View.ObserverLife = Life.Life;
    View.Generation = Observer.Ledger.Generation();
    if (!Observer.Ledger.AllocateRevision(View.Revision, Error)) { return false; }
    View.WorldMapId = Sight.Revision().MapId;
    View.WorldLayoutRevision = Sight.Revision().LayoutRevision;
    View.WorldGeometryRevision = Sight.Revision().GeometryRevision;
    View.SampledAtServerSec = AuthorityMode()->GetAuthorityNowSeconds();
    View.SampledAtAuthorityMs = AuthorityMode()->GetAuthorityNowMs();
    View.OwnRuneFlags = RuneFlags;
    if (bAlive)
    {
        View.Footprint.SourceStatus = ELDObservationSource::ActiveBody;
        View.Footprint.SourceFeetCm = Foot;
        View.Footprint.RadiusCm = float(Sight.MaximumRadius());
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionObserverCoverage);
            View.Footprint.CurrentBits = MoveTemp(Observer.SpareBits);
            if (bRuneSight) { View.Footprint.CurrentBits.Init(0xFF, LDObservation::CoverageBytes); }
            else
            {
                Observer.Coverage.Sample(Sight, Foot, View.SampledAtServerSec, bPublish, Relay != nullptr, View.Footprint.CurrentBits,
                    &CoverageMoveBudget, true);
            }
        }
        View.Units = MoveTemp(Units);
        View.Projectiles = MoveTemp(Projectiles);
        // C-12: unit skills in their windup that lock this observer, only from casters this frame already shows.
        if (Combat)
        {
            TArray<FLDCombatIncomingLock> Locks;
            if (!Combat->ReadIncomingLocks(Observer.ContenderId, Locks, Error)) { return false; }
            for (const FLDCombatIncomingLock& Lock : Locks)
            {
                const FLDObservedUnitView* Caster = View.Units.FindByPredicate([&Lock](const FLDObservedUnitView& Unit)
                    { return Unit.ContenderId == Lock.SourceEntity; });
                if (!Caster || View.IncomingLocks.Num() >= LDObservation::MaxIncomingLocks) { continue; }
                FLDObservedIncomingLock& Seen = View.IncomingLocks.AddDefaulted_GetRef();
                Seen.SourceHandle = Caster->Handle;
                Seen.RemainingMs = uint32(FMath::Clamp<int64>(Lock.RemainingMs, 1, LDObservation::MaxIncomingLockMs));
                Seen.Ability = Lock.Ability;
            }
            View.OwnProtoFlags = Combat->OwnObservedFlags(Observer.ContenderId);
        }
        Observer.Ledger.RecentTerminations(View.RecentTerminations);
        // Ground states: the observer's own ones, and every other whose centre (or a band's end) it sees, nearest first, at
        // most LDObservation::MaxGroundStates; isolation groups follow the owner like a skill effect.
        TArray<TPair<double, const FLDObservedGroundFact*>> SeenGround;
        for (const FLDObservedGroundFact& Fact : Grounds)
        {
            FLDObservedProjectileFact Probe;
            Probe.SourceEntity = Fact.OwnerEntity;
            // An ownerless (DEV) ground state belongs to no isolation group: plain sight decides.
            const ELDObservedFlightAccess Rule = Fact.OwnerEntity.IsValid() ? FlightAccess(Probe) : ELDObservedFlightAccess::Sight;
            bool bVisible = Fact.OwnerEntity.IsValid() && Fact.OwnerEntity == Observer.ContenderId;
            if (!bVisible && Rule == ELDObservedFlightAccess::Sight)
            {
                const ELDSightResult Result = Sight.Trace(Foot, Fact.CentreCm);
                if (Result == ELDSightResult::StaleWorld) { Error = TEXT("StaleWorld: ground-state sight has no current world."); return false; }
                bVisible = Result == ELDSightResult::Visible;
            }
            if (bVisible)
            {
                SeenGround.Emplace(FVector2D::DistSquared(FVector2D(Foot.X, Foot.Y), FVector2D(Fact.CentreCm.X, Fact.CentreCm.Y)), &Fact);
            }
        }
        SeenGround.Sort([](const TPair<double, const FLDObservedGroundFact*>& A, const TPair<double, const FLDObservedGroundFact*>& B)
        { return A.Key < B.Key; });
        for (int32 Index = 0; Index < SeenGround.Num() && Index < LDObservation::MaxGroundStates; ++Index)
        { View.GroundStates.Add(LDObservation::GroundView(*SeenGround[Index].Value)); }
        // Camp-clear recovery orbs are strictly fog-of-war authorized: only a field observer with line-of-sight sees them.
        if (Mode && Mode->IsFieldRunning() && !Mode->IsShowdown() && !Mode->IsInRestSpace(Observer.ContenderId))
        {
            const uint8 Segment = Mode->GetTimeline().GetFieldSegment();
            if (Observer.EmptyCampSegment != Segment)
            {
                Observer.EmptyCampSegment = Segment;
                Observer.WitnessedEmptyCamps.Reset();
            }
            if (const ALDCampDirector* Camps = Mode->Camps.Get())
            {
                const FLDCampMatchState& State = Camps->GetState();
                for (int32 Index = 0; Index < State.NumCamps(); ++Index)
                {
                    const FLDCampSpec& Spec = State.GetRoster()->Camps[Index];
                    const FLDCampGroupState& Group = *State.FindCamp(Index);
                    if (Group.Generation == 0 || (!bRuneSight && Sight.Trace(Foot, Spec.AnchorCm) != ELDSightResult::Visible)) { continue; }
                    if (Group.Members.ContainsByPredicate([](const FLDCampMemberState& Member) { return Member.bAlive; }))
                    {
                        Observer.WitnessedEmptyCamps.Remove(Spec.CampId);
                    }
                    else
                    {
                        Observer.WitnessedEmptyCamps.Add(Spec.CampId);
                    }
                }
            }
            View.WitnessedEmptyCamps = Observer.WitnessedEmptyCamps.Array();
            View.WitnessedEmptyCamps.Sort(FNameLexicalLess());
            const int64 FieldNowMs = Mode->GetFieldNowMs();
            TArray<TPair<double, const FLDRecoveryOrbView*>> SeenOrbs;
            for (const FLDRecoveryOrbView& Orb : Mode->GetRecoveryOrbs())
            {
                if (Orb.Serial == 0 || FieldNowMs >= Orb.ExpireAtMs) { continue; }
                const double PackRange = Orb.ExpireAtMs == MAX_int64 ? LDFieldEcology::Centimeters(Content->Get().Parameters.FieldMapRecoverySightCm) : 0.;
                const ELDSightResult Result = bRuneSight ? ELDSightResult::Visible : Sight.Trace(Foot, Orb.PositionCm, PackRange);
                if (Result == ELDSightResult::StaleWorld)
                {
                    Error = TEXT("StaleWorld: recovery-orb sight has no current world.");
                    return false;
                }
                if (Result == ELDSightResult::Visible)
                {
                    SeenOrbs.Emplace(FVector2D::DistSquared(FVector2D(Foot.X, Foot.Y), FVector2D(Orb.PositionCm.X, Orb.PositionCm.Y)), &Orb);
                }
            }
            SeenOrbs.Sort([](const TPair<double, const FLDRecoveryOrbView*>& A, const TPair<double, const FLDRecoveryOrbView*>& B)
            { return A.Key < B.Key; });
            for (int32 Index = 0; Index < SeenOrbs.Num() && Index < LDObservation::MaxRecoveryOrbs; ++Index)
            {
                FLDObservedRecoveryOrb AuthorizedOrb;
                AuthorizedOrb.Serial = SeenOrbs[Index].Value->Serial;
                AuthorizedOrb.PositionCm = SeenOrbs[Index].Value->PositionCm;
                AuthorizedOrb.Kind = SeenOrbs[Index].Value->Kind;
                View.RecoveryOrbs.Add(AuthorizedOrb);
            }
        }
    }
    if (!LDObservation::ValidateView(View, Error)) { return false; }
    // The view (units and the whole coverage mask) is kept, not copied, and published from where it is kept.
    Observer.SpareBits = MoveTemp(Observer.Latest.Footprint.CurrentBits);
    Observer.Latest = MoveTemp(View);
    Observer.bHasLatest = true;
    if (bPublish && Relay && !Watched.IsValid())
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionObserverSend);
        // Only a remote connection carries the frame over the wire; the Listen Host's own view never leaves the process.
        const ALDPlayerController* Viewer = Observer.Controller.Get();
        if (bMeasureCoverageWire && Viewer && !Viewer->IsLocalController()) { NoteCoverageWire(Observer); }
        Relay->ClientFullView(Observer.Latest);
        const APawn* Listener = Viewer ? Viewer->GetPawn() : nullptr;
        Relay->PublishBossMusic(bAlive && Listener && Mode && Mode->Camps
            ? Mode->Camps->BossMusicView(Mode->GetAuthorityNowMs(), Listener->GetActorLocation()) : FLDBossMusicView());
    }
    return true;
}

void ALDVisionDirector::NoteCoverageWire(FObserver& Observer)
{
    const TArray<uint8>& Bits = Observer.Latest.Footprint.CurrentBits;
    if (Bits.Num() != LDObservation::CoverageBytes) { return; }
    const int32 Full = LDObservation::CoverageWireBytes(Bits);
    const bool bPrior = Observer.LastSentBits.Num() == Bits.Num();
    const int32 Delta = bPrior ? LDObservation::CoverageWireBytes(Bits, Observer.LastSentBits) : Full;
    const bool bUnchanged = bPrior && Bits == Observer.LastSentBits;
    Observer.LastSentBits = Bits;
    ++Observer.CoverageSends;
    Observer.CoverageUnchanged += bUnchanged ? 1 : 0;
    Observer.CoverageFullBytes += uint64(Full);
    Observer.CoverageDeltaBytes += uint64(Delta);
    TRACE_COUNTER_ADD(LDVisionCoverageWireFull, Full);
    TRACE_COUNTER_ADD(LDVisionCoverageWireDelta, Delta);
}

void ALDVisionDirector::ReportCoverageWire(const FObserver& Observer) const
{
    if (Observer.CoverageSends == 0) { return; }
    UE_LOG(LogLDNet, Display, TEXT("LD_VISION_COVERAGE_WIRE contender=%s sends=%llu unchanged=%llu full_bytes=%llu delta_bytes=%llu"),
        *LDLog::Id(Observer.ContenderId), Observer.CoverageSends, Observer.CoverageUnchanged, Observer.CoverageFullBytes,
        Observer.CoverageDeltaBytes);
}

void ALDVisionDirector::RequestSkillFlightSample(int64 NowMs)
{
    if (!bActive || !bSampled || (NextSampleMs<=NowMs && NextPublishMs<=NowMs)) { return; }
    // PublishAuthority runs after combat on this boundary. Coalesce all simultaneous casts and let it apply its normal
    // observer-specific sight filters. The following periodic deadlines remain one full interval after this publication.
    NextSampleMs=FMath::Min(NextSampleMs,NowMs);
    NextPublishMs=FMath::Min(NextPublishMs,NowMs);
#if WITH_DEV_AUTOMATION_TESTS
    if (FParse::Param(FCommandLine::Get(),TEXT("LDFanDuel")))
    { UE_LOG(LogLDNet,Log,TEXT("LD_FAN_FLIGHT_SAMPLE t=%lld frame=%llu"),NowMs,GFrameCounter); }
#endif
}

bool ALDVisionDirector::PublishAuthority(const FLDMatchContext& InMatch, FString& Error)
{
    auto* Core = AuthorityMode();
    if (!bActive || !Core || InMatch != ActiveMatch || Core->GetMatchContext() != ActiveMatch)
    {
        Error = TEXT("Observation publication requires the current active match.");
        return false;
    }
    const auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!Registry || Registry->Revision() != Sight.Revision())
    {
        Error = TEXT("StaleWorld: the registered world changed under observation.");
        return false;
    }
    const int64 NowMs = Core->GetAuthorityNowMs();
    if (const auto* Props = GetWorld()->GetSubsystem<ULDBreakablePropSet>()) { Sight.SetBlockerSerial(Props->SightSerial()); }
    // Movement rescans run under a per-frame time budget shared in turn: a slice starts only while the budget lasts, from
    // the observer after the last one served, so the overrun is one slice whatever the number of observers. A first scan
    // takes its slice every frame (at least its FLDObserverCoverage::FirstScanFrames share), and the frame it completes in
    // samples and publishes at once.
    const double ScanDeadline = FPlatformTime::Seconds() + CoverageScanBudgetSeconds;
    const int32 FirstServed = CoverageScanCursor;
    bool bFirstScanCompleted = false;
    for (int32 Step = 0; Step < Observers.Num(); ++Step)
    {
        const int32 Index = (FirstServed + Step) % Observers.Num();
        FObserver& Observer = Observers[Index];
        if (!Observer.Coverage.IsScanning()) { continue; }
        const bool bFirstScan = Observer.Coverage.IsFirstScan();
        if (!bFirstScan && FPlatformTime::Seconds() >= ScanDeadline) { continue; }
        CoverageScanCursor = Index + 1;
        TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionCoverageAdvance);
        const bool bCompleted = Observer.Coverage.Advance(Sight, Core->GetAuthorityNowSeconds(), ScanDeadline);
        bFirstScanCompleted |= bFirstScan && bCompleted;
    }
    if (bFirstScanCompleted && bSampled)
    {
        NextSampleMs = FMath::Min(NextSampleMs, NowMs);
        NextPublishMs = FMath::Min(NextPublishMs, NowMs);
    }
    // A rest leaves the field idle: its columns are sampled ahead of the next field segment, a little each frame.
    if (Core->IsRestPhase(ActiveMatch) && !Sight.CoveragePrefilled())
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDVision_CoveragePrefill);
        Sight.PrefillCoverage(FPlatformTime::Seconds() + CoveragePrefillBudgetSeconds);
    }
    else if (!bPrefillReported && !Sight.CoveragePrefilled())
    {
        // A field segment that starts before the rest sampled every column fills the missing ones inside first scans.
        bPrefillReported = true;
        UE_LOG(LogLDWorld, Display, TEXT("LD_VISION_PREFILL_UNFINISHED match=%u remaining=%d"), ActiveMatch.Generation,
            Sight.CoveragePrefillRemaining());
    }
    if (bSampled && NowMs < NextSampleMs) { Error.Reset(); return true; }
    const bool bPublish = !bSampled || NowMs >= NextPublishMs;
    NextSampleMs = LDObservation::NextSampleDue(NowMs, NextSampleMs, SamplePeriodMs, bSampled);
    if (bPublish) { NextPublishMs = LDObservation::NextSampleDue(NowMs, NextPublishMs, PublishPeriodMs, bSampled); }
    bSampled = true;
    TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionSample);
    TArray<FLDObservedTarget> Targets;
    if (!LD_TRACED(LDVisionGatherTargets, GatherTargets(Targets, Error))) { return false; }
    // Combat's flights after its last Effects advance; Vision only decides who may see them.
    TArray<FLDObservedProjectileFact> Flights;
    if (!Core->Combat->ReadObservedProjectiles(Flights, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("LD_OBSERVATION_PROJECTILES_UNAVAILABLE"); }
        return false;
    }
    // Spec §8.3/§14: every live ground state is public; each observer sees the ones in its sight.
    TArray<FLDObservedGroundFact> Grounds;
    if (!Core->Combat->ReadObservedGround(Grounds, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("LD_OBSERVATION_GROUND_UNAVAILABLE"); }
        return false;
    }
    CoverageMoveBudget = FLDObserverCoverage::MovingRescansPerSample;
    for (FObserver& Observer : Observers)
    {
        if (!SampleObserver(Observer, Targets, Flights, Grounds, bPublish, Error)) { return false; }
    }
    // P4-B: the bench mirrors what its followed observers just published, nothing sampled for itself.
    if (bPublish && (!PublishWatchers(Targets, Error) || !PublishBench(Targets, Error))) { return false; }
    Error.Reset();
    return true;
}

bool ALDVisionDirector::FollowView(FBenchViewer& Viewer, const FObserver& Source, const TArray<FLDObservedTarget>& Targets, uint32 Generation,
    uint32 Revision, FLDWorldView& Out, FString& Error)
{
    const FLDWorldView& Followed = Source.Latest;
    // The followed body as anyone who sees it sees it, under a handle of this bench interval.
    const FLDObservedTarget* Self = Followed.Footprint.SourceStatus == ELDObservationSource::ActiveBody
        ? Targets.FindByPredicate([&Viewer, &Followed](const FLDObservedTarget& Each)
            { return Each.Body.Victim.EntityId == Viewer.Focus && Each.Body.Victim.Life == Followed.ObserverLife; })
        : nullptr;
    FLDObservedUnitView Shown;
    if (Self)
    {
        Shown = Self->Presented;
        Shown.EventCue = 0;
        Shown.EventCueAgePlusOneMs = 0;
        if (!Viewer.SelfHandle.IsValid() || Viewer.SelfLife != Self->Body.Victim.Life || !Viewer.bSelfShown)
        {
            if (Viewer.SelfEpoch == MAX_uint32) { Error = TEXT("Bench observation epoch exhausted."); return false; }
            Viewer.SelfHandle = FGuid::NewGuid();
            Viewer.SelfLife = Self->Body.Victim.Life;
            ++Viewer.SelfEpoch;
            Viewer.SelfRevision = 1;
            Viewer.SelfShown = Shown;
            Viewer.bSelfShown = true;
        }
        else if (!SameObservedPresentation(Viewer.SelfShown, Shown))
        {
            if (Viewer.SelfRevision == MAX_uint32) { Error = TEXT("Bench observed state revision exhausted."); return false; }
            ++Viewer.SelfRevision;
            Viewer.SelfShown = Shown;
        }
        Shown.Handle = Viewer.SelfHandle;
        Shown.ObservationEpoch = Viewer.SelfEpoch;
        Shown.StateRevision = Viewer.SelfRevision;
        if (Shown.RecentHitId.IsValid())
        {
            Shown.RecentHitId = LDObservation::ScopedHitId(Shown.Handle, Shown.RecentHitId);
            if (!Shown.RecentHitId.IsValid()) { Error = TEXT("Could not scope a bench hit identity."); return false; }
        }
    }
    // A followed rune sight is the focus's own power: the bench still sees only around the focus, never the whole map.
    const bool bRuneSight = (Followed.OwnRuneFlags & LDObservation::RuneSightFlag) != 0;
    const double Limit = bRuneSight ? Sight.Radius() : 0.;
    if (!LDObservation::BenchView(Followed, Self ? &Shown : nullptr, Generation, Revision, Limit, Out, Error))
    { return false; }
    // A followed opponent AI has no relay, so its sampled coverage is the codec's empty raster: the bench then draws the
    // plain sight disk around the focus instead (display only; units, flights and orbs stay exactly the focus's).
    if ((bRuneSight || !Source.Relay.IsValid()) && Out.Footprint.SourceStatus == ELDObservationSource::ActiveBody)
    {
        Out.Footprint.CurrentBits.Init(0, LDObservation::CoverageBytes);
        Sight.AddDisk(Out.Footprint.SourceFeetCm, Sight.Radius(), Out.Footprint.CurrentBits);
    }
    Error.Reset();
    return true;
}

bool ALDVisionDirector::PublishWatchers(const TArray<FLDObservedTarget>& Targets, FString& Error)
{
    for (FObserver& Observer : Observers)
    {
        FBenchViewer& Watch = Observer.Watch;
        ALDWorldViewRelay* Relay = Observer.Relay.Get();
        if (!Watch.Focus.IsValid() || !Relay) { continue; }
        const FObserver* Current = Observers.FindByPredicate([&Watch](const FObserver& Each) { return Each.ContenderId == Watch.Focus; });
        if (!Current || !Current->bHasLatest) { continue; }
        // Another focus, or another life of it, is another interval of this observer.
        if (Watch.FocusGeneration != Current->Latest.Generation)
        {
            if (!Observer.Ledger.NextInterval(Error)) { return false; }
            Watch.FocusGeneration = Current->Latest.Generation;
            Watch.bSelfShown = false;
        }
        uint32 Revision = 0;
        FLDWorldView View;
        if (!Observer.Ledger.AllocateRevision(Revision, Error)
            || !FollowView(Watch, *Current, Targets, Observer.Ledger.Generation(), Revision, View, Error)) { return false; }
        // The frame is this observer's: its machine reads it for its own (ended) life.
        View.ObserverLife = Observer.Ledger.ObserverLife();
        Relay->ClientFullView(View);
        Relay->PublishBossMusic(FLDBossMusicView());
    }
    Error.Reset();
    return true;
}

bool ALDVisionDirector::PublishBench(const TArray<FLDObservedTarget>& Targets, FString& Error)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDVisionPublishBench);
    auto* Core = AuthorityMode();
    if (!Core) { Error = TEXT("The bench follows the core's room."); return false; }
    TArray<ALDPlayerController*> Waiting;
    Core->ReadBenchViewers(Waiting);
    for (int32 Index = BenchViewers.Num() - 1; Index >= 0; --Index)
    {
        ALDPlayerController* Viewer = BenchViewers[Index].Controller.Get();
        if (Viewer && Waiting.Contains(Viewer)) { continue; }
        if (auto* Relay = BenchViewers[Index].Relay.Get()) { Relay->Destroy(); }
        BenchViewers.RemoveAt(Index);
    }
    for (ALDPlayerController* Viewer : Waiting)
    {
        if (BenchViewers.ContainsByPredicate([Viewer](const FBenchViewer& Existing) { return Existing.Controller.Get() == Viewer; })) { continue; }
        // A bench spectator is always a remote friend: only a real connection presents a frame.
        if (!Viewer->GetNetConnection() && !Viewer->GetLocalPlayer()) { continue; }
        FActorSpawnParameters Params;
        Params.Owner = Viewer;
        FBenchViewer& Added = BenchViewers.AddDefaulted_GetRef();
        Added.Controller = Viewer;
        Added.Relay = GetWorld()->SpawnActor<ALDWorldViewRelay>(ALDWorldViewRelay::StaticClass(), FTransform::Identity, Params);
        if (!Added.Relay.IsValid())
        {
            Error = TEXT("The bench spectator's owner-only relay could not be created.");
            return false;
        }
    }
    const int64 NowMs = Core->GetAuthorityNowMs();
    const FGuid Desired = Core->ReadBenchFocus();
    for (FBenchViewer& Viewer : BenchViewers)
    {
        ALDPlayerController* Controller = Viewer.Controller.Get();
        ALDWorldViewRelay* Relay = Viewer.Relay.Get();
        if (!Controller || !Relay) { continue; }
        const FObserver* Current = Viewer.Focus.IsValid()
            ? Observers.FindByPredicate([&Viewer](const FObserver& Each) { return Each.ContenderId == Viewer.Focus; }) : nullptr;
        if (LDMatchLifecycle::BenchFocusSwitch(Viewer.Focus.IsValid(), Current != nullptr, Desired == Viewer.Focus, Desired.IsValid(),
            NowMs, Viewer.SwitchedAtMs))
        {
            Viewer.Focus = Desired;
            Viewer.SwitchedAtMs = NowMs;
            Viewer.FocusGeneration = 0;
            Viewer.bSelfShown = false;
            Controller->BenchFocus = Desired;
            Controller->ForceNetUpdate();
            Current = Observers.FindByPredicate([&Viewer](const FObserver& Each) { return Each.ContenderId == Viewer.Focus; });
            UE_LOG(LogLDNet, Display, TEXT("LD_BENCH_FOCUS focus=%s at_ms=%lld"), *LDLog::Id(Desired), NowMs);
        }
        if (!Current || !Current->bHasLatest) { continue; }
        const FLDWorldView& Followed = Current->Latest;
        // A new focus or a new life of the focus is a new bench interval: the client clears and starts over.
        if (Viewer.FocusGeneration != Followed.Generation || Viewer.Generation == 0)
        {
            if (Viewer.Generation == MAX_uint32) { Error = TEXT("Bench observation generation exhausted."); return false; }
            ++Viewer.Generation;
            Viewer.FocusGeneration = Followed.Generation;
            Viewer.Revision = 0;
            Viewer.bSelfShown = false;
        }
        if (Viewer.Revision == MAX_uint32) { Error = TEXT("Bench observation revision exhausted."); return false; }
        FLDWorldView View;
        if (!FollowView(Viewer, *Current, Targets, Viewer.Generation, ++Viewer.Revision, View, Error)) { return false; }
        Relay->ClientFullView(View);
    }
    Error.Reset();
    return true;
}
bool ALDVisionDirector::RecordObservedDeath(const FLDGameplayWritePermit& Permit, const FLDCombatBodyRef& Victim,
    double OccurredAtSeconds, FString& Error)
{
    auto* Core = AuthorityMode();
    if (!bActive || !Core)
    {
        Error = TEXT("Observation is not active for this match.");
        return false;
    }
    const ELDCommitReject Permission = Core->ValidateWritePermit(Permit, ELDCommitPhase::DeathsAndRewards);
    if (Permission != ELDCommitReject::None || Permit.GetBoundary().Match != ActiveMatch)
    {
        Error = FString::Printf(TEXT("An observed death requires the current DeathsAndRewards permit (%u)."), uint32(Permission));
        return false;
    }
    if (!FMath::IsFinite(OccurredAtSeconds) || OccurredAtSeconds != Core->GetAuthorityNowSeconds())
    {
        Error = TEXT("An observed death is witnessed only at the core's current actual time; no historical pose evidence exists.");
        return false;
    }
    ALDCharacter* VictimBody = nullptr;
    if (Core->ResolveBody(ActiveMatch, Victim, VictimBody) != ELDCommitReject::None || !VictimBody)
    {
        Error = TEXT("An observed death requires the victim's current registered body.");
        return false;
    }
    int64 OccurredAtMs = 0;
    if (!LDMatchLifecycle::AuthoritySecondsToEventMs(OccurredAtSeconds, OccurredAtMs, Error)) { return false; }
    for (FObserver& Observer : Observers)
    {
        if (!Observer.Ledger.IsBound(Victim)) { continue; }
        FLDContenderLifeRead Life;
        FVector Foot;
        if (!ReadObserver(Observer, Life, Foot, Error)) { return false; }
        if (!ObserverHasLiveBinding(Observer.Ledger, Life)) { continue; }
        const ELDSightResult Result = CurrentObservation(Foot, *VictimBody);
        const ELDObservedResolve Witnessed = LDObservation::ResolveFromSight(Result);
        if (Witnessed == ELDObservedResolve::AuthorityFault)
        {
            Error = FString::Printf(TEXT("Observed death sight failed (%u)."), uint32(Result));
            return false;
        }
        if (Witnessed != ELDObservedResolve::Resolved) { continue; }
        FLDObservedTerminationFact Fact;
        const auto Outcome = Observer.Ledger.Terminate(Victim, ActiveMatch, OccurredAtSeconds, OccurredAtMs, Fact, Error);
        if (Outcome == FLDObserverLedger::ETerminate::Failed) { return false; }
        if (Outcome != FLDObserverLedger::ETerminate::Terminated) { continue; }
        if (ALDWorldViewRelay* Relay = Observer.Relay.Get())
        {
            FLDObservedTerminationNotice Notice;
            Notice.MatchGeneration = ActiveMatch.Generation;
            Notice.Termination = Fact.Wire;
            // The killing blow's reaction rides on the termination: the dead body is in no later frame.
            const FLDBodyCombatState* Dying = Core->Combat ? Core->Combat->StateFor(VictimBody) : nullptr;
            if (Dying && Dying->Cues.LastReaction != 0 && Dying->Cues.LastReactionAtMs > 0 && Dying->Cues.LastReactionAtMs <= OccurredAtMs
                && OccurredAtMs - Dying->Cues.LastReactionAtMs < LDObservation::RecentReactionWindowMs)
            {
                Notice.Termination.RecentReaction = Dying->Cues.LastReaction;
                Notice.Termination.RecentReactionElement = Dying->Cues.LastReactionElement;
                Notice.Termination.RecentReactionAgeMs = uint16(OccurredAtMs - Dying->Cues.LastReactionAtMs);
            }
            if (!Observer.Ledger.AllocateRevision(Notice.Revision, Error)) { return false; }
            Relay->ClientTermination(Notice);
        }
    }
    Error.Reset();
    return true;
}

ELDObservedResolve ALDVisionDirector::BindObserved(const ALDPlayerController& RegisteredCaller, const FGuid& Handle, uint32 ObservationEpoch,
    const FObserver*& Observer, ALDGameMode*& Core, FVector& Foot, FLDCombatBodyRef& Target, ALDCharacter*& TargetBody, FString* Diagnostic) const
{
    Observer = FindObserver(RegisteredCaller);
    Core = AuthorityMode();
    if (!bActive || !Core || !Observer) { return VisionRefuse(Diagnostic, ELDObservedResolve::ObserverUnavailable, TEXT("The caller is not a registered observer.")); }
    FLDContenderLifeRead Life;
    FString Error;
    if (!ReadObserver(*Observer, Life, Foot, Error)) { return VisionRefuse(Diagnostic, ELDObservedResolve::AuthorityFault, Error); }
    if (!ObserverHasLiveBinding(Observer->Ledger, Life))
    { return VisionRefuse(Diagnostic, ELDObservedResolve::ObserverUnavailable, TEXT("The observer has no living body bound to its current observation generation.")); }
    if (!Observer->Ledger.FindBinding(Handle, ObservationEpoch, Target))
    { return VisionRefuse(Diagnostic, ELDObservedResolve::TargetUnavailable, TEXT("No current observation interval matches this handle and epoch.")); }
    TargetBody = nullptr;
    if (Core->ResolveBody(ActiveMatch, Target, TargetBody) != ELDCommitReject::None || !TargetBody)
    { return VisionRefuse(Diagnostic, ELDObservedResolve::TargetUnavailable, TEXT("The observed life has no current registered body.")); }
    return ELDObservedResolve::Resolved;
}

ELDObservedResolve ALDVisionDirector::ResolveObservedUnit(const ALDPlayerController& RegisteredCaller, const FGuid& Handle,
    uint32 ObservationEpoch, ELDObservationPurpose Purpose, FLDAuthorityTargetSample& Out, FString* Diagnostic) const
{
    // Purpose never widens authorization: every purpose requires current sight; range rules stay with their owners.
    const FObserver* Observer = nullptr;
    ALDGameMode* Core = nullptr;
    FVector Foot;
    FLDCombatBodyRef Target;
    ALDCharacter* TargetBody = nullptr;
    if (const ELDObservedResolve Bound = BindObserved(RegisteredCaller, Handle, ObservationEpoch, Observer, Core, Foot, Target, TargetBody, Diagnostic);
        Bound != ELDObservedResolve::Resolved) { return Bound; }
    const FVector TargetFoot = FootOf(*TargetBody);
    if (Core->Combat && Core->Combat->IsHiddenFrom(Observer->ContenderId, Target))
    { return VisionRefuse(Diagnostic, ELDObservedResolve::TargetUnavailable, TEXT("The target is hidden from this observer.")); }
    ELDSightResult Sighted = CurrentObservation(Foot, *TargetBody);
    if ((Sighted == ELDSightResult::Blocked || Sighted == ELDSightResult::OutOfRange)
        && Core->Combat && Core->Combat->HasRuneSight(Observer->ContenderId))
    {
        Sighted = ELDSightResult::Visible;
    }
    const ELDObservedResolve Outcome = LDObservation::ResolveFromSight(Sighted);
    if (Outcome == ELDObservedResolve::AuthorityFault)
    { return VisionRefuse(Diagnostic, Outcome, FString::Printf(TEXT("Observation sight failed at this authority moment (%u)."), uint32(Sighted))); }
    if (Outcome != ELDObservedResolve::Resolved && !InSightGrace(*Observer, Target, Foot, TargetFoot))
    { return VisionRefuse(Diagnostic, Outcome, TEXT("The target is not visible at this authority moment.")); }
    Out.Target = Target;
    Out.FootCm = TargetFoot;
    Out.World = Sight.Revision();
    Out.SampledAtSeconds = Core->GetAuthorityNowSeconds();
    if (Diagnostic) { Diagnostic->Reset(); }
    return ELDObservedResolve::Resolved;
}

ELDObservedResolve ALDVisionDirector::ResolvePresentedUnit(const ALDPlayerController& RegisteredCaller, const FGuid& Handle,
    uint32 ObservationEpoch, FLDAuthorityTargetSample& Out, FString* Diagnostic) const
{
    const FObserver* Observer = nullptr;
    ALDGameMode* Core = nullptr;
    FVector Foot;
    FLDCombatBodyRef Target;
    ALDCharacter* TargetBody = nullptr;
    FString Error;
    if (const ELDObservedResolve Bound = BindObserved(RegisteredCaller, Handle, ObservationEpoch, Observer, Core, Foot, Target, TargetBody, Diagnostic);
        Bound != ELDObservedResolve::Resolved) { return Bound; }
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Registry || !Sight.IsValid() || Registry->Revision() != Sight.Revision())
    { return VisionRefuse(Diagnostic, ELDObservedResolve::AuthorityFault, TEXT("The registered world changed under observation.")); }
    const FVector TargetFoot = FootOf(*TargetBody);
    const ELDObservedResolve Outcome = Core->Combat && Core->Combat->HasRuneSight(Observer->ContenderId)
        && !Core->Combat->IsHiddenFrom(Observer->ContenderId, Target)
        ? ELDObservedResolve::Resolved
        : PresentationSight(Core->Combat.Get(), Observer->ContenderId, Foot, Target, TargetFoot, Sight, Error);
    if (Outcome != ELDObservedResolve::Resolved)
    { return VisionRefuse(Diagnostic, Outcome, Outcome == ELDObservedResolve::AuthorityFault ? Error : TEXT("The target is not currently presentable.")); }
    Out.Target = Target;
    Out.FootCm = TargetFoot;
    Out.World = Sight.Revision();
    Out.SampledAtSeconds = Core->GetAuthorityNowSeconds();
    if (Diagnostic) { Diagnostic->Reset(); }
    return ELDObservedResolve::Resolved;
}

bool ALDVisionDirector::EnumerateVisibleUnits(const ALDPlayerController& RegisteredCaller, ELDObservationPurpose Purpose,
    FLDWorldView& Out, FString& Error) const
{
    const FObserver* Observer = FindObserver(RegisteredCaller);
    if (!bActive || !Observer || !Observer->bHasLatest)
    {
        Error = TEXT("No authorized observation frame exists for this caller.");
        return false;
    }
    FLDContenderLifeRead Life;
    FVector Foot;
    if (!ReadObserver(*Observer, Life, Foot, Error)) { return false; }
    if (Life.Phase != Observer->Ledger.Phase() || Life.Life != Observer->Ledger.ObserverLife())
    {
        Error = TEXT("The observer changed after its latest frame; wait for the next authorized sample.");
        return false;
    }
    Out = Observer->Latest;
    Error.Reset();
    return true;
}

bool ALDVisionDirector::FindObservedTermination(const ALDPlayerController& RegisteredCaller, const FGuid& Handle,
    uint32 ObservationEpoch, FLDObservedTerminationFact& Out) const
{
    const FObserver* Observer = FindObserver(RegisteredCaller);
    const FLDObservedTerminationFact* Fact = bActive && Observer ? Observer->Ledger.FindTermination(Handle, ObservationEpoch) : nullptr;
    if (!Fact) { return false; }
    Out = *Fact;
    return true;
}

bool ALDVisionDirector::BindObservedOrder(const ALDPlayerController& Caller, const FLDMoveIdentity& Order, FGuid Handle,
    uint32 ObservationEpoch, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Core = AuthorityMode();
    FObserver* Observer = FindObserver(Caller);
    if (!bActive || !Core || !Observer)
    {
        Error = TEXT("ObserverUnavailable: the caller is not a registered observer.");
        return false;
    }
    const ELDCommitReject Permission = Core->ValidateWritePermit(Permit, ELDCommitPhase::Actions);
    if (Permission != ELDCommitReject::None || Permit.GetBoundary().Match != ActiveMatch)
    {
        Error = FString::Printf(TEXT("AuthorityFault: an order pin requires the current Actions permit (%u)."), uint32(Permission));
        return false;
    }
    FLDContenderLifeRead Life;
    FVector Foot;
    if (!ReadObserver(*Observer, Life, Foot, Error))
    {
        Error = TEXT("AuthorityFault: ") + Error;
        return false;
    }
    if (!ObserverHasLiveBinding(Observer->Ledger, Life))
    {
        Error = TEXT("ObserverUnavailable: the observer has no living body bound to its current observation generation.");
        return false;
    }
    FLDCombatBodyRef Target;
    ALDCharacter* TargetBody = nullptr;
    if (!Observer->Ledger.FindBinding(Handle, ObservationEpoch, Target)
        || Core->ResolveBody(ActiveMatch, Target, TargetBody) != ELDCommitReject::None || !TargetBody)
    {
        Error = TEXT("TargetUnavailable: an order can only pin a unit visible at this authority moment.");
        return false;
    }
    const ELDSightResult Sighted = CurrentObservation(Foot, *TargetBody);
    const ELDObservedResolve Outcome = LDObservation::ResolveFromSight(Sighted);
    if (Outcome != ELDObservedResolve::Resolved)
    {
        Error = Outcome == ELDObservedResolve::AuthorityFault
            ? FString::Printf(TEXT("AuthorityFault: observation sight failed at this authority moment (%u)."), uint32(Sighted))
            : FString(TEXT("TargetUnavailable: an order can only pin a unit visible at this authority moment."));
        return false;
    }
    return Observer->Ledger.BindOrder(Order, Handle, ObservationEpoch, Error);
}

bool ALDVisionDirector::ReleaseObservedOrder(const ALDPlayerController& Caller, const FLDMoveIdentity& Order, FString& Error)
{
    FObserver* Observer = FindObserver(Caller);
    if (!bActive || !Observer)
    {
        Error = TEXT("ObserverUnavailable: the caller is not a registered observer.");
        return false;
    }
    return Observer->Ledger.ReleaseOrder(Order, Error);
}

ELDSightResult ALDVisionDirector::TraceSight(const FVector& SourceFootCm, const FVector& TargetFootCm, const FLDWorldRevision& Expected) const
{
    if (!Sight.IsValid() || Expected != Sight.Revision()) { return ELDSightResult::StaleWorld; }
    return Sight.Trace(SourceFootCm, TargetFootCm);
}

ELDSightResult ALDVisionDirector::TraceReach(const FVector& SourceFootCm, const FVector& TargetFootCm, const FLDWorldRevision& Expected,
    const AActor* TargetActor, bool bFlightEnds) const
{
    if (!Sight.IsValid() || Expected != Sight.Revision()) { return ELDSightResult::StaleWorld; }
    return Sight.TraceReach(SourceFootCm, TargetFootCm, TargetActor, bFlightEnds);
}

double ALDVisionDirector::SightGroundZ(const FVector& FootCm) const
{
    return Sight.IsValid() ? Sight.GroundZ(FootCm) : FootCm.Z;
}

ELDSightResult ALDVisionDirector::TraceObservation(const FVector& SourceFootCm, const ALDCharacter& Target,
    const FLDWorldRevision& Expected) const
{
    return TraceSight(SourceFootCm, FootOf(Target), Expected);
}

bool ALDVisionDirector::InSightGrace(const FObserver& Observer, const FLDCombatBodyRef& Target, const FVector& ObserverFootCm,
    const FVector& TargetFootCm) const
{
    // A body that moves farther than this between two samples was placed (respawn, rest), not hidden.
    constexpr double TeleportCm = 400.;
    const FObserver::FSeen* Seen = Observer.LastSeen.Find(Target.Victim.EntityId);
    const ALDGameMode* Core = AuthorityMode();
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    if (!Seen || !Core || !Content || !Registry || Seen->Life != Target.Victim.Life
        || FVector::Dist2D(Seen->FootCm, TargetFootCm) > TeleportCm
        || Core->GetAuthorityNowSeconds() - Seen->AtSeconds > double(Content->Get().Parameters.VisionSightGraceMs) / 1000.)
    { return false; }
    return TraceSight(ObserverFootCm, TargetFootCm, Registry->Revision()) == ELDSightResult::Blocked;
}

ELDSightResult ALDVisionDirector::CurrentObservation(const FVector& SourceFootCm, const ALDCharacter& Target) const
{
    const auto* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    return Registry ? TraceObservation(SourceFootCm, Target, Registry->Revision()) : ELDSightResult::StaleWorld;
}

bool ALDVisionDirector::SendConsumedImpact(ALDPlayerController& Viewer, const FGuid& Flight, const FVector& Centre, const FGuid& Body, uint32 Epoch, uint32 OwnLife)
{
    FObserver* Observer = FindObserver(Viewer);
    if (!bActive || !Observer || !Observer->Relay.IsValid()) { return false; }
    const FGuid Handle = Observer->Ledger.ProjectileHandle(Flight);
    Observer->Relay->ClientConsumedImpact(Handle, Centre, Body, Epoch, OwnLife);
    return true;
}

bool ALDVisionDirector::FindObservedHandle(const ALDPlayerController& Caller, const FLDCombatBodyRef& Body, FGuid& OutHandle,
    uint32& OutEpoch) const
{
    const FObserver* Observer = FindObserver(Caller);
    return bActive && Observer && Observer->Ledger.FindHandle(Body, OutHandle, OutEpoch);
}

void ALDVisionDirector::SendVisibleHit(const FLDCombatBodyRef& Viewer, const FLDCombatBodyRef& Other, const FGuid& HitId,
    int64 OccurredAtMs, ELDObservedHitLook HitLook, uint8 HitFlags, bool bIncoming)
{
    if (!bActive || Viewer.Victim.Kind != ELDVictimKind::Contender || Viewer == Other || !HitId.IsValid() || OccurredAtMs <= 0) { return; }
    FObserver* Observer = Observers.FindByPredicate([&Viewer](const FObserver& Candidate)
        { return Candidate.ContenderId == Viewer.Victim.EntityId; });
    ALDPlayerController* Controller = Observer ? Observer->Controller.Get() : nullptr;
    ALDWorldViewRelay* Relay = Observer ? Observer->Relay.Get() : nullptr;
    if (!Observer || !Controller || !Relay || Observer->Ledger.Phase() != ELDLifePhase::Alive
        || Observer->Ledger.ObserverLife() != Viewer.Victim.Life) { return; }
    FGuid Handle;
    uint32 Epoch = 0;
    if (!FindObservedHandle(*Controller, Other, Handle, Epoch)) { return; }
    FLDAuthorityTargetSample Resolved;
    FString Diagnostic;
    const ELDObservedResolve Outcome = ResolvePresentedUnit(*Controller, Handle, Epoch, Resolved, &Diagnostic);
    if (Outcome == ELDObservedResolve::AuthorityFault)
    { UE_LOG(LogLDWorld, Error, TEXT("LD_HIT_RECEIPT_AUTHORITY_FAULT %s"), *Diagnostic); }
    if (Outcome != ELDObservedResolve::Resolved || !(Resolved.Target == Other)) { return; }
    FLDObservedHitReceipt Receipt;
    Receipt.MatchGeneration = Observer->Ledger.MatchGeneration();
    Receipt.ObserverLife = Observer->Ledger.ObserverLife();
    Receipt.Generation = Observer->Ledger.Generation();
    Receipt.Handle = Handle;
    Receipt.ObservationEpoch = Epoch;
    Receipt.HitId = LDObservation::ScopedHitId(Handle, HitId);
    if (!Receipt.HitId.IsValid())
    {
        UE_LOG(LogLDWorld, Error, TEXT("LD_HIT_RECEIPT_ID scope=failed"));
        return;
    }
    Receipt.OccurredAtMs = OccurredAtMs;
    Receipt.HitLook = HitLook;
    Receipt.HitFlags = HitFlags;
    Receipt.bIncoming = bIncoming;
    Relay->ClientPresentedHit(Receipt);
}
