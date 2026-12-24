#pragma once
#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Navigation/LDNavigationComponent.h"
#include "Character/LDNativeMotionTypes.h"
#include "Combat/LDCombatSourceRules.h"
#include "LDCharacterMovementComponent.generated.h"

struct FLDObjectiveView;

namespace LDDashCurve
{
    // Deterministic EaseOutCubic progress 1 - (1 - t)^3 on [0, 1] for voluntary dashes (#335 §3.1).
    LOCKDOWN_API double EaseOutCubic(double NormalizedTime);
    // The cubic (Hermite) progress on [0, 1] from 0 to 1 that ends at rest and starts at StartRatio times EaseOutCubic's start
    // speed (3 x the mean): StartRatio 1 is EaseOutCubic, 0 a smooth start from rest. StartRatio is clamped to [0, 1], where the
    // progress never runs backwards.
    LOCKDOWN_API double BlendedProgress(double NormalizedTime, double StartRatio);
    // D 丝滑档: the share of a fresh voluntary dash (EaseOutCubic over DistanceCm in DurationSeconds) at which its speed has
    // fallen to MoveSpeedCmPerSec. The dash ends there instead of crawling through its slow tail (it still covers its whole
    // distance, FLDRootMotionSource_EaseOutDash::EndFraction), so the walk takes over at full speed. 1 when there is no walking
    // speed or the dash never runs faster than walking; never below MinReleaseFraction, so only the tail is cut.
    inline constexpr double MinReleaseFraction = .6;
    LOCKDOWN_API double ReleaseFraction(double DistanceCm, double DurationSeconds, double MoveSpeedCmPerSec);
    // The shortest share of a curve a source may run: a push stopped by a wall right in front of it runs the first sliver.
    inline constexpr double MinCurveFraction = .01;
    // Mechanics phase 2 "快出、硬停" (PO-approved 2026-12-20): a push leaves as fast as BlendedProgress (StartRatio x 3 x the mean)
    // but still runs at KnockEndSpeedRatio() x its mean speed at its end and stops there, instead of crawling through a near
    // motionless tail its window still locked. The same distance in the same time; the cubic (Hermite) progress with those end
    // speeds never runs backwards for StartRatio in [0, 1] and an end ratio in [0, 3]. The ratio is COMBAT.KnockEndSpeedRatio:
    // the authority sets it from its content (SetKnockEndSpeedRatio) and each push carries it to its clients.
    inline constexpr double DefaultKnockEndSpeedRatio = .6;
    LOCKDOWN_API double KnockEndSpeedRatio();
    LOCKDOWN_API void SetKnockEndSpeedRatio(double Ratio);
    LOCKDOWN_API double KnockProgress(double NormalizedTime, double StartRatio, double EndRatio = KnockEndSpeedRatio());
    // The normalized time at which BlendedProgress(t, StartRatio) (bHardStop: KnockProgress) reaches Share (clamped to [0, 1]):
    // where a push along the whole curve meets a wall at Share of its distance, still moving.
    LOCKDOWN_API double TimeAtProgress(double Share, double StartRatio, bool bHardStop = false, double EndRatio = KnockEndSpeedRatio());
}

USTRUCT()
struct LOCKDOWN_API FLDRootMotionSource_EaseOutDash : public FRootMotionSource_ConstantForce
{
    GENERATED_BODY()

    FLDRootMotionSource_EaseOutDash() = default;
    virtual ~FLDRootMotionSource_EaseOutDash() = default;

    // The start speed as a share of the fresh ease-out start (LDDashCurve::BlendedProgress): 1 for a dash or a push from rest,
    // less for a push that lands on a body already moving slower along it.
    UPROPERTY() float StartSpeedRatio = 1.f;
    // The share of the curve the source runs (LDDashCurve::ReleaseFraction; 1 for a push): its duration is that share of the
    // curve's, and the curve up to there is scaled to the whole distance.
    UPROPERTY() float EndFraction = 1.f;
    // A push runs the hard-stop curve (LDDashCurve::KnockProgress); a voluntary dash the ease-out one.
    UPROPERTY() bool bHardStop = false;
    // A push's end speed as a share of its mean (COMBAT.KnockEndSpeedRatio at the authority when it started).
    UPROPERTY() float EndSpeedRatio = float(LDDashCurve::DefaultKnockEndSpeedRatio);
    double Curve(double NormalizedTime) const
    {
        return bHardStop ? LDDashCurve::KnockProgress(NormalizedTime, StartSpeedRatio, EndSpeedRatio)
            : LDDashCurve::BlendedProgress(NormalizedTime, StartSpeedRatio);
    }
    double Progress(double NormalizedTime) const
    {
        const double End = FMath::Clamp(double(EndFraction), LDDashCurve::MinCurveFraction, 1.);
        return Curve(NormalizedTime * End) / Curve(End);
    }

