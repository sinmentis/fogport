#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDBrawlArena.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class USpotLightComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UTextRenderComponent;

// 淫人王 brawl arena (docs/systems/BRAWL_ARENA.md): one 1v1 ring of the brawl map, built from fixed numbers so the three
// copies of L_BrawlArena are the same ring. Geometry, collision and look only: who stands in it, when the rails drop or the
// boundary shrinks and what counts as out are the brawl rules' calls, which drive it through FLDBrawlArenaState.
// Coordinates are the arena's local plan in cm, +X east and +Y south as on every Lockdown map (world -Y is north).
namespace LDBrawlArena
{
    // 方案第二版 §擂台: a ring of 7 m (154 m²); four gaps of 2.75 m due north, east, south and west (a quarter of the
    // perimeter); four pillars of 0.6 m radius on the diagonals 3.5 m from the centre; two entry points on one diagonal
    // 5.5 m out, two pillars between them and rail behind each.
    inline constexpr double RingRadiusCm = 700.;
    inline constexpr double GapWidthCm = 275.;
    inline constexpr int32 GapCount = 4;
    inline constexpr double PillarRadiusCm = 60.;
    inline constexpr double PillarRingCm = 350.;
    inline constexpr int32 PillarCount = 4;
    inline constexpr double EntryRingCm = 550.;
    // While the rails are up nobody leaves on his own feet (a walk, a dash, a leap or a blink stays inside this circle, gaps
    // included); only a push goes out through a gap. One capsule radius (28) inside the rail: where a rail stops a body.
    inline constexpr double HoldRadiusCm = RingRadiusCm - 28.;

    // Rails stop bodies, never flights or sight: they block Pawn and WorldStatic traces (a push that meets them is a wall
    // push, so pins and rebounds read them), carry no LDFadeable tag and ignore LDVision. RailHeightCm is hip high, under
    // the flight's eye line. RailThicknessCm is the collision slab; its inner face lies on RingRadiusCm.
    inline constexpr double RailHeightCm = 100.;
    inline constexpr double RailThicknessCm = 12.;
    // Longest chord of one rail collision slab: short enough that the slabs sit within 1 cm of the circle.
    inline constexpr double RailMaxChordCm = 75.;
    // Pillars stop bodies and flights (LDFadeable, the flight's building stop) but not sight (the ring has no fog).
    inline constexpr double PillarHeightCm = 210.;
    // Rails sink into the floor over this long when they drop (their collision goes at once).
    inline constexpr float RailDropSeconds = .45f;

    // The courtyard round each ring: its square floor, and the walls that keep a body pushed out within the camera.
    inline constexpr double CourtHalfCm = 1450.;
    inline constexpr double CourtWallHeightCm = 420.;
    inline constexpr double CourtWallThicknessCm = 40.;
    // Three copies on one map stand this far apart along +X: past sight, flight and camera from one another.
    inline constexpr double SiteSpacingCm = 9000.;
    inline constexpr int32 SiteCount = 3;

