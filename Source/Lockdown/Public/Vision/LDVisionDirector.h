#pragma once
#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "GameFramework/Actor.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Navigation/LDNavigationComponent.h"
#include "World/LDWorldQueryTypes.h"
#include "Vision/LDViewTypes.h"
#include "Region/LDMapGeometry.h"
#include "UObject/ObjectKey.h"
#include "Vision/LDVisionSupport.h"
#include "LDVisionDirector.generated.h"
class ALDPlayerController;
class ALDWorldViewRelay;
class ALDCharacter;
class ALDGameMode;
class UPrimitiveComponent;
class FLDDemoContentSnapshot;
struct FLDDemoWorldGeometry;
struct FLDDemoRational;

enum class ELDSightResult : uint8 { Visible, OutOfRange, Blocked, InvalidPoint, StaleWorld };
enum class ELDObservationPurpose : uint8 { Inspect, NewAttackOrder, AttackMoveCandidate, AttackStart };
enum class ELDObservedResolve : uint8 { Resolved, TargetUnavailable, ObserverUnavailable, AuthorityFault };

namespace LDObservation
{
    LOCKDOWN_API double HeightRadiusScale(const FLDDemoVisionRangeParameters& Parameters, double SourceGroundZ, double TargetGroundZ);
    // P1-D 坡道视线对称: two supporting points are joined by walkable ground when the ground under the straight line between
    // them is walkable slope (no steeper than the body's walkable floor angle) and steps: every run of steeper ground
    // (a riser, a sloped face) rises or drops by at most one step, MaxStepHeight plus the movement's floor-distance
    // tolerance. A cliff, a platform lip or a wall top breaks it. Samples lie so densely that the steepest walkable
    // slope rises at most MaxStepHeight between neighbours; steeper pieces are bisected down to 2 cm, so several short
    // treads between two samples count as separate steps.
    // GroundAt returns the support at Point within [LowZ, HighZ], false when there is none.
    struct FWalkableBreak
    {
        // Where the profile stopped: the sample, the height before it and, when there was support, its height.
        FVector2D Point = FVector2D::ZeroVector;
        double PreviousZ = 0, Z = 0;
        bool bSupported = false;
    };
    LOCKDOWN_API bool WalkableProfile(const FVector& FromGround, const FVector& ToGround,
        TFunctionRef<bool(const FVector2D& Point, double LowZ, double HighZ, double& OutZ)> GroundAt,
        FWalkableBreak* OutBreak = nullptr);
    // Keeps the schedule's phase across ordinary late frames; after a stall it skips the missed intervals instead
    // of replaying them, so a caller samples the current pose once.
    inline int64 NextSampleDue(int64 NowMs, int64 DueMs, int64 PeriodMs, bool bStarted)
    { return !bStarted || NowMs - DueMs > PeriodMs ? NowMs + PeriodMs : DueMs + PeriodMs; }

    // Authority-time sight to a target: only Visible resolves; OutOfRange/Blocked are ordinary unavailability.
    // InvalidPoint/StaleWorld break a body or world invariant and surface as a fault, never as a missing target.
    inline ELDObservedResolve ResolveFromSight(ELDSightResult Sight)
    {
        switch (Sight)
        {
        case ELDSightResult::Visible: return ELDObservedResolve::Resolved;
        case ELDSightResult::OutOfRange:
        case ELDSightResult::Blocked: return ELDObservedResolve::TargetUnavailable;
        default: return ELDObservedResolve::AuthorityFault;
        }
    }
    // A hit identity is scoped to one fresh observation handle, so observers cannot correlate server hit identities.
    LOCKDOWN_API FGuid ScopedHitId(const FGuid& Handle, const FGuid& HitId);
}

// Valid only inside the calling authority phase; never cached, serialized or shown.
struct FLDAuthorityTargetSample
{
    FLDCombatBodyRef Target;
    FVector FootCm = FVector::ZeroVector;
    FLDWorldRevision World;
    double SampledAtSeconds = 0;
    // The support height sight measured the target at; unset falls back to FootCm.Z.
    TOptional<double> SightGroundZ;
};

// Server-only ObservedDeath fact with its core binding. Never serialized.
struct FLDObservedTerminationFact
{
    FLDObservedUnitTermination Wire;
    FLDMatchContext Match;
    FLDVictimKey Victim;
    double OccurredAtSeconds = 0;
};

// One registered body at one authority sample, read from the core body/combat owners.
struct FLDObservedTarget
{
    FLDCombatBodyRef Body;
    FVector FootCm = FVector::ZeroVector;
    FLDObservedUnitView Presented; // authorized fields; Handle/Epoch/StateRevision are observer-local
    int64 CleanseAtMs = -1; // authority only, used to scope the event to a visibility interval
    // Authority only (P1-D): who caused Presented's EventCue; a resisted control or nullified hit (EventResisted / EventImmune)
    // with a valid source reaches only an observer that is that source or sees it (FLDObserverLedger::Sample).
    FGuid EventSourceEntity;
};