    virtual FRootMotionSource* Clone() const override;
    virtual void PrepareRootMotion(
        float SimulationTime,
        float MovementTickTime,
        const ACharacter& Character,
        const UCharacterMovementComponent& MoveComponent) override;
    virtual UScriptStruct* GetScriptStruct() const override;
    virtual FString ToSimpleString() const override;
    virtual bool NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess) override;
};

template<>
struct TStructOpsTypeTraits<FLDRootMotionSource_EaseOutDash> : public TStructOpsTypeTraitsBase2<FLDRootMotionSource_EaseOutDash>
{
    enum
    {
        WithNetSerializer = true,
        WithCopy = true
    };
};

struct FLDNetworkMoveData : FCharacterNetworkMoveData
{
    FLDMoveIdentity Navigation;
    virtual void ClientFillNetworkMoveData(const FSavedMove_Character& Move,ENetworkMoveType Type) override;
    virtual bool Serialize(UCharacterMovementComponent& Movement,FArchive& Ar,UPackageMap* Map,ENetworkMoveType Type) override;
};
struct FLDNetworkMoveDataContainer : FCharacterNetworkMoveDataContainer
{
    FLDNetworkMoveData Moves[3];
    FLDNetworkMoveDataContainer(){NewMoveData=&Moves[0];PendingMoveData=&Moves[1];OldMoveData=&Moves[2];}
};

// Owner prediction of a walk: the owning client starts walking in the click frame and the server starts the same order
// when the request arrives, so both stand at the same point at the instant the server checks a client move sent at the
// same moment; what is left is frame and arrival quantization. While either side walks, an error within
// MaxSpeed*WalkLeadSeconds+WalkSlackCm is no correction. At rest, under root motion (dash, knockback) and in another
// movement mode the native check stands.
namespace LDOwnerPrediction
{
    inline constexpr double WalkLeadSeconds=.1;
    inline constexpr double WalkSlackCm=10.;
    LOCKDOWN_API bool AcceptsWalkError(const FVector& ServerMinusClient, double MaxSpeedCmPerSec);
}

// Owner corrections are still applied to the capsule immediately. Only the local model/camera ease back afterwards.
struct LOCKDOWN_API FLDOwnerCorrectionSmoothing
{
    FVector Offset=FVector::ZeroVector;
    void Reconcile(const FVector& OldPresented, const FVector& NewPosition, double MaxSmoothCm, double SnapCm);
    void Advance(float DeltaSeconds, float SmoothSeconds);
};

// Whether any other Lockdown body's capsule comes within reach of this body's separation query (BodySeparation: a capsule
// one centimetre wider than the own). False proves the separation is zero; true decides nothing. The bodies are listed once
// per authority step and read where they stand now (earlier bodies of the step have moved).
namespace LDBodyNear
{
    LOCKDOWN_API bool AnyBodyNear(const UCharacterMovementComponent& Movement, uint64 StepSerial);
}

