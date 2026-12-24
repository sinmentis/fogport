#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDMechanicFeel.h"
#include "Core/LDLog.h"
#include "GameFramework/Character.h"
#include "GameFramework/RootMotionSource.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDPathSteering.h"
#include "Framework/LDGameMode.h"
#include "Framework/LDGameState.h"
#include "Character/LDCharacter.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Misc/ScopeExit.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDRuleset.h"
#include "World/LDBrawlArena.h"
#include "Region/LDMapRegistry.h"
#include "Combat/LDGroundLanding.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "EngineUtils.h"

namespace LDCharacterMovementDetail
{
    bool IsDemoMovement(const UWorld* World)
    { return LDDemoEntry::IsWorldMap(World); }

    const FName DashSourceName(TEXT("LDDemoDash"));

    // LDBodyNear's list of one authority step: every body's capsule where it stood when listed, in plan cells; a body whose
    // capsule moves afterwards (its TransformUpdated, which every transform change of a registered capsule broadcasts once
    // no scoped movement defers it) or changes shape is marked live and read where it stands at each query.
    struct FBodyList
    {
        const UWorld* World = nullptr;
        uint64 Step = 0;
        uint64 Frame = 0;
        uint64 Id = 0;
        struct FEntry
        {
            TWeakObjectPtr<const UCapsuleComponent> Capsule;
            bool bLive = false;
        };
        TArray<FEntry> Entries;
        TMap<FIntPoint, TArray<int32, TInlineAllocator<4>>> Cells;
        TArray<int32> Live;
        // The widest listed capsule's radius when listed (a listed, unmoved capsule keeps its shape: a reshape marks it live).
        double MaxRadius = 0.;
    };
    constexpr double BodyCellCm = 256.;

    FBodyList& BodyList()
    {
        static FBodyList List;
        return List;
    }

    FIntPoint BodyCell(double X, double Y)
    { return FIntPoint(FMath::FloorToInt32(X / BodyCellCm), FMath::FloorToInt32(Y / BodyCellCm)); }

    void MarkBodyLive(int32 Slot, uint64 Id)
    {
        FBodyList& List = BodyList();
        if (Id == 0 || List.Id != Id || !List.Entries.IsValidIndex(Slot) || List.Entries[Slot].bLive) { return; }
        List.Entries[Slot].bLive = true;
        List.Live.Add(Slot);
    }

    void ListBodies(FBodyList& List, const UWorld& World)
    {
        List.Entries.Reset();
        List.Cells.Reset();
        List.Live.Reset();
        List.MaxRadius = 0.;
        ++List.Id;
        for (TActorIterator<ALDCharacter> It(const_cast<UWorld*>(&World)); It; ++It)
        {
            const UCapsuleComponent* Capsule = It->GetCapsuleComponent();
            if (!Capsule) { continue; }
            const int32 Slot = List.Entries.Num();
            FBodyList::FEntry& Entry = List.Entries.AddDefaulted_GetRef();
            Entry.Capsule = Capsule;
            auto* Movement = Cast<ULDCharacterMovementComponent>(It->GetCharacterMovement());
            // Only a registered capsule broadcasts its moves, and one inside a scoped movement broadcasts at its end: either
            // is read live, as is a body without the Lockdown movement to watch it.
            if (!Movement || !Capsule->IsRegistered() || Capsule->IsDeferringMovementUpdates())
            {
                Entry.bLive = true;
                List.Live.Add(Slot);
                continue;
            }
            UCapsuleComponent* Watched = const_cast<UCapsuleComponent*>(Capsule);
            if (Movement->WatchedCapsule.Get() != Watched)
            {
                if (USceneComponent* Old = Movement->WatchedCapsule.Get()) { Old->TransformUpdated.Remove(Movement->WatchedCapsuleHandle); }
                Movement->WatchedCapsuleHandle = Watched->TransformUpdated.AddUObject(Movement, &ULDCharacterMovementComponent::NoteBodyMoved);
                Movement->WatchedCapsule = Watched;
            }
            Movement->BodyListSlot = Slot;
            Movement->BodyListId = List.Id;
            const FVector At = Capsule->GetComponentLocation();
            List.Cells.FindOrAdd(BodyCell(At.X, At.Y)).Add(Slot);
            List.MaxRadius = FMath::Max(List.MaxRadius, double(Capsule->GetScaledCapsuleRadius()));
        }
    }
}

bool LDBodyNear::AnyBodyNear(const UCharacterMovementComponent& Movement, uint64 StepSerial)
{
    using namespace LDCharacterMovementDetail;
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_BodyNear);
    check(IsInGameThread());
    FBodyList& List = BodyList();
    const UWorld* World = Movement.GetWorld();
    const ACharacter* Self = Movement.GetCharacterOwner();
    const UCapsuleComponent* Own = Self ? Self->GetCapsuleComponent() : nullptr;
    if (!World || !Own) { return true; }
    if (List.World != World || List.Step != StepSerial || List.Frame != GFrameCounter)
    {
        List.World = World;
        List.Step = StepSerial;
        List.Frame = GFrameCounter;
        ListBodies(List, *World);
    }
    // Margin beyond the query's own inflation (1 cm) and any collision skin.
    constexpr double MarginCm = 5.;
    const FVector Centre = Own->GetComponentLocation();
    const double Radius = Own->GetScaledCapsuleRadius() + 1. + MarginCm, Half = Own->GetScaledCapsuleHalfHeight() + MarginCm;
    const auto Near = [&](const FBodyList::FEntry& Entry)
    {
        const UCapsuleComponent* Other = Entry.Capsule.Get();
        if (!Other || Other == Own) { return false; }
        const FVector At = Other->GetComponentLocation();
        const double Reach = Radius + Other->GetScaledCapsuleRadius();
        return FMath::Abs(At.Z - Centre.Z) < Half + Other->GetScaledCapsuleHalfHeight()
            && FVector::DistSquared2D(At, Centre) < Reach * Reach;
    };
    // An unmoved capsule within reach stands within Reach of the centre along each axis, so in one of these cells.
    const double Reach = Radius + List.MaxRadius;
    const FIntPoint Low = BodyCell(Centre.X - Reach, Centre.Y - Reach), High = BodyCell(Centre.X + Reach, Centre.Y + Reach);
    for (int32 X = Low.X; X <= High.X; ++X)
    {
        for (int32 Y = Low.Y; Y <= High.Y; ++Y)
        {
            const TArray<int32, TInlineAllocator<4>>* Cell = List.Cells.Find(FIntPoint(X, Y));
            if (!Cell) { continue; }
            for (const int32 Slot : *Cell)
            {
                const FBodyList::FEntry& Entry = List.Entries[Slot];
                if (!Entry.bLive && Near(Entry)) { return true; }
            }
        }
    }
    for (const int32 Slot : List.Live)
    {
        if (Near(List.Entries[Slot])) { return true; }
    }
    return false;
}

void ULDCharacterMovementComponent::NoteBodyMoved(USceneComponent*, EUpdateTransformFlags, ETeleportType)
{
    if (BodyListId != 0) { LDCharacterMovementDetail::MarkBodyLive(BodyListSlot, BodyListId); }
}

double LDDashCurve::EaseOutCubic(double NormalizedTime)
{
    const double Clamped=FMath::Clamp(NormalizedTime,0.,1.);
    const double Inv=1.-Clamped;
    return 1.-Inv*Inv*Inv;
}

double LDDashCurve::BlendedProgress(double NormalizedTime, double StartRatio)
{
    const double T=FMath::Clamp(NormalizedTime,0.,1.);
    const double K=FMath::Clamp(StartRatio,0.,1.);
    // p(0)=0, p'(0)=3K, p(1)=1, p'(1)=0; p' = (1-t)(6t+3K-9Kt) >= 0 for K in [0, 1].
    return T*T*(3.-2.*T)+3.*K*T*(1.-T)*(1.-T);
}

double LDDashCurve::ReleaseFraction(double DistanceCm, double DurationSeconds, double MoveSpeedCmPerSec)
{
    if (!FMath::IsFinite(DistanceCm) || !FMath::IsFinite(DurationSeconds) || !FMath::IsFinite(MoveSpeedCmPerSec)
        || DistanceCm<=0 || DurationSeconds<=0 || MoveSpeedCmPerSec<=0) { return 1.; }
    // EaseOutCubic's speed is 3 (1 - t)^2 times the mean (DistanceCm / DurationSeconds); it falls to the walking speed at t.
    const double Share=MoveSpeedCmPerSec*DurationSeconds/(3.*DistanceCm);
    if (Share>=1.) { return 1.; }
    return FMath::Clamp(1.-FMath::Sqrt(Share),MinReleaseFraction,1.);
}

namespace LDCharacterMovementDetail { static double GKnockEndSpeedRatio=LDDashCurve::DefaultKnockEndSpeedRatio; }
double LDDashCurve::KnockEndSpeedRatio() { return LDCharacterMovementDetail::GKnockEndSpeedRatio; }
void LDDashCurve::SetKnockEndSpeedRatio(double Ratio)
{
    if (FMath::IsFinite(Ratio)) { LDCharacterMovementDetail::GKnockEndSpeedRatio=FMath::Clamp(Ratio,0.,3.); }
}

double LDDashCurve::KnockProgress(double NormalizedTime, double StartRatio, double EndRatio)
{
    const double T=FMath::Clamp(NormalizedTime,0.,1.);
    // p(0)=0, p'(0)=A, p(1)=1, p'(1)=B: p=(A+B-2)t^3+(3-2A-B)t^2+At; p' is linear in A and >= 0 on [0, 1] at A=0 and A=3.
    const double A=3.*FMath::Clamp(StartRatio,0.,1.);
    const double B=FMath::Clamp(FMath::IsFinite(EndRatio) ? EndRatio : DefaultKnockEndSpeedRatio,0.,3.);
    return ((A+B-2.)*T+(3.-2.*A-B))*T*T+A*T;
}

