#pragma once

#include "Framework/LDGameMode.h"
#include "Development/LDDemoRuleset.h"
#include "Framework/LDBrawlTournament.h"
#include "LDBrawlGameMode.generated.h"

class APlayerStart;

// 淫人王 plan v2: the brawl arena's match (LDDemoEntry::BrawlMap, ELDRuleset::Brawl). The room travels here with its humans
// (BeginRoomTravel); the arena fills the remaining BRAWL.Seats with roster opponents and starts straight on its field like
// the practice field (IsDirectFieldMode): no timeline rests, pacing, camps or turf. Combat, growth and lives are the shared
// authorities; this class adds only the brawl's flow on its own hooks (AdvanceModeWorld, CloseModeIfDue, NoteModeDeath).
//
// The arena map (/Game/Lockdown/Brawl/Maps/L_BrawlArena, docs/systems/BRAWL_ARENA.md): three ALDBrawlArena rings, each
// in its own walled court, their floors tagged LDBrawlFloor; six player starts brawl_<ring>_<side> on the entry points.
// Seat s is ring s / 2, side s % 2. The rings' rails, gaps, pillars and lighting follow SetState from this class.
UCLASS()
class LOCKDOWN_API ALDBrawlGameMode : public ALDGameMode
{
    GENERATED_BODY()

public:
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual void StartPlay() override;
    virtual void PostLogin(APlayerController* NewPlayer) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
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
    virtual bool CloseModeIfDue(const FLDGameplayWritePermit& Permit, FString& Error) override;
    virtual void NoteModeDeath(const FLDCommittedDeath& Fact, const FGuid& Killer) override;
    virtual bool PresentModeFall(uint8 Seat, const FVector& FloorCm, float YawDeg, const FVector& Away) override;
    virtual int64 NextModeDueMs() const override;
    virtual FGuid ModeWatchFocus(const FGuid& Contender) const override;
    virtual FGuid ReadBenchFocus() const override;
    virtual void FillModeResult(FLDResultView& View) const override;
    // Transactions: the pick window's end picks and installs what is still open (AutoPickBrawl) before the fight closes the build.
    virtual bool AdvanceModeTransactions(const FLDGameplayWritePermit& Permit, FString& Error) override;
    // Only a live ball lets its two duelists attack, cast, dash or parry, and be hurt: never the pick window, the countdown
    // or the moment after a knockout.
    virtual bool ModeActionsOpen(const FGuid& Contender) const override;
    virtual void NoteModeDamage(const FGuid& Source, const FGuid& Victim, int64 AmountP2, int64 VictimMaxHpP2) override;
    virtual LDProgression::EMatchStage ReadBuildStage(const FLDMatchContext& Match) const override;

    // Side Side (0, 1) of ring Ring went down in its live ball: the one entry every knockout goes through (a death here, a
    // body over the ring's edge, a seat that left). The ring's next AdvanceRing judges the ball from every side that went down
    // by then, so two falls in one step are a tie ball. False when it does not count: no live ball, or that side is down.
    bool ScoreKnockout(int32 Ring, int32 Side, ELDBrawlFall Reason);