// Runtime sight uses native scene collision; data/import fixtures can build the approved polygon model.
// The importer guarantees every authored sight blocker is a
// strictly convex polygon or an upright cylinder standing on one flat level, taller than the sight sample height.
// Range is horizontal and varies smoothly with the actual relative supporting heights. Terrain is tested from
// the observer's virtual eye to the target ground. Downhill terrain exempts only the connected departure plane's
// near-foot blind spot; subsequent terrain and ordinary props retain actual occlusion. No mesh identity or
// quantized world-height tier grants sight.
// Terrain occlusion is mutual between two feet joined by walkable ground (LDObservation::WalkableProfile: a ramp, a
// stair or a walkable slope): a line terrain hides only one way is visible both ways, each within its own range. Across a
// cliff or platform lip the high side keeps its one-way view; prop occlusion is never made mutual.
class LOCKDOWN_API FLDSightGeometry
{
public:
    bool Build(const FLDDemoWorldGeometry& Geometry, const FLDWorldRevision& InWorld, const FLDDemoRational& InRadius,
        const FLDDemoVisionRangeParameters& RangeParameters, FString& Error, UWorld* NativeScene = nullptr,
        const LDDemoWorld::FTerrain* NativeTerrain = nullptr, bool bLazyCoverage = false);
    bool IsValid() const { return World.IsValid() && RadiusCm > 0; }
    const FLDWorldRevision& Revision() const { return World; }
    double Radius() const { return RadiusCm; }
    double MaximumRadius() const { return RadiusCm * DownhillScale; }
    // APP_SPEC 大雾: shortens every sight line by CutBp of the built radius (0 restores it); true when the radius changed.
    bool SetRadiusCut(int64 CutBp);
    double RadiusForHeights(double SourceGroundZ, double TargetGroundZ) const;
    // The support-surface height a sight query uses for this foot point (the foot's own Z without native support).
    double GroundZ(const FVector& Foot) const;
    struct FQueryDiagnostics
    {
        uint64 TerrainBuilds=0,PropBuilds=0,DepartureCalls=0,Scopes=0;
        double TerrainBuildSeconds=0,PropBuildSeconds=0,DepartureSeconds=0,ScopeSeconds=0;
    };
    const FQueryDiagnostics& QueryDiagnostics()const{return Diagnostics;}
    const FVector2D& MinCm() const { return Min; }
    const FVector2D& MaxCm() const { return Max; }
    const FBox2D& CoverageBounds() const { return CoverageWorldBounds; }
    bool InBounds(const FVector& FootCm) const;
    ELDSightResult Trace(const FVector& SourceFootCm, const FVector& TargetFootCm, double FixedRangeCm = 0.) const;
    // Whether the two feet's supports are joined by walkable ground, the condition under which Trace makes terrain
    // occlusion mutual (LDObservation::WalkableProfile). False for an invalid sight or a point off the ground; OutBreak
    // then tells where the profile stopped (diagnostics only).
    bool WalkableConnection(const FVector& SourceFootCm, const FVector& TargetFootCm,
        LDObservation::FWalkableBreak* OutBreak = nullptr) const;
    // Skill reach (APP_SPEC §3 技能不看高低): heights never matter, only walls. The line keeps eye height over the walkable
    // ground it crosses (ground, ramps, platforms and cliffs are never walls); a view blocker standing anywhere on it blocks.
    // No sight radius: the skill's own range bounds it.
    // TargetActor (a breakable prop being struck) never blocks its own reach. bFlightEnds: both points are a flight's, at its
    // launch height; they take the walkable ground under them instead of their own Z, and a building's wall stops them: a
    // static part the camera fades (LDFadeable) that is neither NoViewBlock (trees) nor ground, met at eye height.
    ELDSightResult TraceReach(const FVector& SourceFootCm, const FVector& TargetFootCm, const AActor* TargetActor = nullptr,
        bool bFlightEnds = false) const;
    FVector2D CellCentre(int32 Index) const;
    struct FCoverageScan
    {
        FVector Ground = FVector::ZeroVector;
        FHitResult Support;
        FIntRect Region{0,0,0,0};
        FIntPoint Next{0,0};
        TArray<uint8> Bits;
        // A slice visits at least this many cells before its deadline may end it (a first scan's per-frame share).
        int32 MinVisits = 0;
    };
    bool BeginCoverage(const FVector& SourceFootCm, FCoverageScan& Scan) const;
    // A zero deadline runs the whole scan. A yielded scan retains its exact source and next column.
    bool ContinueCoverage(FCoverageScan& Scan, double DeadlineSeconds = 0.) const;
    void Coverage(const FVector& SourceFootCm, TArray<uint8>& OutBits) const;
    // Samples coverage columns no scan has reached yet, in index order, until DeadlineSeconds; their answers are those a
    // scan would sample on reaching them.
    void PrefillCoverage(double DeadlineSeconds) const;
    bool CoveragePrefilled() const { return PrefillCursor >= CoverageGround.Num(); }
    int32 CoveragePrefillRemaining() const { return FMath::Max(0, CoverageGround.Num() - PrefillCursor); }
    // The live sight blockers' change count (ULDBreakablePropSet::SightSerial): a scan in progress that sees it change
    // starts over, so it never mixes shadows from before and after a prop broke.
    uint32 BlockerSerial() const { return SightBlockers; }
    void SetBlockerSerial(uint32 Serial) { SightBlockers = Serial; }
    // #198 session D: marks every coverage cell whose centre lies within the disk (a spectator's arena permission).
    void AddDisk(const FVector& CentreCm, double DiskRadiusCm, TArray<uint8>& InOutBits) const;
private:
    // Terrain occlusion of Source's eye toward Target's ground, then prop occlusion of the same line; native terrain
    // queries use the scope PrepareNativeScope prepared for the traced line's forward source.
    bool TerrainBlocked(const FVector& From, const FVector& To,
        const FHitResult& SourceSupport, const FHitResult& TargetSupport, double DistanceFractionSquared) const;
    bool PropBlocked(const FVector& From, const FVector& To,
        const FHitResult& SourceSupport, const FHitResult& TargetSupport) const;
    bool WalkableGround(const FVector& From, const FVector& To, LDObservation::FWalkableBreak* OutBreak = nullptr) const;
    // Native walkable-ground samples sweep a sphere this wide down onto the support, so a seam between floor pieces or a
    // stair nosing the body's foot rests across never reads as a drop.
    static constexpr double WalkableProbeRadiusCm = 10.;
    ELDSightResult TracePrepared(const FVector& From, const FVector& To,
        const FHitResult& SourceSupport, const FHitResult& TargetSupport, double FixedRangeCm = 0.) const;
    void ResolveFoot(const FVector& Foot, FVector& Ground, FHitResult& Support) const;
    void PrepareNativeScope(const FVector2D& From) const;
    // TraceReach follows the ground under its line in steps of this length.
    static constexpr double ReachSampleCm = 100.;
    // #97: forests hold hundreds of trunks, so blockers are bucketed in a coarse grid; a segment tests only the
    // blockers of the cells its bounds touch (a blocker may be tested more than once, never skipped).
    void BuildGrid(bool bLazyCoverage);
    void CacheCoverageGround(int32 Index, const FVector2D& Centre) const;
    void CellRange(const FVector2D& Low, const FVector2D& High, int32& X0, int32& Y0, int32& X1, int32& Y1) const;
    static constexpr double GridCellCm = 400.;
    int32 GridWidth = 0, GridHeight = 0;
    double MaxCircleRadius = 0;
    TArray<TArray<int32>> CellPolygons;
    TArray<TArray<int32>> CellCircles;
    TArray<TArray<int32>> CellRegions;
    struct FGroundSample
    {
        FVector Foot = FVector::ZeroVector;
        FHitResult Support;
    };
    mutable TArray<TArray<FGroundSample>> CoverageGround;
    mutable TBitArray<> CachedCoverageColumns;
    mutable int32 PrefillCursor = 0;
    uint32 SightBlockers = 0;
    // Standing bodies ask for the same foot every authority step; the support under a foot is fixed for one Build.
    mutable TMap<FVector, FGroundSample> FootGround;
    FBox2D CoverageWorldBounds{ForceInit};
    struct FCircle
    {
        FVector2D Centre = FVector2D::ZeroVector;
        double Radius = 0;
        int32 Level = 0;
        double HeightCm = 0;
    };
    FLDWorldRevision World;
    FVector2D Min = FVector2D::ZeroVector;
    FVector2D Max = FVector2D::ZeroVector;
    double RadiusCm = 0;
    double BuiltRadiusCm = 0;
    int64 RadiusCutBp = 0;
    FLDDemoVisionRangeParameters RangeParameters;
    double DownhillScale = 0;
    TArray<TArray<FVector2D>> Blockers;
    TArray<int32> BlockerLevels;
    TArray<double> BlockerHeights;
    TArray<FCircle> Circles;
    LDDemoWorld::FTerrain Terrain;
    TWeakObjectPtr<UWorld> Scene;
    double SampleHeightCm = 0;
    FCollisionQueryParams NativePropQuery;
    FCollisionQueryParams NativeTerrainQuery;
    TSet<FObjectKey> NativeTerrainParts;
    mutable TMap<TPair<FObjectKey,FObjectKey>,FCollisionQueryParams> NativePropQueries;
    struct FExcludedPart {TWeakObjectPtr<UPrimitiveComponent> Component;FBox Bounds;};
    TArray<FExcludedPart> NativeTerrainExcludedParts,NativePropExcludedParts;
    mutable TArray<TWeakObjectPtr<UPrimitiveComponent>> LocalTerrainExcludedParts;
    mutable bool bHasNativeScope=false;
    mutable FIntPoint NativeScopeCell;
    mutable FCollisionQueryParams LocalTerrainQuery,LocalPropQuery;
    mutable TMap<TPair<FObjectKey,FObjectKey>,FCollisionQueryParams> NativeTerrainQueries;
    // Scopes of other source cells, most recent last: observers in different places switch back to theirs instead of
    // rebuilding them. A scope depends only on its cell and this Build's excluded parts.
    struct FNativeScope
    {
        FIntPoint Cell;
        FCollisionQueryParams Terrain, Prop;
        TArray<TWeakObjectPtr<UPrimitiveComponent>> TerrainExcluded;
        TMap<TPair<FObjectKey,FObjectKey>,FCollisionQueryParams> TerrainQueries, PropQueries;
    };
    static constexpr int32 KeptNativeScopes = 8;
    mutable TArray<FNativeScope> NativeScopes;
    FLDVisionSupport SupportSurfaces;
    mutable FQueryDiagnostics Diagnostics;
};

