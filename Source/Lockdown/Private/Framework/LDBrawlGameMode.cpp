#include "Framework/LDBrawlGameMode.h"
#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Region/LDMapRegistry.h"
#include "TimerManager.h"

FName ALDBrawlGameMode::SeatTag(int32 Seat)
{
    return FName(*FString::Printf(TEXT("BrawlSeat%d"), Seat + 1));
}

bool ALDBrawlGameMode::CollectSeats(UWorld* World, TArray<APlayerStart*>& Out, FString& Error)
{
    Out.Reset();
    TMap<FName, APlayerStart*> Tagged;
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        if (It->IsEditorOnly() || !It->PlayerStartTag.ToString().StartsWith(TEXT("BrawlSeat"))) { continue; }
        if (Tagged.Contains(It->PlayerStartTag)) { Error = TEXT("Duplicate brawl seat: ") + It->PlayerStartTag.ToString(); return false; }
        Tagged.Add(It->PlayerStartTag, *It);
    }
    for (int32 Seat = 0; Seat < LDBrawlRoom::Seats; ++Seat)
    {
        APlayerStart* Start = Tagged.FindRef(SeatTag(Seat));
        if (!Start) { Error = TEXT("Missing brawl seat: ") + SeatTag(Seat).ToString(); return false; }
        Out.Add(Start);
    }
    if (Tagged.Num() != LDBrawlRoom::Seats) { Error = TEXT("The brawl arena has an unknown BrawlSeat tag."); return false; }
    Error.Reset();
    return true;
}

void ALDBrawlGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    ExpectedHumans = FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("LDBrawlHumans"), 1), 1, LDBrawlRoom::MaxHumans);
    Super::InitGame(MapName, Options, ErrorMessage);
}

void ALDBrawlGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);
    TryStartBrawl();
}

void ALDBrawlGameMode::StartPlay()
{
    Super::StartPlay();
    bWorldReady = true;
    GetWorldTimerManager().SetTimer(ArrivalTimer, this, &ALDBrawlGameMode::TryStartBrawl, .25f, true);
    TryStartBrawl();
}

void ALDBrawlGameMode::TryStartBrawl()
{
    if (!bWorldReady) { return; }
    if (MatchPhase != ELDMatchPhase::Lobby) { GetWorldTimerManager().ClearTimer(ArrivalTimer); return; }
    if (!LobbyHost.IsValid()) { return; }
    // Seamless travel finishes for each connection on its own; a guest who drops meanwhile stops counting.
    int32 Needed = ExpectedHumans;
    if (const UNetDriver* Driver = GetWorld()->GetNetDriver()) { Needed = FMath::Min(Needed, 1 + Driver->ClientConnections.Num()); }
    if (Contenders.Num() < Needed) { return; }
    GetWorldTimerManager().ClearTimer(ArrivalTimer);
    FString Error;
    TArray<APlayerStart*> Found;
    if (!LDDemoRuleset::LoadBrawlRules(Rules, Error) || !CollectSeats(GetWorld(), Found, Error))
    {
        FaultAuthority(Error);
        return;
    }
    Seats.Reset();
    for (APlayerStart* Start : Found) { Seats.Add(Start); }
    RingGroups.Reset();
    for (int32 Ring = 0; Ring < Rings; ++Ring) { RingGroups.Add(FGuid::NewGuid()); }
    // The roster opponents fill every seat the humans leave.
    LobbyAISlots.Reset();
    for (int32 Slot = Contenders.Num(); Slot < Rules.Seats; ++Slot) { LobbyAISlots.Add(FGuid::NewGuid()); }
    ELDSessionReject Reject;
    if (!CheckDemoStartInputs(Error) || !StartDemoMatch(Reject, Error))
    {
        FaultAuthority(Error.IsEmpty() ? TEXT("Failed to start the brawl; see LD_MATCH_START_ABORTED.") : Error);
        return;
    }
    // Round 1 pairs the roster in seat order (the tournament replaces this with its round-robin pairing).
    Placement.Reset();
    for (int32 Index = 0; Index < RosterOrder.Num(); ++Index) { Placement.Add(RosterOrder[Index], TPair<int32, int32>(Index / 2, Index % 2)); }
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ARENA_READY generation=%u seats=%d humans=%d opponents=%d"), MatchContext.Generation,
        RosterOrder.Num(), RosterOrder.Num() - LockedAISlots.Num(), LockedAISlots.Num());
}