UCLASS()
class LOCKDOWN_API ULDCharacterMovementComponent : public UCharacterMovementComponent
{
    GENERATED_BODY()
public:
    ULDCharacterMovementComponent();
    // LDBodyNear's step list: the capsule's transform changed (its TransformUpdated) or its shape did, since it was listed.
    void NoteBodyMoved(USceneComponent* Moved=nullptr, EUpdateTransformFlags Flags=EUpdateTransformFlags::None,
        ETeleportType Teleport=ETeleportType::None);
    // Kept by LDBodyNear: the capsule watched for moves, and this body's place in the current step list (Id 0: none).
    TWeakObjectPtr<USceneComponent> WatchedCapsule;
    FDelegateHandle WatchedCapsuleHandle;
    int32 BodyListSlot=INDEX_NONE;
    uint64 BodyListId=0;
    virtual void PerformMovement(float DeltaSeconds) override;
    virtual float GetMaxSpeed() const override;
    // Spec §8.3 ice inertia: acceleration and braking scaled by the authoritative movement parameter (server: Combat; owning
    // client: its owner view), so prediction and correction agree.
    virtual float GetMaxAcceleration() const override;
    virtual float GetMaxBrakingDeceleration() const override;
    float AccelScale() const;
    // The braking deceleration and ground friction scales from the same source (路面结冰 slides and drifts).
    void InertiaScales(float& OutBrake, float& OutFriction) const;
    virtual FNetworkPredictionData_Client* GetPredictionData_Client() const override;
    virtual void MoveAutonomous(float TimeStamp,float Delta,uint8 Flags,const FVector& Accel) override;
    virtual bool ForcePositionUpdate(float DeltaTime) override;
    virtual void ServerMove_PerformMovement(const FCharacterNetworkMoveData& MoveData) override;
    virtual bool ServerShouldUseAuthoritativePosition(float ClientTimeStamp, float DeltaTime, const FVector& Accel,
        const FVector& ClientWorldLocation, const FVector& RelativeClientLocation,
        FMovementBaseInterfaceData* ClientBase, FName ClientBaseBoneName, uint8 ClientMovementMode) override;
    // Server: counts the client moves this server answers with a correction (the Host's per-connection playtest summary).
    virtual bool ServerCheckClientError(float ClientTimeStamp, float DeltaTime, const FVector& Accel,
        const FVector& ClientWorldLocation, const FVector& RelativeClientLocation,
        FMovementBaseInterfaceData* ClientBase, FName ClientBaseBoneName, uint8 ClientMovementMode) override;
    // Server: a walking owner's position error within LDOwnerPrediction::AcceptsWalkError is no error.
    using UCharacterMovementComponent::ServerExceedsAllowablePositionError;
    virtual bool ServerExceedsAllowablePositionError(float ClientTimeStamp, float DeltaTime, const FVector& Accel,
        const FVector& ClientWorldLocation, const FVector& RelativeClientLocation,
        FMovementBaseInterfaceData* ClientBase, FName ClientBaseBoneName, uint8 ClientMovementMode) override;
    uint32 ServerCorrectionCount=0;
    // Server: client moves whose walking lead stayed inside the prediction bound (no correction sent).
    uint64 ServerAcceptedWalkLeads=0;
    bool AdvanceAuthorityMovement(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body,
        const FVector& Input, const FLDGameplayWritePermit& Permit, FString& Error);
    // Demo dash on the server authority body: one planar override root-motion source (Distance/Duration,
    // zero finish velocity) integrated by the issued authority steps; never a teleport.
    // bKnockback: a forced push, which other bodies block like static geometry (#198 F C02); a voluntary dash runs
    // through bodies.
    // Every displacement (dash, knockback, pull, camp lunge) ends on legal ground with a walking route back
    // (LandedDashDistance; a voluntary dash where PlanDashLanding puts it, sliding along a wall it meets); the speed stays, so a shortened one ends earlier. A push stops before the first obstacle on its
    // straight line; when static geometry facing it stopped it, that is the push's real block once its motion ends.
    bool StartDemoDash(const FVector& Direction, double DistanceCm, double DurationSeconds, FString& Error, bool bKnockback=false);
    // How far a displacement from Foot along Direction may travel: up to the last ground LDGroundLanding accepts (legal
    // ground reached by a complete walking route from the start), 0 when there is none. A push (bPush) travels only its
    // straight line of legal ground (LDGroundLanding::ResolvePush); OutWall, when given, tells whether static geometry
    // facing it is what stopped it short. False only on a query error.
    static bool LandedDashDistance(const class ULDMapRegistry& Registry, const FVector& Foot, const FVector& Direction,
        double DistanceCm, const FCollisionShape& Capsule, double& OutCm, FString& Error, bool bPush = false,
        TWeakObjectPtr<AActor>* OutWall = nullptr, FHitResult* OutWallContact = nullptr);
    // Where a voluntary dash lands, as a planar offset from Foot: LandedDashDistance's landing along the aim. A wall (a thick
    // container, a building) the straight landing stopped short of does not shorten it: the dash keeps the budget the native
    // walk spends sliding along that wall (as far as the slide stays on legal ground with a walking route back); only ground
    // the walk cannot stand on (a ledge, a drop, the sea) or a head-on wall shortens it. When a walking capsule along that line
    // would meet static geometry it only grazes (its centre line passes clear of it, or meets it within DashEdgeRadii capsule
    // radii of the obstacle's side edge: a pillar's or a box's corner), the dash turns past that edge by at most DashSlipDegrees,
    // just enough for its capsule to clear it by up to a capsule radius, keeping its length, provided that line is clear and
    // lands on legal ground. Otherwise (a wall met farther from any edge, head-on or oblique) the aim stands and the dash slides
    // along what it meets. Zero when nothing lands. False only on a query error.
    static constexpr double DashSlipDegrees = 40.;
    static constexpr double DashEdgeRadii = 1.1;
    static bool PlanDashLanding(const class ULDMapRegistry& Registry, const FVector& Foot, const FVector& Direction,
        double DistanceCm, const FCollisionShape& Capsule, FVector& OutEnd, FString& Error);
    // The first static geometry a walking capsule meets on the straight way from the foot FromFoot to To (planar), following
    // the walkable support every LDGroundLanding::StepCm with the lower step height cut away (the walk steps over it): a face
    // too steep to walk on, or a drop deeper than a step (with bLedgeSides, also beside the line under either capsule side).
    // False when the way is clear. bOutLedge tells a drop (no face was struck); OutFoot is where the walk stands when it is
    // stopped (the capsule touching the face, or the last support before the drop).
    static bool FindDashBlock(const class ULDMapRegistry& Registry, const FVector& FromFoot, const FVector& To,
        const FCollisionShape& Capsule, FHitResult& OutHit, bool bLedgeSides = false, bool* bOutLedge = nullptr,
        FVector* OutFoot = nullptr);
    // #198 F C02: the first real block of the current push (a body, or registered static geometry facing the push; walkable
    // support and grazing slides are none). Watching starts with WatchKnockbackBlock and ends with the first fact.
    // Phase 2C pin: RemainingCm is the push distance still to go when the block stopped it (the planned distance its landing
    // fell short by, plus what the running push had left); Surface the struck wall's material class (presentation only),
    // Contact the struck point.
    struct FKnockbackBlock
    {
        bool bBody=false;
        TWeakObjectPtr<AActor> Blocker;
        FVector Direction=FVector::ZeroVector;
        double RemainingCm=0;
        ELDWallSurface Surface=ELDWallSurface::Concrete;
        FVector Contact=FVector::ZeroVector;
    };
    // The material class of a blocking hit (LDCombatSourceRules::WallSurfaceOf): a bag's blocker is a creation; the hit
    // part's LDSurface:* tag (or its actors'), else its static mesh's name, picks rail or concrete.
    static ELDWallSurface SurfaceOf(const FHitResult& Hit);
    void WatchKnockbackBlock() { bWatchKnockbackBlock=true; KnockbackBlock.Reset(); }
    // The native block, else (once the push's motion has ended) the static geometry its landing stopped short of.
    TOptional<FKnockbackBlock> TakeKnockbackBlock();
    void StopKnockbackWatch() { bWatchKnockbackBlock=false; KnockbackBlock.Reset(); ClampedBlock.Reset(); }
    // Sweeps the current capsule along a planar direction against static geometry; false only when it is immediately blocked
    // by a surface facing the dash within DashHeadOnDegrees of head-on whose slide has no room (the dash's tangential share
    // along that face is nil, or that way is closed within half the probe: a dead end). Any other wall is slid along.
    static constexpr double DashHeadOnDegrees = 8.;
    bool CanStartDash(const FVector& Direction, double ProbeCm) const;
    // The dash root motion is running: its moves pass through other bodies (#97), static geometry still stops it.
    bool IsDashing() const;
    // The seconds the running dash or push root motion has left (0 when none runs).
    double DashSecondsLeft() const;
    bool IsKnockbackMotion() const { return bKnockbackMotion; }
    // P1-A: the latest root motion was a push and the body is still off its feet from it: the push still runs, or the body
    // falls (a fall after a push, before the next dash, counts too).
    bool IsKnockbackAirborne() const { return bKnockbackMotion && (IsDashing() || IsFalling()); }
    bool CanFinishKnockback() const { return bKnockbackMotion && bWatchKnockbackBlock && !bKnockbackCutShort && !ClampedBlock.IsSet(); }
    // The push still running: its planar velocity and the seconds it has left; false when no push is running.
    bool KnockbackLeft(FVector& OutVelocity, double& OutSeconds) const;
    // The distance the running push has still to go, and what it would have left now had it not been stretched by
    // StretchSeconds (the same distance over its duration less StretchSeconds, the same curve), and its planar heading; false
    // when no push is running.
    bool KnockbackLeftCm(double StretchSeconds, double& OutLeftCm, double& OutUnstretchedLeftCm, FVector& OutHeading) const;
    void StopDemoDash();
    virtual void StartFalling(int32 Iterations, float RemainingTime, float TimeTick, const FVector& Delta, const FVector& SubLocation) override;
    virtual void PhysWalking(float DeltaSeconds, int32 Iterations) override;
    // Soft body collision: the authority adds the separation from overlapping bodies (LDPathSteering::SeparationVelocity) to
    // this step's walking velocity once, and a body only being separated never walks off a ledge.
    virtual void CalcVelocity(float DeltaTime, float Friction, bool bFluid, float BrakingDeceleration) override;
    virtual bool CanWalkOffLedges() const override;
    virtual void PhysFalling(float DeltaSeconds, int32 Iterations) override;
    // MOVE_Flying is only the combat leap (ALDCombatDirector::StartLeap), whose arc the director places every tick; under
    // native capture the flying physics never integrates input or velocity, so a steering body cannot sweep unwitnessed.
    virtual void PhysFlying(float DeltaSeconds, int32 Iterations) override;
    virtual FVector NewFallVelocity(const FVector& InitialVelocity, const FVector& Gravity, float DeltaTime) const override;
    virtual void MoveAlongFloor(const FVector& InVelocity, float DeltaSeconds, FStepDownResult* OutStepDownResult) override;
    virtual bool StepUp(const FVector& GravityDirection, const FVector& Delta, const FHitResult& Hit, FStepDownResult* OutStepDownResult) override;
    virtual FVector GetLedgeMove(const FVector& OldLocation, const FVector& Delta, const FFindFloorResult& OldFloor) const override;
    virtual bool CheckFall(const FFindFloorResult& OldFloor, const FHitResult& Hit, const FVector& Delta,
        const FVector& OldLocation, float RemainingTime, float TimeTick, int32 Iterations, bool MustJump) override;
    using UMovementComponent::SafeMoveUpdatedComponent;
    virtual bool SafeMoveUpdatedComponent(const FVector& Delta, const FQuat& Rotation, bool Sweep,
        FHitResult& Hit, ETeleportType Teleport=ETeleportType::None) override;
    virtual bool ResolvePenetrationImpl(const FVector& Adjustment, const FHitResult& Hit, const FQuat& Rotation) override;
    virtual void AdjustFloorHeight() override;
    // A body riding a moving base (another body under its feet) follows it outside the timed step: an adjustment.
    virtual void UpdateBasedMovement(float DeltaSeconds) override;
    virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode) override;
    virtual void FindFloor(const FVector& CapsuleLocation, FFindFloorResult& OutFloorResult,
        bool UseCachedLocation, const FHitResult* DownwardSweepResult=nullptr) const override;
    virtual void OnClientCorrectionReceived(FNetworkPredictionData_Client_Character& ClientData,float TimeStamp,FVector NewLocation,FVector NewVelocity,FMovementBaseInterfaceData* NewBase,FName NewBaseBoneName,bool bHasBase,bool bBaseRelativePosition,uint8 ServerMovementMode,FVector ServerGravityDirection) override;
    virtual bool ClientUpdatePositionAfterServerUpdate() override;
    void AdvanceOwnerPresentation(float DeltaSeconds);
    FVector OwnerPresentationOffset() const { return OwnerSmoothing.Offset; }
    // Authority body: how far the world clock is past the last integrated step (the driver issues whole milliseconds, so up
    // to one), at most 2 ms. The shown body leads by Velocity times it, so its per-frame travel follows rendered time.
    double PresentationLeadSeconds() const;
    uint32 CorrectionCount=0;
    double MaxCorrectionCm=0;
    double LastCorrectionCm=0;
    uint64 AuthorityIntegrationCount=0, RejectedAuthorityMoves=0, NetworkBookkeepingMoves=0, SuppressedNetworkSimulationMoves=0;
    uint64 AuthorityStationarySteps=0;
    double AuthorityIntegratedSeconds=0;
