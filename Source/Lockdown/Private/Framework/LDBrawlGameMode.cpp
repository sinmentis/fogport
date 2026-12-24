#include "Framework/LDBrawlGameMode.h"
#include "Combat/LDCombatDirector.h"
#include "Core/LDLog.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Region/LDMapRegistry.h"
#include "World/LDBrawlArena.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDBrawlLadder.h"
#include "Framework/LDBrawlRoster.h"
#include "Framework/LDBrawlStart.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameState.h"
#include "Containers/Ticker.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "TimerManager.h"

FName ALDBrawlGameMode::SeatTag(int32 Seat)
{
    return FName(*FString::Printf(TEXT("brawl_%d_%d"), Seat / 2, Seat % 2));
}

bool ALDBrawlGameMode::CollectSeats(UWorld* World, TArray<APlayerStart*>& Out, FString& Error)
{
    Out.Reset();
    TMap<FName, APlayerStart*> Tagged;
    for (TActorIterator<APlayerStart> It(World); It; ++It)
    {
        if (It->IsEditorOnly() || !It->PlayerStartTag.ToString().StartsWith(TEXT("brawl_"))) { continue; }
        if (Tagged.Contains(It->PlayerStartTag)) { Error = TEXT("Duplicate brawl seat: ") + It->PlayerStartTag.ToString(); return false; }
        Tagged.Add(It->PlayerStartTag, *It);
    }
    for (int32 Seat = 0; Seat < LDBrawlRoom::Seats; ++Seat)
    {
        APlayerStart* Start = Tagged.FindRef(SeatTag(Seat));
        if (!Start) { Error = TEXT("Missing brawl seat: ") + SeatTag(Seat).ToString(); return false; }
        Out.Add(Start);
    }
    if (Tagged.Num() != LDBrawlRoom::Seats) { Error = TEXT("The brawl arena has an unknown brawl_ seat tag."); return false; }
    Error.Reset();
    return true;
}

void ALDBrawlGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    ExpectedHumans = FMath::Clamp(UGameplayStatics::GetIntOption(Options, TEXT("LDBrawlHumans"), 1), 1, LDBrawlRoom::MaxHumans);
    Super::InitGame(MapName, Options, ErrorMessage);
}

void ALDBrawlGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
    LDBrawlRoster::Clear(GetWorld());
    Super::EndPlay(Reason);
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
#if !UE_BUILD_SHIPPING
    if (FParse::Param(FCommandLine::Get(), TEXT("LDBrawlHostAI")) && !BenchHostForTelemetry(Error))
    {
        FaultAuthority(Error);
        return;
    }
#endif
    TArray<APlayerStart*> Found;
    if (!LDDemoRuleset::LoadBrawlRules(Rules, Error) || !CollectSeats(GetWorld(), Found, Error) || !Table.Begin(Rules, Error))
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
    if (RosterOrder.Num() != Rules.Seats || !DemoContent || Rules.OfferSize != DemoContent->Get().Parameters.Cards.OfferSize
        || Rules.LoserOfferSize != Rules.OfferSize + 1)
    {
        FaultAuthority(TEXT("The brawl needs its six seats, BRAWL.OfferSize = CARDS.OfferSize and BRAWL.LoserOfferSize one larger."));
        return;
    }
    // The opening bodies stand where round 1 pairs them (StartRound places them again for the first pick window).
    Placement.Reset();
    const TArray<TPair<int32, int32>> Opening = FLDBrawlTournament::RobinPairs(Rules.Seats, 0);
    for (int32 Ring = 0; Ring < Opening.Num(); ++Ring)
    {
        Placement.Add(RosterOrder[Opening[Ring].Key], TPair<int32, int32>(Ring, 0));
        Placement.Add(RosterOrder[Opening[Ring].Value], TPair<int32, int32>(Ring, 1));
    }
    // The opponent seats play the roster entries their names came from (OpponentAINames).
    TMap<FGuid, int32> RosterSeats;
    for (int32 Slot = 0; Slot < LockedAISlots.Num(); ++Slot) { RosterSeats.Add(LockedAISlots[Slot], LDBrawlRoster::EntryOfSeat(Slot, LockedAISlots[0])); }
    LDBrawlRoster::Assign(GetWorld(), RosterSeats);
    for (const TPair<FGuid, int32>& Pair : RosterSeats)
    {
        if (const FLDBrawlRosterEntry* Entry = LDBrawlRoster::Of(GetWorld(), Pair.Key))
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROSTER contender=%s name=%s family=%s archetype=%s goal=%s"), *LDLog::Id(Pair.Key),
                Entry->Name, Entry->Family, Entry->Archetype, Entry->BreakoutGoal);
        }
    }
    RingStates.SetNum(Rings);
    Stage = EStage::Waiting;
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Board = GetWorld()->SpawnActor<ALDBrawlBoard>(Spawn);
    PublishBoard();
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ARENA_READY generation=%u seats=%d humans=%d opponents=%d"), MatchContext.Generation,
        RosterOrder.Num(), RosterOrder.Num() - LockedAISlots.Num(), LockedAISlots.Num());
}

#if !UE_BUILD_SHIPPING
void ALDBrawlGameMode::StartRoomDriver(ALDPlayerController& Controller)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("LDBrawlFromRoom")) || !Controller.IsLocalController()
        || Cast<ALDBrawlGameMode>(Controller.GetWorld()->GetAuthGameMode())) { return; }
    TWeakObjectPtr<ALDPlayerController> Weak(&Controller);
    double NextAt = 0;
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak, NextAt](float) mutable
    {
        ALDPlayerController* PC = Weak.Get();
        const ALDGameState* State = PC && PC->GetWorld() ? PC->GetWorld()->GetGameState<ALDGameState>() : nullptr;
        if (!PC) { return false; }
        if (!State || FPlatformTime::Seconds() < NextAt) { return true; }
        NextAt = FPlatformTime::Seconds() + 1.;
        const FLDLobbyView& Lobby = State->DemoLobby;
        if (Lobby.Phase != ELDMatchPhase::Lobby || !Lobby.Generation) { return true; }
        if (Lobby.Ruleset != ELDRuleset::Brawl)
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROOM_DRIVER step=select"));
            PC->SetBrawlMode(true);
            return true;
        }
        const FLDLobbyMember* Self = Lobby.Members.FindByPredicate([PC](const FLDLobbyMember& Row)
            { return Row.ContenderId == PC->OwnerState.ContenderId; });
        if (!Self || !Self->Ready)
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROOM_DRIVER step=ready"));
            PC->SetDemoReady(true);
            return true;
        }
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROOM_DRIVER step=start can_start=%d blocker=%s"), Lobby.CanStart ? 1 : 0,
            *LDLog::Quote(Lobby.StartBlocker));
        PC->StartDemoMatch();
        return false;
    }), .25f);
}

bool ALDBrawlGameMode::BenchHostForTelemetry(FString& Error)
{
    ALDPlayerController* Host = LobbyHost.Get();
    const FLDContenderRecord* Record = Host ? Contenders.Find(Host) : nullptr;
    if (!Record || Contenders.Num() != 1)
    {
        Error = TEXT("-LDBrawlHostAI needs the host as the only human in the arena.");
        return false;
    }
    FLDBenchRecord& Seat = Bench.Add(Host);
    Seat.Name = Record->Name;
    Seat.Order = ++NextBenchOrder;
    RosterOrder.Remove(Record->Session);
    Lives.Remove(Record->Session);
    Contenders.Remove(Host);
    Host->bBenchSpectator = true;
    Host->BenchFocus.Invalidate();
    Host->OwnerState = FLDOwnerState();
    Host->OwnerState.Match = MatchContext.Generation;
    Host->OwnerState.Revision = 1;
    Host->ForceNetUpdate();
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_HOST_BENCHED generation=%u (DEV telemetry: the roster plays every seat)"), MatchContext.Generation);
    Error.Reset();
    return true;
}
#endif

