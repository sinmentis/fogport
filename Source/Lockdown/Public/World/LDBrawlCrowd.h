#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDBrawlCrowd.generated.h"

class UAnimSequence;
class USkeletalMeshComponent;

// 淫人王 onlookers (docs/systems/BRAWL_ARENA.md): dark figures behind the rail of the ring on screen, who stir on their feet
// and jump when somebody goes down. Local picture only: never replicated, no collision, no navigation, no sight; they stand
// clear of the four gaps. One crowd per client follows the shown ring (ULDBrawlStage).
namespace LDBrawlCrowd
{
    inline constexpr int32 Count = 18;
    // Plan spots round a ring's centre (cm): two loose rows outside the rail, none within GapClearCm of a gap's way out.
    inline constexpr double NearCm = 860.;
    inline constexpr double FarCm = 1010.;
    inline constexpr double GapClearCm = 90.;
    LOCKDOWN_API FVector2D Spot(int32 Index);
    // A figure's height over the floor AgeSeconds into a cheer that starts for it after its own delay; 0 outside it.
    inline constexpr float CheerSeconds = 1.8f;
    LOCKDOWN_API double HopCm(int32 Index, float AgeSeconds);
}

UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDBrawlCrowd : public AActor
{
    GENERATED_BODY()
public:
    ALDBrawlCrowd();
    virtual void Tick(float DeltaSeconds) override;
    // Dresses the figures from the art catalog's camp bodies; false when the catalog is not available.
    bool Fill();
    void Cheer();
private:
    struct FFigure
    {
        TWeakObjectPtr<USkeletalMeshComponent> Mesh;
        TWeakObjectPtr<UAnimSequence> Idle;
        TWeakObjectPtr<UAnimSequence> Roused;
        bool bRoused = false;
    };
    TArray<FFigure> Figures;
    float CheerAge = -1.f;
};
