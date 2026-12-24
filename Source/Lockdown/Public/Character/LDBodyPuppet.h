#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LDBodyPuppet.generated.h"

class ULDHumanoidVisualComponent;

// Client presentation of a body that just died: a non-replicated, collision-free actor (never a pawn, never attached
// to a proxy or a body) that copies the body's look and placement, falls on its back and removes itself.
UCLASS(NotPlaceable, Transient)
class LOCKDOWN_API ALDBodyPuppet : public AActor
{
    GENERATED_BODY()
public:
    ALDBodyPuppet();
    virtual void Tick(float Delta) override;
    // An observed body's published death: the fall plays at once. Null when the world cannot spawn it.
    static ALDBodyPuppet* SpawnFall(const ULDHumanoidVisualComponent& Source);
    // 淫人王: a contender knocked out at FloorCm (its feet): the seat's body holds the blow, is thrown along Away until a rail
    // or a pillar stops it (LDBrawlShow::ThrowAt) and lies there until its owner (ULDBrawlStage) removes it.
    static ALDBodyPuppet* SpawnThrown(UWorld& World, uint8 Seat, const FVector& FloorCm, float YawDeg, const FVector& Away);
    // A seat's body that only stands there (ULDBrawlPortraits); its owner poses and removes it.
    static ALDBodyPuppet* SpawnModel(UWorld& World, uint8 Seat, const FTransform& At);
    ULDHumanoidVisualComponent* FallingBody() const;
private:
    static ALDBodyPuppet* Spawn(const ULDHumanoidVisualComponent& Source);
    UPROPERTY() TObjectPtr<ULDHumanoidVisualComponent> Body;
    void TickThrown(float Delta);
    bool bThrown = false;
    bool bStruckRail = false;
    bool bDropped = false;
    float ThrownAge = 0.f;
    FVector ThrownFrom = FVector::ZeroVector;
    FVector ThrownAlong = FVector::ZeroVector;
    double ThrownReach = 1.;
};