double LDDashCurve::TimeAtProgress(double Share, double StartRatio, bool bHardStop, double EndRatio)
{
    const double Want=FMath::Clamp(Share,0.,1.);
    if (Want<=0.) { return 0.; }
    if (Want>=1.) { return 1.; }
    double Low=0., High=1.;
    for (int32 Step=0; Step<40; ++Step)
    {
        const double Mid=(Low+High)*.5;
        if ((bHardStop ? KnockProgress(Mid,StartRatio,EndRatio) : BlendedProgress(Mid,StartRatio))<Want) { Low=Mid; } else { High=Mid; }
    }
    return High;
}

bool FLDRootMotionSource_EaseOutDash::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
    if (!FRootMotionSource_ConstantForce::NetSerialize(Ar,Map,bOutSuccess)) { return false; }
    Ar << StartSpeedRatio;
    Ar << EndFraction;
    Ar << bHardStop;
    Ar << EndSpeedRatio;
    bOutSuccess=bOutSuccess && !Ar.IsError();
    return true;
}

FRootMotionSource* FLDRootMotionSource_EaseOutDash::Clone() const
{
    return new FLDRootMotionSource_EaseOutDash(*this);
}

void FLDRootMotionSource_EaseOutDash::PrepareRootMotion(
    float SimulationTime,
    float MovementTickTime,
    const ACharacter& Character,
    const UCharacterMovementComponent& MoveComponent)
{
    RootMotionParams.Clear();
    const double TotalSeconds=double(GetDuration());
    const double StartSec=double(GetTime());
    const double EndSec=StartSec+double(FMath::Max(0.f,SimulationTime));
    FVector Velocity=FVector::ZeroVector;
    if (TotalSeconds>UE_SMALL_NUMBER && MovementTickTime>UE_SMALL_NUMBER)
    {
        const double T0=FMath::Clamp(StartSec/TotalSeconds,0.,1.);
        const double T1=FMath::Clamp(EndSec/TotalSeconds,0.,1.);
        const FVector TotalDisplacement=Force*TotalSeconds;
        const FVector DeltaDisplacement=TotalDisplacement*(Progress(T1)-Progress(T0));
        Velocity=DeltaDisplacement/double(MovementTickTime);
    }
    RootMotionParams.Set(FTransform(Velocity));
    SetTime(GetTime()+SimulationTime);
}

UScriptStruct* FLDRootMotionSource_EaseOutDash::GetScriptStruct() const
{
    return FLDRootMotionSource_EaseOutDash::StaticStruct();
}

FString FLDRootMotionSource_EaseOutDash::ToSimpleString() const
{
    return FString::Printf(TEXT("[ID:%u]FLDRootMotionSource_EaseOutDash %s"),LocalID,*InstanceName.GetPlainNameString());
}

void ULDCharacterMovementComponent::OnClientCorrectionReceived(FNetworkPredictionData_Client_Character& ClientData,float TimeStamp,FVector NewLocation,FVector NewVelocity,FMovementBaseInterfaceData* NewBase,FName NewBaseBoneName,bool bHasBase,bool bBaseRelativePosition,uint8 ServerMovementMode,FVector ServerGravityDirection)
{
    ++CorrectionCount;
    if (UpdatedComponent)
    {
        if (!BeforeCorrection) { BeforeCorrection=UpdatedComponent->GetComponentLocation()+OwnerSmoothing.Offset; }
        // NewLocation is already rebased by CMC before this callback, including base-relative corrections.
        const FVector Predicted=ClientData.LastAckedMove.IsValid()
            ? ClientData.LastAckedMove->SavedLocation : UpdatedComponent->GetComponentLocation();
        LastCorrectionCm=FVector::Distance(Predicted,NewLocation);
        MaxCorrectionCm=FMath::Max(MaxCorrectionCm,LastCorrectionCm);
    }
    Super::OnClientCorrectionReceived(ClientData,TimeStamp,NewLocation,NewVelocity,NewBase,NewBaseBoneName,bHasBase,bBaseRelativePosition,ServerMovementMode,ServerGravityDirection);
}

void FLDOwnerCorrectionSmoothing::Reconcile(const FVector& OldPresented, const FVector& NewPosition, double MaxSmoothCm, double SnapCm)
{
    const FVector Difference=OldPresented-NewPosition;
    Offset=Difference.SizeSquared()>FMath::Square(SnapCm) ? FVector::ZeroVector : Difference.GetClampedToMaxSize(MaxSmoothCm);
}

void FLDOwnerCorrectionSmoothing::Advance(float DeltaSeconds, float SmoothSeconds)
{
    if (SmoothSeconds<=0) { Offset=FVector::ZeroVector; return; }
    Offset*=FMath::Exp(-FMath::Max(0.f,DeltaSeconds)/SmoothSeconds);
    if (Offset.IsNearlyZero(.01)) { Offset=FVector::ZeroVector; }
}

bool ULDCharacterMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
    const bool Replayed=Super::ClientUpdatePositionAfterServerUpdate();
    if (BeforeCorrection && UpdatedComponent)
    {
        const auto* Data=GetPredictionData_Client_Character();
        OwnerSmoothing.Reconcile(*BeforeCorrection,UpdatedComponent->GetComponentLocation(),
            Data->MaxSmoothNetUpdateDist,Data->NoSmoothNetUpdateDist);
        BeforeCorrection.Reset();
    }
    return Replayed;
}

void ULDCharacterMovementComponent::AdvanceOwnerPresentation(float DeltaSeconds)
{ OwnerSmoothing.Advance(DeltaSeconds,NetworkSimulatedSmoothLocationTime); }

namespace LDCharacterMovementDetail
{
    class FLDSavedMove : public FSavedMove_Character
    {
    public:
        using Super = FSavedMove_Character;
        FLDMoveIdentity Navigation;
        virtual void Clear() override { Super::Clear(); Navigation={}; }
        virtual bool CanCombineWith(const FSavedMovePtr& NewMove, ACharacter* Character, float MaxDelta) const override
        {
            return Navigation==static_cast<const FLDSavedMove*>(NewMove.Get())->Navigation
                && Super::CanCombineWith(NewMove, Character, MaxDelta);
        }
        virtual void SetMoveFor(ACharacter* Character, float Delta, const FVector& Accel, FNetworkPredictionData_Client_Character& Data) override
        {
            Super::SetMoveFor(Character, Delta, Accel, Data);
            if(const auto* PC=Cast<ALDPlayerController>(Character->GetController())){Navigation=PC->Navigation->PredictedIdentity();}
        }
    };
    class FLDClientPrediction : public FNetworkPredictionData_Client_Character
    {
    public:
        explicit FLDClientPrediction(const UCharacterMovementComponent& Movement) : FNetworkPredictionData_Client_Character(Movement) {}
        virtual FSavedMovePtr AllocateNewMove() override { return FSavedMovePtr(new FLDSavedMove()); }
    };
}

// No body jumps. CMC's apex substep refunds part of a falling slice after the fall velocity already opened it, which
// native capture cannot witness: a falling body never splits its slice at an apex.
ULDCharacterMovementComponent::ULDCharacterMovementComponent(){SetNetworkMoveDataContainer(NetworkMoves);MaxJumpApexAttemptsPerSimulation=0;}
void FLDNetworkMoveData::ClientFillNetworkMoveData(const FSavedMove_Character& Move,ENetworkMoveType Type)
{FCharacterNetworkMoveData::ClientFillNetworkMoveData(Move,Type);Navigation=static_cast<const LDCharacterMovementDetail::FLDSavedMove&>(Move).Navigation;}
bool FLDNetworkMoveData::Serialize(UCharacterMovementComponent& Movement,FArchive& Ar,UPackageMap* Map,ENetworkMoveType Type)
{
    const bool Valid=FCharacterNetworkMoveData::Serialize(Movement,Ar,Map,Type);
    Ar.SerializeIntPacked(Navigation.Match);Ar.SerializeIntPacked(Navigation.Life);
    Ar.SerializeIntPacked(Navigation.Order);Ar.SerializeIntPacked(Navigation.Epoch);
    return Valid&&!Ar.IsError();
}
void ULDCharacterMovementComponent::MoveAutonomous(float TimeStamp,float Delta,uint8 Flags,const FVector& Accel)
{
    if (CharacterOwner && CharacterOwner->HasAuthority() && LDCharacterMovementDetail::IsDemoMovement(GetWorld()))
    {
        ++SuppressedNetworkSimulationMoves;
        return;
    }
    FVector Applied=Accel;
    auto* PC=CharacterOwner?Cast<ALDPlayerController>(CharacterOwner->GetController()):nullptr;
    if(PC&&PC->Navigation->Enabled())
    {
        const auto* Data=static_cast<const FLDNetworkMoveData*>(GetCurrentNetworkMoveData());
        const bool Legal=Data&&(CharacterOwner->HasAuthority()?PC->Navigation->AuthorizesMove(Data->Navigation):Data->Navigation==PC->Navigation->PredictedIdentity());
        if(!Legal)
        {
            Applied=FVector::ZeroVector;
            if(!Accel.IsNearlyZero()){++PC->Navigation->RejectedMoves;}
            // Reject stale horizontal steering without resetting native gravity or committed root motion.
            if(IsFalling()){Velocity.X=Velocity.Y=0;}else if(!HasRootMotionSources()){StopMovementImmediately();}
        }
    }
    Super::MoveAutonomous(TimeStamp,Delta,Flags,Applied);
}

bool ULDCharacterMovementComponent::ForcePositionUpdate(float DeltaTime)
{
    // A late client is not a reason to integrate: only the match driver moves Demo bodies, so no update happened.
    if (CharacterOwner && CharacterOwner->HasAuthority() && LDCharacterMovementDetail::IsDemoMovement(GetWorld())) { return false; }
    return Super::ForcePositionUpdate(DeltaTime);
}