bool ALDBrawlGameMode::RingCentre(int32 Ring, FVector& Out) const
{
    const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Ring);
    if (!Arena) { return false; }
    Out = Arena->CentreWorld();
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
    if (!EntryPoint(Ring, EntrySideOf(Ring, Side), OutFootCm, OutSurface) || !RingCentre(Ring, Centre)) { return false; }
    OutRotation = (Centre - OutFootCm).GetSafeNormal2D().Rotation();
    return true;
}

int32 ALDBrawlGameMode::EntrySideOf(int32 Ring, int32 Side) const
{
    const bool bSwapped = Table.Duels().IsValidIndex(Ring) && Table.Duels()[Ring].Balls % 2 == 1;
    return bSwapped ? 1 - Side : Side;
}

double ALDBrawlGameMode::BoundaryOf(int32 Ring, int64 Now) const
{
    if (!RingStates.IsValidIndex(Ring)) { return LDBrawlArena::RingRadiusCm; }
    // The finish shows the ring as it was when the ball ended.
    const FRing& State = RingStates[Ring];
    if (State.Ball == EBall::Finish) { Now = State.FinishUntilMs - Rules.BallFinishMs; }
    else if (State.Ball != EBall::Live) { return LDBrawlArena::RingRadiusCm; }
    return LDBrawlArena::BoundaryAt(Now - State.RailDropAtMs, Rules.ShrinkMs, Rules.ShrunkRadiusCm);
}

bool ALDBrawlGameMode::IsLastDuel(int32 Ring) const
{
    // The championship is what everybody waits to see: it is never hurried, and it hurries nobody.
    const bool bPlacement = Table.IsPlacementRound();
    if (bPlacement && Ring == 0) { return false; }
    for (int32 Other = bPlacement ? 1 : 0; Other < Table.Duels().Num(); ++Other)
    {
        if (Other != Ring && !Table.Duels()[Other].IsDone()) { return false; }
    }
    return Table.Duels().Num() > 1;
}

int32 ALDBrawlGameMode::JudgeRingOut(int32 Ring, int64 Now) const
{
    const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Ring);
    if (!Arena || !Table.Duels().IsValidIndex(Ring)) { return INDEX_NONE; }
    const double Boundary = BoundaryOf(Ring, Now);
    double Outside[2] = {-LDBrawlArena::RingRadiusCm, -LDBrawlArena::RingRadiusCm};
    const int32 Life[2] = {LifeBpOf(Ring, 0), LifeBpOf(Ring, 1)};
    FVector2D At[2] = {FVector2D::ZeroVector, FVector2D::ZeroVector};
    bool bPushed[2] = {false, false};
    for (int32 Side = 0; Side < 2; ++Side)
    {
        FLDCombatBodyRef Body;
        FVector Foot;
        if (!ReadLivingBody(SeedId(Table.Duels()[Ring].Side[Side]), Body, Foot)) { continue; }
        At[Side] = Arena->ToLocal(Foot);
        Outside[Side] = LDBrawlArena::OutsideCm(At[Side], Boundary);
        bPushed[Side] = Now - RingStates[Ring].PushedAtMs[Side] <= 500;
    }
    const int32 Victim = LDBrawlArena::RingOutVictim(Outside, Life);
    if (Victim == INDEX_NONE) { return INDEX_NONE; }
    const bool bRailsDown = Now >= RingStates[Ring].RailDropAtMs;
    UE_LOG(LogLDMatch, Display,
        TEXT("LD_BRAWL_RINGOUT round=%d ring=%d victim=%s rails=%s gap=%d pushed=%d boundary_cm=%.0f outside_cm=%.0f both=%d life_bp=%d ball_ms=%lld"),
        Table.Round(), Ring, *LDLog::Id(SeedId(Table.Duels()[Ring].Side[Victim])), bRailsDown ? TEXT("down") : TEXT("up"),
        LDBrawlArena::GapAt(FMath::Atan2(At[Victim].Y, At[Victim].X)), bPushed[Victim] ? 1 : 0, Boundary, Outside[Victim],
        Outside[0] > 0. && Outside[1] > 0. ? 1 : 0, Life[Victim], Now - RingStates[Ring].BallStartMs);
    return Victim;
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
    return AdvanceFlow(Permit, Error) && SyncRingGroups(Permit, Error);
}

bool ALDBrawlGameMode::ReturnToRoom(FString& Error)
{
    // The arena is its own map: the whole room travels back to L_Demo, keeping the brawl selected.
    return BeginRoomTravel(ELDRuleset::Classic, Error);
}

// ---- The brawl flow (淫人王 plan v2 §一局怎么打) ----

FString ALDBrawlGameMode::SeatName(int32 Seed) const
{
    const FLDContenderRecord* Record = const_cast<ALDBrawlGameMode*>(this)->FindContender(SeedId(Seed));
    return Record ? Record->Name : FString::Printf(TEXT("seat%d"), Seed);
}

int32 ALDBrawlGameMode::LifeBpOf(int32 Ring, int32 Side) const
{
    if (!Table.Duels().IsValidIndex(Ring)) { return 0; }
    FLDCombatBodyRef Body;
    FVector Foot;
    int64 Hp = 0, MaxHp = 0;
    if (!ReadLivingBody(SeedId(Table.Duels()[Ring].Side[Side]), Body, Foot) || !Combat || !Combat->ReadBodyHealth(Body, Hp, MaxHp)
        || MaxHp <= 0) { return 0; }
    return int32(FMath::Clamp<int64>(Hp * 10000 / MaxHp, 0, 10000));
}

int64 ALDBrawlGameMode::NextModeDueMs() const
{
    // Work that waits on the next boundary (the first round, the close, a ring whose bodies are still standing up) asks for
    // one shortly after now, never at now, so a boundary run cannot spin on it.
    const int64 Soon = AuthorityNowMs + 50;
    if (Stage == EStage::Waiting || bCloseDue) { return Soon; }
    int64 Due = MAX_int64;
    if (Stage == EStage::Pick && (bAutoPickDue || bAutoPicked || LoadWaitSinceMs > 0)) { return Soon; }
    if ((Stage == EStage::Pick || Stage == EStage::Settle) && StageEndsMs > 0) { Due = StageEndsMs; }
    // A pick window also ends early once every human has picked: the next second looks again.
    if (Stage == EStage::Pick) { Due = FMath::Min(Due, AuthorityNowMs + 1000); }
    for (const FRing& Ring : RingStates)
    {
        if (Ring.Ball == EBall::Placing || Ring.HasFall()) { Due = FMath::Min(Due, Soon); }
        if (Ring.Ball == EBall::Reset) { Due = FMath::Min(Due, Ring.LiveAtMs); }
        if (Ring.Ball == EBall::Live)
        {
            Due = FMath::Min(Due, Ring.BallStartMs + Rules.BallCapMs);
            if (Ring.RailDropAtMs > AuthorityNowMs) { Due = FMath::Min(Due, Ring.RailDropAtMs); }
        }
        if (Ring.Ball == EBall::Finish) { Due = FMath::Min(Due, Ring.FinishUntilMs); }
    }
    return Due;
}

void ALDBrawlGameMode::NoteModeDeath(const FLDCommittedDeath& Fact, const FGuid& Killer)
{
    const FGuid Victim = Fact.VictimContender;
    int32 Side = 0;
    const int32 Ring = RingOf(Victim, &Side);
    // The dead stay down: their next life is the ring's next reset (or the next round's), never a respawn timer.
    if (Victim.IsValid()) { PendingPhasePlacement.Add(Victim); }
    // A knockout scores for the victim's opponent whoever dealt it (a self-inflicted fall counts the same).
    if (!ScoreKnockout(Ring, Side, ELDBrawlFall::Blood)) { return; }
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_KO round=%d ring=%d victim=%s killer=%s"), Table.Round(), Ring, *LDLog::Id(Victim),
        *LDLog::Id(Killer));
}

bool ALDBrawlGameMode::PresentModeFall(uint8 Seat, const FVector& FloorCm, float YawDeg, const FVector& Away)
{
    if (!Board) { return false; }
    Board->MulticastFall(Seat, FloorCm, YawDeg, Away);
    return true;
}