// Per-observer display memoization only; never used to authorize a unit or flight.
class LOCKDOWN_API FLDObserverCoverage
{
public:
    // A moving source rescans at most this often; a first sample, a reset or a new world starts its scan at once. The client
    // draws its own fog locally, so this display grant may trail a moving foot by up to this long.
    static constexpr double MovingRefreshSeconds = .25;
    // Movement rescans one sample may run across all observers: a push that moves every body at once (the typhoon) spreads
    // its rescans over the next samples instead of one frame. First samples and new worlds are never deferred.
    static constexpr int32 MovingRescansPerSample = 2;
    // A sliced first scan completes within this many frames after its sample: each frame's slice visits at least this
    // fraction of its region's cells, past the frame's ALDVisionDirector::CoverageScanBudgetSeconds if need be. The region
    // is the source's sight square clamped to the LDObservation::CoverageWidth x CoverageHeight (512 x 320) grid. 18 =
    // ceil(35 ms / 2 ms): the costliest cold first scan measured (DemoPerfBudget -Match, 2026-12-12: 15-35 ms) over the
    // frame budget, so a slice stays near the budget even then; a warm scan finishes inside the budget in a frame or two.
    static constexpr int32 FirstScanFrames = 18;
    // Returns whether new coverage was completed. Non-published/non-relay samples get a codec-valid zero bitmap. A due movement
    // rescan spends one of MoveBudget (when given); with none left it keeps the previous bits until a later sample.
    // A first sample, a reset or a new world has no bits to keep. Without bSliced it scans to the end at once. With bSliced
    // it only starts here and publishes a zero bitmap until Advance completes it, within FirstScanFrames frames; a movement
    // rescan likewise only starts here and keeps the previous bits while Advance runs it within the frame's shared budget.
    bool Sample(const FLDSightGeometry& Sight, const FVector& Foot, double NowSeconds, bool bPublish, bool bHasRelay, TArray<uint8>& OutBits,
        int32* MoveBudget = nullptr, bool bSliced = false);
    // Continues an unfinished scan until DeadlineSeconds (at least one slice); true when it completed now.
    bool Advance(const FLDSightGeometry& Sight, double NowSeconds, double DeadlineSeconds);
    bool IsScanning() const { return bScanning; }
    // The scan running is a first scan (no bits of this life and world yet).
    bool IsFirstScan() const { return bScanning && bFirstScan; }
    void Reset() { *this = FLDObserverCoverage(); }
private:
    // Starts a scan from Foot; false when it completed at once (a foot outside the map: no coverage).
    bool Begin(const FLDSightGeometry& Sight, const FVector& Foot, double NowSeconds);
    void Complete(const FLDSightGeometry& Sight, double NowSeconds);
    FLDWorldRevision World;
    FVector SourceFeet = FVector::ZeroVector;
    double NextMoveRefreshAt = 0;
    TArray<uint8> Bits;
    FLDSightGeometry::FCoverageScan Pending;
    FVector PendingFeet = FVector::ZeroVector;
    FLDWorldRevision PendingWorld;
    uint32 PendingBlockers = 0;
    bool bScanning = false;
    bool bFirstScan = false;
};

