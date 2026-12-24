#pragma once

#include "CoreMinimal.h"
#include "Development/LDDemoRuleset.h"

// 淫人王 plan v2: the brawl's six-round table, pure and deterministic (no world, no clock). Rounds 0..4 are the round robin
// (every seed meets every other once, three duels a round); round 5 pairs the standings 1v2 (the championship), 3v4, 5v6.
// A duel is won by the first to DuelWins knockouts (PlacementWins in 3v4 and 5v6, FinalWins in the championship, the
// standings leader entering with FinalLeaderHead). Standings: wins, then the head-to-head among the tied, then net knockouts, then the remaining life summed
// over every ball played, then seed order.
struct LOCKDOWN_API FLDBrawlDuel
{
    // Seed indices (0..Seats-1) of side 0 and side 1; ring = the duel's index in its round.
    int32 Side[2] = {INDEX_NONE, INDEX_NONE};
    int32 KOs[2] = {0, 0};
    int32 Target = 2;
    int32 Balls = 0;
    // INDEX_NONE until decided; then 0 or 1, or Draw (a round-robin duel whose second tie ball found equal damage).
    static constexpr int32 Draw = 2;
    int32 Winner = INDEX_NONE;
    // Tie balls so far, and the damage each side really dealt over the duel (basis points of the other side's life bar, what its
    // shield took included; a fall off the ring deals nothing).
    int32 Ties = 0;
    int64 DamageBp[2] = {0, 0};
    // Knockouts side 0 entered with (the championship's FinalLeaderHead): no lead of its own at a tie.
    int32 HeadStart = 0;
    bool IsDone() const { return Winner != INDEX_NONE; }
    bool IsDraw() const { return Winner == Draw; }
    int32 SideOf(int32 Seed) const { return Side[0] == Seed ? 0 : Side[1] == Seed ? 1 : INDEX_NONE; }
};

// Why a side went down in a live ball (ALDBrawlGameMode::ScoreKnockout).
enum class ELDBrawlFall : uint8 { None, Blood, RingOut, Left };

namespace LDBrawlBall
{
    // How a ball ended, as the board carries it (FLDBrawlBoardRing::LastEnd); the values are replicated and logged.
    enum class EEnd : uint8 { None, Ko, Cap, CapTie, Left, TieDamage, TieDraw, TieSeed, RingOut, BothDown, TieLead };
    LOCKDOWN_API const TCHAR* EndName(EEnd End);
    // The ball's end from the sides that went down in it (at least one did): one side down scores for the other, both down
    // is a tie ball (OutScorer INDEX_NONE).
    LOCKDOWN_API EEnd Judge(const ELDBrawlFall (&Fallen)[2], int32& OutScorer);
}

namespace LDBrawlLoad
{
    // The pick window holds the fight back while a present human's effects still load, at most this long, once per player:
    // a machine that never reports cannot hold the match.
    inline constexpr int64 MaxWaitMs = 20000;
    // SinceMs is when the wait began (0: it has not).
    constexpr bool Holds(bool bMissing, int64 SinceMs, int64 NowMs) { return bMissing && (SinceMs == 0 || NowMs - SinceMs < MaxWaitMs); }
}

namespace LDBrawlWatch
{
    // Open has bit r set while ring r has a duel to watch. The ring a seat without a duel of its own now watches: Current while
    // it is open, else Wanted (the ring of the rival it meets next; INDEX_NONE without one) while that is open, else the first
    // open one after Own; Current (INDEX_NONE before the first) when none is open.
    LOCKDOWN_API int32 Choose(int32 Own, int32 Current, uint8 Open, int32 Rings, int32 Wanted = INDEX_NONE);
    // The next (or previous) open ring after Current; Current when there is no other.
    LOCKDOWN_API int32 Step(int32 Current, uint8 Open, int32 Rings, bool bNext);
}

struct LOCKDOWN_API FLDBrawlStanding
{
    int32 Seed = INDEX_NONE;
    int32 Wins = 0;
    int32 Draws = 0;
    int32 Played = 0;
    int32 KOsFor = 0;
    int32 KOsAgainst = 0;
    // Sum over every ball of the remaining life ratio at its end, basis points.
    int64 LifeBp = 0;
    int32 NetKOs() const { return KOsFor - KOsAgainst; }
};