bool ALDBrawlGameMode::ScoreKnockout(int32 Ring, int32 Side, ELDBrawlFall Reason)
{
    if (Stage != EStage::Fight || !RingStates.IsValidIndex(Ring) || (Side != 0 && Side != 1) || Reason == ELDBrawlFall::None) { return false; }
    FRing& State = RingStates[Ring];
    if (State.Ball != EBall::Live || State.Fallen[Side] != ELDBrawlFall::None) { return false; }
    State.Fallen[Side] = Reason;
    return true;
}

bool ALDBrawlGameMode::ModeActionsOpen(const FGuid& Contender) const
{
    const int32 Ring = RingOf(Contender);
    return Stage == EStage::Fight && RingStates.IsValidIndex(Ring) && RingStates[Ring].Ball == EBall::Live;
}

void ALDBrawlGameMode::NoteModeDamage(const FGuid& Source, const FGuid& Victim, int64 AmountP2, int64 VictimMaxHpP2)
{
    int32 From = 0, To = 0;
    const int32 Ring = RingOf(Source, &From);
    if (AmountP2 <= 0 || VictimMaxHpP2 <= 0 || !RingStates.IsValidIndex(Ring) || RingOf(Victim, &To) != Ring || From == To
        || RingStates[Ring].Ball != EBall::Live) { return; }
    RingStates[Ring].DealtBp[From] += AmountP2 * 10000 / VictimMaxHpP2;
}

LDProgression::EMatchStage ALDBrawlGameMode::ReadBuildStage(const FLDMatchContext& Match) const
{
    const LDProgression::EMatchStage Shared = Super::ReadBuildStage(Match);
    return Shared == LDProgression::EMatchStage::Closed ? Shared : LDProgression::StageForBrawl(uint8(Stage));
}

bool ALDBrawlGameMode::IsSeatPlaying(const FGuid& Id) const
{
    const int64 ParkAt = DisconnectParkAtMs(Id);
    return IsMemberPresent(Id) && !(ParkAt > 0 && AuthorityNowMs >= ParkAt);
}

bool ALDBrawlGameMode::IsHumanWaitedFor(const FGuid& Id) const
{
    const FLDContenderRecord* Record = const_cast<ALDBrawlGameMode*>(this)->FindContender(Id);
    return Record && Record->Kind == ELDContenderKind::Human && !Record->bDisconnected && IsMemberPresent(Id);
}

bool ALDBrawlGameMode::AnyOfferOpen() const
{
    return Development && RosterOrder.ContainsByPredicate([this](const FGuid& Id)
    {
        const FLDProgressionState* Progression = Development->FindProgression(Id);
        return Progression && (Progression->CardOffer.IsSet() || !Progression->CardQueue.IsEmpty());
    });
}

bool ALDBrawlGameMode::AdvanceModeTransactions(const FLDGameplayWritePermit& Permit, FString& Error)
{
    Error.Reset();
    if (!bAutoPickDue) { return true; }
    bAutoPickDue = false;
    bAutoPicked = true;
    return Development && Development->AutoPickBrawl(RosterOrder, Permit, Error);
}

bool ALDBrawlGameMode::QueuePicks(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Development) { Error = TEXT("The brawl pick window needs the growth domain."); return false; }
    TMap<FGuid, int32> Offers;
    TSet<FGuid> Losers;
    // Round 1: the match's opening offer is the first of BRAWL.FirstRoundPicks.
    const int32 Count = Table.Round() == 0 ? Rules.FirstRoundPicks - 1 : Rules.PicksOf(Table.Round());
    for (int32 Seed = 0; Seed < Rules.Seats; ++Seed)
    {
        Offers.Add(SeedId(Seed), Count);
        if (Table.LostLast(Seed)) { Losers.Add(SeedId(Seed)); }
    }
    return Development->GrantBrawlOffers(Offers, Losers, Table.Round() == 0 ? 0 : Rules.PickRerolls, Rules.LoserExtraRerolls, Permit, Error);
}

void ALDBrawlGameMode::SkipSettle(ALDPlayerController& Controller)
{
    const FLDContenderRecord* Record = Contenders.Find(&Controller);
    if (Stage != EStage::Settle || !Record || Record->Kind != ELDContenderKind::Human) { return; }
    SettleSkipped.Add(Record->Session);
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_SETTLE_SKIP round=%d contender=%s"), Table.Round(), *LDLog::Id(Record->Session));
}

bool ALDBrawlGameMode::HumansSkippedSettle() const
{
    bool bAnyHuman = false;
    for (const FGuid& Id : RosterOrder)
    {
        if (!IsHumanWaitedFor(Id)) { continue; }
        bAnyHuman = true;
        if (!SettleSkipped.Contains(Id)) { return false; }
    }
    return bAnyHuman;
}

void ALDBrawlGameMode::NoteEffectsReady(ALDPlayerController& Controller)
{
    bool bKnown = false;
    EffectsReady.Add(&Controller, &bKnown);
    if (!bKnown) { UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_EFFECTS_READY at_ms=%lld"), AuthorityNowMs); }
}

bool ALDBrawlGameMode::HoldForEffects(int64 Now)
{
    TArray<ALDPlayerController*> Missing;
    for (const FGuid& Id : RosterOrder)
    {
        ALDPlayerController* Controller = IsHumanWaitedFor(Id) ? FindContenderController(Id) : nullptr;
        if (Controller && !EffectsReady.Contains(Controller)) { Missing.Add(Controller); }
    }
    if (LDBrawlLoad::Holds(!Missing.IsEmpty(), LoadWaitSinceMs, Now))
    {
        if (LoadWaitSinceMs == 0)
        {
            LoadWaitSinceMs = FMath::Max<int64>(Now, 1);
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_LOAD_WAIT round=%d players=%d"), Table.Round(), Missing.Num());
        }
        return true;
    }
    if (LoadWaitSinceMs > 0)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_LOAD_WAIT_END round=%d waited_ms=%lld missing=%d"), Table.Round(), Now - LoadWaitSinceMs,
            Missing.Num());
    }
    // Whoever is still loading after the whole wait is not waited for again.
    for (ALDPlayerController* Late : Missing) { EffectsReady.Add(Late); }
    LoadWaitSinceMs = 0;
    return false;
}

bool ALDBrawlGameMode::HumansPicked() const
{
    if (!Development) { return false; }
    bool bAnyHuman = false;
    for (const FGuid& Id : RosterOrder)
    {
        if (!IsHumanWaitedFor(Id)) { continue; }
        bAnyHuman = true;
        const FLDProgressionState* Progression = Development->FindProgression(Id);
        if (!Progression || Progression->CardOffer.IsSet() || !Progression->CardQueue.IsEmpty()) { return false; }
    }
    return bAnyHuman;
}

