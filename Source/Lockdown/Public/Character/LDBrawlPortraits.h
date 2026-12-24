#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "LDBrawlPortraits.generated.h"

class ALDBodyPuppet;
class UTexture2D;
class UTextureRenderTarget2D;

// 淫人王: a half-length picture of each fighter as it is dressed in the ring (LDBrawlLooks), so a face on the board is the body
// in the fight. Taken once a match on this client, far over the arena, while cards are picked; until then the plates keep the
// seat's drawn avatar.
namespace LDBrawlPortraits
{
    // The picture (px) and what it holds of the body round the head bone (cm).
    inline constexpr int32 Wide = 384, Tall = 480;
    inline constexpr double OverHeadCm = 36., UnderHeadCm = 84.;
    // What a seat plate shows of it: the head and what it wears.
    inline constexpr double PlateOverCm = 28., PlateUnderCm = 20.;
    // Where the whole picture goes so that its head fills Plate.
    LOCKDOWN_API FBox2D PlateBox(const FBox2D& Plate);
    // Twice-size linear colour with the scene depth (cm) in alpha to the finished picture: the body exposed by its own bright
    // parts, everything at FarCm and beyond clear, soft edges. False when no body is in it.
    LOCKDOWN_API bool Compose(TConstArrayView<FLinearColor> Shot, int32 OutWide, int32 OutTall, float FarCm, TArray<FColor>& Out);
}

UCLASS()
class LOCKDOWN_API ULDBrawlPortraits : public UTickableWorldSubsystem
{
    GENERATED_BODY()
public:
    // Null outside 淫人王.
    static ULDBrawlPortraits* Get(const UWorld* World);
    // The picture of lobby seat Seat; null until it is taken.
    UTexture2D* Shot(int32 Seat) const;
    virtual void Tick(float DeltaSeconds) override;
    virtual bool IsTickable() const override;
    virtual TStatId GetStatId() const override;
    virtual void Deinitialize() override;
private:
    // Slot's body takes its place before the camera; they all share it, each picture shows its own.
    bool Seat(int32 Slot);
    void Take(int32 Slot);
    void Close();
    UPROPERTY(Transient) TObjectPtr<UTexture2D> Shots[8];
    UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Target;
    UPROPERTY(Transient) TObjectPtr<ALDBodyPuppet> Subjects[8];
    UPROPERTY(Transient) TObjectPtr<AActor> Lamps;
    // The seats still to take.
    TArray<int32> Queue;
    bool bListed = false;
    float Stood = 0.f;
    int32 Frames = 0;
};
