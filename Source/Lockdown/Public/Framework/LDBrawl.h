#pragma once

#include "CoreMinimal.h"
#include "LDBrawl.generated.h"

struct FLDDemoContentParameters;

// 淫人王 (docs/brawl): seven rounds in one fenced arena around the flagpole. Rounds 1..Rounds-1 are timed respawn brawls
// that pay score (kills, assists, the crown); the last round is a lives elimination whose order ranks the match. This file
// holds the pure rules (no world, no clock reads: every call passes the authority instant) and their public read model.

// One seat of the public brawl board, in roster order.
USTRUCT()
struct LOCKDOWN_API FLDBrawlSeatView
{
    GENERATED_BODY()
    UPROPERTY() FGuid Contender;
    // The match total and this round's share of it.
    UPROPERTY() int32 Score = 0;
    UPROPERTY() int32 RoundScore = 0;
    UPROPERTY() uint16 Kills = 0;
    UPROPERTY() uint16 Assists = 0;
    UPROPERTY() uint16 Deaths = 0;
    // Deciding round only: the lives left (-1 before it).
    UPROPERTY() int8 Lives = -1;
    // The final place once decided (1 is the 淫人王); 0 while undecided.
    UPROPERTY() uint8 Place = 0;
};

// The public brawl board (FLDPublicMatchView::Brawl). bActive is false in the classic match.
USTRUCT()
struct LOCKDOWN_API FLDBrawlView
{
    GENERATED_BODY()
    UPROPERTY() bool bActive = false;
    // 1-based round being played or picked for (a rest before round r shows r); Rounds is the total.
    UPROPERTY() uint8 Round = 0;
    UPROPERTY() uint8 Rounds = 0;
    UPROPERTY() bool bDeciding = false;
    // The crowned top scorer (invalid until someone scores); never moves in the deciding round.
    UPROPERTY() FGuid Crown;
    // Authority ms: the instant this round's respawns stop (timed rounds) or the deciding round's cap; 0 outside a round.
    UPROPERTY() int64 RespawnsStopAtMs = 0;
    UPROPERTY() int64 CapAtMs = 0;
    // The level this round plays at.
    UPROPERTY() uint8 Level = 0;
    UPROPERTY() TArray<FLDBrawlSeatView> Seats;

    const FLDBrawlSeatView* Seat(const FGuid& Id) const
    { return Seats.FindByPredicate([&Id](const FLDBrawlSeatView& Row) { return Row.Contender == Id; }); }
};

// BRAWL.* as the rules read them.
struct LOCKDOWN_API FLDBrawlRules
{
    int32 Rounds = 7;
    int64 RoundMs = 70000;
    int64 OvertimeMs = 5000;
    int64 FinalCapMs = 180000;
    int32 FirstLevel = 4;
    int32 LevelsPerRound = 2;
    int32 OffersPerRound = 2;
    int32 KillPoints = 2;
    int32 AssistPoints = 1;
    int32 CrownKillPoints = 4;
    int64 AssistWindowMs = 8000;
    int64 AssistMaxHPBp = 2000;
    int64 RespawnMs = 3000;
    int64 RespawnProtectMs = 2000;
    int32 FinalLeaderLives = 3;
    int32 FinalLeaderSeats = 2;
    int32 FinalLives = 2;
    double ArenaRadiusCm = 900;
    double SpawnRingCm = 750;

    static FLDBrawlRules FromContent(const FLDDemoContentParameters& Content);
    // The level round Round (0-based) plays at.
    int32 LevelOf(int32 Round) const { return FirstLevel + Round * LevelsPerRound; }
    bool IsDeciding(int32 Round) const { return Round == Rounds - 1; }
};

// What one KO paid, for the log and the kill feed.
struct FLDBrawlKO
{
    FGuid Victim;
    FGuid Killer;
    TArray<FGuid> Assisters;
    int32 KillerPoints = 0;
    bool bCrownKill = false;
    bool bEliminated = false;
    int32 LivesLeft = -1;
};

// The pure brawl state of one match.
class LOCKDOWN_API FLDBrawlState
{
public:
    void Begin(const FLDBrawlRules& InRules, TConstArrayView<FGuid> Roster);
    void Reset() { *this = FLDBrawlState(); }
    bool IsActive() const { return bActive; }
    const FLDBrawlRules& GetRules() const { return Rules; }

