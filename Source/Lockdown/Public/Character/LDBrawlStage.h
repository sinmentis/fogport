#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "LDBrawlStage.generated.h"

class ALDBodyPuppet;
class ALDBrawlArena;
class ALDBrawlCrowd;
class ALDCharacter;
class ALDPlayerController;
class ULDHumanoidVisualComponent;
class UAnimSequence;
namespace LDBrawlLooks { struct FLook; }

// 淫人王 staging (docs/systems/BRAWL_UI.md): how a knockout, a caught parry and a won duel are shown, and what the camera
// frames meanwhile. Pure curves over local seconds; nothing here moves a body, scores or decides anything.
namespace LDBrawlShow
{
    // A knockout: both bodies hold the blow for HoldSeconds, then the loser is thrown along it and lies where it lands.
    inline constexpr float HoldSeconds = .15f;
    inline constexpr float FlightSeconds = .46f;
    inline constexpr double ThrowCm = 260.;
    inline constexpr double ThrowLiftCm = 70.;
    struct FThrow
    {
        // Share of the way covered 0..1, the height over the floor, and the beats.
        double Share = 0.;
        double LiftCm = 0.;
        bool bHeld = false;
        bool bLanded = false;
    };
    // The loser's body AgeSeconds after the blow. Reach 0..1: how much of the way is free before a rail or a pillar stops it.
    LOCKDOWN_API FThrow ThrowAt(float AgeSeconds, double Reach);
    // The picture leans in on a knockout: the arm length's factor (exactly 1 before and after) and how far the focus goes
    // from the fight to the fallen body.
    inline constexpr float PushShare = .12f;
    inline constexpr float PushSeconds = 1.4f;
    LOCKDOWN_API float PushFactor(float AgeSeconds);
    inline constexpr double FallenShare = .4;

    // The fight's framing on the ring's plan (cm from its centre): between both bodies, leaning to the own one and to the
    // centre, and the arm factor that keeps both inside the middle two thirds of the picture as they part.
    inline constexpr double OwnWeight = .42;
    inline constexpr double FoeWeight = .33;
    LOCKDOWN_API FVector2D Focus(const FVector2D& OwnCm, const FVector2D& FoeCm);
    inline constexpr double NearCm = 420.;
    inline constexpr double FarCm = 1150.;
    inline constexpr float FarArm = 1.16f;
    LOCKDOWN_API float ArmFor(double SeparationCm);
    // A focus farther away than this is another ring or a new placement: the picture cuts instead of gliding.
    inline constexpr double CutCm = 420.;
    inline constexpr float GlideHalfLife = .13f;

    // The winner's moves after a ball: a nod for a ball, the dance once the duel is won, from CheerAtSeconds on.
    inline constexpr float CheerAtSeconds = .5f;
    // The crowned champion's shot: from CrownFromCm away to CrownToCm over CrownSeconds, low, turning slowly round them.
    inline constexpr float CrownSeconds = 2.4f;
    inline constexpr double CrownFromCm = 1150.;
    inline constexpr double CrownToCm = 560.;
    LOCKDOWN_API FTransform CrownPose(const FVector& FeetCm, float AgeSeconds);
    // How long a caught parry holds both bodies.
    inline constexpr float ParryHoldSeconds = .11f;
    inline constexpr float ParryWordSeconds = .9f;
}