bool ALDBrawlGameMode::StartRound(int64 Now, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!Table.PairRound(Error)) { return false; }
    Placement.Reset();
    for (int32 Ring = 0; Ring < Table.Duels().Num(); ++Ring)
    {
        for (int32 Side = 0; Side < 2; ++Side) { Placement.Add(SeedId(Table.Duels()[Ring].Side[Side]), TPair<int32, int32>(Ring, Side)); }
    }
    // Before the first window retires the opening bodies (their life is read here).
    if (Table.Round() == 0)
    {
        if (!Development) { Error = TEXT("The brawl start needs the growth domain."); return false; }
        // Each roster opponent takes its own family (three skills and a core card) as its first pick.
        TMap<FGuid, FName> Families;
        for (int32 Seed = 0; Seed < Rules.Seats; ++Seed)
        {
            const FLDBrawlRosterEntry* Entry = LDBrawlRoster::Of(GetWorld(), SeedId(Seed));
            if (Entry) { Families.Add(SeedId(Seed), FName(Entry->FamilyId)); }
        }
        if (!Development->InstallBrawlStartBuilds(Families, Permit, Error)) { return false; }
        // Every seat starts equal (固定 8 级、均衡加点): without its cards, every attribute of the six builds is the same, and each
        // body stands on its own build. A difference is a fault of the start, never a match to play on.
        FString First;
        for (int32 Seed = 0; Seed < Rules.Seats; ++Seed)
        {
            const FGuid Id = SeedId(Seed);
            FLDCombatBodyRef Body;
            FVector Foot;
            FLDCombatBodyRead Read;
            FString Stats, Why = TEXT("unreadable");
            const FLDGrowthBuild* Build = Development->FindBuild(Id);
            if (!Build || !DemoContent || !ReadLivingBody(Id, Body, Foot) || !Combat || !Combat->ReadCombatBody(Body, Read)
                || !LDBrawlStart::BareStats(Development->MakeProjectionInput(*Build), *DemoContent, Stats, Why)
                || !LDBrawlStart::StandsOn(Read.MaxHPP2, Read.AttackRangeCm, Development->MakeProjectionInput(*Build), *DemoContent, Why))
            {
                Error = FString::Printf(TEXT("The brawl start refuses seat %d: %s."), Seed, *Why);
            }
            else
            {
                UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_START_STATS contender=%s %s"), *LDLog::Id(Id), *Stats);
                if (First.IsEmpty()) { First = Stats; }
                if (Stats == First) { continue; }
                Error = FString::Printf(TEXT("The brawl seats do not start equal: seat %d has %s, seat 0 has %s."), Seed, *Stats, *First);
            }
            UE_LOG(LogLDMatch, Error, TEXT("LD_BRAWL_START_UNEQUAL contender=%s %s"), *LDLog::Id(Id), *Error);
#if !UE_BUILD_SHIPPING
            return false;
#endif
        }
    }
    Stage = EStage::Pick;
    Watching.Reset();
    bAutoPickDue = bAutoPicked = false;
    StageStartMs = Now;
    StageEndsMs = Now + Rules.PickWindowMs(Table.Round());
    // Everyone stands at the new ring's entry point for the whole window, protected; the fight starts after it.
    for (int32 Ring = 0; Ring < RingStates.Num(); ++Ring)
    {
        RingStates[Ring] = FRing();
        if (!BeginRingPlacement(Ring, StageEndsMs + Rules.EntryMs, EBall::Idle, Permit, Error)) { return false; }
    }
    if (!QueuePicks(Permit, Error)) { return false; }
    FString Pairs;
    for (const FLDBrawlDuel& Duel : Table.Duels())
    {
        Pairs += FString::Printf(TEXT("%s%s-%s/%d"), Pairs.IsEmpty() ? TEXT("") : TEXT(","), *LDLog::Id(SeedId(Duel.Side[0])),
            *LDLog::Id(SeedId(Duel.Side[1])), Duel.Target);
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROUND_START round=%d placement=%d window_ms=%lld duels=%s"), Table.Round(),
        Table.IsPlacementRound() ? 1 : 0, StageEndsMs - Now, *Pairs);
    return true;
}

bool ALDBrawlGameMode::EndRingEffects(int32 Ring, const FLDGameplayWritePermit& Permit, FString& Error)
{
    // Both sides, the fallen one too: its flights, zones, ties and queued repeats must not reach the next ball.
    for (int32 Side = 0; Side < 2; ++Side)
    {
        if (!Combat || !Combat->EndEntityEffects(SeedId(Table.Duels()[Ring].Side[Side]), Permit, Error)) { return false; }
    }
    Error.Reset();
    return true;
}

bool ALDBrawlGameMode::IsFinalWaiting() const
{
    return Stage == EStage::Fight && Table.IsPlacementRound() && Table.Duels().Num() > 1 && RingStates.IsValidIndex(0)
        && RingStates[0].Ball == EBall::Idle;
}

uint8 ALDBrawlGameMode::OpenRings() const
{
    uint8 Open = 0;
    if (Stage != EStage::Fight) { return Open; }
    for (int32 Ring = 0; Ring < RingStates.Num() && Ring < Table.Duels().Num(); ++Ring)
    {
        if (RingStates[Ring].Ball != EBall::Done && RingStates[Ring].Ball != EBall::Idle) { Open |= uint8(1u << Ring); }
    }
    return Open;
}

FGuid ALDBrawlGameMode::WatchedDuelist(int32 Ring) const
{
    FGuid Side[2];
    for (const TPair<FGuid, TPair<int32, int32>>& Each : Placement)
    {
        if (Each.Value.Key == Ring) { Side[Each.Value.Value] = Each.Key; }
    }
    const auto Stands = [this](const FGuid& Id)
    {
        const FLDLifeRecord* Life = Id.IsValid() ? Lives.Find(Id) : nullptr;
        return Life && Life->Phase == ELDLifePhase::Alive;
    };
    // Between balls both are down for a moment: the watched side stays, so the view never jumps at a knockout.
    const bool bDecided = RingStates.IsValidIndex(Ring) && RingStates[Ring].Ball == EBall::Done;
    return (bDecided || !IsMemberPresent(Side[0])) && !Stands(Side[0]) && Stands(Side[1]) ? Side[1] : Side[0];
}

void ALDBrawlGameMode::UpdateWatching()
{
    if (Stage != EStage::Fight) { return; }
    const uint8 Open = OpenRings();
    for (const FGuid& Id : RosterOrder)
    {
        const int32 Own = RingOf(Id);
        if (!RingStates.IsValidIndex(Own) || (Open & (1u << Own))) { Watching.Remove(Id); continue; }
        const int32* Current = Watching.Find(Id);
        int32 Rival = INDEX_NONE;
        for (int32 Seed = 0; Seed < Table.Seats(); ++Seed) { if (SeedId(Seed) == Id) { Rival = Table.NextRivalOf(Seed); break; } }
        const int32 Ring = LDBrawlWatch::Choose(Own, Current ? *Current : INDEX_NONE, Open, Rings,
            Rival == INDEX_NONE ? INDEX_NONE : Table.DuelOf(Rival));
        if (Ring != INDEX_NONE) { Watching.Add(Id, Ring); }
    }
}

FGuid ALDBrawlGameMode::ModeWatchFocus(const FGuid& Contender) const
{
    const int32* Ring = Watching.Find(Contender);
    return Ring ? WatchedDuelist(*Ring) : FGuid();
}

FGuid ALDBrawlGameMode::ReadBenchFocus() const
{
    if (!IsGameplayWriteOpen(MatchContext) || Placement.IsEmpty()) { return Super::ReadBenchFocus(); }
    const uint8 Open = OpenRings();
    for (int32 Ring = 0; Ring < Rings; ++Ring) { if (Open & (1u << Ring)) { return WatchedDuelist(Ring); } }
    // No duel is on (the pick window, the settle): whoever stands.
    for (int32 Ring = 0; Ring < Rings; ++Ring)
    {
        const FGuid Id = WatchedDuelist(Ring);
        const FLDLifeRecord* Life = Id.IsValid() ? Lives.Find(Id) : nullptr;
        if (Life && Life->Phase == ELDLifePhase::Alive) { return Id; }
    }
    return Super::ReadBenchFocus();
}

void ALDBrawlGameMode::CycleWatch(ALDPlayerController& Controller, bool bNext)
{
    const FLDContenderRecord* Record = Contenders.Find(&Controller);
    int32* Ring = Record ? Watching.Find(Record->Session) : nullptr;
    if (Ring) { *Ring = LDBrawlWatch::Step(*Ring, OpenRings(), Rings, bNext); }
}

bool ALDBrawlGameMode::RetireRing(int32 Ring, const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!EndRingEffects(Ring, Permit, Error)) { return false; }
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const FGuid Id = SeedId(Table.Duels()[Ring].Side[Side]);
        const FLDLifeRecord* Life = Lives.Find(Id);
        if (Life && Life->Phase == ELDLifePhase::Alive && !RetireLifeForPhase(Id, Permit, Error)) { return false; }
        if (Life) { PendingPhasePlacement.Add(Id); }
    }
    Error.Reset();
    return true;
}