void ULDCharacterMovementComponent::PerformMovement(float DeltaSeconds)
{
    // Soft body collision (PO 2026-12-11): a body's own movement step (moves, floor and step-up sweeps) ignores other bodies;
    // a forced push keeps colliding with them (#198 F). Server and owning client run the same rule.
    UPrimitiveComponent* const Capsule=UpdatedPrimitive;
    const bool bSoft=Capsule && !(IsDashing()&&bKnockbackMotion) && Capsule->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block;
    // An idle camp member that provably sleeps this step never switches its pawn response (two physics filter updates).
    bool bSoftApplied=false;
    const auto ApplySoft=[&]()
    {
        if (bSoft && !bSoftApplied) { Capsule->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore); bSoftApplied=true; }
    };
    ON_SCOPE_EXIT { if (bSoftApplied && IsValid(Capsule)) { Capsule->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block); } };
    if (CharacterOwner && CharacterOwner->HasAuthority() && LDCharacterMovementDetail::IsDemoMovement(GetWorld()))
    {
        const auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
        if (!bAuthorityMovementRunning || bNativeIntegrationActive || !NativeWritePermit || !Mode
            || Mode->ValidateWritePermit(*NativeWritePermit,ELDCommitPhase::Motion)!=ELDCommitReject::None
            || Mode->ValidateMotionStep(Mode->GetAuthorityStep(),NativeBody)!=ELDCommitReject::None)
        {
            ++RejectedAuthorityMoves;
            UE_LOG(LogLDNav, Warning, TEXT("LD_DEMO_NATIVE_MOVE_REJECTED Native integration requires the current body step."));
            return;
        }
        TGuardValue<bool> NativeScope(bNativeIntegrationActive,true);
        TGuardValue<const FLDObjectiveView*> FenceScope(MovementFence, Mode->ArenaFenceFor(NativeBody));
        TGuardValue<const ALDBrawlArena*> HoldScope(RingHold,
            Mode->IsBrawlMode() ? ALDBrawlArena::HoldingAt(GetWorld(),GetActorFeetLocation()) : nullptr);
        const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
        const bool bSleepCandidate=bStationaryAuthorityInput && NativeBody.Victim.Kind==ELDVictimKind::CampMember && Registry
            && StationaryWorld==Registry->Revision() && StationaryBody==NativeBody;
        // No other body's capsule anywhere near this one: the separation below is zero without its overlap query.
        bool bSlept=false, bTriedSleep=false;
        if (bSleepCandidate && !LDBodyNear::AnyBodyNear(*this,Mode->GetAuthorityStep().StepSerial))
        {
            PendingSeparation=FVector::ZeroVector;
            AppliedSeparation=FVector::ZeroVector;
            TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_IdleSleep);
            // The same test the full path would run next (with the pawn response switched): a refusal is not retried.
            bSlept=TryAdvanceStationaryMovement(DeltaSeconds,bSoft);
            bTriedSleep=true;
        }
        if (!bSlept)
        {
            ApplySoft();
            PendingSeparation=BodySeparation(*Mode);
        }
        AppliedSeparation=FVector::ZeroVector;
        const bool CanSleep=!bTriedSleep && PendingSeparation.IsZero() && bSleepCandidate;
        if (bSlept || (CanSleep && TryAdvanceStationaryMovement(DeltaSeconds))) { ++AuthorityStationarySteps; }
        else
        {
            Super::PerformMovement(DeltaSeconds);
            // The separation moved this step only; the body's own velocity carries on.
            if (!AppliedSeparation.IsZero() && IsMovingOnGround())
            {
                Velocity-=AppliedSeparation;
                if (Acceleration.IsNearlyZero() && Velocity.SizeSquared2D()<1.) { Velocity=FVector::ZeroVector; }
            }
            RememberStationarySupport();
            if (Registry) { StationaryWorld=Registry->Revision(); }
            StationaryBody=NativeBody;
        }
        PendingSeparation=FVector::ZeroVector;
        AppliedSeparation=FVector::ZeroVector;
        ++AuthorityIntegrationCount;
        AuthorityIntegratedSeconds+=DeltaSeconds;
        return;
    }
    ApplySoft();
    // Predict only the owning contender's movement. Simulated proxies and network corrections take the server pose.
    const FLDObjectiveView* Fence = nullptr;
    const ALDBrawlArena* Hold = nullptr;
    if (CharacterOwner && CharacterOwner->GetLocalRole() == ROLE_AutonomousProxy && LDRuleset::OfWorld(GetWorld()) == ELDRuleset::Brawl)
    { Hold = ALDBrawlArena::HoldingAt(GetWorld(), GetActorFeetLocation()); }
    if (CharacterOwner && CharacterOwner->GetLocalRole() == ROLE_AutonomousProxy)
    {
        const auto* PC = Cast<ALDPlayerController>(CharacterOwner->GetController());
        const auto* State = GetWorld()->GetGameState<ALDGameState>();
        if (PC && PC->OwnerState.bActive && State && PC->OwnerState.Match == State->PublicMatch.Generation
            && (State->PublicMatch.Phase == ELDMatchPhase::Development || State->PublicMatch.Phase == ELDMatchPhase::CaptureOpen))
        { Fence = LDFieldPacing::FindArena(State->PublicMatch.Objectives, true); }
    }
    TGuardValue<const FLDObjectiveView*> FenceScope(MovementFence, Fence);
    TGuardValue<const ALDBrawlArena*> HoldScope(RingHold, Hold);
    Super::PerformMovement(DeltaSeconds);
    RememberStationarySupport();
}

namespace LDCharacterMovementDetail
{
    // Soft body collision: a body the separation does not move. A body its remote client predicts is never moved apart by
    // the authority (the other body takes the whole share), so its owner's prediction and the server agree; rooted, stunned
    // and acting bodies, and bodies in the air or under root motion (a dash, a push) stay put too.
    bool HoldsSeparation(const ALDCharacter& Body, const ALDCombatDirector& Combat)
    {
        const auto* Movement=Body.GetCharacterMovement();
        return Body.GetRemoteRole()==ROLE_AutonomousProxy
            || !Movement || !Movement->IsMovingOnGround() || Movement->HasRootMotionSources() || Combat.HoldsGround(Body);
    }
}

FVector ULDCharacterMovementComponent::BodySeparation(const ALDGameMode& Mode) const
{
    const auto* Self=Cast<ALDCharacter>(CharacterOwner);
    if (!Self || !Mode.Combat || !UpdatedPrimitive || LDCharacterMovementDetail::HoldsSeparation(*Self,*Mode.Combat)) { return FVector::ZeroVector; }
    const double Cap=Mode.Combat->BodySeparationCapCmPerSec();
    const auto* Capsule=Self->GetCapsuleComponent();
    if (!(Cap>0.) || !Capsule) { return FVector::ZeroVector; }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_BodySeparation);
    const double Radius=Capsule->GetScaledCapsuleRadius(), Half=Capsule->GetScaledCapsuleHalfHeight();
    const FVector Centre=UpdatedComponent->GetComponentLocation();
    TArray<FOverlapResult> Overlaps;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDBodySeparation),false,Self);
    GetWorld()->OverlapMultiByObjectType(Overlaps,Centre,FQuat::Identity,FCollisionObjectQueryParams(ECC_Pawn),
        FCollisionShape::MakeCapsule(float(Radius+1.),float(Half)),Query);
    TArray<LDPathSteering::FSeparationBody, TInlineAllocator<8>> Others;
    for (const FOverlapResult& Overlap : Overlaps)
    {
        const auto* Other=Cast<ALDCharacter>(Overlap.GetActor());
        const auto* OtherCapsule=Other?Other->GetCapsuleComponent():nullptr;
        if (!Other || Other==Self || !OtherCapsule || OtherCapsule!=Overlap.GetComponent()) { continue; }
        const FVector At=OtherCapsule->GetComponentLocation();
        // Bodies on different levels (one on a ledge above the other) do not touch.
        if (FMath::Abs(At.Z-Centre.Z)>=Half+OtherCapsule->GetScaledCapsuleHalfHeight()) { continue; }
        Others.Add({FVector2D(At.X,At.Y),OtherCapsule->GetScaledCapsuleRadius(),
            LDCharacterMovementDetail::HoldsSeparation(*Other,*Mode.Combat),Other->GetUniqueID()});
    }
    const FVector2D Push=LDPathSteering::SeparationVelocity(FVector2D(Centre.X,Centre.Y),Radius,Self->GetUniqueID(),Others,Cap);
    return FVector(Push.X,Push.Y,0.);
}

void ULDCharacterMovementComponent::CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration)
{
    // 路面结冰: less ground friction, so a turn keeps its old heading for a while and a release slides on.
    float BrakeScale=1.f, FrictionScale=1.f;
    if (!bFluid) { InertiaScales(BrakeScale,FrictionScale); }
    Super::CalcVelocity(DeltaTime,Friction*FrictionScale,bFluid,BrakingDeceleration);
    if (PendingSeparation.IsZero() || !bNativeIntegrationActive || !IsMovingOnGround()) { return; }
    Velocity+=PendingSeparation;
    AppliedSeparation+=PendingSeparation;
    PendingSeparation=FVector::ZeroVector;
}

bool ULDCharacterMovementComponent::CanWalkOffLedges() const
{
    return (AppliedSeparation.IsZero() || !Acceleration.IsNearlyZero()) && Super::CanWalkOffLedges();
}

void ULDCharacterMovementComponent::RememberStationarySupport()
{
    StationaryFloor=CurrentFloor.HitResult.GetComponent();
    if (StationaryFloor.IsValid()) { StationaryFloorTransform=StationaryFloor->GetComponentTransform(); }
    if (CharacterOwner)
    {
        const auto* Capsule=CharacterOwner->GetCapsuleComponent();
        StationaryCapsuleSize=FVector(Capsule->GetScaledCapsuleRadius(),Capsule->GetScaledCapsuleHalfHeight(),0);
    }
}