    // The flow of one match: a pick window, the three duels, a short settle, six times; then the result. In the placement
    // round the championship (ring 0) waits, its finalists bodiless and watching, until the other duels are decided; it is
    // fought alone and its end closes the match at once, without a settle.
    enum class EStage : uint8 { Waiting, Pick, Fight, Settle, Over };
    EStage GetStage() const { return Stage; }
    const FLDBrawlTournament& GetTournament() const { return Table; }

protected:
    // One ring's ball: Reset (both bodies stand protected at their entry points) until LiveAtMs, then Live until a
    // knockout or a ring-out (the BallCap is a technical stop), then Finish for BRAWL.BallFinishSec (the ball is scored, nobody can act or be hurt, both
    // bodies stay where they are so the fall and the winner are seen); Done once its duel is decided.
    enum class EBall : uint8 { Idle, Placing, Reset, Live, Done, Finish };
    struct FRing
    {
        EBall Ball = EBall::Idle;
        int64 LiveAtMs = 0;
        int64 BallStartMs = 0;
        // When this live ball's rails drop; at once when the other two duels are done (0 outside a live ball).
        int64 RailDropAtMs = 0;
        // Telemetry: how long in this ball neither duelist had the other in reach of anything it can do, and the last sample.
        int64 NoReachMs = 0;
        int64 ReachAtMs = 0;
        // Telemetry: when each side was last seen carried by a push or a pull (a ring-out just after one is pushed, not walked).
        int64 PushedAtMs[2] = {-1000000, -1000000};
        // Protection end and the ball state to enter once both bodies stand again (Placing).
        int64 PlaceProtectUntilMs = 0;
        EBall AfterPlace = EBall::Reset;
        // When this placement began, and when its last block was logged (TryPlaceRing).
        int64 PlaceSinceMs = 0;
        int64 PlaceLoggedMs = 0;
        // Finish: when it ends, and when the next ball goes live (BRAWL.BallResetSec after the knockout).
        int64 FinishUntilMs = 0;
        int64 NextLiveAtMs = 0;
        // The damage each side dealt in this ball, basis points of the other's life bar (NoteModeDamage).
        int64 DealtBp[2] = {0, 0};
        // The sides that went down in this ball and why (ScoreKnockout), judged at the next AdvanceRing.
        ELDBrawlFall Fallen[2] = {ELDBrawlFall::None, ELDBrawlFall::None};
        bool HasFall() const { return Fallen[0] != ELDBrawlFall::None || Fallen[1] != ELDBrawlFall::None; }
        void ClearFalls() { Fallen[0] = Fallen[1] = ELDBrawlFall::None; }
        // The last scored ball (FLDBrawlBoardRing::LastEnd / LastScorerSide).
        uint8 LastEnd = 0;
        uint8 LastScorerSide = 255;
    };
    bool AdvanceFlow(const FLDGameplayWritePermit& Permit, FString& Error);
    bool StartRound(int64 Now, const FLDGameplayWritePermit& Permit, FString& Error);
    bool AdvanceRing(int32 Ring, int64 Now, const FLDGameplayWritePermit& Permit, FString& Error);
    // Retires both duelists' living bodies and starts placing them at their entry points (Placing); the protection runs to
    // ProtectUntil and the ring then enters After.
    bool BeginRingPlacement(int32 Ring, int64 ProtectUntil, EBall After, const FLDGameplayWritePermit& Permit, FString& Error);
    // Places the ring's bodies jointly once both are bodiless and free to stand; bPlaced false to retry next boundary. An
    // entry point still blocked after PlaceNearMs gives way to the nearest free spot; after PlaceFaultMs the match stops with
    // the reason instead of waiting forever.
    static constexpr int64 PlaceNearMs = 1000;
    static constexpr int64 PlaceFaultMs = 10000;
    // Ends the ring's effects and retires its duelists' living bodies; their next life is a placement's.
    bool RetireRing(int32 Ring, const FLDGameplayWritePermit& Permit, FString& Error);
    bool TryPlaceRing(int32 Ring, const FLDGameplayWritePermit& Permit, bool& bPlaced, FString& Error);
    bool ScoreRing(int32 Ring, int32 Scorer, LDBrawlBall::EEnd End, int64 Now, const FLDGameplayWritePermit& Permit, FString& Error);
    // The live boundary (cm from the ring's centre) of ring Ring at Now.
    double BoundaryOf(int32 Ring, int64 Now) const;
    // Every duel but ring Ring's is decided: the last one still played hurries (its rails drop at once).
    bool IsLastDuel(int32 Ring) const;
    // Judges the edge of a live ball: the side out of the ring (INDEX_NONE: neither), logged with how it left.
    int32 JudgeRingOut(int32 Ring, int64 Now) const;
    // The entry point side Side of ring Ring stands on this ball: the two swap ends every ball.
    int32 EntrySideOf(int32 Ring, int32 Side) const;
    // Ends everything both duelists still have in the world (flights, zones, ties, queued repeats, marks and controls).
    bool EndRingEffects(int32 Ring, const FLDGameplayWritePermit& Permit, FString& Error);
    // Remaining life ratio (bp) of side Side of ring Ring; 0 without a living body.
    int32 LifeBpOf(int32 Ring, int32 Side) const;
    FGuid SeedId(int32 Seed) const { return RosterOrder.IsValidIndex(Seed) ? RosterOrder[Seed] : FGuid(); }
    bool QueuePicks(const FLDGameplayWritePermit& Permit, FString& Error);
    bool HumansPicked() const;
    // Seat Id still plays: present, and not past the disconnect window (LIFE.DisconnectSettleSec). A seat that does not forfeits
    // its live ball and every next one until its player resumes.
    bool IsSeatPlaying(const FGuid& Id) const;
    // Seat Id is a human whose choice the flow waits for: present and connected now.
    bool IsHumanWaitedFor(const FGuid& Id) const;
    bool AnyOfferOpen() const;
    // The championship waits for the other placement duels.
    bool IsFinalWaiting() const;
    // Bit r: ring r has a duel being fought now.
    uint8 OpenRings() const;
    // Whom a watcher of ring Ring follows: side 0, or the side still standing once the duel is decided or side 0 has left.
    FGuid WatchedDuelist(int32 Ring) const;
    // Every seat whose own duel is decided or still waits watches an open ring; it keeps the last one until the next round.
    void UpdateWatching();
    // Contender to the ring it watches.
    TMap<FGuid, int32> Watching;
    void PushArenaStates();
    void PublishBoard();
    // Everything the public board shows that can change during a match, as numbers: the board is built again when they move.
    TArray<int64> BoardFacts() const;
    TArray<int64> PublishedFacts;
    FString SeatName(int32 Seed) const;