bool ALDBrawlGameMode::BeginRingPlacement(int32 Ring, int64 ProtectUntil, EBall After, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FRing& State = RingStates[Ring];
    if (!RetireRing(Ring, Permit, Error)) { return false; }
    State.Ball = EBall::Placing;
    State.PlaceProtectUntilMs = ProtectUntil;
    State.AfterPlace = After;
    State.RailDropAtMs = 0;
    State.PlaceSinceMs = State.PlaceLoggedMs = AuthorityNowMs;
    State.DealtBp[0] = State.DealtBp[1] = 0;
    State.ClearFalls();
    return true;
}

bool ALDBrawlGameMode::TryPlaceRing(int32 Ring, const FLDGameplayWritePermit& Permit, bool& bPlaced, FString& Error)
{
    bPlaced = false;
    FRing& State = RingStates[Ring];
    const int64 WaitedMs = AuthorityNowMs - State.PlaceSinceMs;
    TArray<FVector> Taken;
    TArray<FLDPhaseTarget> Targets;
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const FGuid Id = SeedId(Table.Duels()[Ring].Side[Side]);
        // A seat whose member left stays empty; the other still stands.
        if (!IsMemberPresent(Id)) { PendingPhasePlacement.Remove(Id); continue; }
        const FLDLifeRecord* Life = Lives.Find(Id);
        if (!Life || Life->Phase == ELDLifePhase::Alive) { continue; }
        FLDPhaseTarget& Target = Targets.AddDefaulted_GetRef();
        Target.Contender = Id;
        Target.Where.Kind = FLDPlacementTarget::EKind::Exact;
        FRotator Facing;
        if (!ModeSpawnPoint(Id, Target.Where.FootCm, Target.Where.Surface, Facing))
        {
            Error = FString::Printf(TEXT("Brawl ring %d has no entry point for side %d."), Ring, Side);
            return false;
        }
        FLDLegalGround Near;
        if (WaitedMs >= PlaceNearMs && StandSpotNear(Target.Where.FootCm, Taken, Near, true))
        {
            Target.Where.FootCm = Near.FootCm;
            Target.Where.Surface = Near.SurfaceId;
        }
        Taken.Add(Target.Where.FootCm);
    }
    if (Targets.IsEmpty()) { bPlaced = true; Error.Reset(); return true; }
    TArray<FLDPhasePrepared> Prepared;
    bool bBlocked = false;
    FString Reason;
    if (!PrepareJointPhase(Targets, Permit, Prepared, bBlocked, Reason, Error)) { return false; }
    if (bBlocked)
    {
        // The retired bodies' last motion is consumed within a step or two; anything longer is said.
        if (AuthorityNowMs - State.PlaceLoggedMs >= PlaceNearMs)
        {
            State.PlaceLoggedMs = AuthorityNowMs;
            UE_LOG(LogLDMatch, Warning, TEXT("LD_BRAWL_PLACE_BLOCKED round=%d ring=%d waited_ms=%lld reason=%s"), Table.Round(), Ring,
                WaitedMs, *LDLog::Quote(Reason));
        }
        if (WaitedMs >= PlaceFaultMs)
        {
            Error = FString::Printf(TEXT("Brawl ring %d could not place its duelists for %lld ms: %s"), Ring, WaitedMs, *Reason);
            return false;
        }
        Error.Reset();
        return true;
    }
    // A placement held up past its planned protection end (a body still blocking the entry) still places protected bodies:
    // a respawn needs a protection end after now (LDCaptureReducer).
    State.PlaceProtectUntilMs = FMath::Max(State.PlaceProtectUntilMs, AuthorityNowMs + 500);
    const int64 ProtectUntil = State.PlaceProtectUntilMs;
    for (FLDPhasePrepared& Entry : Prepared)
    {
        if (!CommitPhaseBody(Entry, ProtectUntil, Permit, Error)) { return false; }
    }
    for (const FLDPhasePrepared& Entry : Prepared)
    {
        const FGuid Contender = Entry.Placed.Contender;
        const FLDLifeRecord& Committed = Lives.FindChecked(Contender);
        // As the field return (CommitFieldReturn): the body (re)joins the spray roster, then every cooldown is ready.
        FLDCaptureEligibilityEvent Fact;
        Fact.Body = Committed.Body;
        Fact.Change = CaptureReducer.IsCommittedMember(Contender) ? ELDCaptureEligibilityChange::Respawned : ELDCaptureEligibilityChange::Joined;
        Fact.ProtectedUntilMs = Committed.ProtectedUntilMs;
        Fact.InitialFootCm = Committed.MotionLastFoot;
        Fact.InitialSupport.Grounded = Committed.MotionGrounded;
        Fact.InitialSupport.Floor = Committed.MotionFloor;
        if (!FLDCaptureEventTime::FromMs(AuthorityNowMs, Fact.Time, Error) || !PublishEligibility(Permit, Fact, Error)) { return false; }
        NotifyLife(Committed.Body, Fact.Change == ELDCaptureEligibilityChange::Joined ? ELDLifeChange::Joined : ELDLifeChange::Respawned,
            Committed.Revision, AuthorityNowMs);
        if (!Combat->ReadyAllForPhase(Contender, Permit, Error)) { return false; }
    }
    bPlaced = true;
    Error.Reset();
    return true;
}

bool ALDBrawlGameMode::ScoreRing(int32 Ring, int32 Scorer, LDBrawlBall::EEnd End, int64 Now, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FRing& State = RingStates[Ring];
    int32 Life[2] = {LifeBpOf(Ring, 0), LifeBpOf(Ring, 1)};
    // A side that went down has nothing left, also one that fell off the ring alive.
    for (int32 Side = 0; Side < 2; ++Side) { if (State.Fallen[Side] != ELDBrawlFall::None) { Life[Side] = 0; } }
    const FLDBrawlDuel Before = Table.Duels()[Ring];
    int32 Awarded = INDEX_NONE;
    const bool bDecided = Table.ScoreBall(Ring, Scorer, Life, Error, &Awarded, State.DealtBp);
    if (!Error.IsEmpty()) { return false; }
    const FLDBrawlDuel& Duel = Table.Duels()[Ring];
    // A second tie is no longer replayed (FLDBrawlTournament::TieLimit): the knockouts of the duel decide the ball, then its
    // damage; both equal draws the duel (the championship goes to the higher standing).
    if (Scorer == INDEX_NONE && Before.Ties + 1 >= FLDBrawlTournament::TieLimit)
    {
        End = Awarded != INDEX_NONE
                ? (Before.KOs[0] - Before.HeadStart != Before.KOs[1] ? LDBrawlBall::EEnd::TieLead : LDBrawlBall::EEnd::TieDamage) : Duel.IsDraw() ? LDBrawlBall::EEnd::TieDraw : LDBrawlBall::EEnd::TieSeed;
    }
    Scorer = Awarded;
    State.LastEnd = uint8(End);
    State.LastScorerSide = Scorer == INDEX_NONE ? 255 : uint8(Scorer);
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_BALL round=%d ring=%d ball=%d end=%s duration_ms=%lld scorer=%s a=%s b=%s ko=%d-%d life_bp=%d-%d no_reach_ms=%lld"),
        Table.Round(), Ring, Duel.Balls, LDBrawlBall::EndName(End), Now - State.BallStartMs,
        Scorer == INDEX_NONE ? TEXT("none") : *LDLog::Id(SeedId(Duel.Side[Scorer])), *LDLog::Id(SeedId(Duel.Side[0])),
        *LDLog::Id(SeedId(Duel.Side[1])), Duel.KOs[0], Duel.KOs[1], Life[0], Life[1], State.NoReachMs);
    // The ball is over but the bodies stay: BRAWL.BallFinishSec of the reset shows the fall and the winner. Nothing still in
    // the air may hurt anyone in it.
    State.Ball = EBall::Finish;
    State.FinishUntilMs = Now + Rules.BallFinishMs;
    State.NextLiveAtMs = Now + Rules.BallResetMs;
    State.ClearFalls();
    if (!EndRingEffects(Ring, Permit, Error)) { return false; }
    if (bDecided)
    {
        State.NextLiveAtMs = 0;
        const int32 W = Duel.IsDraw() ? 0 : Duel.Winner;
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_DUEL round=%d ring=%d winner=%s loser=%s ko=%d-%d balls=%d target=%d draw=%d damage_bp=%lld-%lld"),
            Table.Round(), Ring, *LDLog::Id(SeedId(Duel.Side[W])), *LDLog::Id(SeedId(Duel.Side[1 - W])), Duel.KOs[W], Duel.KOs[1 - W],
            Duel.Balls, Duel.Target, Duel.IsDraw() ? 1 : 0, Duel.DamageBp[W], Duel.DamageBp[1 - W]);
    }
    return true;
}