bool ULDCharacterMovementComponent::TryAdvanceStationaryMovement(float DeltaSeconds, bool bIgnoreBodies)
{
    const auto* Floor=StationaryFloor.Get();
    if (!HasValidData() || !UpdatedPrimitive || !Floor || MovementMode!=MOVE_Walking || !CurrentFloor.IsWalkableFloor()
        || CurrentFloor.HitResult.GetComponent()!=Floor || CurrentFloor.HitResult.bStartPenetrating
        || bForceNextFloorCheck || bJustTeleported || !Velocity.IsZero() || !Acceleration.IsZero()
        || !LastUpdateVelocity.IsZero() || !PendingImpulseToApply.IsZero() || !PendingForceToApply.IsZero()
        || !PendingLaunchVelocity.IsZero() || bHasRequestedVelocity || bForceMaxAccel
        || HasRootMotionSources() || HasAnimRootMotion() || CharacterOwner->IsPlayingRootMotion()
        || bWantsToCrouch || CharacterOwner->bIsCrouched || CharacterOwner->bPressedJump
        || bOrientRotationToMovement || bUseControllerDesiredRotation
        || CharacterOwner->OnCharacterMovementUpdated.IsBound()
        || !UpdatedComponent->IsQueryCollisionEnabled() || UpdatedComponent->IsSimulatingPhysics()
        || Floor->Mobility!=EComponentMobility::Static || !Floor->IsQueryCollisionEnabled()
        || Floor->GetCollisionResponseToChannel(UpdatedComponent->GetCollisionObjectType())!=ECR_Block
        || !Floor->GetComponentTransform().Equals(StationaryFloorTransform,0)
        || UpdatedComponent->GetComponentLocation()!=LastUpdateLocation
        || UpdatedComponent->GetComponentQuat()!=LastUpdateRotation)
    { return false; }
    const auto* Base=GetMovementBaseInterfaceData();
    const auto* Capsule=CharacterOwner->GetCapsuleComponent();
    const double FloorDistance=CurrentFloor.bLineTrace?CurrentFloor.LineDist:CurrentFloor.FloorDist;
    if (!Base || !Base->IsValid() || MovementBaseUtility::IsDynamicBase(Base)
        || Base->GetBodyInstanceOwner()!=Floor
        || StationaryCapsuleSize!=FVector(Capsule->GetScaledCapsuleRadius(),Capsule->GetScaledCapsuleHalfHeight(),0)
        || !FMath::IsFinite(FloorDistance) || FloorDistance<MIN_FLOOR_DIST || FloorDistance>MAX_FLOOR_DIST)
    { return false; }
    // Another body can finish a dash inside this capsule without setting this CMC's floor/teleport flags. Only movable
    // things can arrive: static collision exists only in the registered world, whose revision already wakes the body,
    // so the test skips the static scene (most of its cost for ~150 idle camp members a step).
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDStationaryPenetration),false,CharacterOwner);
    Query.MobilityType=EQueryMobilityType::Dynamic;
    FCollisionResponseParams Response;
    UpdatedPrimitive->InitSweepCollisionParams(Query,Response);
    if (bIgnoreBodies) { Response.CollisionResponse.SetResponse(ECC_Pawn,ECR_Ignore); }
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_StationaryOverlap);
        if (GetWorld()->OverlapBlockingTestByChannel(LastUpdateLocation,LastUpdateRotation,
            UpdatedPrimitive->GetCollisionObjectType(),UpdatedPrimitive->GetCollisionShape(),Query,Response))
        { return false; }
    }
    // ControlledCharacterMove already processed jump/input. Stable static support needs no physics or floor sweep.
    bTeleportedSinceLastUpdate=false;
    CharacterOwner->ClearJumpInput(DeltaSeconds);
    NumJumpApexAttempts=0;
    LastUpdateRequestedVelocity=FVector::ZeroVector;
    OnMovementUpdated(DeltaSeconds,LastUpdateLocation,LastUpdateVelocity);
    CallMovementUpdateDelegate(DeltaSeconds,LastUpdateLocation,LastUpdateVelocity);
    return true;
}
// Demo speed is the sole Combat projection: the authority reads it for every registered body (contenders and
// camp members), the owning client predicts from its own owner view; nothing else may move voluntarily.
float ULDCharacterMovementComponent::GetMaxSpeed() const
{
    if (!LDCharacterMovementDetail::IsDemoMovement(GetWorld())) { return Super::GetMaxSpeed(); }
    const auto* Body=Cast<ALDCharacter>(CharacterOwner);
    if (!Body) { return 0; }
    if (Body->HasAuthority())
    {
        const auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
        float Speed=0;
        return Mode && Mode->Combat && !Mode->Combat->IsMoveBlocked(*Body) && Mode->Combat->ReadMoveSpeed(*Body,Speed)
            && FMath::IsFinite(Speed) && Speed>0 ? Speed : 0;
    }
    const auto* PC=Cast<ALDPlayerController>(Body->GetController());
    if (!PC || !PC->OwnerState.BodyRef.IsValid() || !PC->OwnerState.bActive) { return 0; }
    const FLDCombatOwnerView& View=PC->CombatView;
    return View.Generation==PC->OwnerState.Match && View.Life==PC->OwnerState.Life && View.bHasBody && !View.bRooted
        && FMath::IsFinite(View.MoveSpeedCmPerSec) && View.MoveSpeedCmPerSec>0 ? View.MoveSpeedCmPerSec : 0;
}

float ULDCharacterMovementComponent::AccelScale() const
{
    if (!LDCharacterMovementDetail::IsDemoMovement(GetWorld())) { return 1.f; }
    const auto* Body=Cast<ALDCharacter>(CharacterOwner);
    if (!Body) { return 1.f; }
    if (Body->HasAuthority())
    {
        const auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
        return Mode && Mode->Combat ? Mode->Combat->ReadMoveAccelScale(*Body) : 1.f;
    }
    const auto* PC=Cast<ALDPlayerController>(Body->GetController());
    if (!PC || !PC->OwnerState.BodyRef.IsValid() || !PC->OwnerState.bActive) { return 1.f; }
    const FLDCombatOwnerView& View=PC->CombatView;
    return View.Generation==PC->OwnerState.Match && View.Life==PC->OwnerState.Life && FMath::IsFinite(View.MoveAccelScale)
        && View.MoveAccelScale>0 && View.MoveAccelScale<=1 ? View.MoveAccelScale : 1.f;
}

float ULDCharacterMovementComponent::GetMaxAcceleration() const { return Super::GetMaxAcceleration()*AccelScale(); }

void ULDCharacterMovementComponent::InertiaScales(float& OutBrake, float& OutFriction) const
{
    OutBrake=OutFriction=1.f;
    if (!LDCharacterMovementDetail::IsDemoMovement(GetWorld())) { return; }
    const auto* Body=Cast<ALDCharacter>(CharacterOwner);
    if (!Body) { return; }
    if (Body->HasAuthority())
    {
        const auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
        if (Mode && Mode->Combat) { Mode->Combat->ReadMoveInertia(*Body,OutBrake,OutFriction); }
        return;
    }
    const auto* PC=Cast<ALDPlayerController>(Body->GetController());
    if (!PC || !PC->OwnerState.BodyRef.IsValid() || !PC->OwnerState.bActive) { return; }
    const FLDCombatOwnerView& View=PC->CombatView;
    if (View.Generation!=PC->OwnerState.Match || View.Life!=PC->OwnerState.Life) { return; }
    const auto Valid=[](float V){return FMath::IsFinite(V) && V>0 && V<=1 ? V : 1.f;};
    OutBrake=Valid(View.MoveBrakeScale);
    OutFriction=Valid(View.MoveFrictionScale);
}

float ULDCharacterMovementComponent::GetMaxBrakingDeceleration() const
{
    float Brake=1.f, Friction=1.f;
    InertiaScales(Brake,Friction);
    return Super::GetMaxBrakingDeceleration()*Brake;
}

bool ULDCharacterMovementComponent::StartDemoDash(const FVector& Direction, double DistanceCm, double DurationSeconds, FString& Error,
    bool bKnockback)
{
    PlannedWallHit.Reset();
    bKnockbackMotion=bKnockback;
    bKnockbackCutShort=false;
    KnockbackShortCm=0;
    StopKnockbackWatch();
    if (!CharacterOwner || !CharacterOwner->HasAuthority() || !UpdatedComponent
        || !LDCharacterMovementDetail::IsDemoMovement(GetWorld()))
    {
        Error=TEXT("A Demo dash runs only on the server authority body.");
        return false;
    }
    const auto* Capsule=CharacterOwner->GetCapsuleComponent();
    if (!Capsule || !FMath::IsFinite(DistanceCm) || DistanceCm<=0)
    {
        Error=TEXT("A Demo dash needs the body capsule and a positive distance.");
        return false;
    }
    // Like a ground skill's landing: a world without a registered map (a rule fixture) leaves the distance unjudged.
    const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
    const auto* Geometry=Registry ? Registry->GetGeometry() : nullptr;
    if (!Registry || !Registry->Enabled() || !Geometry || Geometry->Surfaces.IsEmpty())
    { return ApplyDashRootMotion(Direction,DistanceCm,DurationSeconds,Error); }
    if (!bKnockback)
    {
        FVector End;
        if (!PlanDashLanding(*Registry,GetActorFeetLocation(),Direction,DistanceCm,Capsule->GetCollisionShape(),End,Error))
        { return false; }
        // No legal ground along the way: the body stays where it is.
        const double LandedCm=End.Size2D();
        if (LandedCm<1.) { Error.Reset(); return true; }
        return ApplyDashRootMotion(End.GetSafeNormal2D(),LandedCm,DurationSeconds*LandedCm/DistanceCm,Error);
    }
    double LandedCm=0;
    TWeakObjectPtr<AActor> Wall;
    FHitResult WallHit;
    if (!LandedDashDistance(*Registry,GetActorFeetLocation(),Direction,DistanceCm,Capsule->GetCollisionShape(),LandedCm,Error,
        bKnockback,&Wall,&WallHit))
    { return false; }
    bKnockbackCutShort=LandedCm<DistanceCm-UE_KINDA_SMALL_NUMBER;
    if (Wall.IsValid())
    {
        KnockbackShortCm=FMath::Max(0.,DistanceCm-LandedCm);
        ClampedBlock.Emplace();
        ClampedBlock->Blocker=Wall;
        ClampedBlock->Direction=FVector(Direction.X,Direction.Y,0).GetSafeNormal();
        ClampedBlock->RemainingCm=KnockbackShortCm;
        ClampedBlock->Surface=SurfaceOf(WallHit);
        ClampedBlock->Contact=WallHit.ImpactPoint;
    }
    // No legal ground along the way: the body stays where it is (a push into ground it could never walk from). A push
    // still replaces a dash in progress; ClampedBlock settles once it has stopped.
    if (LandedCm<1.)
    {
        StopDemoDash();
        if (Wall.IsValid())
        {
            PlannedWallHit = WallHit;
            PlannedWallFoot = GetActorFeetLocation();
        }
        Error.Reset();
        return true;
    }
    // A push into a wall runs its own curve (the whole distance in the whole time) and is stopped at the wall still moving:
    // it reaches the face at speed and the block is read at that contact, not after a shortened curve that eases to rest.
    if (Wall.IsValid() ? !ApplyDashRootMotion(Direction,DistanceCm,DurationSeconds,Error,LandedCm)
        : !ApplyDashRootMotion(Direction,LandedCm,DurationSeconds*LandedCm/DistanceCm,Error)) { return false; }
    if (Wall.IsValid())
    {
        PlannedWallHit = WallHit;
        PlannedWallFoot = GetActorFeetLocation() + Direction.GetSafeNormal2D() * LandedCm;
    }
    return true;
}