// The brawl world's local staging; it exists in every game world and stays idle outside 淫人王 (Get returns null there).
UCLASS()
class LOCKDOWN_API ULDBrawlStage : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    static ULDBrawlStage* Get(const UWorld* World);
    virtual void OnWorldBeginPlay(UWorld& World) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual bool IsTickable() const override;
    virtual TStatId GetStatId() const override;

    // A contender went down (ALDBrawlBoard::MulticastFall): its falling copy, the hold, the sound, the camera's lean.
    void NoteFall(uint8 Seat, const FVector& FloorCm, float YawDeg, const FVector& Away);
    // The duel parry caught a blow on Body: the hold of both bodies, the flash and the word over it.
    void NoteParry(const ULDHumanoidVisualComponent* Body, const FVector& CentreCm, bool bOwn);

    // The own camera this frame: what it looks at and its arm factor. False until a ring is known (the old camera then).
    bool Frame(const ALDPlayerController& PC, const ALDCharacter* Body, float DeltaSeconds, FVector& OutFocusCm);
    // The same framing for a watcher: on the fighter of seat Seat, last reported at FollowedCm, and whoever it fights.
    bool FrameWatched(uint8 Seat, const FVector& FollowedCm, float DeltaSeconds, FVector& OutFocusCm);
    float ArmFactor() const { return ShownArm; }
    // The word over a caught parry: where, how long ago, whose. False when none shows.
    bool ReadParryWord(FVector& OutAtCm, float& OutAge, bool& bOutOwn) const;
    // Seconds since the last knockout in the ring on screen; negative before any.
    double FallAge() const { return FallAt < 0. ? -1. : Clock - FallAt; }
    int32 ShownRing() const { return Ring; }
    static UAnimSequence* DanceClip();
    // The outfit of the opponent in lobby seat Seat; null for a human.
    const LDBrawlLooks::FLook* LookOfSeat(uint8 Seat) const;
    // The champion's own light, from the crown camera's side, while the closed match shows them (the ring's key is down then).
    void LightCrown(const FVector& FeetCm);
private:
    UPROPERTY(Transient) TObjectPtr<class ASpotLight> CrownLight;
    bool FrameOwn(float DeltaSeconds, uint8 OwnSeat, FVector& OutFocusCm);
    void HoldRing(float Seconds);
    void PoseFighters();
    // The beat of a ball that ends at AtCm in the ring on screen: the hold, the camera's lean, the flash and the low hit.
    void Knock(const FVector& AtCm);
    // Ring Index's ball ended by a ring-out: nobody died, so the loser's own body goes down where it left, until the next ball.
    void TumbleOut(int32 Index, const struct FLDBrawlBoardView& View);
    // The rails of the ring on screen went down: heard once.
    void HearRails();
    struct FTumbled
    {
        TWeakObjectPtr<ULDHumanoidVisualComponent> Body;
        int32 Ring = INDEX_NONE;
    };
    TArray<FTumbled> Tumbled;
    int32 RailsRing = INDEX_NONE;
    bool bRailsDown = false;
    // Every opponent in sight wears its family's outfit (LDBrawlLooks), the thrown body too.
    void DressFighters();
    struct FFallen
    {
        TWeakObjectPtr<ALDBodyPuppet> Puppet;
        int32 Ring = INDEX_NONE;
        double At = 0.;
    };
    TArray<FFallen> Fallen;
    // The onlookers stand round the ring on screen and move with it.
    void SeatCrowd();
    TWeakObjectPtr<ALDBrawlCrowd> Crowd;
    int32 CrowdRing = INDEX_NONE;
    double CrowdAskedAt = -10.;
    // Bodies whose pose this holds now, released once their reason ends.
    TArray<TWeakObjectPtr<ULDHumanoidVisualComponent>> Posed;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> Dance;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> Nod;
    UPROPERTY(Transient) TObjectPtr<UAnimSequence> Guard;
    double Clock = 0.;
    double FallAt = -1.;
    FVector FallCm = FVector::ZeroVector;
    double ParryAt = -1.;
    FVector ParryCm = FVector::ZeroVector;
    bool bParryOwn = false;
    int32 Ring = INDEX_NONE;
    FVector OwnCm = FVector::ZeroVector;
    FVector FoeCm = FVector::ZeroVector;
    bool bOwnKnown = false, bFoeKnown = false;
    FVector ShownCm = FVector::ZeroVector;
    bool bShown = false;
    float BaseArm = 1.f;
    float ShownArm = 1.f;
    // Per ring: the ball state seen last and when it entered it.
    uint8 BallSeen[3] = {0, 0, 0};
    double BallSince[3] = {0., 0., 0.};
    // The row whose knockouts grew as the ring's last ball ended (INDEX_NONE: nobody's), and every row's figure seen last. The
    // entry sides change hands every ball, so the arena's seats do not tell the duel's sides apart.
    int32 ScorerRow[3] = {INDEX_NONE, INDEX_NONE, INDEX_NONE};
    uint8 KOsSeen[8] = {0, 0, 0, 0, 0, 0, 0, 0};
};