bool ALDBrawlGameMode::AdvanceRing(int32 Ring, int64 Now, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FRing& State = RingStates[Ring];
    if (State.Ball == EBall::Placing)
    {
        bool bPlaced = false;
        if (!TryPlaceRing(Ring, Permit, bPlaced, Error)) { return false; }
        if (bPlaced)
        {
            State.Ball = State.AfterPlace;
            State.LiveAtMs = State.PlaceProtectUntilMs;
        }
        return true;
    }
    if (Stage != EStage::Fight) { return true; }
    if (State.Ball == EBall::Finish)
    {
        if (Now < State.FinishUntilMs) { return true; }
        if (Table.Duels()[Ring].IsDone())
        {
            State.Ball = EBall::Done;
            // While another duel is on or still to come both leave their ring and watch it; the round's last winner stays standing.
            const bool bMore = RingStates.ContainsByPredicate([](const FRing& Other) { return Other.Ball != EBall::Done; });
            return !bMore || RetireRing(Ring, Permit, Error);
        }
        // Both back to their ends at full life and momentum, every cooldown ready, protected until the next ball.
        return BeginRingPlacement(Ring, State.NextLiveAtMs, EBall::Reset, Permit, Error);
    }
    if (State.Ball == EBall::Reset && Now >= State.LiveAtMs)
    {
        // A ball never starts with a body missing: whatever took one during the countdown, the ring stands up again first.
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const FGuid Id = SeedId(Table.Duels()[Ring].Side[Side]);
            const FLDLifeRecord* Life = Lives.Find(Id);
            if (IsMemberPresent(Id) && Life && Life->Phase != ELDLifePhase::Alive)
            {
                UE_LOG(LogLDMatch, Warning, TEXT("LD_BRAWL_RESET_AGAIN round=%d ring=%d contender=%s"), Table.Round(), Ring, *LDLog::Id(Id));
                return BeginRingPlacement(Ring, Now + Rules.BallResetMs, EBall::Reset, Permit, Error);
            }
        }
        State.Ball = EBall::Live;
        State.BallStartMs = Now;
        State.RailDropAtMs = Now + Rules.RailDropMs;
        State.NoReachMs = 0;
        State.PushedAtMs[0] = State.PushedAtMs[1] = -1000000;
        State.ReachAtMs = Now;
        // The keys were refused through the countdown (ModeActionsOpen): the owners read them as open now.
        for (int32 Side = 0; Side < 2; ++Side) { Combat->RefreshOwnerView(SeedId(Table.Duels()[Ring].Side[Side])); }
    }
    if (State.Ball != EBall::Live) { return true; }
    // A seat whose member left, or stayed disconnected past the settlement window, forfeits the ball.
    const FLDBrawlDuel& Duel = Table.Duels()[Ring];
    for (int32 Side = 0; Side < 2; ++Side)
    {
        if (!IsSeatPlaying(SeedId(Duel.Side[Side]))) { ScoreKnockout(Ring, Side, ELDBrawlFall::Left); }
    }
    if (Now >= State.ReachAtMs + 100)
    {
        FLDCombatBodyRef Body;
        FVector Foot[2];
        if (Combat && ReadLivingBody(SeedId(Duel.Side[0]), Body, Foot[0]) && ReadLivingBody(SeedId(Duel.Side[1]), Body, Foot[1])
            && FVector::Dist2D(Foot[0], Foot[1]) > FMath::Max(Combat->DuelReachCm(SeedId(Duel.Side[0])), Combat->DuelReachCm(SeedId(Duel.Side[1]))))
        { State.NoReachMs += Now - State.ReachAtMs; }
        State.ReachAtMs = Now;
    }
    for (int32 Side = 0; Side < 2; ++Side)
    {
        FLDCombatBodyRef Body;
        FVector Foot;
        if (Combat && ReadLivingBody(SeedId(Duel.Side[Side]), Body, Foot) && Combat->IsForcedPushed(Body, Now)) { State.PushedAtMs[Side] = Now; }
    }
    // The last duel still played hurries: whoever is done waits for this one.
    if (State.RailDropAtMs > Now && IsLastDuel(Ring))
    {
        State.RailDropAtMs = Now;
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_HURRY round=%d ring=%d ball_ms=%lld"), Table.Round(), Ring, Now - State.BallStartMs);
    }
    // Out of the ring is a knockout whatever life is left. A ball already decided this step (a death, a seat that left) stands.
    if (!State.HasFall())
    {
        if (const int32 Out = JudgeRingOut(Ring, Now); Out != INDEX_NONE) { ScoreKnockout(Ring, Out, ELDBrawlFall::RingOut); }
    }
    if (State.HasFall())
    {
        int32 Scorer = INDEX_NONE;
        const LDBrawlBall::EEnd End = LDBrawlBall::Judge(State.Fallen, Scorer);
        return ScoreRing(Ring, Scorer, End, Now, Permit, Error);
    }
    if (Now >= State.BallStartMs + Rules.BallCapMs)
    {
        // The shrunk ring ends every ball long before this. Reaching it is a fault worth a log line, not a rule: the ball
        // goes to the side with more life, then to the one nearer the centre, so the match can still end.
        const int32 A = LifeBpOf(Ring, 0), B = LifeBpOf(Ring, 1);
        double Off[2] = {0., 0.};
        const ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Ring);
        for (int32 Side = 0; Side < 2; ++Side)
        {
            FLDCombatBodyRef Body;
            FVector Foot;
            if (Arena && ReadLivingBody(SeedId(Duel.Side[Side]), Body, Foot)) { Off[Side] = Arena->ToLocal(Foot).Size(); }
        }
        const int32 Scorer = A != B ? (A > B ? 0 : 1) : (Off[1] < Off[0] ? 1 : 0);
        UE_LOG(LogLDMatch, Error, TEXT("LD_BRAWL_BALL_CAP round=%d ring=%d a=%s b=%s life_bp=%d-%d centre_cm=%.0f-%.0f"), Table.Round(), Ring,
            *LDLog::Id(SeedId(Duel.Side[0])), *LDLog::Id(SeedId(Duel.Side[1])), A, B, Off[0], Off[1]);
        return ScoreRing(Ring, Scorer, LDBrawlBall::EEnd::Cap, Now, Permit, Error);
    }
    return true;
}

