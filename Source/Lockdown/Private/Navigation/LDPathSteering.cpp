#include "Navigation/LDPathSteering.h"
#include "Region/LDMapGeometry.h"
#include "Region/LDMapRegistry.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "EngineUtils.h"
#include "UObject/ObjectKey.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "NavigationData.h"
#include "NavMesh/RecastNavMesh.h"
#include "Character/LDCharacter.h"
#include "Engine/World.h"
#include "World/LDNativeGround.h"
#include "World/LDSpawnPlacement.h"
#include "Combat/LDCombatBagBlocker.h"
#include "World/LDBreakableProp.h"
#include "Vision/LDWorldViewRelay.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace LDPathSteering
{
    static bool TraceLocalFloor(const ULDMapRegistry& Registry, const FVector& Foot, double Step, FHitResult& Hit)
    {
        // A bypass follows the character's current layer, even under a bridge, canopy, or roof.
        const FVector Rise(0., 0., Step);
        return Registry.TraceGround(Foot + Rise, Foot - Rise, Hit);
    }

    void HaltLocomotion(ACharacter* Body)
    {
        if (!Body) { return; }
        Body->ConsumeMovementInputVector();
        auto* Move=Body->GetCharacterMovement();
        if (Move->IsFalling()) { Move->Velocity.X=Move->Velocity.Y=0; }
        else if (!Move->HasRootMotionSources()) { Move->StopMovementImmediately(); }
    }

    double AlongPath(const TArray<FVector>& Path, const FVector& Position)
    {
        double Length=0, BestDistance=DBL_MAX, Progress=0;
        for (int32 Index=1; Index<Path.Num(); ++Index)
        {
            const FVector A=Path[Index-1], Direction=Path[Index]-A;
            const double Segment=Direction.Size2D();
            if (Segment<UE_SMALL_NUMBER) { continue; }
            const double T=FMath::Clamp(FVector::DotProduct(FVector(Position.X-A.X,Position.Y-A.Y,0),
                FVector(Direction.X,Direction.Y,0))/(Segment*Segment),0.,1.);
            const double Distance=FVector::DistSquared2D(Position,A+Direction*T);
            if (Distance<BestDistance) { BestDistance=Distance; Progress=Length+T*Segment; }
            Length+=Segment;
        }
        return Progress;
    }

    bool ShouldAdvanceCorner(const TArray<FVector>& Path, int32 Index, const FVector& Foot, bool bSlopedFloor)
    {
        if (!Path.IsValidIndex(Index) || Index>=Path.Num()-1) { return false; }
        const FVector Corner=Path[Index];
        const bool bElevationCorner=FMath::Abs(Path[Index+1].Z-Corner.Z)>ElevationCornerDeltaZCm
            || (Index>0 && FMath::Abs(Corner.Z-Path[Index-1].Z)>ElevationCornerDeltaZCm)
            || bSlopedFloor;
        if (bElevationCorner)
        {
            // A body standing above the corner (pushed onto a prop or ledge the navmesh does not cover) is past it: the
            // next segment walks it off and down. Below the corner it still has to climb to it.
            return FVector::DistSquared2D(Foot,Corner)<=FMath::Square(ElevationWaypointToleranceCm)
                && (FMath::Abs(Foot.Z-Corner.Z)<=ElevationCornerMaxVerticalDiffCm || Foot.Z>Corner.Z);
        }
        const FVector Incoming=Index>0?(Corner-Path[Index-1]).GetSafeNormal2D():FVector::ZeroVector;
        return FVector::DistSquared2D(Foot,Corner)<=FMath::Square(WaypointToleranceCm)
            || FVector::DotProduct(FVector(Foot.X-Corner.X,Foot.Y-Corner.Y,0),Incoming)>=0;
    }

    FVector Steering(const TArray<FVector>& Path, int32& Index, const ACharacter& Body)
    {
        if (!Path.IsValidIndex(Index)) { return FVector::ZeroVector; }
        const FVector Foot=Body.GetNavAgentLocation();
        const auto* Move=Body.GetCharacterMovement();
        const bool bSlopedFloor=Move && Move->CurrentFloor.bBlockingHit
            && Move->CurrentFloor.HitResult.ImpactNormal.Z<0.999;
        // Flat corners advance once reached or once the foot crosses the normal plane; elevation/ramp corners require
        // reaching within 28 cm horizontally and 35 cm vertically so pure 2D plane-crossing never skips ramp ends.
        while (ShouldAdvanceCorner(Path,Index,Foot,bSlopedFloor))
        {
            const FVector Next = Path[Index + 1] - Foot;
            const auto* Capsule = Body.GetCapsuleComponent();
            const double CornerDistanceSq = FVector::DistSquared2D(Foot, Path[Index]);
            // A walking body crosses the corner in whole steps, so the nearest it is seen is up to half a step off: asking for
            // less held it there, stepping to and fro over the corner, until the no-progress replan.
            const double OnCorner = Move ? FMath::Clamp(Move->GetMaxSpeed() * Body.GetWorld()->GetDeltaSeconds() * .55, 1., WaypointToleranceCm * .5) : 1.;
            if (Move && Capsule && !bSlopedFloor && FMath::Abs(Next.Z) <= ElevationCornerDeltaZCm
                && CornerDistanceSq > OnCorner * OnCorner && CornerDistanceSq <= FMath::Square(WaypointToleranceCm))
            {
                // A Recast corner is a clearance point for the centre of the capsule. Leaving it early can
                // send the capsule straight into the prop even though both original path legs are clear.
                const FVector Centre = Body.GetActorLocation();
                const FVector Ahead = Next.GetSafeNormal2D()
                    * FMath::Min(Next.Size2D(), Capsule->GetScaledCapsuleRadius() + WaypointToleranceCm);
                const FCollisionQueryParams Query(SCENE_QUERY_STAT(LDSteeringCorner), false, &Body);
                FHitResult Hit;
                if (LDNativeGround::Sweep(*Body.GetWorld(), Hit, Centre, Centre + Ahead, Capsule->GetCollisionShape(), Query)
                    && !Move->IsWalkable(Hit))
                {
                    const auto* Registry = Body.GetWorld()->GetSubsystem<ULDMapRegistry>();
                    if (Registry && !Registry->IsTerrainFloor(Hit.GetComponent())) { break; }
                }
            }
            ++Index;
        }
        const FVector Delta=Path[Index]-Foot;
        // Only the final point is an arrival: intermediate corners are taken at full speed.
        const double Scale=Index<Path.Num()-1?1.:
            FMath::Clamp(Delta.Size2D()/FMath::Max(1.,Body.GetCharacterMovement()->GetMaxSpeed()*.2),.08,1.);
        return Delta.GetSafeNormal2D()*Scale;
    }

    namespace CreationRoute
    {
        // The parameter at which segment A-B enters the box of half extents (Long, Wide) in the creation's own plan frame.
        bool Enters(const FVector2D& A, const FVector2D& B, double Long, double Wide, double& OutT)
        {
            double Enter = 0., Leave = 1.;
            const FVector2D D = B - A;
            const double Lo[2] = {-Long, -Wide}, Hi[2] = {Long, Wide};
            for (int32 Axis = 0; Axis < 2; ++Axis)
            {
                const double From = Axis == 0 ? A.X : A.Y, Step = Axis == 0 ? D.X : D.Y;
                if (FMath::Abs(Step) < UE_SMALL_NUMBER)
                {
                    if (From <= Lo[Axis] || From >= Hi[Axis]) { return false; }
                    continue;
                }
                double T0 = (Lo[Axis] - From) / Step, T1 = (Hi[Axis] - From) / Step;
                if (T0 > T1) { Swap(T0, T1); }
                Enter = FMath::Max(Enter, T0);
                Leave = FMath::Min(Leave, T1);
                if (Enter >= Leave) { return false; }
            }
            OutT = Enter;
            return true;
        }

        // A point just inside a creation's box (a body pressed against it, a waypoint beside it) put on the box's nearest face.
        FVector2D Outside(const FVector2D& P, double Long, double Wide)
        {
            const double ByX = Long - FMath::Abs(P.X), ByY = Wide - FMath::Abs(P.Y);
            if (ByX <= 0. || ByY <= 0.) { return P; }
            return ByY <= ByX ? FVector2D(P.X, (P.Y >= 0. ? 1. : -1.) * (Wide + 1.)) : FVector2D((P.X >= 0. ? 1. : -1.) * (Long + 1.), P.Y);
        }

        // The creation actors of a world, listed by actor iteration and kept while the world's scene stamp holds (no actor
        // joined, no level came or went): every mover of every step reads the same list, and each entry's state (collision,
        // a break, its footprint) is read live below. One destroyed since drops out as the iteration would skip it.
        struct FCandidates
        {
            LDNativeGround::FSceneStamp Stamp;
            bool bBuilt = false;
            TArray<TWeakObjectPtr<ALDCombatBagBlocker>> Blockers;
            TArray<TWeakObjectPtr<ALDObservedProjectileProxy>> Proxies;
            TArray<TWeakObjectPtr<ALDBreakableProp>> Props;
        };

        const FCandidates& CandidatesOf(UWorld& World)
        {
            check(IsInGameThread());
            static TMap<TObjectKey<UWorld>, FCandidates> Memo;
            const LDNativeGround::FSceneStamp Stamp = LDNativeGround::SceneStamp(World);
            const TObjectKey<UWorld> Key(&World);
            FCandidates* Found = Memo.Find(Key);
            if (!Found)
            {
                for (auto It = Memo.CreateIterator(); It; ++It) { if (!It.Key().ResolveObjectPtr()) { It.RemoveCurrent(); } }
                Found = &Memo.Add(Key);
            }
            if (!Found->bBuilt || !(Found->Stamp == Stamp))
            {
                Found->Blockers.Reset();
                Found->Proxies.Reset();
                Found->Props.Reset();
                for (TActorIterator<ALDCombatBagBlocker> It(&World); It; ++It) { Found->Blockers.Add(*It); }
                for (TActorIterator<ALDObservedProjectileProxy> It(&World); It; ++It) { Found->Proxies.Add(*It); }
                for (TActorIterator<ALDBreakableProp> It(&World); It; ++It) { Found->Props.Add(*It); }
                Found->Stamp = Stamp;
                Found->bBuilt = true;
            }
            return *Found;
        }

        void Collect(UWorld& World, TArray<FLDCreationFootprint>& Out)
        {
            const FCandidates& Candidates = CandidatesOf(World);
            for (const TWeakObjectPtr<ALDCombatBagBlocker>& Weak : Candidates.Blockers)
            {
                const ALDCombatBagBlocker* Blocker = Weak.Get();
                if (Blocker && Blocker->GetActorEnableCollision()) { Out.Add(Blocker->Footprint()); }
            }
            for (const TWeakObjectPtr<ALDObservedProjectileProxy>& Weak : Candidates.Proxies)
            {
                const ALDObservedProjectileProxy* Proxy = Weak.Get();
                FLDCreationFootprint Print;
                if (Proxy && Proxy->CollidesLocally() && Proxy->ReadFootprint(Print)) { Out.Add(Print); }
            }
            // Phase 4R: a whole street prop (L_Demo's runtime layout, LDPropLayout) blocks like a creation; its debris does not.
            for (const TWeakObjectPtr<ALDBreakableProp>& Weak : Candidates.Props)
            {
                const ALDBreakableProp* Prop = Weak.Get();
                if (!Prop || Prop->IsBroken() || !Prop->bSolidWhenIntact || !Prop->GetActorEnableCollision()) { continue; }
                const FBox Box = Prop->Bounds();
                if (!Box.IsValid) { continue; }
                const FVector Half = Box.GetExtent();
                FLDCreationFootprint Print;
                // ALDBreakableProp::FootCm of the same bounds.
                Print.Centre = FVector(Box.GetCenter().X, Box.GetCenter().Y, Box.Min.Z);
                Print.Along = Half.X >= Half.Y ? FVector2D(1, 0) : FVector2D(0, 1);
                Print.HalfLengthCm = FMath::Max(Half.X, Half.Y);
                Print.HalfWidthCm = FMath::Min(Half.X, Half.Y);
                Out.Add(MoveTemp(Print));
            }
        }
    }

    void CreationExits(const FLDCreationFootprint& Print, const FVector& Point, const FVector& Foot, double Radius, double ClearanceCm,
        TArray<FVector2D>& Out)
    {
        Out.Reset();
        const FVector2D U = Print.Along.GetSafeNormal(), N(-U.Y, U.X), C(Print.Centre);
        const auto Plan = [&](const FVector& At) { const FVector2D Off = FVector2D(At) - C; return FVector2D(FVector2D::DotProduct(Off, U), FVector2D::DotProduct(Off, N)); };
        const double Long = Print.HalfLengthCm + Radius + ClearanceCm, Wide = Print.HalfWidthCm + Radius + ClearanceCm;
        const FVector2D P = Plan(Point), F = Plan(Foot);
        TArray<FVector2D, TInlineAllocator<4>> Local = {FVector2D(P.X, Wide), FVector2D(P.X, -Wide), FVector2D(Long, P.Y), FVector2D(-Long, P.Y)};
        Local.Sort([&P, &F](const FVector2D& A, const FVector2D& B)
        {
            const double NearA = FMath::FloorToDouble(FVector2D::Distance(P, A)), NearB = FMath::FloorToDouble(FVector2D::Distance(P, B));
            return NearA != NearB ? NearA < NearB : FVector2D::DistSquared(F, A) < FVector2D::DistSquared(F, B);
        });
        for (const FVector2D& Exit : Local) { Out.Add(C + U * Exit.X + N * Exit.Y); }
    }

    bool RouteAroundCreations(TArray<FVector>& Path, int32 Index, const ACharacter& Body)
    {
        UWorld* World = Body.GetWorld();
        const auto* Capsule = Body.GetCapsuleComponent();
        const auto* Move = Body.GetCharacterMovement();
        const auto* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
        if (!Path.IsValidIndex(Index) || !World || !Capsule || !Move) { return false; }
        TArray<FLDCreationFootprint> Prints;
        CreationRoute::Collect(*World, Prints);
        if (Prints.IsEmpty()) { return false; }
        const FVector Foot = Body.GetNavAgentLocation();
        const double Radius = Capsule->GetScaledCapsuleRadius();
        // The full body width, kept off the floor as the detour's sweeps are; a corner needs walkable ground of its own.
        // The query's ignore list is the world's shared one (LDNativeGround::SharedQuery); this call's copy with the body
        // ignored is made only once a sweep or overlap needs it (most calls find no creation on the walk).
        TOptional<FCollisionQueryParams> QueryMemo;
        const auto Query = [&]() -> const FCollisionQueryParams&
        {
            if (!QueryMemo) { QueryMemo.Emplace(LDNativeGround::SharedQuery(*World)); QueryMemo->AddIgnoredActor(&Body); }
            return *QueryMemo;
        };
        const FVector Height(0., 0., Capsule->GetScaledCapsuleHalfHeight());
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(float(FMath::Max(1., Radius - DetourContactSkinCm)),
            float(FMath::Max(1., Capsule->GetScaledCapsuleHalfHeight() - DetourContactSkinCm)));
        // The first creation the walk to the waypoint runs into, on this level; every creation of this level the body is not
        // inside bounds the detour's legs too. A body pressed against a creation or a waypoint beside one (a target standing
        // behind a wall) counts from the face it is at: only being inside it (a wall raised on the body, which walks out of
        // it) leaves it out.
        const double Deep = Radius * .5;
        // P1-A: a waypoint inside a creation the body is not in (a wall raised on it since the route was planned) is no stop
        // the body can reach: an intermediate corner is dropped, the route's end moves out to the creation's first exit that
        // has walkable ground, room for the body and no creation on it.
        const auto Covering = [&](const FVector& At) -> const FLDCreationFootprint*
        { return Prints.FindByPredicate([&](const FLDCreationFootprint& Print) { return !Print.Holds(Foot, Deep) && Print.Holds(At, Deep); }); };
        bool bChanged = false;
        while (Index < Path.Num() - 1 && Covering(Path[Index]))
        {
            Path.RemoveAt(Index);
            bChanged = true;
        }
        if (const FLDCreationFootprint* Cover = Index == Path.Num() - 1 ? Covering(Path[Index]) : nullptr)
        {
            TArray<FVector2D> Exits;
            CreationExits(*Cover, Path[Index], Foot, Radius, WaypointToleranceCm, Exits);
            for (const FVector2D& Exit : Exits)
            {
                FVector Ground;
                if (!LDCreationGround::GroundNear(*World, FVector(Exit, Path[Index].Z), Ground) || Covering(Ground)
                    || LDNativeGround::Overlaps(*World, Ground + Height, Shape, Query()))
                { continue; }
                Path[Index] = Ground;
                bChanged = true;
                break;
            }
        }
        const FVector Goal = Path[Index];
        const FLDCreationFootprint* Hit = nullptr;
        TArray<const FLDCreationFootprint*, TInlineAllocator<8>> Near;
        double First = 2.;
        for (const FLDCreationFootprint& Print : Prints)
        {
            const FVector2D U = Print.Along, N(-U.Y, U.X), C(Print.Centre);
            const auto Plan = [&](const FVector& At) { const FVector2D Off = FVector2D(At) - C; return FVector2D(FVector2D::DotProduct(Off, U), FVector2D::DotProduct(Off, N)); };
            const double Long = Print.HalfLengthCm + Radius, Wide = Print.HalfWidthCm + Radius;
            double T = 0.;
            if (Print.Holds(Foot, Deep) || Print.Holds(Goal, Deep)
                || (FMath::Abs(Print.Centre.Z - Foot.Z) > 300. && FMath::Abs(Print.Centre.Z - Goal.Z) > 300.))
            { continue; }
            Near.Add(&Print);
            if (!CreationRoute::Enters(CreationRoute::Outside(Plan(Foot), Long, Wide), CreationRoute::Outside(Plan(Goal), Long, Wide), Long, Wide, T)
                || T >= First)
            { continue; }
            First = T;
            Hit = &Print;
        }
        if (!Hit) { return bChanged; }
        const FVector2D U = Hit->Along, N(-U.Y, U.X), C(Hit->Centre);
        const double Long = Hit->HalfLengthCm + Radius, Wide = Hit->HalfWidthCm + Radius;
        const auto Plan = [&](const FVector& At) { const FVector2D Off = FVector2D(At) - C; return FVector2D(FVector2D::DotProduct(Off, U), FVector2D::DotProduct(Off, N)); };
        const auto World2D = [&](const FVector2D& Local) { return C + U * Local.X + N * Local.Y; };
        // A leg (in Hit's plan frame) that runs into no other creation either; the body's start and the waypoint count from the
        // face of one they press against, as for Hit.
        const auto ClearOfOthers = [&](const FVector2D& A, const FVector2D& B, bool bAIsFoot, bool bBIsGoal)
        {
            const FVector2D WA = World2D(A), WB = World2D(B);
            for (const FLDCreationFootprint* Other : Near)
            {
                if (Other == Hit) { continue; }
                const FVector2D OU = Other->Along, ON(-OU.Y, OU.X), OC(Other->Centre);
                const auto Local = [&](const FVector2D& P) { const FVector2D Off = P - OC; return FVector2D(FVector2D::DotProduct(Off, OU), FVector2D::DotProduct(Off, ON)); };
                const double OLong = Other->HalfLengthCm + Radius, OWide = Other->HalfWidthCm + Radius;
                FVector2D LA = Local(WA), LB = Local(WB);
                if (bAIsFoot) { LA = CreationRoute::Outside(LA, OLong, OWide); }
                if (bBIsGoal) { LB = CreationRoute::Outside(LB, OLong, OWide); }
                double T = 0.;
                if (CreationRoute::Enters(LA, LB, OLong, OWide, T)) { return false; }
            }
            return true;
        };
        // Round one end, round one end to the far side, or along one side past both ends: every candidate whose legs all
        // stay clear of the creation (and of every other near it), shortest first.
        struct FRoute { TArray<FVector2D, TInlineAllocator<2>> Corners; double Length = 0.; };
        const FVector2D From = CreationRoute::Outside(Plan(Foot), Long, Wide), To = CreationRoute::Outside(Plan(Goal), Long, Wide);
        // A leg may rise as steeply as the body walks (its walkable floor angle) or by a step.
        const double WalkableZ = FMath::Max(double(Move->GetWalkableFloorZ()), .01);
        const double MaxRise = FMath::Sqrt(FMath::Max(0., 1. - WalkableZ * WalkableZ)) / WalkableZ;
        // A leg is good when the thinned body sweeps through it and the floor holds under it all the way.
        const auto LegClear = [&](const FVector& LegFrom, const FVector& LegTo)
        {
            FHitResult Blocked;
            if (LDNativeGround::Sweep(*World, Blocked, LegFrom + Height, LegTo + Height, Shape, Query())) { return false; }
            const int32 Steps = FMath::Clamp(FMath::CeilToInt(FVector::Dist2D(LegFrom, LegTo) / Radius), 1, 8);
            for (int32 Step = 1; Step <= Steps && Registry; ++Step)
            {
                FHitResult Support;
                if (!TraceLocalFloor(*Registry, FMath::Lerp(LegFrom, LegTo, double(Step) / Steps), Move->MaxStepHeight * 2., Support)) { return false; }
            }
            return true;
        };
        const auto Rises = [&](const FVector& Low, const FVector& High)
        { return FMath::Abs(High.Z - Low.Z) > FMath::Max(double(Move->MaxStepHeight), FVector::Dist2D(High, Low) * MaxRise); };
        // Playtest 0.17.0 (camp members stalled against walls, LD_CAMP_PATH_STALLED detoured=0): the corners stand
        // CreationClearanceCm past the creation, else a body's width farther (past a prop or a ledge lip at a corner); and the
        // walk rejoins the route at Path[Index] or, when that leg is blocked (a navmesh corner hugging a building that the
        // detour now meets from its other side), at one of the next two route points, dropping the points between.
        for (const double Clearance : {CreationClearanceCm, CreationClearanceCm + Radius})
        {
            const auto Corner = [&](double End, double Side) { return FVector2D(End * (Long + Clearance), Side * (Wide + Clearance)); };
            TArray<FRoute, TInlineAllocator<12>> Routes;
            for (const double End : {-1., 1.})
            {
                for (const double Side : {-1., 1.})
                {
                    for (int32 Kind = 0; Kind < 3; ++Kind)
                    {
                        FRoute Route;
                        Route.Corners.Add(Corner(End, Side));
                        if (Kind == 1) { Route.Corners.Add(Corner(End, -Side)); }
                        if (Kind == 2) { Route.Corners.Add(Corner(-End, Side)); }
                        FVector2D Last = From;
                        bool bClear = true;
                        double Ignored = 0.;
                        for (int32 Leg = 0; Leg <= Route.Corners.Num() && bClear; ++Leg)
                        {
                            const FVector2D Next = Leg < Route.Corners.Num() ? Route.Corners[Leg] : To;
                            bClear = !CreationRoute::Enters(Last, Next, Long, Wide, Ignored)
                                && ClearOfOthers(Last, Next, Leg == 0, Leg == Route.Corners.Num());
                            Route.Length += FVector2D::Distance(Last, Next);
                            Last = Next;
                        }
                        if (bClear) { Routes.Add(MoveTemp(Route)); }
                    }
                }
            }
            Routes.Sort([](const FRoute& Left, const FRoute& Right) { return Left.Length < Right.Length; });
            for (const FRoute& Route : Routes)
            {
                TArray<FVector, TInlineAllocator<2>> Points;
                FVector Last = Foot;
                bool bGood = true;
                for (const FVector2D& Local : Route.Corners)
                {
                    const FVector2D Flat = C + U * Local.X + N * Local.Y;
                    FVector Ground;
                    if (!LDCreationGround::GroundNear(*World, FVector(Flat, FMath::Lerp(Foot.Z, Goal.Z, .5)), Ground)
                        || Rises(Last, Ground) || !LegClear(Last, Ground))
                    { bGood = false; break; }
                    Points.Add(Ground);
                    Last = Ground;
                }
                if (!bGood) { continue; }
                // The last corner must reach the route again (the waypoint, else one of the next two points), or the other
                // end of the creation is tried.
                int32 Rejoin = INDEX_NONE;
                for (int32 Ahead = Index; Ahead < FMath::Min(Path.Num(), Index + 3) && Rejoin == INDEX_NONE; ++Ahead)
                {
                    const FVector& Target = Path[Ahead];
                    if (Ahead > Index)
                    {
                        const FVector2D Later = CreationRoute::Outside(Plan(Target), Long, Wide);
                        double Ignored = 0.;
                        if (Covering(Target) || Hit->Holds(Target, Deep) || CreationRoute::Enters(Route.Corners.Last(), Later, Long, Wide, Ignored)
                            || !ClearOfOthers(Route.Corners.Last(), Later, false, true))
                        { continue; }
                    }
                    if (Rises(Last, Target) || !LegClear(Last, Target)) { continue; }
                    Rejoin = Ahead;
                }
                if (Rejoin == INDEX_NONE) { continue; }
                // From where the body stands, so the first corner is approached (not passed) along its own leg.
                Points.Insert(Foot, 0);
                if (Rejoin > Index) { Path.RemoveAt(Index, Rejoin - Index); }
                Path.Insert(Points.GetData(), Points.Num(), Index);
                return true;
            }
        }
        return bChanged;
    }

    bool TryBlockerDetour(TArray<FVector>& Path, int32& Index, const ACharacter& Body)
    {
        if (RouteAroundCreations(Path, Index, Body)) { return true; }
        const UWorld* World = Body.GetWorld();
        const auto* Registry = World ? World->GetSubsystem<ULDMapRegistry>() : nullptr;
        const auto* Move = Body.GetCharacterMovement();
        const auto* Capsule = Body.GetCapsuleComponent();
        if (!Path.IsValidIndex(Index) || !Registry || !Move || !Capsule || !Move->IsMovingOnGround()) { return false; }

        const FVector Foot = Body.GetNavAgentLocation();
        const FVector ToWaypoint = Path[Index] - Foot;
        const double Distance = ToWaypoint.Size2D();
        const double Radius = Capsule->GetScaledCapsuleRadius();
        if (Distance <= WaypointToleranceCm || FMath::Abs(ToWaypoint.Z) > Move->MaxStepHeight) { return false; }
        const FVector Forward = ToWaypoint.GetSafeNormal2D();
        const FVector Left(-Forward.Y, Forward.X, 0.);
        const FVector Height(0., 0., Capsule->GetScaledCapsuleHalfHeight());
        // The native movement leaves a body pressed into a prop a fraction of a centimetre deep, so the full capsule starts
        // every sweep inside it: the sweeps use a capsule a contact skin thinner, which sees the prop ahead of it and lets a
        // leg leading away from it pass.
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(float(FMath::Max(1., Radius - DetourContactSkinCm)),
            float(FMath::Max(1., Capsule->GetScaledCapsuleHalfHeight() - DetourContactSkinCm)));
        FCollisionQueryParams Query = LDNativeGround::SharedQuery(*World);
        Query.AddIgnoredActor(&Body);

        // Only static blockers stall a walk: bodies pass each other while walking (soft collision), so none is gone round.
        const FVector Ahead = Foot + Forward * FMath::Min(Distance, Radius * 3.);
        FHitResult Blocker;
        if (!LDNativeGround::Sweep(*World, Blocker, Foot + Height, Ahead + Height, Shape, Query) || Move->IsWalkable(Blocker)) { return false; }
        // A prop-sized blocker's plan footprint, seen along the leg: how far it reaches to either side and ahead (a wall's or a
        // building's bounds say nothing of where it stands in the way).
        double SpanLeft = 0., SpanRight = 0., SpanAhead = Blocker.Distance;
        FBox2D Inflated(ForceInit);
        const UPrimitiveComponent* Part = Blocker.GetComponent();
        if (Part && Part->Bounds.BoxExtent.X <= DetourPropExtentCm && Part->Bounds.BoxExtent.Y <= DetourPropExtentCm)
        {
            const FBox Box = Part->Bounds.GetBox();
            Inflated = FBox2D(FVector2D(Box.Min), FVector2D(Box.Max)).ExpandBy(Radius);
            for (const double X : {Box.Min.X, Box.Max.X})
            for (const double Y : {Box.Min.Y, Box.Max.Y})
            {
                const FVector Corner = FVector(X, Y, Foot.Z) - Foot;
                SpanLeft = FMath::Max(SpanLeft, FVector::DotProduct(Corner, Left));
                SpanRight = FMath::Max(SpanRight, -FVector::DotProduct(Corner, Left));
                SpanAhead = FMath::Max(SpanAhead, FVector::DotProduct(Corner, Forward));
            }
        }
        // A planned corner inside the blocker's reach (a navmesh corner hugging a dynamic prop's edge) cannot be walked to:
        // the walk goes on to the next one instead.
        if (Inflated.bIsValid && Inflated.IsInside(FVector2D(Path[Index])) && Path.IsValidIndex(Index + 1))
        {
            Path.RemoveAt(Index);
            TryBlockerDetour(Path, Index, Body);
            return true;
        }
        // The route resumes a few radii past the prop, and past its far side when that is nearer than the waypoint.
        const double Advance = FMath::Min(Distance, FMath::Max(Blocker.Distance + Radius * 4., SpanAhead + Radius * 2.));
        const FVector Rejoin = Foot + Forward * Advance;
        // The departure leg starts in contact and takes the thinner capsule; every later leg must fit the body's whole width
        // (keeping the same lift off the floor, which the floor traces below follow).
        const FCollisionShape Whole = FCollisionShape::MakeCapsule(float(Radius), Shape.GetCapsuleHalfHeight());
        const auto Clear = [&](const FVector& Start, const FVector& End, bool bDeparture)
        {
            FHitResult Hit;
            if (LDNativeGround::Sweep(*World, Hit, Start + Height, End + Height, bDeparture ? Shape : Whole, Query)) { return false; }
            const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector::Dist2D(Start, End) / Radius));
            for (int32 Step = 1; Step <= Steps; ++Step)
            {
                const FVector Location = FMath::Lerp(Start, End, double(Step) / Steps);
                FHitResult Support;
                if (!TraceLocalFloor(*Registry, Location, Move->MaxStepHeight, Support)) { return false; }
            }
            return true;
        };

        // Try short, swept paths on either side of the prop. The original route resumes beyond it. A body wedged between two
        // blockers first backs off them.
        // The fixed widths step round a small prop; a long one (a vehicle met side-on) is passed beyond its own end.
        const double PastLeft = (SpanLeft + Radius * 1.5) / Radius, PastRight = (SpanRight + Radius * 1.5) / Radius;
        for (const double Back : {.25, 2.})
        for (const double Width : {1.5, 2.5, 3.5, -1.})
        {
            for (const double Side : {-1., 1.})
            {
                const double Wide = Width > 0. ? Width : (Side > 0. ? PastLeft : PastRight);
                if (Width < 0. && Wide <= 3.5) { continue; }
                const FVector Offset = Left * (Side * Radius * Wide);
                const FVector Entry = Foot + Offset - Forward * (Radius * Back);
                const FVector Exit = Rejoin + Offset;
                if (Clear(Foot, Entry, true) && Clear(Entry, Exit, false) && Clear(Exit, Rejoin, false))
                {
                    const FVector Detour[] = {Foot, Entry, Exit, Rejoin};
                    Path.Insert(Detour, UE_ARRAY_COUNT(Detour), Index);
                    ++Index;
                    return true;
                }
            }
        }
        return false;
    }

    bool FindTerrainExit(const ULDMapRegistry& Registry, const ACharacter& Body, const FVector& Goal,
        FName Surface, FLDLegalGround& Exit)
    {
        const auto* Move = Body.GetCharacterMovement();
        const auto* Capsule = Body.GetCapsuleComponent();
        if (!Move || !Capsule || !Move->IsMovingOnGround() || !Move->CurrentFloor.IsWalkableFloor()) { return false; }
        const FHitResult& Floor = Move->CurrentFloor.HitResult;
        const auto* Support = Floor.GetComponent();
        if (!Support || !LDNativeGround::IsSupport(*Support)) { return false; }

        UWorld& World = *Body.GetWorld();
        auto* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
        const auto* Data = Nav ? Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate) : nullptr;
        if (!Data) { return false; }
        const FVector Foot = Body.GetNavAgentLocation();
        const FVector Centre = Body.GetActorLocation();
        const FCollisionShape Shape = Capsule->GetCollisionShape();
        const double Radius = Shape.GetCapsuleRadius();
        FCollisionQueryParams Query = LDNativeGround::SharedQuery(World);
        Query.AddIgnoredActor(&Body);
        FVector SweepStart = Centre;
        FCollisionShape Departure = Shape;
        if (LDNativeGround::Overlaps(World, Centre, Shape, Query))
        {
            // CMC uses a shortened capsule for its floor sweep. A bevel under the capsule's outer rim can
            // touch the full shape even while the character is grounded. Check clearance just above that contact.
            SweepStart.Z += UCharacterMovementComponent::MAX_FLOOR_DIST * 2.;
            FCollisionQueryParams LiftQuery = Query;
            LiftQuery.AddIgnoredComponent(Support);
            FHitResult Hit;
            if (LDNativeGround::Sweep(World, Hit, Centre, SweepStart, Shape, LiftQuery)
                || LDNativeGround::Overlaps(World, SweepStart, Shape, Query))
            {
                // P1-A: pressed a fraction of a centimetre into a wall or prop (the native movement's contact), the body
                // starts its walk-off a contact skin thinner, as the detour's sweeps do; deeper inside, it has no exit.
                const FCollisionShape Thin = FCollisionShape::MakeCapsule(float(FMath::Max(1., Radius - DetourContactSkinCm)),
                    float(FMath::Max(1., Shape.GetCapsuleHalfHeight() - DetourContactSkinCm)));
                if (LDNativeGround::Overlaps(World, Centre, Thin, Query)) { return false; }
                SweepStart = Centre;
                Departure = Thin;
            }
        }

        FVector Away = (Centre - Floor.ImpactPoint).GetSafeNormal2D();
        if (Away.IsNearlyZero()) { Away = (Goal - Foot).GetSafeNormal2D(); }
        if (Away.IsNearlyZero()) { Away = FVector::ForwardVector; }
        for (const double Reach : {1.5, 2.5, 3.5})
        {
            for (const double Angle : {0., 45., -45., 90., -90., 135., -135., 180.})
            {
                const FVector Offset = Away.RotateAngleAxis(Angle, FVector::UpVector) * (Radius * Reach);
                const FVector Across = SweepStart + Offset;
                FHitResult Hit;
                if (LDNativeGround::Sweep(World, Hit, SweepStart, Across, Departure, Query)) { continue; }

                FHitResult Ground;
                FLDLegalGround Landing;
                ELDWorldQueryFailure Failure;
                FString Error;
                FVector OnMesh;
                if (!TraceLocalFloor(Registry, Foot + Offset, Move->MaxStepHeight, Ground)
                    || !VerticalNavPoint(*Data, Ground.ImpactPoint, Move->MaxStepHeight, OnMesh)
                    || !Registry.QueryGround(Registry.Revision(), Ground.ImpactPoint, Shape, Surface, Landing, Failure, Error)) { continue; }
                const FVector Standing = LDSpawnPlacement::StandingOrigin(Landing);
                if (Standing.Z > Across.Z + UCharacterMovementComponent::MAX_FLOOR_DIST
                    || LDNativeGround::Sweep(World, Hit, Across, Standing, Shape, Query)) { continue; }

                // The real movement uses CMC and needs ground for the entire walk off the prop.
                const int32 Samples = FMath::CeilToInt(Offset.Size2D() / (Radius * .5));
                bool bContinuousGround = true;
                for (int32 Sample = 0; Sample < Samples; ++Sample)
                {
                    const FVector XY = Foot + Offset * (double(Sample) / Samples);
                    if (!TraceLocalFloor(Registry, XY, Move->MaxStepHeight, Ground))
                    { bContinuousGround = false; break; }
                }
                if (!bContinuousGround) { continue; }
                Exit = MoveTemp(Landing);
                return true;
            }
        }
        return false;
    }

    bool AtGoal(const ACharacter& Body, const FVector& Goal, double AcceptanceCm)
    {
        const auto* Movement=Body.GetCharacterMovement();
        return Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor()
            && !Movement->HasRootMotionSources()
            && FMath::Abs(Body.GetNavAgentLocation().Z-Goal.Z)<=Movement->MaxStepHeight+UCharacterMovementComponent::MAX_FLOOR_DIST
            && FVector::DistSquared2D(Body.GetNavAgentLocation(),Goal)<=FMath::Square(AcceptanceCm);
    }

    FVector2D SeparationVelocity(const FVector2D& Self, double Radius, uint32 SelfOrder, TConstArrayView<FSeparationBody> Others,
        double CapCmPerSec)
    {
        if (!(CapCmPerSec > 0.) || !(Radius > 0.)) { return FVector2D::ZeroVector; }
        FVector2D Sum = FVector2D::ZeroVector;
        for (const FSeparationBody& Other : Others)
        {
            const double Reach = Radius + Other.Radius;
            const FVector2D Delta = Self - Other.Centre;
            const double Apart = Delta.Size();
            const double Depth = Reach - Apart;
            if (!(Reach > 0.) || !(Depth > 0.)) { continue; }
            const FVector2D Direction = Apart > .5 ? Delta / Apart : FVector2D(SelfOrder < Other.Order ? 1. : -1., 0.);
            Sum += Direction * CapCmPerSec * FMath::Min(Depth / Reach, 1.) * (Other.bAnchored ? 1. : .5);
        }
        return Sum.SizeSquared() > CapCmPerSec * CapCmPerSec ? Sum.GetSafeNormal() * CapCmPerSec : Sum;
    }

    bool BlockedAtHeldGoal(const FVector2D& Foot, double Radius, const FVector2D& Goal, TConstArrayView<FBodyDisc> Others)
    {
        const auto Touch=[](const FVector2D& A, double RA, const FBodyDisc& B)
        { return FVector2D::DistSquared(A,B.Foot)<=FMath::Square(RA+B.Radius+WaypointToleranceCm); };
        TArray<bool> Holds;
        Holds.Init(false,Others.Num());
        TArray<int32> Open;
        for (int32 I=0; I<Others.Num(); ++I)
        {
            if (FVector2D::DistSquared(Others[I].Foot,Goal)<FMath::Square(Others[I].Radius+Radius)) { Holds[I]=true; Open.Add(I); }
        }
        while (!Open.IsEmpty())
        {
            const int32 Holder=Open.Pop(EAllowShrinking::No);
            if (Touch(Foot,Radius,Others[Holder])) { return true; }
            for (int32 I=0; I<Others.Num(); ++I)
            {
                if (!Holds[I] && Touch(Others[Holder].Foot,Others[Holder].Radius,Others[I])) { Holds[I]=true; Open.Add(I); }
            }
        }
        return false;
    }

    bool BlockedAtHeldGoal(const ACharacter& Body, const FVector& Goal)
    {
        const auto* Movement=Body.GetCharacterMovement();
        const auto* World=Body.GetWorld();
        if (!World || !Movement->IsMovingOnGround() || Movement->HasRootMotionSources()
            || FMath::Abs(Body.GetNavAgentLocation().Z-Goal.Z)>Movement->MaxStepHeight+UCharacterMovementComponent::MAX_FLOOR_DIST) { return false; }
        TArray<FBodyDisc> Others;
        for (TActorIterator<ACharacter> It(World); It; ++It)
        {
            const auto* Capsule=It->GetCapsuleComponent();
            if (*It==&Body || !IsValid(*It) || !Capsule || !Capsule->IsCollisionEnabled()
                || Capsule->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block) { continue; }
            const FVector Other=It->GetNavAgentLocation();
            Others.Add({FVector2D(Other.X,Other.Y),Capsule->GetScaledCapsuleRadius()});
        }
        const FVector Foot=Body.GetNavAgentLocation();
        return BlockedAtHeldGoal(FVector2D(Foot.X,Foot.Y),Body.GetCapsuleComponent()->GetScaledCapsuleRadius(),
            FVector2D(Goal.X,Goal.Y),Others);
    }

    // #97: the registered terrain's standing height at an XY (ground, plateau or ramp), where a foot there rests.
    FVector TerrainFoot(const ULDMapRegistry& Registry, double X, double Y)
    {
        FVector Walkable = FVector::ZeroVector;
        if (Registry.ResolveWalkableGround(FVector2D(X, Y), Walkable))
        {
            return Walkable;
        }
        double Z = 0;
        FVector Normal;
        Registry.GetTerrain().Ground(FVector2D(X, Y), Z, Normal);
        return FVector(X, Y, FMath::IsFinite(Z) ? Z : 0.);
    }

    bool VerticalNavPoint(const ANavigationData& Data, const FVector& Foot, double HeightToleranceCm, FVector& Out)
    {
        const auto* Recast=Cast<ARecastNavMesh>(&Data);
        if (!Recast || !FMath::IsFinite(HeightToleranceCm) || HeightToleranceCm<=0) { return false; }
        TArray<FNavLocation> Layers;
        if (!Recast->ProjectPointMulti(Foot,Layers,FVector(.01,.01,HeightToleranceCm),
            Foot.Z-HeightToleranceCm,Foot.Z+HeightToleranceCm)) { return false; }
        double Best=HeightToleranceCm+1.;bool bFound=false;
        for (const auto& Layer:Layers)
        {
            const double Height=FMath::Abs(Layer.Location.Z-Foot.Z);
            if (FVector::DistSquared2D(Layer.Location,Foot)<=UE_KINDA_SMALL_NUMBER
                && Height<=HeightToleranceCm && Height<Best)
            { Out=FVector(Foot.X,Foot.Y,Layer.Location.Z);Best=Height;bFound=true; }
        }
        return bFound;
    }

    bool SameLayerNavPoint(const ANavigationData& Data, const FVector& Foot, double ReachCm, double StepCm, FVector& Out)
    {
        FNavLocation OnMesh;
        if (!(ReachCm > 0) || !(StepCm > 0) || !Data.ProjectPoint(Foot, OnMesh, FVector(ReachCm, ReachCm, StepCm))
            || FVector::DistSquared2D(OnMesh.Location, Foot) > FMath::Square(ReachCm) || FMath::Abs(OnMesh.Location.Z - Foot.Z) > StepCm)
        {
            return false;
        }
        Out = OnMesh.Location;
        return true;
    }

    bool PlanStart(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FCollisionShape& Capsule,
        FLDLegalGround& Out, ELDWorldQueryFailure& Failure, FString& Error)
    {
        UWorld* World=Registry.GetWorld();
        auto* Nav=World?FNavigationSystem::GetCurrent<UNavigationSystemV1>(World):nullptr;
        const ANavigationData* Data=Nav?Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate):nullptr;
        const double Reach=Capsule.GetCapsuleRadius()*2.;
        const double StepHeight=GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
        FVector NavPoint;
        FHitResult Support;
        if (!Data || VerticalNavPoint(*Data,BodyGround.SurfaceCm,StepHeight,NavPoint)
            || !SameLayerNavPoint(*Data,BodyGround.SurfaceCm,Reach,StepHeight,NavPoint)
            || !TraceLocalFloor(Registry,NavPoint,StepHeight,Support))
        {
            Out=BodyGround;
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        }
        // Use the support next to this body on the selected navigation layer.
        FLDLegalGround Snapped;
        ELDWorldQueryFailure SnapFailure=ELDWorldQueryFailure::None;
        FString SnapError;
        if (Registry.QueryGround(Registry.Revision(),Support.ImpactPoint,Capsule,BodyGround.SurfaceId,Snapped,SnapFailure,SnapError))
        {
            Out=Snapped;
            Failure=ELDWorldQueryFailure::None;
            Error.Reset();
            return true;
        }
        Out=BodyGround;
        Failure=ELDWorldQueryFailure::None;
        Error.Reset();
        return true;
    }

    // The navmesh point nearest an XY. Detour ranks only the first 128 polygons a query box gathers, in tile order, so a
    // map-wide box over a forest-cut navmesh answers with an arbitrary far point. The box grows from the body's width
    // instead; once one finds the navmesh, a last box as wide as that distance keeps any nearer point just past its edge.
    bool NearestNavPoint(UNavigationSystemV1& Nav, const ANavigationData& Data, const FVector& At, double Limit, double HalfHeight,
        FNavLocation& Out)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDNearestNavPoint);
        for (double Half=FMath::Min(Limit,100.);; Half=FMath::Min(Limit,Half*2))
        {
            if (Nav.ProjectPointToNavigation(At,Out,FVector(Half,Half,HalfHeight),&Data))
            {
                const double Found=FVector::Dist2D(At,Out.Location);
                FNavLocation Nearer;
                if (Found>Half && Nav.ProjectPointToNavigation(At,Nearer,FVector(Found,Found,HalfHeight),&Data)
                    && FVector::Dist2D(At,Nearer.Location)<Found) { Out=Nearer; }
                return true;
            }
            if (Half>=Limit) { return false; }
        }
    }

    bool ProjectableGoalFailure(ELDWorldQueryFailure Failure)
    {
        // Only a clicked point that is not itself a legal, reachable stand: never a stale/missing world or a bad request.
        return Failure==ELDWorldQueryFailure::Blocked || Failure==ELDWorldQueryFailure::NotGrounded
            || Failure==ELDWorldQueryFailure::WrongSurface || Failure==ELDWorldQueryFailure::Unreachable
            || Failure==ELDWorldQueryFailure::IncompletePath || Failure==ELDWorldQueryFailure::SearchLimit;
    }

    bool ShoreAnchor(const ANavigationData& Data, const FVector& NavFrom, const FVector& Toward, FVector& Out)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDShoreAnchor);
        const auto* Recast = Cast<ARecastNavMesh>(&Data);
        if (!Recast || NavFrom.ContainsNaN() || Toward.ContainsNaN()) { return false; }
        const FVector Span(Toward.X - NavFrom.X, Toward.Y - NavFrom.Y, 0.);
        const double Total = Span.Size2D();
        if (Total < 1.) { Out = NavFrom; return true; }
        // Detour keeps at most MAX_PATH_CORRIDOR_POLYS polygons of a ray's corridor, so the ray goes in legs along the same
        // line, each from the navmesh point the last one reached; a leg whose corridor still overflows is halved.
        FVector From = NavFrom;
        double Done = 0., Leg = 2000.;
        for (int32 Guard = 0; Guard < 64; ++Guard)
        {
            const double Next = FMath::Min(Total, Done + Leg);
            const FVector To = NavFrom + Span * (Next / Total);
            ARecastNavMesh::FRaycastResult Result;
            FVector Hit;
            ARecastNavMesh::NavMeshRaycast(Recast, From, FVector(To.X, To.Y, From.Z), Hit, Recast->GetDefaultQueryFilter(), nullptr, Result);
            const NavNodeRef Last = Result.GetLastNodeRef();
            if (Last == INVALID_NAVNODEREF) { return false; }
            if (Result.CorridorPolysCount >= Result.GetMaxCorridorSize())
            {
                if (Leg <= 50.) { return false; }
                Leg *= .5;
                continue;
            }
            // The ray's hit (or the leg's end) lies on the last polygon in plan; that polygon gives its height.
            if (Result.HasHit() || Next >= Total) { return Recast->GetClosestPointOnPoly(Last, Hit, Out); }
            if (!Recast->GetClosestPointOnPoly(Last, Hit, From)) { return false; }
            Done = Next;
        }
        return false;
    }

    bool ProjectGroundGoal(const ULDMapRegistry& Registry, const FLDLegalGround& From, const FVector& Clicked, FName SurfaceId,
        const FCollisionShape& Capsule, FLDCompletePath& OutPath, FLDLegalGround& Out,
        ELDWorldQueryFailure& Failure, FString& Error)
    {
        // Each fallback candidate costs a synchronous path query; the hover cursor probe reaches this too.
        TRACE_CPUPROFILER_EVENT_SCOPE(LDProjectGroundGoal);
        UWorld* World=Registry.GetWorld();
        auto* Nav=World?FNavigationSystem::GetCurrent<UNavigationSystemV1>(World):nullptr;
        const ANavigationData* Data=Nav?Nav->GetDefaultNavDataInstance(FNavigationSystem::DontCreate):nullptr;
        const auto* Layout=Registry.GetGeometry();
        FVector Min, Max;
        if (!Data || !Layout || Layout->Surfaces.IsEmpty() || Clicked.ContainsNaN()
            || !Layout->Surfaces[0].MinCm.ToVector(Min,Error) || !Layout->Surfaces[0].MaxCm.ToVector(Max,Error))
        {
            Failure=ELDWorldQueryFailure::MissingNavigation;
            Error=TEXT("MissingNavigation: no navigation data to project the destination onto.");
            return false;
        }
        // A blocked ground click stays on that walkable layer. The world-high trace only resolves requests
        // that contain no nearby floor, such as a click on the face of a building.
        const double StepHeight=GetDefault<ALDCharacter>()->GetCharacterMovement()->MaxStepHeight;
        FHitResult ClickFloor;
        const bool bClickedFloor = TraceLocalFloor(Registry,Clicked,StepHeight,ClickFloor);
        const FVector Flat = bClickedFloor ? ClickFloor.ImpactPoint : TerrainFoot(Registry,Clicked.X,Clicked.Y);
        const double Reach=FMath::Max(Max.X-Min.X,Max.Y-Min.Y);
        FVector NavFrom = From.SurfaceCm;
        VerticalNavPoint(*Data,From.SurfaceCm,StepHeight,NavFrom);
        // P1-A two anchors: the nearest (the navmesh point nearest the click on its own layer) and the shore anchor (where the
        // walk from the body toward the click leaves its navmesh, or the navmesh over or under the click).
        FNavLocation OnMesh;
        const bool bNear=NearestNavPoint(*Nav,*Data,Flat,Reach,StepHeight,OnMesh);
        FVector Shore=FVector::ZeroVector;
        const bool bShore=ShoreAnchor(*Data,NavFrom,Flat,Shore);
        if (!bNear && !bShore)
        {
            Failure=ELDWorldQueryFailure::Unreachable;
            Error=TEXT("Unreachable: no navmesh point near the clicked destination.");
            return false;
        }

        TArray<FVector> Candidates;
        if (bNear)
        {
            FPathFindingQuery ReachableQuery(&Registry,*Data,NavFrom,OnMesh.Location);
            ReachableQuery.SetAllowPartialPaths(true);
            const FPathFindingResult Reachable=Nav->FindPathSync(Data->GetConfig(),ReachableQuery);
            if ((!Reachable.IsSuccessful() && !Reachable.IsPartial()) || !Reachable.Path.IsValid()
                || Reachable.Path->GetPathPoints().IsEmpty())
            {
                if (!bShore)
                {
                    Failure=ELDWorldQueryFailure::Unreachable;
                    Error=TEXT("Unreachable: no reachable route to a navmesh destination.");
                    return false;
                }
            }
            else if (Reachable.Path->IsPartial())
            {
                for (const FNavPathPoint& Point : Reachable.Path->GetPathPoints()) { Candidates.Add(Point.Location); }
                Candidates.Sort([&Flat](const FVector& A, const FVector& B)
                {
                    return FVector::DistSquared2D(A,Flat)<FVector::DistSquared2D(B,Flat);
                });
            }
            else { Candidates.Add(OnMesh.Location); }
        }
        if (bShore)
        {
            // A click with no navmesh on its own layer (the sea, ground far below a pier) takes the shore anchor. Otherwise it
            // goes first unless the nearest anchor is more than ShoreAnchorSlackCm nearer the click (in 3D, so the navmesh of
            // another level over the click does not win on plan distance).
            const bool bShoreFirst=!bNear || FVector::Dist(Shore,Flat)<=FVector::Dist(OnMesh.Location,Flat)+ShoreAnchorSlackCm;
            Candidates.Insert(Shore,bShoreFirst?0:Candidates.Num());
        }

        const auto TryCandidate = [&](const FVector& Target) -> bool
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDProjectGoalCandidate);
            FVector NavPoint;
            FHitResult Ground;
            if (!SameLayerNavPoint(*Data,Target,4.,StepHeight,NavPoint)
                || !TraceLocalFloor(Registry,NavPoint,StepHeight,Ground)
                || !Registry.QueryGround(Registry.Revision(),Ground.ImpactPoint,Capsule,SurfaceId,Out,Failure,Error))
            {
                return false;
            }
            return Registry.QueryCompletePath(Registry.Revision(),From,Out,Capsule,OutPath,Failure,Error);
        };

        // A partial path is confined to the start's connected navmesh. Try its closest points to the click first;
        // each candidate must still pass the same legal-ground and complete-route checks as an ordinary destination.
        for (const FVector& Base : Candidates)
        {
            if (TryCandidate(Base)) { return true; }
            const FVector Inward=(Base-Flat).GetSafeNormal2D();
            if (!Inward.IsNearlyZero())
            {
                for (const double Step : { 2., 5., 10., 18., 28., 45. })
                {
                    if (TryCandidate(Base+Inward*Step)) { return true; }
                }
            }
            // Corner/border and unbaked-obstacle fallback: search outward toward From first, then radial rings, up to building scale.
            const FVector TowardStart=(From.SurfaceCm-Base).GetSafeNormal2D();
            const double DistToStart=FVector::Dist2D(From.SurfaceCm,Base);
            const FVector RefDir=!Inward.IsNearlyZero() ? Inward : (!TowardStart.IsNearlyZero() ? TowardStart : FVector(1.,0.,0.));
            if (!TowardStart.IsNearlyZero())
            {
                for (double BackStep=60.; BackStep<=FMath::Min(DistToStart,800.); BackStep+=40.)
                {
                    if (TryCandidate(Base+TowardStart*BackStep)) { return true; }
                }
            }
            TArray<FVector,TInlineAllocator<8>> Directions;
            for (int32 DirIdx=0; DirIdx<8; ++DirIdx)
            {
                const double Angle=UE_DOUBLE_TWO_PI*double(DirIdx)/8.;
                Directions.Add(FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.));
            }
            Directions.Sort([&RefDir](const FVector& A, const FVector& B)
            {
                return FVector::DotProduct(A,RefDir)>FVector::DotProduct(B,RefDir);
            });
            for (const double Step : { 12., 25., 45., 90., 145., 220., 340., 500., 700. })
            {
                for (const FVector& Dir : Directions)
                {
                    if (TryCandidate(Base+Dir*Step)) { return true; }
                }
            }
        }
        Failure=ELDWorldQueryFailure::Unreachable;
        Error=TEXT("Unreachable: no legal navmesh destination has a complete route from the current body.");
        return false;
    }

    bool PlanRoute(const ULDMapRegistry& Registry, const FLDLegalGround& BodyGround, const FVector& Goal, FName SurfaceId,
        EGoal GoalKind, const FCollisionShape& Capsule, FLDCompletePath& OutPath, FLDLegalGround& OutGoal,
        ELDWorldQueryFailure& Failure, FString& Error)
    {
        FLDLegalGround From, GoalGround;
        if (!PlanStart(Registry,BodyGround,Capsule,From,Failure,Error)) { return false; }
        if (GoalKind==EGoal::Body)
        {
            return Registry.QueryGround(Registry.Revision(),Goal,Capsule,SurfaceId,GoalGround,Failure,Error)
                && PlanStart(Registry,GoalGround,Capsule,OutGoal,Failure,Error)
                && Registry.QueryCompletePath(Registry.Revision(),From,OutGoal,Capsule,OutPath,Failure,Error);
        }
        if (Registry.QueryGround(Registry.Revision(),Goal,Capsule,SurfaceId,GoalGround,Failure,Error)
            && Registry.QueryCompletePath(Registry.Revision(),From,GoalGround,Capsule,OutPath,Failure,Error))
        {
            OutGoal=GoalGround;
            return true;
        }
        if (!ProjectableGoalFailure(Failure)) { return false; }
        const FString Strict=Error;
        if (!ProjectGroundGoal(Registry,From,Goal,SurfaceId,Capsule,OutPath,GoalGround,Failure,Error))
        {
            Error=TEXT("Destination projection failed (")+Error+TEXT("); clicked point: ")+Strict;
            return false;
        }
        OutGoal=GoalGround;
        return true;
    }
}