bool ULDCharacterMovementComponent::LandedDashDistance(const ULDMapRegistry& Registry, const FVector& Foot, const FVector& Direction,
    double DistanceCm, const FCollisionShape& Capsule, double& OutCm, FString& Error, bool bPush, TWeakObjectPtr<AActor>* OutWall, FHitResult* OutWallContact)
{
    OutCm=0;
    if (OutWall) { OutWall->Reset(); }
    if (OutWallContact) { *OutWallContact=FHitResult(); }
    if (bPush)
    {
        if (!LDGroundLanding::ResolvePush(Registry,Foot,Direction,DistanceCm,Capsule,OutCm,Error)) { return false; }
        if ((!OutWall && !OutWallContact) || OutCm>=DistanceCm-1.) { return true; }
        // Stopped short: static geometry facing the push within the last samples is the wall it was pushed into.
        const FVector Planar=FVector(Direction.X,Direction.Y,0).GetSafeNormal();
        const FVector Centre=Foot+FVector(0,0,Capsule.GetCapsuleHalfHeight()+1.);
        FHitResult Hit;
        const double WalkableZ=GetDefault<ALDCharacter>()->GetCharacterMovement()->GetWalkableFloorZ();
        if (Registry.GetTerrain().SweepScene(Centre,Centre+Planar*DistanceCm,Capsule,Hit) && Hit.bBlockingHit
            && Hit.ImpactNormal.Z<WalkableZ && Hit.Distance<=OutCm+3.*LDGroundLanding::PushStepCm
            && FVector::DotProduct(FVector(Hit.Normal.X,Hit.Normal.Y,0).GetSafeNormal(),Planar)<=-.1)
        {
            if (OutWall) { *OutWall=Hit.GetActor(); }
            if (OutWallContact) { *OutWallContact=Hit; }
        }
        return true;
    }
    const FVector Planar=FVector(Direction.X,Direction.Y,0).GetSafeNormal();
    if (Planar.IsNearlyZero() || !FMath::IsFinite(DistanceCm) || DistanceCm<=0)
    {
        Error=TEXT("A Demo dash needs a planar direction and a positive distance.");
        return false;
    }
    TOptional<FVector> Landed;
    if (!LDGroundLanding::Resolve(Registry,Foot,Foot+Planar*DistanceCm,DistanceCm,Capsule,Landed,Error)) { return false; }
    OutCm=Landed?FMath::Min(DistanceCm,FVector::Dist2D(Foot,*Landed)):0.;
    return true;
}

bool ULDCharacterMovementComponent::FindDashBlock(const ULDMapRegistry& Registry, const FVector& FromFoot, const FVector& To,
    const FCollisionShape& Capsule, FHitResult& OutHit, bool bLedgeSides, bool* bOutLedge, FVector* OutFoot)
{
    if (bOutLedge) { *bOutLedge=false; }
    if (OutFoot) { *OutFoot=FromFoot; }
    const auto* Walk=GetDefault<ALDCharacter>()->GetCharacterMovement();
    const double Step=Walk->MaxStepHeight, Half=Capsule.GetCapsuleHalfHeight(), Radius=Capsule.GetCapsuleRadius();
    const double WalkableZ=Walk->GetWalkableFloorZ();
    // The capsule above the step height: what the walk steps over is no block.
    const FCollisionShape Upper=FCollisionShape::MakeCapsule(float(Radius),float(FMath::Max(Radius,Half-Step*.5)));
    const FVector Lift(0,0,Step+Upper.GetCapsuleHalfHeight());
    const auto& Scene=Registry.GetTerrain();
    const int32 Steps=FMath::Max(1,FMath::CeilToInt(FVector::Dist2D(FromFoot,To)/LDGroundLanding::StepCm));
    FVector Previous=FromFoot;
    const auto Ledge=[&](const FVector& Point, const FVector& At)
    {
        OutHit=FHitResult(Previous+Lift,Point+Lift);
        OutHit.bBlockingHit=true;
        OutHit.ImpactPoint=OutHit.Location=At;
        if (bOutLedge) { *bOutLedge=true; }
        if (OutFoot) { *OutFoot=Previous; }
    };
    for (int32 Index=1; Index<=Steps; ++Index)
    {
        FVector Point(FMath::Lerp(FVector2D(FromFoot),FVector2D(To),double(Index)/Steps),Previous.Z);
        if (Scene.SweepScene(Previous+Lift,Point+Lift,Upper,OutHit) && OutHit.bBlockingHit && OutHit.ImpactNormal.Z<WalkableZ)
        {
            if (OutFoot) { *OutFoot=FVector(OutHit.Location.X,OutHit.Location.Y,Previous.Z); }
            return true;
        }
        // The support the walk stands on next: within a step up, and no more than a step down (a deeper drop is a ledge).
        FHitResult Support;
        if (!Scene.TraceScene(Point+FVector(0,0,Step),Point-FVector(0,0,Step+1.),Support) || Support.bStartPenetrating
            || Support.ImpactNormal.Z<WalkableZ)
        {
            Ledge(Point,Point);
            OutHit.ImpactNormal=OutHit.Normal=FVector(Previous.X-Point.X,Previous.Y-Point.Y,0).GetSafeNormal();
            return true;
        }
        Point.Z=Support.ImpactPoint.Z;
        // A capsule side over a drop deeper than a step: the walk edges along a ledge it may stop at.
        if (bLedgeSides)
        {
            const FVector Side=FVector(Previous.Y-Point.Y,Point.X-Previous.X,0).GetSafeNormal()*Radius;
            for (const FVector& Beside : {Point+Side,Point-Side})
            {
                FHitResult Edge;
                if (!Scene.TraceScene(Beside+FVector(0,0,Step),Beside-FVector(0,0,Step+1.),Edge))
                {
                    Ledge(Point,Beside);
                    return true;
                }
            }
        }
        Previous=Point;
    }
    return false;
}

namespace LDCharacterMovementDetail
{
    // The budget along the aim a voluntary dash keeps when a wall stopped its straight landing short (PlanDashLanding): from
    // where the walking capsule meets that wall, the rest of the budget slides the body along the face by its tangential share
    // (the native SlideAlongSurface), as far as that slide stays clear of drops and other faces and ends on legal ground with a
    // walking route back. OutCm is 0 when no face stopped the landing (a ledge, a drop, the sea or ground off the walk did: the
    // landing stands), the contact itself when the slide has no room. False only on a query error.
    bool DashSlideBudgetCm(const ULDMapRegistry& Registry, const FVector& Foot, const FVector& Aim, double DistanceCm,
        double LandedCm, const FCollisionShape& Capsule, double& OutCm, FString& Error)
    {
        OutCm=0;
        FHitResult Wall;
        bool bLedge=false;
        FVector ContactFoot=Foot;
        if (!ULDCharacterMovementComponent::FindDashBlock(Registry,Foot,Foot+Aim*DistanceCm,Capsule,Wall,false,&bLedge,&ContactFoot)
            || bLedge || Wall.bStartPenetrating) { return true; }
        const double ContactCm=FVector::Dist2D(Foot,ContactFoot);
        // The landing lies past this face (round it), or something before the face stopped it: the landing stands.
        if (ContactCm+LDGroundLanding::StepCm<LandedCm || ContactCm>LandedCm+LDGroundLanding::StepCm+5.) { return true; }
        OutCm=FMath::Min(DistanceCm,ContactCm);
        const FVector Normal=FVector(Wall.ImpactNormal.X,Wall.ImpactNormal.Y,0).GetSafeNormal();
        const double Into=FVector::DotProduct(Aim,Normal);
        const FVector Tangent=Aim-Normal*Into;
        const double Share=Tangent.Size();
        // Head-on: there is nothing to slide along.
        if (Normal.IsNearlyZero() || Into>=0. || Share<.05) { return true; }
        const FVector Slide=Tangent/Share;
        // The sweeps along the face start a hair off it.
        const FVector From=ContactFoot+Normal*2.;
        double SlideCm=(DistanceCm-ContactCm)*Share;
        FHitResult Stop;
        FVector StopFoot=From;
        if (ULDCharacterMovementComponent::FindDashBlock(Registry,From,From+Slide*SlideCm,Capsule,Stop,true,nullptr,&StopFoot))
        { SlideCm=FMath::Max(0.,FVector::Dist2D(From,StopFoot)-1.); }
        for (const double Part : {1.,.75,.5,.25})
        {
            const double Cm=SlideCm*Part;
            if (Cm<LDGroundLanding::StepCm*.5) { break; }
            const FVector End=From+Slide*Cm;
            TOptional<FVector> Landing;
            if (!LDGroundLanding::Resolve(Registry,Foot,End,FVector::Dist2D(Foot,End)+1.,Capsule,Landing,Error)) { return false; }
            if (Landing && FVector::Dist2D(*Landing,End)<=1.)
            {
                OutCm=FMath::Min(DistanceCm,ContactCm+Cm/Share);
                break;
            }
        }
        Error.Reset();
        return true;
    }
}

