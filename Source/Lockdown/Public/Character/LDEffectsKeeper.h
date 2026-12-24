#pragma once
#include "CoreMinimal.h"
#include "Engine/StreamableManager.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "LDEffectsKeeper.generated.h"

// Holds the match effects in memory across the travel from the room to the match world. Each world's ULDImpactFxSubsystem asks
// for its own set and lets go of it as the world ends, so without this a match started right after the room read everything
// from disk a second time and its first blow waited for it (LD_VFX_LATE_SYNC, 7 to 10 s in the brawl world). Loading only.
UCLASS()
class LOCKDOWN_API ULDEffectsKeeper : public UGameInstanceSubsystem
{
    GENERATED_BODY()
public:
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Deinitialize() override;
    // Keeps these packages' objects (joining the ones already held) until Release.
    void Keep(const TArray<FSoftObjectPath>& Paths);
    // Back at the main menu nothing is held.
    void Release();
    int32 HeldPaths() const { return Held.Num(); }
private:
    FStreamableManager Streamable;
    TArray<TSharedPtr<FStreamableHandle>> Handles;
    TSet<FSoftObjectPath> Held;
};