bool ALDBrawlGameMode::AdvanceFlow(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (Stage == EStage::Over || RingStates.Num() != Rings) { Error.Reset(); return true; }
    const int64 Now = Permit.GetBoundary().AtMs;
    if (Stage == EStage::Waiting && !StartRound(Now, Permit, Error)) { return false; }
    const bool bPickOver = Stage == EStage::Pick && (Now >= StageEndsMs || (Now >= StageStartMs + 3000 && HumansPicked()));
    // What nobody picked in time is picked for them, by the opponents' own scoring, in this boundary's Transactions phase
    // (AdvanceModeTransactions); the fight starts at the next boundary with everything installed.
    if (bPickOver && !bAutoPicked && AnyOfferOpen()) { bAutoPickDue = true; }
    else if (bPickOver && !HoldForEffects(Now))
    {
        // Every ring enters the fight together: both bodies stand again at their ends (the new cards installed, every
        // cooldown ready), protected BRAWL.EntrySec from now, and the first ball starts then.
        // The championship alone waits: its finalists leave their ring and watch the other placement duels first.
        const bool bFinalWaits = Table.IsPlacementRound() && Table.Duels().Num() > 1;
        for (int32 Ring = 0; Ring < RingStates.Num(); ++Ring)
        {
            if (bFinalWaits && Ring == 0)
            {
                if (!RetireRing(Ring, Permit, Error)) { return false; }
                RingStates[Ring] = FRing();
                continue;
            }
            if (!BeginRingPlacement(Ring, Now + Rules.EntryMs, EBall::Reset, Permit, Error)) { return false; }
        }
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_FIGHT round=%d window_used_ms=%lld"), Table.Round(), Now - StageStartMs);
        Stage = EStage::Fight;
        StageStartMs = Now;
        StageEndsMs = 0;
    }
    for (int32 Ring = 0; Ring < RingStates.Num(); ++Ring)
    {
        if (!AdvanceRing(Ring, Now, Permit, Error)) { return false; }
    }
    if (IsFinalWaiting() && OpenRings() == 0)
    {
        if (!BeginRingPlacement(0, Now + Rules.EntryMs, EBall::Reset, Permit, Error)) { return false; }
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_FINAL_START round=%d waited_ms=%lld"), Table.Round(), Now - StageStartMs);
    }
    UpdateWatching();
    if (Stage == EStage::Fight && Table.IsRoundDone()
        && !RingStates.ContainsByPredicate([](const FRing& Ring) { return Ring.Ball == EBall::Finish; }))
    {
        // The settle shows this round's wins and losses: they count from its first moment.
        if (!Table.TallyRound(Error)) { return false; }
        Stage = EStage::Settle;
        StageStartMs = Now;
        // The championship was the last duel: its winner is crowned now, not after a settle.
        StageEndsMs = Now + (Table.IsPlacementRound() ? 0 : Rules.RoundSettleMs);
        SettleSkipped.Reset();
    }
    if (Stage == EStage::Settle && (Now >= StageEndsMs || HumansSkippedSettle()))
    {
        if (!Table.CloseRound(Error)) { return false; }
        FString Standings;
        for (const int32 Seed : Table.Ranking())
        {
            const FLDBrawlStanding& Row = Table.StandingOf(Seed);
            Standings += FString::Printf(TEXT("%s%s:%d/%d/%+d"), Standings.IsEmpty() ? TEXT("") : TEXT(","), *LDLog::Id(SeedId(Seed)), Row.Wins,
                Row.Played, Row.NetKOs());
        }
        UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROUND_END round=%d standings=%s"), Table.Round() - 1, *Standings);
        if (Table.IsOver())
        {
            Stage = EStage::Over;
            bCloseDue = true;
        }
        else if (!StartRound(Now, Permit, Error)) { return false; }
    }
    PushArenaStates();
    PublishBoard();
    Error.Reset();
    return true;
}

bool ALDBrawlGameMode::CloseModeIfDue(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (!bCloseDue) { Error.Reset(); return true; }
    const TArray<int32> Places = Table.FinalPlaces();
    if (Places.IsEmpty()) { Error = TEXT("The brawl closed without final places."); return false; }
    FString Line;
    for (int32 Place = 0; Place < Places.Num(); ++Place)
    {
        Line += FString::Printf(TEXT("%s%d:%s"), Line.IsEmpty() ? TEXT("") : TEXT(","), Place + 1, *LDLog::Id(SeedId(Places[Place])));
    }
    const FGuid Champion = SeedId(Places[0]);
    UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_RESULT generation=%u champion=%s places=%s duration_ms=%lld"), MatchContext.Generation,
        *LDLog::Id(Champion), *Line, Permit.GetBoundary().AtMs - MatchStartedAtMs);
    bCloseDue = false;
    // 后街排行: every placement duel is played for the two seats' places on it. A match without a human leaves it alone.
    FLDBrawlLadder Ladder;
    LadderMoves.Reset();
    TArray<FString> Humans;
    for (int32 Seed = 0; Seed < Table.Seats(); ++Seed)
    {
        const FLDContenderRecord* Record = FindContender(SeedId(Seed));
        if (Record && Record->Kind == ELDContenderKind::Human) { Humans.Add(Record->Name); }
    }
    if (!Humans.IsEmpty())
    {
        Ladder = FLDBrawlLadder::Load();
        Ladder.Join(Humans);
        TMap<int32, int32> Before;
        for (const int32 Seed : Places) { Before.Add(Seed, Ladder.PlaceOf(SeatName(Seed))); }
        for (int32 Place = 0; Place + 1 < Places.Num(); Place += 2) { Ladder.Settle(SeatName(Places[Place]), SeatName(Places[Place + 1])); }
        for (const int32 Seed : Places)
        {
            const int32 After = Ladder.PlaceOf(SeatName(Seed));
            LadderMoves.Add(SeedId(Seed), TPair<int32, int32>(Before[Seed], After));
            UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_LADDER contender=%s from=%d to=%d"), *LDLog::Id(SeedId(Seed)), Before[Seed] + 1, After + 1);
        }
    }
    if (!TryCloseMatch(ELDMatchEndReason::ScoreReached, Champion, Permit.GetBoundary().AtMs, Error)) { return false; }
    if (!Humans.IsEmpty() && !Ladder.Save()) { UE_LOG(LogLDMatch, Warning, TEXT("LD_BRAWL_LADDER_NOT_SAVED path=%s"), *FLDBrawlLadder::Path()); }
#if !UE_BUILD_SHIPPING
    // DEV telemetry: one tournament per process; the log holds every LD_BRAWL_* line SummarizeBrawlTelemetry.py reads.
    if (FParse::Param(FCommandLine::Get(), TEXT("LDBrawlExitOnResult")))
    {
        FTimerHandle Exit;
        GetWorldTimerManager().SetTimer(Exit, FTimerDelegate::CreateLambda([] { FPlatformMisc::RequestExitWithStatus(false, 0); }), 2.f, false);
    }
#endif
    return true;
}

void ALDBrawlGameMode::FillModeResult(FLDResultView& View) const
{
    const TArray<int32> Places = Table.FinalPlaces();
    for (int32 Place = 0; Place < Places.Num(); ++Place)
    {
        const FGuid Id = SeedId(Places[Place]);
        FLDResultRow* Row = View.Rows.FindByPredicate([&Id](const FLDResultRow& Each) { return Each.ContenderId == Id; });
        if (!Row) { continue; }
        const FLDBrawlStanding& Standing = Table.StandingOf(Places[Place]);
        Row->BrawlPlace = uint8(Place + 1);
        if (const TPair<int32, int32>* Move = LadderMoves.Find(Id))
        {
            Row->BrawlLadderFrom = uint8(FMath::Clamp(Move->Key + 1, 0, 255));
            Row->BrawlLadderTo = uint8(FMath::Clamp(Move->Value + 1, 0, 255));
        }
        Row->BrawlWins = uint8(Standing.Wins);
        Row->BrawlDraws = uint8(Standing.Draws);
        Row->BrawlLosses = uint8(FMath::Max(0, Standing.Played - Standing.Wins - Standing.Draws));
        Row->BrawlNetKOs = int8(FMath::Clamp(Standing.NetKOs(), -127, 127));
    }
}