    // Plan angle (radians, atan2(Y, X)) of gap I: 0 north (-Y), 1 east (+X), 2 south (+Y), 3 west (-X).
    LOCKDOWN_API double GapAngle(int32 Index);
    // Half the angle a gap's chord spans at RingRadiusCm.
    LOCKDOWN_API double GapHalfAngle();
    // Index of the gap whose arc holds plan angle A at the ring, or INDEX_NONE.
    LOCKDOWN_API int32 GapAt(double Angle);
    // Plan centre of pillar I: north-east, south-east, south-west, north-west.
    LOCKDOWN_API FVector2D PillarCentre(int32 Index);
    // Entry point of side 0 (south-west) and side 1 (north-east); a ball's sides swap by the rules, not here.
    LOCKDOWN_API FVector2D EntryPoint(int32 Side);
    // A spot a body can stand on: At itself, or, inside a pillar's ClearCm, the nearest point at that distance from its centre
    // (on the ring centre's side when the nearest one lies beyond MaxRadiusCm).
    LOCKDOWN_API FVector2D ClearOfPillars(const FVector2D& At, double ClearCm, double MaxRadiusCm);
    // Facing (yaw degrees) of an entry point towards the centre.
    LOCKDOWN_API double EntryYaw(int32 Side);
    // Whether a plan point lies inside a ring of Radius (on the line counts inside).
    LOCKDOWN_API bool IsInside(const FVector2D& Local, double RadiusCm);
    // Where the segment From -> To leaves the ring of RingRadiusCm through a gap: the gap's index, or INDEX_NONE when it
    // does not cross the ring or crosses it on a rail arc. Only the crossing that leaves (inside to outside) counts.
    LOCKDOWN_API int32 ExitGap(const FVector2D& From, const FVector2D& To);
    // Where a body's own movement From -> To ends while the rails are up: To itself inside HoldRadiusCm, else slid along that
    // circle; a body already past it (pushed to the line of a gap) comes no farther out.
    LOCKDOWN_API FVector2D HoldInside(const FVector2D& From, const FVector2D& To);
    // The live boundary SinceDropMs after the rails dropped (negative: still up): RingRadiusCm, shrinking evenly to EndCm.
    LOCKDOWN_API double BoundaryAt(int64 SinceDropMs, int64 ShrinkMs, double EndCm);
    // How far a body's centre stands outside the live boundary (0 or less: inside; on the line counts inside).
    LOCKDOWN_API double OutsideCm(const FVector2D& Local, double BoundaryCm);
    // Which side a ring-out goes against: the one side out, or of two the one farther out, then the one with less life left,
    // then side 0; INDEX_NONE when both stand inside.
    LOCKDOWN_API int32 RingOutVictim(const double (&Outside)[2], const int32 (&LifeBp)[2]);
    // The rail slabs of a ring (each a box: plan centre, yaw, chord length), with or without the gaps cut out.
    struct FRailSlab { FVector2D Centre; double YawDeg = 0.; double LengthCm = 0.; };
    LOCKDOWN_API void RailSlabs(bool bGaps, TArray<FRailSlab>& Out);
    // The camera framing a fight reads best in (presentation hint for the rules' camera): the plan point between the own
    // body and the ring centre the camera should look at, and the arm length (cm, before LDCamera::ArmScale) that keeps
    // the ring's near and far edges in view at the game camera's pitch.
    LOCKDOWN_API FVector2D FramingFocus(const FVector2D& OwnLocal);
    inline constexpr float FramingArmLength = 2300.f;
}

// What the rules show of one ring. Replicated by the arena itself; a client may also apply a state it read elsewhere.
USTRUCT(BlueprintType)
struct LOCKDOWN_API FLDBrawlArenaState
{
    GENERATED_BODY()
    // Step 4 parts (第 1 步只有栏杆围成的平圈): the four gaps in the rail, and the four pillars.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") bool bGaps = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") bool bPillars = false;
    // The rails have dropped (18 s into a ball): no rail collision, the whole edge is out.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") bool bRailsDown = false;
    // The live boundary the floor shows (cm); RingRadiusCm until the shrink starts.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") float BoundaryRadiusCm = float(LDBrawlArena::RingRadiusCm);
    // Roster seats (0..7, LDArt seat palette) standing on entry side 0 and 1; 255 leaves that corner unpainted.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") uint8 SeatA = 255;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") uint8 SeatB = 255;
    // Whether the ring is in play (lit) or idle (dimmed).
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Brawl") bool bLive = true;
    bool operator==(const FLDBrawlArenaState& Other) const
    {
        return bGaps == Other.bGaps && bPillars == Other.bPillars && bRailsDown == Other.bRailsDown
            && BoundaryRadiusCm == Other.BoundaryRadiusCm && SeatA == Other.SeatA && SeatB == Other.SeatB && bLive == Other.bLive;
    }
    bool operator!=(const FLDBrawlArenaState& Other) const { return !(*this == Other); }
};