    FLDBrawlTournament Table;
    EStage Stage = EStage::Waiting;
    int64 StageEndsMs = 0;
    int64 StageStartMs = 0;
    // The pick window is over: the open offers are picked in the next Transactions phase, then the fight starts.
    bool bAutoPickDue = false;
    bool bAutoPicked = false;
    TArray<FRing> RingStates;
    UPROPERTY(Transient) TObjectPtr<class ALDBrawlBoard> Board;
    // The seats' places on the 后街排行 before and after the match (0-based), once it is over.
    TMap<FGuid, TPair<int32, int32>> LadderMoves;
    bool bCloseDue = false;

    void TryStartBrawl();
public:
    // A present human skipped this round's results (ServerSkipBrawlSettle); the settle ends once every one has.
    void SkipSettle(ALDPlayerController& Controller);
    // A watching player asks for the next or previous ring still fighting (ServerCycleBrawlWatch).
    void CycleWatch(ALDPlayerController& Controller, bool bNext);
    // A player's machine has its effects in memory: the first cast of the fight will not freeze it.
    void NoteEffectsReady(ALDPlayerController& Controller);
private:
    // The fight still waits for a present human's effects (LDBrawlLoad); the wait itself ends here when it runs out.
    bool HoldForEffects(int64 Now);
    TSet<TWeakObjectPtr<ALDPlayerController>> EffectsReady;
    int64 LoadWaitSinceMs = 0;
    TSet<FGuid> SettleSkipped;
    bool HumansSkippedSettle() const;
#if !UE_BUILD_SHIPPING
public:
    // DEV room-path check (-LDBrawlFromRoom, RunDemoOpponentCheck.ps1 -Brawl -FromRoom): the local host in the classic
    // room presses what a player presses (淫人王 switch, ready, 进入擂台) through the same controller requests the lobby
    // buttons send; the arena then plays the brawl with the host seated.
    static void StartRoomDriver(class ALDPlayerController& Controller);
private:
    // DEV telemetry (-LDBrawlHostAI, RunDemoOpponentCheck.ps1 -Brawl): the host leaves its seat for the bench before the
    // start, so the six roster opponents play every seat. False with Error when the host has no seat to give up.
    bool BenchHostForTelemetry(FString& Error);
#endif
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