bool ULDCharacterMovementComponent::PlanDashLanding(const ULDMapRegistry& Registry, const FVector& Foot, const FVector& Direction,
    double DistanceCm, const FCollisionShape& Capsule, FVector& OutEnd, FString& Error)
{
    OutEnd=FVector::ZeroVector;
    double LandedCm=0;
    if (!LandedDashDistance(Registry,Foot,Direction,DistanceCm,Capsule,LandedCm,Error)) { return false; }
    const FVector Aim=FVector(Direction.X,Direction.Y,0).GetSafeNormal();
    // D 丝滑档: a wall the straight landing stopped short of (a thick container, a building) keeps the dash's budget for the
    // native walk to slide along it; only ground the walk cannot stand on (a ledge, a drop, the sea) shortens it.
    if (LandedCm<DistanceCm-1.)
    {
        double SlideBudgetCm=0;
        if (!LDCharacterMovementDetail::DashSlideBudgetCm(Registry,Foot,Aim,DistanceCm,LandedCm,Capsule,SlideBudgetCm,Error))
        { return false; }
        LandedCm=FMath::Max(LandedCm,SlideBudgetCm);
    }
    if (LandedCm<1.) { return true; }
    OutEnd=Aim*LandedCm;
    FHitResult Block;
    if (!FindDashBlock(Registry,Foot,Foot+OutEnd,Capsule,Block) || Block.bStartPenetrating) { return true; }
    // Only what the dash grazes turns it (the centre line follows the ground and steps over the same low things as the
    // capsule): the capsule meets it while the centre line passes clear (the dash turns away from the contact), or the centre
    // line meets it within DashEdgeRadii capsule radii of its side edge (a pillar's or a box's corner: the dash turns toward
    // that edge, past it). A wall the centre line meets farther from any edge, head-on or oblique, keeps the aim, and the dash
    // slides along it.
    const FVector Left(-Aim.Y,Aim.X,0);
    const FVector Contact=Block.ImpactPoint-Foot;
    const double ContactSide=FVector::DotProduct(Contact,Left);
    const double Radius=Capsule.GetCapsuleRadius();
    const FCollisionShape CentreLine=FCollisionShape::MakeCapsule(1.f,Capsule.GetCapsuleHalfHeight());
    FHitResult CentreBlock;
    bool bCentreLedge=false;
    double Along=FVector::DotProduct(Contact,Aim), EdgeCm=0.;
    int32 Turn=0;
    if (!FindDashBlock(Registry,Foot,Foot+OutEnd,CentreLine,CentreBlock,false,&bCentreLedge))
    {
        if (FMath::Abs(ContactSide)<1.) { return true; }
        Turn=ContactSide>0. ? -1 : 1;
    }
    else
    {
        if (bCentreLedge || CentreBlock.bStartPenetrating || !CentreBlock.GetComponent()) { return true; }
        Along=FVector::DotProduct(CentreBlock.ImpactPoint-Foot,Aim);
        // The nearer side edge: the smallest shift of the centre line, either way, that no longer meets the same obstacle (a
        // tie turns away from where the capsule met it).
        const int32 FirstWay=ContactSide>0. ? -1 : 1;
        constexpr int32 EdgeSteps=5;
        for (int32 Index=1; Index<=EdgeSteps && Turn==0; ++Index)
        {
            const double Offset=DashEdgeRadii*Radius*Index/EdgeSteps;
            for (const int32 Way : {FirstWay,-FirstWay})
            {
                const FVector Shift=Left*(Way*Offset);
                FHitResult Beside;
                if (!FindDashBlock(Registry,Foot+Shift,Foot+Shift+OutEnd,CentreLine,Beside)
                    || Beside.GetComponent()!=CentreBlock.GetComponent())
                {
                    Turn=Way;
                    EdgeCm=Offset;
                    break;
                }
            }
        }
        if (Turn==0) { return true; }
    }
    if (Along<=0.) { return true; }
    constexpr int32 Clearances=5;
    for (int32 Index=1; Index<=Clearances; ++Index)
    {
        const double Degrees=FMath::RadiansToDegrees(FMath::Atan2(EdgeCm+Radius*Index/Clearances,Along));
        if (Degrees>DashSlipDegrees) { break; }
        const FVector End=Aim.RotateAngleAxis(Turn*Degrees,FVector::UpVector)*LandedCm;
        FHitResult Unused;
        if (FindDashBlock(Registry,Foot,Foot+End,Capsule,Unused,true)) { continue; }
        TOptional<FVector> Landing;
        if (!LDGroundLanding::Resolve(Registry,Foot,Foot+End,LandedCm,Capsule,Landing,Error)) { return false; }
        if (!Landing || FVector::Dist2D(*Landing,Foot+End)>1.) { continue; }
        OutEnd=End;
        break;
    }
    Error.Reset();
    return true;
}

bool ULDCharacterMovementComponent::ApplyDashRootMotion(const FVector& Direction, double DistanceCm, double DurationSeconds, FString& Error,
    double StopCm)
{
    const FVector Planar(Direction.X,Direction.Y,0);
    const double Speed=DistanceCm/DurationSeconds;
    if (!CharacterOwner || !UpdatedComponent || Direction.ContainsNaN() || FMath::Abs(Direction.Z)>UE_KINDA_SMALL_NUMBER
        || Planar.IsNearlyZero() || !FMath::IsFinite(DistanceCm) || DistanceCm<=0 || !FMath::IsFinite(DurationSeconds)
        || DurationSeconds<=0 || DurationSeconds>MAX_flt || !FMath::IsFinite(Speed) || Speed>MAX_flt)
    {
        Error=TEXT("A Demo dash needs a finite non-zero planar direction, distance and duration.");
        return false;
    }
    // Displacement is native root motion integrated by the issued authority steps; never a teleport.
    // Dashes and pushes alike settle to rest along a cubic, the same distance in the same time; Force stays the mean velocity
    // (DistanceCm / the source's duration). A dash, and a push on a body at rest, start at EaseOutCubic's start speed (3 x the mean).
    // A push that lands while a dash or push still moves the body starts at the body's speed along the new push instead (a
    // reversal, a rebound, keeps its speed), never above that start speed: the push blends from the motion it replaces.
    // D 丝滑档: a voluntary dash ends once its speed falls to the body's walking speed (its slow tail would only hold the body
    // and its orders below a walk); the curve up to there covers the whole distance, then the walk takes over.
    const TSharedRef<FLDRootMotionSource_EaseOutDash> Curve=MakeShared<FLDRootMotionSource_EaseOutDash>();
    if (bKnockbackMotion && IsDashing())
    {
        const double Along=FVector::DotProduct(FVector(Velocity.X,Velocity.Y,0),Planar.GetSafeNormal());
        Curve->StartSpeedRatio=float(FMath::Clamp(FMath::Abs(Along)/(3.*Speed),0.,1.));
    }
    Curve->bHardStop=bKnockbackMotion;
    Curve->EndSpeedRatio=float(LDDashCurve::KnockEndSpeedRatio());
    double EndFraction=bKnockbackMotion ? 1. : LDDashCurve::ReleaseFraction(DistanceCm,DurationSeconds,GetMaxSpeed());
    // A wall at StopCm: the source runs the whole curve up to where it reaches StopCm, and covers StopCm there.
    double RunCm=DistanceCm;
    if (bKnockbackMotion && StopCm>0. && StopCm<DistanceCm)
    {
        EndFraction=FMath::Max(LDDashCurve::TimeAtProgress(StopCm/DistanceCm,Curve->StartSpeedRatio,true,Curve->EndSpeedRatio),LDDashCurve::MinCurveFraction);
        RunCm=StopCm;
    }
    Curve->EndFraction=float(EndFraction);
    const double SourceSeconds=DurationSeconds*double(Curve->EndFraction);
    TSharedPtr<FRootMotionSource_ConstantForce> Source=StaticCastSharedRef<FRootMotionSource_ConstantForce>(Curve);
    Source->InstanceName=LDCharacterMovementDetail::DashSourceName;
    Source->AccumulateMode=ERootMotionAccumulateMode::Override;
    Source->Priority=5;
    Source->Force=Planar.GetSafeNormal()*(RunCm/SourceSeconds);
    Source->Duration=float(SourceSeconds);
    Source->StrengthOverTime=nullptr;
    Source->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
    Source->FinishVelocityParams.Mode=ERootMotionFinishVelocityMode::SetVelocity;
    Source->FinishVelocityParams.SetVelocity=FVector::ZeroVector;
    // The driver integrates authority motion itself: start with the next issued step, not a client timestamp.
    Source->StartTime=0.f;
    RemoveRootMotionSource(LDCharacterMovementDetail::DashSourceName);
    if (ApplyRootMotionSource(Source)==uint16(ERootMotionSourceID::Invalid))
    {
        Error=TEXT("The native movement component refused the dash root motion.");
        return false;
    }
    // The force is installed but has not moved the capsule yet. Only a voluntary dash has a departure effect.
    if (!bKnockbackMotion)
    {
        ALDGameMode* Mode = GetWorld()->GetAuthGameMode<ALDGameMode>();
        const ALDCharacter* Body = Cast<ALDCharacter>(CharacterOwner);
        if (Mode && Body) { Mode->ShowPlayerDashFx(*Body, Planar.GetSafeNormal()); }
    }
    Error.Reset();
    return true;
}

