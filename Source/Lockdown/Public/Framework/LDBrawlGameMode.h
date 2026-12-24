#pragma once

#include "Framework/LDGameMode.h"
#include "Development/LDDemoRuleset.h"
#include "LDBrawlGameMode.generated.h"

class APlayerStart;

// 淫人王 plan v2: the brawl arena's match (LDDemoEntry::BrawlMap, ELDRuleset::Brawl). The room travels here with its humans
// (BeginRoomTravel); the arena fills the remaining BRAWL.Seats with roster opponents and starts straight on its field like
// the practice field (IsDirectFieldMode): no timeline rests, pacing, camps or turf. Combat, growth and lives are the shared
// authorities; this class adds only the brawl's flow on its own hooks (AdvanceModeWorld, CloseModeIfDue, NoteModeDeath).
//
// The arena map's contract (the arena thread authors /Game/Lockdown/Brawl/L_Brawl against it):
//  - one walkable support surface with baked navigation (ULDSceneAuthoringLibrary::BakeNavigation), like the practice field;
//  - six player starts tagged BrawlSeat1..BrawlSeat6, not editor-only: seats 2k-1 and 2k are ring k's two entry points on
//    one of its diagonals, BRAWL.EntryRadius from its centre (ring centre = their midpoint); rings at least
//    2 x BRAWL.ArenaRadius + 600 cm apart centre to centre;
//  - the rails, pillars and gaps (step 4) are scenery the rules read from the ring circle, not from collision.
UCLASS()
class LOCKDOWN_API ALDBrawlGameMode : public ALDGameMode
{
    GENERATED_BODY()

public:
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual void StartPlay() override;
    virtual void PostLogin(APlayerController* NewPlayer) override;
    virtual ELDRuleset GetRuleset() const override { return ELDRuleset::Brawl; }

    static constexpr int32 Rings = 3;
    static FName SeatTag(int32 Seat);
    static FName FirstSeatTag() { return SeatTag(0); }
    // The arena's six seats in seat order; false with Error when one is missing or doubled.
    static bool CollectSeats(UWorld* World, TArray<APlayerStart*>& Out, FString& Error);
    // Ring Ring's centre (ground plane of its seats) and its two entry points.
    bool RingCentre(int32 Ring, FVector& Out) const;
    bool EntryPoint(int32 Ring, int32 Side, FVector& OutFoot, FName& OutSurface) const;
    const FLDBrawlRules& GetRules() const { return Rules; }
    // The ring a contender plays in now (INDEX_NONE: none) and its side there (0, 1).
    int32 RingOf(const FGuid& Contender, int32* OutSide = nullptr) const;
    FGuid RingGroup(int32 Ring) const { return RingGroups.IsValidIndex(Ring) ? RingGroups[Ring] : FGuid(); }

    // ALDGameMode hooks.
    virtual bool ReturnToRoom(FString& Error) override;
    virtual bool AdvanceModeWorld(const FLDGameplayWritePermit& Permit, FString& Error) override;
    virtual bool ModeSpawnPoint(const FGuid& Contender, FVector& OutFootCm, FName& OutSurface, FRotator& OutRotation) const override;
    virtual bool ModeIsolationGroup(const FGuid& Contender, FGuid& OutGroup) const override;

protected:
    void TryStartBrawl();
    // Puts every living contender's body into its ring's isolation group.
    bool SyncRingGroups(const FLDGameplayWritePermit& Permit, FString& Error);
    // Ring and side of each seated contender for the round being played: Ring = pair index, side 0/1 within the pair.
    TMap<FGuid, TPair<int32, int32>> Placement;
    FLDBrawlRules Rules;
    TArray<TWeakObjectPtr<APlayerStart>> Seats;
    TArray<FGuid> RingGroups;
    FTimerHandle ArrivalTimer;
    int32 ExpectedHumans = 1;
    bool bWorldReady = false;
};