// One ring of the brawl map. Placed by the map builder (LDBrawlArenaMap commandlet) at each site with ArenaIndex 0..2 and
// the actor tag LDSceneAnchor:brawl_arena_<n>; it builds its floor, rails, pillars, courtyard and lights itself.
UCLASS()
class LOCKDOWN_API ALDBrawlArena : public AActor
{
    GENERATED_BODY()
public:
    ALDBrawlArena();
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    // Authority: change the ring (replicates). Elsewhere it applies locally only, for a client that reads the state from
    // the rules' own view.
    UFUNCTION(BlueprintCallable, Category="Brawl") void SetState(const FLDBrawlArenaState& NewState);
    const FLDBrawlArenaState& GetState() const { return State; }
    int32 GetArenaIndex() const { return ArenaIndex; }
    // World positions of the centre and an entry point (on the floor), and an entry's facing.
    FVector CentreWorld() const;
    FVector EntryWorld(int32 Side) const;
    FRotator EntryRotation(int32 Side) const;
    // World plan point to this ring's local plan (and back).
    FVector2D ToLocal(const FVector& World) const;
    // The arena of a given index on World, or null.
    static ALDBrawlArena* Find(const UWorld* World, int32 Index);
    static FName AnchorTag(int32 Index);
    // The ring that holds a body standing at Foot in by its rails (they are up and Foot lies in its court), or null.
    static const ALDBrawlArena* HoldingAt(const UWorld* World, const FVector& Foot);
    // World form of LDBrawlArena::HoldInside: To, or where this ring holds a body's own movement (To's height kept).
    FVector HoldTravel(const FVector& From, const FVector& To) const;

    // Shown components, for tests and captures.
    const UInstancedStaticMeshComponent* GetRailCollision() const { return RailCollision; }
    const UInstancedStaticMeshComponent* GetPillars() const { return Pillars; }
    const UStaticMeshComponent* GetFloor() const { return Floor; }

    UPROPERTY(EditAnywhere, Category="Brawl") int32 ArenaIndex = 0;
    // The state the ring starts in (and shows in the editor).
    UPROPERTY(EditAnywhere, Category="Brawl") FLDBrawlArenaState InitialState;

    static constexpr const TCHAR* FloorMaterialPath = TEXT("/Game/Lockdown/Brawl/Materials/M_LDBrawlFloor.M_LDBrawlFloor");
private:
    UFUNCTION() void OnRep_State();
    void Apply(bool bAnimate);
    void BuildStatic();
    void LayRails(bool bGaps);
    void SinkRails();
    void PaintRing();
    void PaintAll();
    void PaintFloor();
    UMaterialInstanceDynamic* Paint(UPrimitiveComponent& Part, const FLinearColor& Tint, float Roughness, const FLinearColor& Glow,
        bool bFade);

    UPROPERTY(ReplicatedUsing=OnRep_State) FLDBrawlArenaState State;
    FLDBrawlArenaState Shown;
    bool bBuilt = false;
    bool bShownOnce = false;
    float RailSink = 0.f;
    float RailSinkTarget = 0.f;
    // The boundary the floor shows now: follows the state's steps smoothly while it shrinks.
    float ShownBoundaryCm = float(LDBrawlArena::RingRadiusCm);

    UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Root;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Floor;
    // Rail collision slabs (invisible) and the rail's look: posts, top and mid bars, the gap posts' bright caps.
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> RailCollision;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> RailPosts;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> RailBars;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> GapCaps;
    // The light tube at the rail's foot, in the ring's own colour, and the two rim lights of that colour.
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> RailTubes;
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UPointLightComponent>> RimLights;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Pillars;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> PillarBands;
    // Courtyard: walls (collision and fade), shutters and trim, the overhead cable and its bulbs.
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Walls;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> WallTrim;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Shutters;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Bulbs;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Cables;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Signs;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UInstancedStaticMeshComponent> Windows;
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UPointLightComponent>> StringLights;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UTextRenderComponent> SignText;
    UPROPERTY(VisibleAnywhere) TObjectPtr<USpotLightComponent> KeyLight;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> SignLight;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> BackLight;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UPointLightComponent> LampLight;
    // Courtyard props, one instanced component per kind (LDBrawlArena.cpp PropKinds).
    UPROPERTY(VisibleAnywhere) TArray<TObjectPtr<UInstancedStaticMeshComponent>> Props;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> FloorPaint;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> CapPaint;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BulbPaint;
};