ELDWallSurface ULDCharacterMovementComponent::SurfaceOf(const FHitResult& Hit)
{
    const UPrimitiveComponent* Part=Hit.GetComponent();
    const bool bCreation=Cast<ALDCombatBagBlocker>(Hit.GetActor())!=nullptr;
    TArray<FName> HitTags;
    FString MeshName;
    if (Part)
    {
        HitTags.Append(Part->ComponentTags);
        for (const AActor* Holder=Part->GetOwner(); Holder; Holder=Holder->GetAttachParentActor()) { HitTags.Append(Holder->Tags); }
        // A collision box (a breakable's Solid) names its actor's root mesh.
        const auto* MeshPart=Cast<UStaticMeshComponent>(Part);
        if (!MeshPart && Part->GetOwner()) { MeshPart=Cast<UStaticMeshComponent>(Part->GetOwner()->GetRootComponent()); }
        if (MeshPart && MeshPart->GetStaticMesh()) { MeshName=MeshPart->GetStaticMesh()->GetName(); }
    }
    return LDCombatSourceRules::WallSurfaceOf(bCreation,MeshName,HitTags);
}

TOptional<ULDCharacterMovementComponent::FKnockbackBlock> ULDCharacterMovementComponent::TakeKnockbackBlock()
{
    TOptional<FKnockbackBlock> Out=MoveTemp(KnockbackBlock);
    KnockbackBlock.Reset();
    if (!Out && bWatchKnockbackBlock && ClampedBlock && !IsDashing())
    {
        Out=MoveTemp(ClampedBlock);
        ClampedBlock.Reset();
    }
    return Out;
}

bool ULDCharacterMovementComponent::IsDashing() const
{
    return const_cast<ULDCharacterMovementComponent*>(this)->GetRootMotionSource(LDCharacterMovementDetail::DashSourceName).IsValid();
}

double ULDCharacterMovementComponent::DashSecondsLeft() const
{
    const TSharedPtr<FRootMotionSource> Source=const_cast<ULDCharacterMovementComponent*>(this)->GetRootMotionSource(
        LDCharacterMovementDetail::DashSourceName);
    return Source.IsValid() ? FMath::Max(0.,double(Source->GetDuration())-double(Source->GetTime())) : 0.;
}

bool ULDCharacterMovementComponent::KnockbackLeft(FVector& OutVelocity, double& OutSeconds) const
{
    if (!bKnockbackMotion) { return false; }
    const TSharedPtr<FRootMotionSource> Source=const_cast<ULDCharacterMovementComponent*>(this)->GetRootMotionSource(
        LDCharacterMovementDetail::DashSourceName);
    // A push is a cubic constant force (ApplyDashRootMotion): Force is its mean velocity over the whole push. What is left of
    // it is given as its own mean velocity over the seconds left, so Velocity * Seconds is the distance still to travel.
    const auto* Push=Source.IsValid() ? static_cast<const FLDRootMotionSource_EaseOutDash*>(Source.Get()) : nullptr;
    if (!Push) { return false; }
    const double Total=double(Push->GetDuration());
    OutSeconds=Total-double(Push->GetTime());
    if (!(OutSeconds>0) || !(Total>0)) { return false; }
    const double Left=1.-Push->Progress(double(Push->GetTime())/Total);
    OutVelocity=FVector(Push->Force.X,Push->Force.Y,0)*(Left*Total/OutSeconds);
    return !OutVelocity.IsNearlyZero();
}

bool ULDCharacterMovementComponent::KnockbackLeftCm(double StretchSeconds, double& OutLeftCm, double& OutUnstretchedLeftCm,
    FVector& OutHeading) const
{
    OutLeftCm=OutUnstretchedLeftCm=0;
    OutHeading=FVector::ZeroVector;
    if (!bKnockbackMotion || !IsDashing()) { return false; }
    const TSharedPtr<FRootMotionSource> Source=const_cast<ULDCharacterMovementComponent*>(this)->GetRootMotionSource(
        LDCharacterMovementDetail::DashSourceName);
    const auto* Push=Source.IsValid() ? static_cast<const FLDRootMotionSource_EaseOutDash*>(Source.Get()) : nullptr;
    if (!Push) { return false; }
    const double Total=double(Push->GetDuration());
    if (!(Total>0)) { return false; }
    const double Time=double(Push->GetTime());
    const FVector Planar(Push->Force.X,Push->Force.Y,0);
    const double DistanceCm=Planar.Size()*Total;
    OutHeading=Planar.GetSafeNormal();
    OutLeftCm=DistanceCm*(1.-Push->Progress(Time/Total));
    const double Base=Total-FMath::Max(StretchSeconds,0.);
    OutUnstretchedLeftCm=Base>0 ? DistanceCm*(1.-Push->Progress(Time/Base)) : 0.;
    return true;
}

void ULDCharacterMovementComponent::StopDemoDash()
{
    bKnockbackCutShort=true;
    PlannedWallHit.Reset();
    RemoveRootMotionSource(LDCharacterMovementDetail::DashSourceName);
    StopMovementImmediately();
}

bool ULDCharacterMovementComponent::CanStartDash(const FVector& Direction, double ProbeCm) const
{
    const FVector Planar(Direction.X,Direction.Y,0);
    if (!CharacterOwner || !UpdatedPrimitive || !GetWorld() || Direction.ContainsNaN()
        || FMath::Abs(Direction.Z)>UE_KINDA_SMALL_NUMBER || Planar.IsNearlyZero() || !FMath::IsFinite(ProbeCm) || ProbeCm<=0)
    { return false; }
    const FVector Heading=Planar.GetSafeNormal();
    const FVector Start=UpdatedComponent->GetComponentLocation();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(LDDemoDashProbe),false,CharacterOwner);
    FCollisionResponseParams Response;
    UpdatedPrimitive->InitSweepCollisionParams(Query,Response);
    // Static geometry only: other bodies never decide whether a dash may start.
    Response.CollisionResponse.SetResponse(ECC_Pawn,ECR_Ignore);
    FHitResult Hit;
    if (!GetWorld()->SweepSingleByChannel(Hit,Start,Start+Heading*ProbeCm,UpdatedComponent->GetComponentQuat(),
        UpdatedPrimitive->GetCollisionObjectType(),UpdatedPrimitive->GetCollisionShape(),Query,Response)) { return true; }
    // Walkable support and any wall met more than DashHeadOnDegrees off head-on let the native movement slide along it.
    const FVector Normal=FVector(Hit.Normal.X,Hit.Normal.Y,0).GetSafeNormal();
    const double Facing=-FVector::DotProduct(Normal,Heading);
    if (IsWalkable(Hit) || Normal.IsNearlyZero() || Facing<FMath::Cos(FMath::DegreesToRadians(DashHeadOnDegrees))) { return true; }
    // Nearly head-on: the dash still slides when its tangential share along the face has room that way (half the probe);
    // straight in, or into a dead end, it is refused.
    const FVector Tangent=Heading+Normal*Facing;
    if (Tangent.Size()<FMath::Sin(FMath::DegreesToRadians(1.))) { return false; }
    const FVector From=Hit.Location+Normal*2.;
    FHitResult Slide;
    return !GetWorld()->SweepSingleByChannel(Slide,From,From+Tangent.GetSafeNormal()*ProbeCm,UpdatedComponent->GetComponentQuat(),
        UpdatedPrimitive->GetCollisionObjectType(),UpdatedPrimitive->GetCollisionShape(),Query,Response)
        || (!Slide.bStartPenetrating && double(Slide.Time)*ProbeCm>=ProbeCm*.5);
}

FNetworkPredictionData_Client* ULDCharacterMovementComponent::GetPredictionData_Client() const
{
    if (!ClientPredictionData)
    {
        const_cast<ULDCharacterMovementComponent*>(this)->ClientPredictionData = new LDCharacterMovementDetail::FLDClientPrediction(*this);
    }
    return ClientPredictionData;
}

void ULDCharacterMovementComponent::ServerMove_PerformMovement(const FCharacterNetworkMoveData& MoveData)
{
    if (CharacterOwner && CharacterOwner->HasAuthority() && LDCharacterMovementDetail::IsDemoMovement(GetWorld()))
    {
        const auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
        const auto* Body=Cast<ALDCharacter>(CharacterOwner);
        FLDCombatBodyRef Ref;
        const auto& Data=static_cast<const FLDNetworkMoveData&>(MoveData);
        if (!Mode || !Body || !Mode->ReadBodyRef(*Body,Ref)
            || Data.Navigation.Match!=Mode->GetMatchContext().Generation || Data.Navigation.Life!=Ref.Victim.Life)
        {
            ++RejectedAuthorityMoves;
            UE_LOG(LogLDNav, Verbose, TEXT("LD_DEMO_NETWORK_MOVE_REJECTED Stale body identity."));
            return;
        }
        ++NetworkBookkeepingMoves;
    }
    // Keep native timestamp validation, ACKs and corrections together. Demo's
    // MoveAutonomous cannot perform a second integration outside the driver.
    Super::ServerMove_PerformMovement(MoveData);
}

bool ULDCharacterMovementComponent::ServerShouldUseAuthoritativePosition(float ClientTimeStamp, float DeltaTime,
    const FVector& Accel, const FVector& ClientWorldLocation, const FVector& RelativeClientLocation,
    FMovementBaseInterfaceData* ClientBase, FName ClientBaseBoneName, uint8 ClientMovementMode)
{
    if (LDCharacterMovementDetail::IsDemoMovement(GetWorld())) { return false; }
    return Super::ServerShouldUseAuthoritativePosition(ClientTimeStamp,DeltaTime,Accel,ClientWorldLocation,
        RelativeClientLocation,ClientBase,ClientBaseBoneName,ClientMovementMode);
}

bool ULDCharacterMovementComponent::ServerCheckClientError(float ClientTimeStamp, float DeltaTime, const FVector& Accel,
    const FVector& ClientWorldLocation, const FVector& RelativeClientLocation,
    FMovementBaseInterfaceData* ClientBase, FName ClientBaseBoneName, uint8 ClientMovementMode)
{
    const bool bError=Super::ServerCheckClientError(ClientTimeStamp,DeltaTime,Accel,ClientWorldLocation,RelativeClientLocation,
        ClientBase,ClientBaseBoneName,ClientMovementMode);
    if (bError && ServerCorrectionCount<MAX_uint32) { ++ServerCorrectionCount; }
    return bError;
}