// How one observer may see one skill-effect projection: the permissions its source's group gives bodies (#198 R15).
// Hidden: another isolation group (the rest space, the frozen world). Sight: a sight line from the observer's foot (a lying
// wall or tape: to its middle or either end). Own: the observer's own effect, always seen (as its own ground states are).
enum class ELDObservedFlightAccess : uint8 { Hidden, Sight, Own };

namespace LDObservation
{
    // R15: the access one observer has to one skill effect from the isolation groups (the effect's source acts in
    // SourceGroup, or is a suspended world body when !bSourceActs; the observer's own group when bObserverGroup).
    LOCKDOWN_API ELDObservedFlightAccess ClassifyFlight(bool bSourceActs, const FGuid& SourceGroup, bool bObserverGroup,
        const FGuid& ObserverGroup);
    // Effects the observer may see under Access, nearest to SourceFootCm first, at most MaxProjectiles. An effect beyond
    // the registered ground is simply out of sight; non-finite geometry or a changed world is a fault.
    LOCKDOWN_API bool SelectVisibleProjectiles(const FLDSightGeometry& Sight, const FVector& SourceFootCm,
        const TArray<FLDObservedProjectileFact>& Facts,
        TFunctionRef<ELDObservedFlightAccess(const FLDObservedProjectileFact&)> Access,
        TArray<const FLDObservedProjectileFact*>& Out, FString& Error);
    // The visible sight-access effects whose creation cue origin (CueFromCm) SourceFootCm cannot see: their cue shows from
    // the creation itself. A changed world is a fault.
    LOCKDOWN_API bool HiddenCueOrigins(const FLDSightGeometry& Sight, const FVector& SourceFootCm,
        const TArray<const FLDObservedProjectileFact*>& Visible,
        TFunctionRef<ELDObservedFlightAccess(const FLDObservedProjectileFact&)> Access,
        TSet<const FLDObservedProjectileFact*>& Out, FString& Error);
    // P1-D: whether an observer must not see a body's Event: a resisted control or nullified hit (EventResisted / EventImmune)
    // whose Source is valid, is not Observer and is not one of the bodies the observer sees now (Visible). Every other event,
    // and one without a source, follows the body's own sight.
    LOCKDOWN_API bool HidesBodyEvent(uint8 Event, const FGuid& Source, const FGuid& Observer,
        TConstArrayView<const FLDObservedTarget*> Visible);
    // P4-B 候补席: a bench spectator's frame is exactly its one followed observer's latest legal frame (Followed), never more:
    // the same units, flights, ground states, orbs and coverage, under the bench's own Generation and Revision. What only the
    // followed body itself may know leaves it (incoming locks, own flags, runes, the own-effect marks), and the followed body
    // joins as Focus (its public presentation, as any observer who sees it gets it; null without a living body). A positive
    // LimitRadiusCm (a followed rune sight) keeps only what lies within that much of the followed foot. Out is validated.
    LOCKDOWN_API bool BenchView(const FLDWorldView& Followed, const FLDObservedUnitView* Focus, uint32 Generation, uint32 Revision,
        double LimitRadiusCm, FLDWorldView& Out, FString& Error);
}