void ALDBrawlGameMode::PushArenaStates()
{
    if (!HasAuthority()) { return; }
    for (int32 Ring = 0; Ring < Rings; ++Ring)
    {
        ALDBrawlArena* Arena = ALDBrawlArena::Find(GetWorld(), Ring);
        if (!Arena) { continue; }
        FLDBrawlArenaState State = Arena->GetState();
        // The gaps and pillars always stand; a live ball drops its rails and shrinks, its finish keeps them as they were, and
        // every other state has them up again.
        const bool bFinish = RingStates.IsValidIndex(Ring) && RingStates[Ring].Ball == EBall::Finish;
        const bool bLiveBall = bFinish || (RingStates.IsValidIndex(Ring) && RingStates[Ring].Ball == EBall::Live);
        const int64 RailNowMs = bFinish ? RingStates[Ring].FinishUntilMs - Rules.BallFinishMs : AuthorityNowMs;
        State.bGaps = true;
        State.bPillars = true;
        State.bRailsDown = bLiveBall && RailNowMs >= RingStates[Ring].RailDropAtMs;
        // Shown in 5 cm steps, rounded in: a body on the shown line is never already out. The rules judge the exact radius.
        const double Boundary = BoundaryOf(Ring, AuthorityNowMs);
        State.BoundaryRadiusCm = float(FMath::FloorToDouble(Boundary / 5.) * 5.);
        const bool bPaired = Table.Duels().IsValidIndex(Ring);
        State.SeatA = bPaired ? uint8(Table.Duels()[Ring].Side[EntrySideOf(Ring, 0)]) : 255;
        State.SeatB = bPaired ? uint8(Table.Duels()[Ring].Side[EntrySideOf(Ring, 1)]) : 255;
        State.bLive = RingStates.IsValidIndex(Ring) && RingStates[Ring].Ball == EBall::Live;
        if (State != Arena->GetState()) { Arena->SetState(State); }
    }
}

TArray<int64> ALDBrawlGameMode::BoardFacts() const
{
    TArray<int64> Key;
    Key.Reserve(4 + 8 * RingStates.Num() + Table.Seats());
    Key.Append({int64(Stage), StageEndsMs, int64(LoadWaitSinceMs > 0), int64(Table.GetRevision())});
    for (const FRing& Ring : RingStates)
    {
        Key.Append({int64(Ring.Ball), Ring.LiveAtMs, Ring.PlaceProtectUntilMs, Ring.NextLiveAtMs, Ring.BallStartMs, Ring.RailDropAtMs,
            int64(Ring.LastEnd), int64(Ring.LastScorerSide)});
    }
    for (int32 Seed = 0; Seed < Table.Seats(); ++Seed)
    {
        const FLDGrowthBuild* Build = Development ? Development->FindBuild(SeedId(Seed)) : nullptr;
        Key.Add(Build ? int64(Build->Revision) : -1);
    }
    return Key;
}

void ALDBrawlGameMode::PublishBoard()
{
    if (!Board) { return; }
    // The rows are built again only when something they show moved, and once a second for the clock (which also catches what
    // the key does not name, such as a renamed seat).
    TArray<int64> Key = BoardFacts();
    if (Key == PublishedFacts && AuthorityNowMs - Board->GetView().ServerNowMs < 1000) { return; }
    PublishedFacts = MoveTemp(Key);
    FLDBrawlBoardView View;
    View.Stage = uint8(Stage);
    View.Round = uint8(FMath::Min(Table.Round(), Rules.Rounds() - 1));
    View.Rounds = uint8(Rules.Rounds());
    View.bWaitingForLoad = Stage == EStage::Pick && LoadWaitSinceMs > 0;
    View.StageEndsMs = View.bWaitingForLoad ? 0 : StageEndsMs;
    View.ServerNowMs = AuthorityNowMs;
    TArray<int32> Ranked = Table.FinalPlaces();
    if (Ranked.IsEmpty()) { Ranked = Table.Ranking(); }
    for (int32 Seed = 0; Seed < Table.Seats(); ++Seed)
    {
        FLDBrawlBoardRow& Row = View.Rows.AddDefaulted_GetRef();
        const FLDBrawlStanding& Standing = Table.StandingOf(Seed);
        Row.Contender = SeedId(Seed);
        Row.Name = SeatName(Seed);
        if (const FLDBrawlRosterEntry* Entry = LDBrawlRoster::Of(GetWorld(), Row.Contender)) { Row.Family = Entry->Family; }
        for (int32 Other = 0; Other < Table.Seats(); ++Other)
        {
            if (Table.Beat(Seed, Other)) { Row.BeatMask |= uint8(1u << Other); }
            if (Table.Beat(Other, Seed)) { Row.LostMask |= uint8(1u << Other); }
        }
        if (const FLDGrowthBuild* Build = Development ? Development->FindBuild(Row.Contender) : nullptr)
        {
            for (const FLDLearnedActive& Active : Build->Actives)
            {
                FLDResultBuildActive& Out = Row.Actives.AddDefaulted_GetRef();
                Out.DefinitionId = Active.Id;
                Out.Slot = Active.Slot;
            }
            // As ALDGrowthDirector::ReadResultBuild: installed cards only, by serial.
            for (const FLDCardInstance& Card : Build->Cards)
            {
                if (!Card.IsInstalled()) { continue; }
                FLDResultBuildCard& Out = Row.Cards.AddDefaulted_GetRef();
                Out.DefinitionId = Card.Id;
                Out.TargetId = Card.Target.Active;
                Out.Element = Card.Target.Element;
                Out.Target = Card.Target.Kind == ELDCardTargetKind::Skill ? ELDResultBuildTarget::Active
                    : Card.Target.Kind == ELDCardTargetKind::Dash ? ELDResultBuildTarget::Dash
                    : Card.Target.Active.IsNone() ? ELDResultBuildTarget::Body : ELDResultBuildTarget::BodySkill;
            }
        }
        Row.Wins = uint8(Standing.Wins);
        Row.Played = uint8(Standing.Played);
        Row.NetKOs = int8(FMath::Clamp(Standing.NetKOs(), -127, 127));
        Row.Rank = uint8(FMath::Max(0, Ranked.IndexOfByKey(Seed)));
        Row.bLostLast = Table.LostLast(Seed);
        const int32 Ring = Table.DuelOf(Seed);
        if (Ring != INDEX_NONE)
        {
            const FLDBrawlDuel& Duel = Table.Duels()[Ring];
            const int32 Side = Duel.SideOf(Seed);
            Row.Ring = uint8(Ring);
            Row.Opponent = uint8(Duel.Side[1 - Side]);
            Row.KOs = uint8(Duel.KOs[Side]);
            Row.OpponentKOs = uint8(Duel.KOs[1 - Side]);
            Row.Target = uint8(Duel.Target);
            Row.bDuelDone = Duel.IsDone();
        }
    }
    if (Table.IsOver() && !Ranked.IsEmpty()) { View.Champion = uint8(Ranked[0]); }
    View.BallCapMs = int32(Rules.BallCapMs);
    View.RailDropMs = int32(Rules.RailDropMs);
    View.ShrinkMs = int32(Rules.ShrinkMs);
    View.ShrunkRadiusCm = int32(Rules.ShrunkRadiusCm);
    View.BallResetMs = int32(Rules.BallResetMs);
    for (const FRing& Ring : RingStates)
    {
        FLDBrawlBoardRing& Out = View.RingViews.AddDefaulted_GetRef();
        Out.Ball = uint8(Ring.Ball);
        Out.LiveAtMs = Ring.Ball == EBall::Placing ? Ring.PlaceProtectUntilMs : Ring.Ball == EBall::Finish ? Ring.NextLiveAtMs : Ring.LiveAtMs;
        Out.BallStartMs = Ring.BallStartMs;
        Out.LastEnd = Ring.LastEnd;
        Out.LastScorerSide = Ring.LastScorerSide;
        Out.RailDropAtMs = Ring.Ball == EBall::Live ? Ring.RailDropAtMs : 0;
    }
    for (int32 Ring = 0; Ring < View.RingViews.Num() && Ring < Table.Duels().Num(); ++Ring) { View.RingViews[Ring].Balls = uint8(Table.Duels()[Ring].Balls); }
    // Republish only on change (the clock alone does not count).
    FLDBrawlBoardView Compare = Board->GetView();
    // A running countdown (the pick window, a reset, a live ball) still refreshes the clock once a second.
    if (View.ServerNowMs - Compare.ServerNowMs < 1000) { Compare.ServerNowMs = View.ServerNowMs; }
    Compare.Serial = View.Serial;
    if (FLDBrawlBoardView::StaticStruct()->CompareScriptStruct(&Compare, &View, PPF_None)) { return; }
    Board->Publish(MoveTemp(View));
}