class LOCKDOWN_API FLDBrawlTournament
{
public:
    static constexpr int32 MaxSeats = 6;

    bool Begin(const FLDBrawlRules& InRules, FString& Error);
    const FLDBrawlRules& GetRules() const { return Rules; }
    int32 Seats() const { return Rules.Seats; }
    // Moves whenever anything read from the table may have changed.
    uint64 GetRevision() const { return Revision; }
    // The round being played or about to be (0-based); Rounds() when the tournament is over.
    int32 Round() const { return CurrentRound; }
    bool IsOver() const { return CurrentRound >= Rules.Rounds(); }
    bool IsPlacementRound() const { return CurrentRound == Rules.RobinRounds(); }

    // Pairs the current round (round robin by the circle method, or the placement round by the standings). Call once per
    // round before any ball.
    bool PairRound(FString& Error);
    const TArray<FLDBrawlDuel>& Duels() const { return RoundDuels; }
    // The duel (ring) a seed plays this round; INDEX_NONE before PairRound or after the tournament.
    int32 DuelOf(int32 Seed) const;
    // The seed this one meets next round; INDEX_NONE when the standings still decide it (the placement round) or nothing follows.
    int32 NextRivalOf(int32 Seed) const;

    // A ball of duel Ring ended: Scorer (side 0/1) knocked the other out or led on life at the cap, or INDEX_NONE for a tie at
    // the cap. LifeBp[i] is side i's remaining life ratio at the end. The first tie of a duel is replayed; from its second
    // tie (TieLimit) a tie goes to the side with more knockouts in the duel (the head start left out), then to the side that
    // dealt more damage over it; both equal draws a round-robin duel and gives a placement duel to side 0 (the higher
    // standing). OutScorer is the side the ball went to (INDEX_NONE: none). DealtBp[i] is the damage side i dealt in the ball
    // (FLDBrawlDuel::DamageBp); null reads it as the life the other side lost. Returns whether the duel is now decided.
    static constexpr int32 TieLimit = 2;
    bool ScoreBall(int32 Ring, int32 Scorer, const int32 LifeBp[2], FString& Error, int32* OutScorer = nullptr,
        const int64* DealtBp = nullptr);
    bool IsRoundDone() const;
    // Counts a fully decided round into the standings and the head-to-head, once. The round and its duels stay readable (the
    // settle shows this round's results) until CloseRound.
    bool TallyRound(FString& Error);
    // Tallies the round when it is not yet, and advances to the next.
    bool CloseRound(FString& Error);

    // Ranking now (seed indices, best first).
    TArray<int32> Ranking() const;
    // Final places once the placement round is tallied: duel k's winner is place 2k, its loser 2k + 1. Empty before.
    TArray<int32> FinalPlaces() const;
    const FLDBrawlStanding& StandingOf(int32 Seed) const { return Table[Seed]; }
    // Seed A beat seed B in their round-robin duel.
    bool Beat(int32 A, int32 B) const { return HeadToHead.Contains(TPair<int32, int32>(A, B)); }
    // Whether seed lost its last decided duel (the loser's bigger offer in the next pick window).
    bool LostLast(int32 Seed) const { return Table.IsValidIndex(Seed) && LastLost.Contains(Seed); }
    // The round-robin pairing of a round (exposed for tests): Seats/2 pairs of seed indices.
    static TArray<TPair<int32, int32>> RobinPairs(int32 Seats, int32 Round);

private:
    FLDBrawlRules Rules;
    int32 CurrentRound = 0;
    uint64 Revision = 0;
    bool bPaired = false;
    bool bTallied = false;
    TArray<FLDBrawlDuel> RoundDuels;
    TArray<FLDBrawlStanding> Table;
    TSet<TPair<int32, int32>> HeadToHead;
    TSet<int32> LastLost;
    TArray<FLDBrawlDuel> PlacementDuels;
};