// Per-observer authorization bookkeeping. It owns opaque handles, epochs, revisions, ObservedDeath
// facts and the single current navigation pin; HP, life and body truth stay with their core owners.
// 死亡保留视野 (2026-12-20 playtest): a contender who just died keeps seeing from the spot it fell on for Seconds (3 s): the
// server goes on sampling its sight there as if it still stood, then its view resets as before. Only the life that died holds
// it; a new life (respawn) or a later death needs its own living sample first.
struct LOCKDOWN_API FLDDeathSight
{
    static constexpr double Seconds = 3.;
    uint32 Life = 0;
    FVector FootCm = FVector::ZeroVector;
    double DiedAt = -1.;
    bool bHasAlive = false;
    // Feeds one sample. True while the fallen life still sees from FootCm.
    bool Observe(bool bAlive, uint32 InLife, const FVector& InFootCm, double Now);
};

class LOCKDOWN_API FLDObserverLedger
{
public:
    enum class ETerminate : uint8 { Terminated, NotBound, Failed };
    bool Begin(uint32 InMatchGeneration, FString& Error);
    bool Bind(ELDLifePhase InPhase, uint32 InLife, bool& bReset, FString& Error);
    // A bodiless observer's next observation interval (it starts to follow another body): the client clears and starts over.
    bool NextInterval(FString& Error);
    bool AllocateRevision(uint32& Out, FString& Error);
    bool Sample(const TArray<const FLDObservedTarget*>& Visible, TArray<FGuid>& Removed,
        TArray<FLDObservedUnitView>& Units, FString& Error, const FGuid& ObserverEntity = FGuid());
    // Visible effects: a fresh opaque handle per visibility interval, keyed by the server-only effect key.
    // Removed lists handles of effects that left sight or ended; output order is observer-local.
    FGuid ProjectileHandle(const FGuid& Flight) const;
    bool SampleProjectiles(const TArray<const FLDObservedProjectileFact*>& Visible, TArray<FGuid>& Removed,
        TArray<FLDObservedProjectileView>& Out, FString& Error, const FGuid& ObserverEntity = FGuid(),
        const TSet<const FLDObservedProjectileFact*>* HiddenCueOrigins = nullptr);
    ETerminate Terminate(const FLDCombatBodyRef& Victim, const FLDMatchContext& InMatch, double OccurredAtSeconds,
        int64 OccurredAtServerMs, FLDObservedTerminationFact& Out, FString& Error);
    bool BindOrder(const FLDMoveIdentity& Order, const FGuid& Handle, uint32 ObservationEpoch, FString& Error);
    bool ReleaseOrder(const FLDMoveIdentity& Order, FString& Error);
    bool FindBinding(const FGuid& Handle, uint32 ObservationEpoch, FLDCombatBodyRef& Out) const;
    // Server-only reverse lookup of the current interval of one body (e.g. a taunter this observer must chase).
    bool FindHandle(const FLDCombatBodyRef& Body, FGuid& OutHandle, uint32& OutEpoch) const;
    bool IsBound(const FLDCombatBodyRef& Body) const;
    const FLDObservedTerminationFact* FindTermination(const FGuid& Handle, uint32 ObservationEpoch) const;
    void RecentTerminations(TArray<FLDObservedUnitTermination>& Out) const;
    bool HasOrderPin() const { return Pin.IsSet(); }
    uint32 MatchGeneration() const { return Match; }
    uint32 Generation() const { return Gen; }
    uint32 Revision() const { return Rev; }
    uint32 ObserverLife() const { return Life; }
    ELDLifePhase Phase() const { return LifePhase; }
private:
    struct FBinding
    {
        FLDCombatBodyRef Body;
        FGuid Handle;
        uint32 Epoch = 0;
        uint32 StateRevision = 0;
        FLDObservedUnitView LastPresented;
        int64 CleanseBeforeSightMs = -1;
        int64 LastVisibleCleanseMs = -1;
        int64 VisibleCleanse(const FLDObservedTarget& Target) const
        { return Target.CleanseAtMs == CleanseBeforeSightMs ? -1 : Target.CleanseAtMs; }
    };
    struct FOrderPin
    {
        FLDMoveIdentity Order;
        FGuid Handle;
        uint32 Epoch = 0;
    };
    struct FProjectileBinding
    {
        FGuid Key;
        FGuid Handle;
    };
    bool OrderBound(const FLDObservedTerminationFact& Fact) const;
    bool Newer(const FLDMoveIdentity& Candidate, const FLDMoveIdentity& Current) const;
    TArray<FBinding> Bindings;
    TArray<FProjectileBinding> ProjectileBindings;
    TArray<FLDObservedTerminationFact> Terminations;
    TOptional<FOrderPin> Pin;
    uint32 Match = 0, Gen = 0, Rev = 0, Life = 0, NextEpoch = 0, NextSequence = 0;
    ELDLifePhase LifePhase = ELDLifePhase::Unspawned;
    bool bBegun = false;
};