protected:
    // bIgnoreBodies: the own movement step's soft body collision (PerformMovement) applied to the overlap test without
    // switching the capsule's pawn response.
    bool TryAdvanceStationaryMovement(float DeltaSeconds, bool bIgnoreBodies = false);
    // The dash root motion itself (no authority or Demo-world gate): a planar override force covering DistanceCm along
    // EaseOutCubic in DurationSeconds that stops against blocking geometry and ends with zero velocity. A voluntary dash ends
    // early, once its speed has fallen to the body's walking speed (LDDashCurve::ReleaseFraction), still covering DistanceCm.
    // Only StartDemoDash and the isolated native probes call it.
    // StopCm (0 = none, else below DistanceCm): a push that meets a wall there runs the curve of the whole DistanceCm in
    // DurationSeconds and ends where it reaches StopCm, at the speed it has there (its contact).
    bool ApplyDashRootMotion(const FVector& Direction, double DistanceCm, double DurationSeconds, FString& Error, double StopCm=0.);
    virtual void HandleImpact(const FHitResult& Hit, float TimeSlice, const FVector& MoveDelta) override;
    virtual bool MoveUpdatedComponentImpl(const FVector& Delta, const FQuat& Rotation, bool Sweep,
        FHitResult* Hit=nullptr, ETeleportType Teleport=ETeleportType::None) override;
