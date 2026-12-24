#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "LDBrawlArenaPreview.generated.h"

class ACameraActor;
class ALDBrawlArena;
class ULDHumanoidVisualComponent;

// DEV capture of the brawl map (Scripts/CaptureBrawlArena.ps1): the real game renderer on L_BrawlArena with no match rules.
// The script starts the game with this as the default game mode and a plain game instance (INI overrides on the command line,
// so no shipped entry path changes). It poses seat bodies in the rings, sets each ring to one stage of the plan (step 1 flat
// ring, step 4 gaps and pillars, rails down with the boundary shrinking), probes the native collision the way bodies,
// pushes and flights meet it, writes BrawlArena.json and screenshots from the game camera, and exits.
UCLASS()
class LOCKDOWN_API ALDBrawlArenaPreview : public AGameModeBase
{
    GENERATED_BODY()
public:
    ALDBrawlArenaPreview();
    virtual void StartPlay() override;
    virtual void Tick(float DeltaSeconds) override;
private:
    struct FShot { FString Name; int32 Arena = 0; double ArmCm = 0; FVector2D FocusLocal = FVector2D::ZeroVector; };
    void Pose();
    void Probe();
    void Aim(const FShot& Shot);
    void Finish();
    TArray<FShot> Shots;
    int32 Next = 0;
    double Clock = 0;
    double ShotAt = 0;
    bool bRequested = false;
    FString Output;
    TArray<TSharedPtr<class FJsonValue>> Checks;
    bool bPassed = true;
    UPROPERTY(Transient) TObjectPtr<ACameraActor> Camera;
    UPROPERTY(Transient) TArray<TObjectPtr<AActor>> Bodies;
    UPROPERTY(Transient) TArray<TObjectPtr<ULDHumanoidVisualComponent>> Looks;
};