UCLASS()
class LOCKDOWN_API ALDVisionDirector : public AActor
{
    GENERATED_BODY()
public:
    ALDVisionDirector();
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    bool BeginMatch(const FLDMatchContext& InMatch, FString& Error);
    void EndMatch();
    bool RegisterObserver(const FGuid& ContenderId, ALDPlayerController* Controller, FString& Error);
    void UnregisterObserver(const FGuid& ContenderId);
    // Read-only Publish work after the driver's last completed step; samples on the core clock.
    bool PublishAuthority(const FLDMatchContext& InMatch, FString& Error);
    bool RecordObservedDeath(const FLDGameplayWritePermit& Permit, const FLDCombatBodyRef& Victim,
        double OccurredAtSeconds, FString& Error);
    ELDObservedResolve ResolveObservedUnit(const ALDPlayerController& RegisteredCaller, const FGuid& Handle,
        uint32 ObservationEpoch, ELDObservationPurpose Purpose, FLDAuthorityTargetSample& Out, FString* Diagnostic = nullptr) const;
    // Rechecks the existing presentation permission; not an attack/order authorization.
    ELDObservedResolve ResolvePresentedUnit(const ALDPlayerController& RegisteredCaller, const FGuid& Handle,
        uint32 ObservationEpoch, FLDAuthorityTargetSample& Out, FString* Diagnostic = nullptr) const;
    bool EnumerateVisibleUnits(const ALDPlayerController& RegisteredCaller, ELDObservationPurpose Purpose,
        FLDWorldView& Out, FString& Error) const;
    bool FindObservedTermination(const ALDPlayerController& RegisteredCaller, const FGuid& Handle,
        uint32 ObservationEpoch, FLDObservedTerminationFact& Out) const;
    bool BindObservedOrder(const ALDPlayerController& Caller, const FLDMoveIdentity& Order, FGuid Handle,
        uint32 ObservationEpoch, const FLDGameplayWritePermit& Permit, FString& Error);
    bool ReleaseObservedOrder(const ALDPlayerController& Caller, const FLDMoveIdentity& Order, FString& Error);
    ELDSightResult TraceSight(const FVector& SourceFootCm, const FVector& TargetFootCm, const FLDWorldRevision& Expected) const;
    // Whether a foot point lies inside the world sight covers; TraceReach reports any other point as InvalidPoint.
    bool InSightBounds(const FVector& FootCm) const { return Sight.InBounds(FootCm); }
    // Whether a skill reaches from SourceFootCm to TargetFootCm: walls only, never heights (FLDSightGeometry::TraceReach).
    ELDSightResult TraceReach(const FVector& SourceFootCm, const FVector& TargetFootCm, const FLDWorldRevision& Expected,
        const AActor* TargetActor = nullptr, bool bFlightEnds = false) const;
    // Whether an observer standing at SourceFootCm may observe Target now: static sight to the target's foot point.
    // Every enemy perception (contenders, opponent AI, camp members, taunt upkeep) uses this, never bare TraceSight.
    ELDSightResult TraceObservation(const FVector& SourceFootCm, const ALDCharacter& Target, const FLDWorldRevision& Expected) const;
    // The support height sight scales its radius by for a foot point; perception radii use it, never the body foot Z.
    double SightGroundZ(const FVector& FootCm) const;
    // The caller's current observer-local handle of Body, only while Body is bound in its latest sample.
    bool SendConsumedImpact(ALDPlayerController& Viewer, const FGuid& Flight, const FVector& Centre, const FGuid& Body, uint32 Epoch, uint32 OwnLife);
    bool FindObservedHandle(const ALDPlayerController& Caller, const FLDCombatBodyRef& Body, FGuid& OutHandle, uint32& OutEpoch) const;
    // Both participants require their own current sight of the other body.
    void SendVisibleHit(const FLDCombatBodyRef& Viewer, const FLDCombatBodyRef& Other, const FGuid& HitId,
        int64 OccurredAtMs, ELDObservedHitLook HitLook, uint8 HitFlags, bool bIncoming);
    // Bring the regular sight check forward at release and short-flight movement boundaries.
    void RequestSkillFlightSample(int64 NowMs);
    static constexpr int64 SamplePeriodMs = 50;
    // Movement coverage rescans left in the current sample (FLDObserverCoverage::MovingRescansPerSample at its start).
    int32 CoverageMoveBudget = 0;
    // Movement rescans of all observers share this much time a frame, taken in turn from the observer after the last one
    // served; an unfinished rescan keeps the previous bits and goes on the next frame (the client draws its own fog meanwhile).
    // A first scan runs inside the same budget but takes at least its FLDObserverCoverage::FirstScanFrames share every frame;
    // the frame it completes publishes at once instead of at the next publication boundary.
    static constexpr double CoverageScanBudgetSeconds = .002;
    // A rest samples the field's coverage columns ahead within this much time a frame.
    static constexpr double CoveragePrefillBudgetSeconds = .001;
    int32 CoverageScanCursor = 0;
    // -LDCoverageWire: measure what the coverage bitmap costs on the wire (PERF-13 decision data); off otherwise.
    bool bMeasureCoverageWire = false;
    static constexpr int64 PublishPeriodMs = 50;
private:
    // Combat rule tests give an isolated world the registered sight of the approved geometry.
    friend struct FLDBuildPrimitivesAccess;
    // P4-B 候补席: one bodiless late joiner following one public focus (ALDGameMode::ReadBenchFocus) through that focus's
    // own observer: no ledger, sight or authorization of its own. Its relay frames carry its own generation (a new focus or a
    // new focus generation starts one) and revision; the focus body is shown under a bench-local handle.
    struct FBenchViewer
    {
        TWeakObjectPtr<ALDPlayerController> Controller;
        TWeakObjectPtr<ALDWorldViewRelay> Relay;
        FGuid Focus;
        int64 SwitchedAtMs = 0;
        uint32 FocusGeneration = 0;
        uint32 Generation = 0;
        uint32 Revision = 0;
        FGuid SelfHandle;
        uint32 SelfEpoch = 0;
        uint32 SelfLife = 0;
        uint32 SelfRevision = 0;
        FLDObservedUnitView SelfShown;
        bool bSelfShown = false;
    };
    struct FObserver
    {
        FGuid ContenderId;
        TWeakObjectPtr<ALDPlayerController> Controller;
        TWeakObjectPtr<ALDWorldViewRelay> Relay;
        FLDObserverLedger Ledger;
        FLDObserverCoverage Coverage;
        FLDWorldView Latest;
        bool bHasLatest = false;
        // VISION.SightGraceSec: when and where each unit's life was last in this observer's own sight.
        struct FSeen { uint32 Life = 0; double AtSeconds = 0; FVector FootCm = FVector::ZeroVector; };
        TMap<FGuid, FSeen> LastSeen;
        uint8 EmptyCampSegment = MAX_uint8;
        TSet<FName> WitnessedEmptyCamps;
        // 死亡保留视野: the last living foot and the death's grace (FLDDeathSight).
        FLDDeathSight DeathSight;
        // A seated contender without a body that its mode lets watch another (ALDGameMode::ModeWatchFocus): its relay carries
        // that one's frame, built as a bench spectator's, under this ledger's generation. Only Focus, FocusGeneration and the
        // Self fields are used.
        FBenchViewer Watch;
        // PERF-13 measurement only: the coverage bytes each sent frame carried, and what the change against the
        // previously sent bitmap would have taken instead.
        TArray<uint8> LastSentBits;
        uint64 CoverageSends = 0, CoverageUnchanged = 0, CoverageFullBytes = 0, CoverageDeltaBytes = 0;
        // The coverage buffer of the view Latest replaced: the next sample writes into it instead of a new 20 KB array.
        TArray<uint8> SpareBits;
    };
    ALDGameMode* AuthorityMode() const;
    FObserver* FindObserver(const ALDPlayerController& Caller);
    const FObserver* FindObserver(const ALDPlayerController& Caller) const;
    bool ReadObserver(const FObserver& Observer, FLDContenderLifeRead& Life, FVector& Foot, FString& Error) const;
    // The observed resolves' shared start: a live registered observer, Handle's binding at ObservationEpoch and its body.
    ELDObservedResolve BindObserved(const ALDPlayerController& RegisteredCaller, const FGuid& Handle, uint32 ObservationEpoch, const FObserver*& Observer,
        ALDGameMode*& Core, FVector& Foot, FLDCombatBodyRef& Target, ALDCharacter*& TargetBody, FString* Diagnostic) const;
    // Authority-time observation of a registered body that also proves the registered world has not changed under
    // observation.
    ELDSightResult CurrentObservation(const FVector& SourceFootCm, const ALDCharacter& Target) const;
    // VISION.SightGraceSec: Target was in Observer's own sight a moment ago and only an obstacle hides it now (in range,
    // the same life, no teleport).
    bool InSightGrace(const FObserver& Observer, const FLDCombatBodyRef& Target, const FVector& ObserverFootCm,
        const FVector& TargetFootCm) const;
    bool GatherTargets(TArray<FLDObservedTarget>& Out, FString& Error) const;
    bool SampleObserver(FObserver& Observer, const TArray<FLDObservedTarget>& Targets,
        const TArray<FLDObservedProjectileFact>& Flights, const TArray<FLDObservedGroundFact>& Grounds, bool bPublish, FString& Error);
    static FVector FootOf(const ALDCharacter& Body);
    void NoteCoverageWire(FObserver& Observer);
    void ReportCoverageWire(const FObserver& Observer) const;
    TArray<FObserver> Observers;
    TArray<FBenchViewer> BenchViewers;
    // Follows the core's bench (adds new spectators with their relay, drops gone ones) and sends each its followed frame.
    bool PublishBench(const TArray<FLDObservedTarget>& Targets, FString& Error);
    // Sends each watching contender (FObserver::Watch) its followed frame.
    bool PublishWatchers(const TArray<FLDObservedTarget>& Targets, FString& Error);
    // Viewer's frame of the observer it follows: that one's latest legal frame and its body as anyone who sees it sees it.
    bool FollowView(FBenchViewer& Viewer, const FObserver& Followed, const TArray<FLDObservedTarget>& Targets, uint32 Generation,
        uint32 Revision, FLDWorldView& Out, FString& Error);
    FLDMatchContext ActiveMatch;
    FLDSightGeometry Sight;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    int64 NextSampleMs = 0;
    int64 NextPublishMs = 0;
    bool bSampled = false;
    bool bActive = false;
    // LD_VISION_PREFILL_UNFINISHED is reported once per match.
    bool bPrefillReported = false;
};