    // A pick window before round Round (0-based) opens: the board shows that round.
    void EnterPick(int32 Round);
    // Round Round (0-based) starts at AtMs. The deciding round deals the lives by the score standing.
    void BeginRound(int32 Round, int64 AtMs);
    // The round's field ended (timed rounds only).
    void EndRound();
    int32 GetRound() const { return Round; }
    bool InRound() const { return bInRound; }
    bool IsDeciding() const { return bInRound && Rules.IsDeciding(Round); }
    int64 RespawnsStopAtMs() const { return bInRound && !Rules.IsDeciding(Round) ? RoundStartedAtMs + Rules.RoundMs : 0; }
    int64 CapAtMs() const { return bInRound && Rules.IsDeciding(Round) ? RoundStartedAtMs + Rules.FinalCapMs : 0; }

    // A contender died at AtMs, killed by Killer (invalid: no contender credit) with Assisters (already filtered by the
    // assist rule). Pays the score and takes a life in the deciding round.
    FLDBrawlKO NoteKO(const FGuid& Victim, const FGuid& Killer, TConstArrayView<FGuid> Assisters, int64 AtMs);
    // A contender left the match at AtMs: in the deciding round he is out at once.
    void NoteLeft(const FGuid& Contender, int64 AtMs);
    // Whether Victim's death at AtMs is followed by a respawn.
    bool RespawnsAfterDeath(const FGuid& Victim, int64 AtMs) const;
    // The deciding round is over at AtMs: one contender (or none) still has lives, or the cap is reached. Places are set.
    bool IsDecided(int64 AtMs) const;
    // Settles the places at AtMs (deciding round over); returns the 淫人王 (invalid when nobody is left in the roster).
    FGuid Settle(int64 AtMs);

    int32 ScoreOf(const FGuid& Id) const;
    int32 LivesOf(const FGuid& Id) const;
    const FGuid& GetCrown() const { return Crown; }
    FLDBrawlView MakeView(int32 Level) const;
    // The seats' round scores (log at round end).
    FString RoundScoresText() const;

    struct FSeat
    {
        FGuid Contender;
        int32 Score = 0;
        int32 RoundScore = 0;
        uint16 Kills = 0, Assists = 0, Deaths = 0;
        int32 Lives = -1;
        // Deciding round: the authority ms the last life went (0 still standing); Place once settled.
        int64 OutAtMs = 0;
        // Order of reaching the current score (crown tiebreak: whoever reached the top score first keeps it).
        uint64 ScoredSerial = 0;
        bool bLeft = false;
        uint8 Place = 0;
    };
    const TArray<FSeat>& GetSeats() const { return Seats; }

private:
    FSeat* Find(const FGuid& Id);
    const FSeat* Find(const FGuid& Id) const;
    void AddScore(FSeat& Seat, int32 Points);
    void RefreshCrown();

    FLDBrawlRules Rules;
    TArray<FSeat> Seats;
    FGuid Crown;
    int32 Round = 0;
    bool bInRound = false;
    bool bActive = false;
    bool bSettled = false;
    int64 RoundStartedAtMs = 0;
    uint64 Serial = 0;
};

namespace LDBrawl
{
    // The assisters of a KO: every other contender who dealt at least AssistMaxHPBp of MaxHealthP2 within AssistWindowMs
    // before it (Hits: attacker, ms before the death, damage), sorted.
    LOCKDOWN_API TArray<FGuid> Assisters(const FLDBrawlRules& Rules, const FGuid& Victim, const FGuid& Killer, int64 MaxHealthP2,
        TConstArrayView<TTuple<FGuid, int32, int64>> Hits);
    // Ring point Index of Count around Centre (north = -Y first, clockwise).
    LOCKDOWN_API FVector RingPoint(const FVector& Centre, double RadiusCm, int32 Index, int32 Count);
    // The ring point farthest from every foot in Others (the largest nearest distance; ties keep the lower index).
    LOCKDOWN_API int32 FarthestRingPoint(const FVector& Centre, double RadiusCm, int32 Count, TConstArrayView<FVector> Others);
    inline constexpr int32 RingPoints = 8;
}