bool LDOwnerPrediction::AcceptsWalkError(const FVector& ServerMinusClient, double MaxSpeedCmPerSec)
{
    if (ServerMinusClient.ContainsNaN() || !FMath::IsFinite(MaxSpeedCmPerSec) || MaxSpeedCmPerSec<0) { return false; }
    return ServerMinusClient.SizeSquared()<=FMath::Square(MaxSpeedCmPerSec*WalkLeadSeconds+WalkSlackCm);
}

bool ULDCharacterMovementComponent::ServerExceedsAllowablePositionError(float ClientTimeStamp, float DeltaTime,
    const FVector& Accel, const FVector& ClientWorldLocation, const FVector& RelativeClientLocation,
    FMovementBaseInterfaceData* ClientBase, FName ClientBaseBoneName, uint8 ClientMovementMode)
{
    const bool bLargeBefore=bNetworkLargeClientCorrection;
    if (!Super::ServerExceedsAllowablePositionError(ClientTimeStamp,DeltaTime,Accel,ClientWorldLocation,RelativeClientLocation,
        ClientBase,ClientBaseBoneName,ClientMovementMode)) { return false; }
    // Only a position error of a plain walk is judged again: the movement mode agrees, no root motion runs, and the
    // server body or the client's own move is walking.
    if (!LDCharacterMovementDetail::IsDemoMovement(GetWorld()) || !UpdatedComponent || ClientMovementMode!=PackNetworkMovementMode()
        || MovementMode!=MOVE_Walking || HasRootMotionSources()
        || (Velocity.SizeSquared2D()<=1. && Accel.SizeSquared2D()<=1.)
        || !LDOwnerPrediction::AcceptsWalkError(UpdatedComponent->GetComponentLocation()-ClientWorldLocation,GetMaxSpeed()))
    { return true; }
    bNetworkLargeClientCorrection=bLargeBefore;
    if (ServerAcceptedWalkLeads<MAX_uint64) { ++ServerAcceptedWalkLeads; }
    return false;
}

void ULDCharacterMovementComponent::HandleImpact(const FHitResult& Hit, float TimeSlice, const FVector& MoveDelta)
{
    Super::HandleImpact(Hit, TimeSlice, MoveDelta);
    if (!bAuthorityMovementRunning || NativeBody.Victim.Kind != ELDVictimKind::Contender
        || !Hit.IsValidBlockingHit() || !Hit.GetComponent() || !Hit.GetActor() || Hit.GetActor()->IsA<APawn>()
        || IsWalkable(Hit) || FVector::DotProduct(MoveDelta.GetSafeNormal2D(), Hit.ImpactNormal) >= -.01)
    { return; }
    StepWallHits.Add(Hit);
}

void ULDCharacterMovementComponent::PublishWallContacts(ALDGameMode& Mode, const FLDCombatBodyRef& Body, const ALDCharacter& Actor)
{
    if (Body.Victim.Kind != ELDVictimKind::Contender) { return; }
    const FVector Centre = Actor.GetActorLocation();
    // A push's own arrival at a wall is shown by its slam (ELDMechanicFx::WallSlam / WallBump at the contact): the walking
    // contact effect is not played over it.
    bool bPushContact = IsDashing() && bKnockbackMotion;
    if (PlannedWallHit)
    {
        bPushContact = true;
        // Navigation can stop a push one ground sample before the physics capsule hits the wall.
        // Publish the original swept surface point only when the character reaches that landing.
        if (PlannedWallHit->GetComponent() && FVector::DistSquared2D(GetActorFeetLocation(), PlannedWallFoot) <= 4.)
        {
            StepWallHits.Add(*PlannedWallHit);
            PlannedWallHit.Reset();
        }
        else if (!IsDashing()) { PlannedWallHit.Reset(); }
    }
    TouchingWalls.RemoveAll([&Centre, &Actor](const FHitResult& Last)
    {
        const UPrimitiveComponent* Wall = Last.GetComponent();
        if (!Wall || FVector::DotProduct(Centre - Last.Location, Last.ImpactNormal) > 2.) { return true; }
        // A sampled push may stop short of the face. Keep the gap accepted on first contact while still on that face.
        const FVector Extent = Actor.GetCapsuleComponent()->Bounds.BoxExtent.ComponentMax((Last.Location - Last.ImpactPoint).GetAbs());
        return !Wall->Bounds.GetBox().ExpandBy(Extent + FVector(2.)).IsInsideOrOn(Centre);
    });
    for (const FHitResult& Hit : StepWallHits)
    {
        if (TouchingWalls.ContainsByPredicate([&Hit](const FHitResult& Last)
            { return Last.GetComponent() == Hit.GetComponent() && FVector::DotProduct(Last.ImpactNormal, Hit.ImpactNormal) > .95; }))
        { continue; }
        FHitResult& Last = TouchingWalls.Add_GetRef(Hit);
        Last.Location = Centre;
        if (!bPushContact || LDMechanicFeel::Legacy()) { Mode.ShowPlayerWallImpact(Body, Actor, Hit.ImpactPoint); }
    }
}

bool ULDCharacterMovementComponent::AdvanceAuthorityMovement(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body,
    const FVector& Input, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Mode=GetWorld()->GetAuthGameMode<ALDGameMode>();
    ALDCharacter* Current=nullptr;
    const double Delta=Step.EndServerSeconds-Step.StartServerSeconds;
    if (!Mode || !CharacterOwner || !CharacterOwner->HasAuthority() || IsComponentTickEnabled()
        || bAuthorityMovementRunning || NativeWritePermit || Input.ContainsNaN() || Input.SizeSquared()>1.+UE_SMALL_NUMBER
        || !FMath::IsFinite(Delta) || Delta<=0 || Delta>MAX_flt
        || Mode->ValidateWritePermit(Permit,ELDCommitPhase::Motion)!=ELDCommitReject::None
        || Mode->ValidateMotionStep(Step,Body)!=ELDCommitReject::None
        || Mode->ResolveBody(Step.Match,Body,Current)!=ELDCommitReject::None || Current!=CharacterOwner)
    {
        Error=TEXT("Native movement rejected a stale, duplicate, tick-enabled or unpermitted body step.");
        return false;
    }
    if (AuthorityIntegrationCount==MAX_uint64)
    { Error=TEXT("Native integration counter exhausted."); return false; }
    TGuardValue<bool> Running(bAuthorityMovementRunning,true);
    TGuardValue<bool> StationaryInput(bStationaryAuthorityInput,Input.IsZero());
    TGuardValue<const FLDGameplayWritePermit*> Scope(NativeWritePermit,&Permit);
    TGuardValue<FLDCombatBodyRef> Binding(NativeBody,Body);
    StepWallHits.Reset();
    const uint64 Before=AuthorityIntegrationCount;
    CharacterOwner->ConsumeMovementInputVector();
    const auto* Walker=Cast<ALDCharacter>(CharacterOwner);
    if (!Input.IsNearlyZero() && !(Walker && Mode->Combat && Mode->Combat->HoldsCastFacing(*Walker)))
    { CharacterOwner->SetActorRotation(FRotator(0,Input.Rotation().Yaw,0)); }
    FGuid Stream;
    const auto* Registry=GetWorld()->GetSubsystem<ULDMapRegistry>();
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_Begin);
        if (!Registry || !Mode->ReadBodyMotionStream(Step.Match,Body,Stream,Error)
            || !BeginNativeMotionCapture(Step,Body,Stream,Registry->Revision(),Error))
        { return false; }
    }
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_Move);
        ControlledCharacterMove(Input,float(Delta));
    }
    TSharedPtr<const FLDNativeMotionBatch> Batch;
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_Finish);
        if (!FinishNativeMotionCapture(Batch,Error)) { return false; }
    }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDMotion_Commit);
    const uint64 Integrations=AuthorityIntegrationCount-Before;
    const bool bNaN=CharacterOwner->GetActorLocation().ContainsNaN();
    const ELDCommitReject Commit=Integrations!=1 || bNaN ? ELDCommitReject::None : Mode->CompleteNativeMotion(Step,Body,Permit,MoveTemp(Batch));
    if (Integrations!=1 || bNaN || Commit!=ELDCommitReject::None)
    {
        Error=FString::Printf(TEXT("Native movement did not commit exactly once for its issued body step. body=%s entity=%s life=%u step=%llu integrations=%llu nan=%d commit_reject=%u mode=%d pos=%s floor=%s walkable=%d"),
            *GetNameSafe(CharacterOwner),*LDLog::Id(Body.Victim.EntityId),Body.Victim.Life,Step.StepSerial,Integrations,bNaN?1:0,uint32(Commit),
            int32(MovementMode),*CharacterOwner->GetActorLocation().ToCompactString(),*GetNameSafe(CurrentFloor.HitResult.GetActor()),
            CurrentFloor.IsWalkableFloor()?1:0);
        return false;
    }
    PublishWallContacts(*Mode, Body, *Current);
    // The authority clock advances in whole milliseconds; the frame is shown up to one later (PresentationLeadSeconds).
    const double Offset=GetWorld()->GetTimeSeconds()-Step.EndServerSeconds;
    if (LastStepEndSeconds<0 || Offset<LeadOriginSeconds || Offset>LeadOriginSeconds+.05) { LeadOriginSeconds=Offset; }
    LastStepEndSeconds=Step.EndServerSeconds;
    Error.Reset();
    return true;
}

double ULDCharacterMovementComponent::PresentationLeadSeconds() const
{
    if (LastStepEndSeconds<0 || !GetWorld()) { return 0; }
    return FMath::Clamp(GetWorld()->GetTimeSeconds()-LeadOriginSeconds-LastStepEndSeconds,0.,.002);
}