#if WITH_DEV_AUTOMATION_TESTS
    bool BeginIsolatedNativeMotionProbe(float DeltaSeconds, FString& Error);
    bool EndIsolatedNativeMotionProbe(TSharedPtr<const FLDNativeMotionBatch>& Out, FString& Error);
    void SetKnockbackMotionForProbe(bool bKnockback) { bKnockbackMotion=bKnockback; }
#endif
private:
    friend class FLDPlayerWallContactProbe;
    void RememberStationarySupport();
    void PublishWallContacts(class ALDGameMode& Mode, const FLDCombatBodyRef& Body, const ALDCharacter& Actor);
    TArray<FHitResult, TInlineAllocator<2>> StepWallHits;
    TArray<FHitResult, TInlineAllocator<2>> TouchingWalls;
    TOptional<FHitResult> PlannedWallHit;
    FVector PlannedWallFoot = FVector::ZeroVector;
    bool bKnockbackMotion=false;
    bool bKnockbackCutShort=false;
    // The planned push distance its landing fell short of (a wall ahead): part of a block's RemainingCm.
    double KnockbackShortCm=0;
    bool bWatchKnockbackBlock=false;
    // The world-minus-authority clock offset (its least seen value: the authority origin) and the last integrated step's end.
    double LeadOriginSeconds=0;
    double LastStepEndSeconds=-1;
    // This authority step's separation still to add, and what was added (taken off the velocity after the step).
    FVector PendingSeparation=FVector::ZeroVector;
    FVector AppliedSeparation=FVector::ZeroVector;
    FVector BodySeparation(const class ALDGameMode& Mode) const;
    TOptional<FKnockbackBlock> KnockbackBlock;
    TOptional<FKnockbackBlock> ClampedBlock;
    TWeakObjectPtr<UPrimitiveComponent> StationaryFloor;
    FTransform StationaryFloorTransform;
    FVector StationaryCapsuleSize=FVector::ZeroVector;
    FLDWorldRevision StationaryWorld;
    FLDCombatBodyRef StationaryBody;
    struct FNativeCapture;
    TSharedPtr<FNativeCapture> NativeCapture;
    uint64 NativeRecordSequence=0;
    bool BeginNativeMotionCapture(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body,
        const FGuid& Stream, const FLDWorldRevision& World, FString& Error);
    bool FinishNativeMotionCapture(TSharedPtr<const FLDNativeMotionBatch>& Out, FString& Error);
    void CaptureNativeSupport() const;
    bool bAuthorityMovementRunning=false;
    bool bStationaryAuthorityInput=false;
    bool bNativeIntegrationActive=false;
    const FLDObjectiveView* MovementFence=nullptr;
    // 淫人王: the brawl ring whose rails hold this body's own movement in during this step (null: none, or no brawl).
    const class ALDBrawlArena* RingHold=nullptr;
    const FLDGameplayWritePermit* NativeWritePermit=nullptr;
    FLDCombatBodyRef NativeBody;
    FLDNetworkMoveDataContainer NetworkMoves;
    FLDOwnerCorrectionSmoothing OwnerSmoothing;
    TOptional<FVector> BeforeCorrection;
};