bool ALDBrawlGameMode::RingCentre(int32 Ring, FVector& Out) const
{
    if (!Seats.IsValidIndex(2 * Ring + 1) || !Seats[2 * Ring].IsValid() || !Seats[2 * Ring + 1].IsValid()) { return false; }
    Out = (Seats[2 * Ring]->GetActorLocation() + Seats[2 * Ring + 1]->GetActorLocation()) * .5;
    return true;
}

bool ALDBrawlGameMode::EntryPoint(int32 Ring, int32 Side, FVector& OutFoot, FName& OutSurface) const
{
    const ULDMapRegistry* Registry = GetWorld() ? GetWorld()->GetSubsystem<ULDMapRegistry>() : nullptr;
    const int32 Seat = 2 * Ring + FMath::Clamp(Side, 0, 1);
    const APlayerStart* Start = Seats.IsValidIndex(Seat) ? Seats[Seat].Get() : nullptr;
    const FLDMapBinding* Site = Registry && Start ? Registry->Resolve(Start->PlayerStartTag, Registry->Generation) : nullptr;
    if (!Site) { return false; }
    OutFoot = Site->Position;
    OutSurface = Site->Surface;
    return true;
}

int32 ALDBrawlGameMode::RingOf(const FGuid& Contender, int32* OutSide) const
{
    const TPair<int32, int32>* Where = Placement.Find(Contender);
    if (OutSide) { *OutSide = Where ? Where->Value : 0; }
    return Where ? Where->Key : INDEX_NONE;
}

bool ALDBrawlGameMode::ModeSpawnPoint(const FGuid& Contender, FVector& OutFootCm, FName& OutSurface, FRotator& OutRotation) const
{
    int32 Side = 0;
    int32 Ring = RingOf(Contender, &Side);
    if (Ring == INDEX_NONE)
    {
        // Before the pairing exists (the opening spawn): the seat of the roster order.
        const int32 Index = RosterOrder.IndexOfByKey(Contender);
        if (Index == INDEX_NONE) { return false; }
        Ring = Index / 2;
        Side = Index % 2;
    }
    FVector Centre;
    if (!EntryPoint(Ring, Side, OutFootCm, OutSurface) || !RingCentre(Ring, Centre)) { return false; }
    OutRotation = (Centre - OutFootCm).GetSafeNormal2D().Rotation();
    return true;
}

bool ALDBrawlGameMode::ModeIsolationGroup(const FGuid& Contender, FGuid& OutGroup) const
{
    const int32 Ring = RingOf(Contender);
    if (Ring == INDEX_NONE) { return false; }
    OutGroup = RingGroup(Ring);
    return OutGroup.IsValid();
}

bool ALDBrawlGameMode::SyncRingGroups(const FLDGameplayWritePermit& Permit, FString& Error)
{
    for (const FGuid& Id : RosterOrder)
    {
        FLDCombatBodyRef Body;
        FVector Foot;
        FGuid Group;
        if (!ReadLivingBody(Id, Body, Foot) || !ModeIsolationGroup(Id, Group)) { continue; }
        if (!Combat->SetIsolationGroup(Body, Group, Permit, Error)) { return false; }
    }
    Error.Reset();
    return true;
}

bool ALDBrawlGameMode::AdvanceModeWorld(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Combat)
    {
        Error = TEXT("The brawl advances only under the current RespawnsAndWorld permit.");
        return false;
    }
    return SyncRingGroups(Permit, Error);
}

bool ALDBrawlGameMode::ReturnToRoom(FString& Error)
{
    // The arena is its own map: the whole room travels back to L_Demo, keeping the brawl selected.
    return BeginRoomTravel(ELDRuleset::Classic, Error);
}
