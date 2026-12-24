#include "Framework/LDBrawlTournament.h"

const TCHAR* LDBrawlBall::EndName(EEnd End)
{
    switch (End)
    {
    case EEnd::Ko: return TEXT("ko");
    case EEnd::Cap: return TEXT("cap");
    case EEnd::CapTie: return TEXT("cap_tie");
    case EEnd::Left: return TEXT("left");
    case EEnd::TieDamage: return TEXT("tie_damage");
    case EEnd::TieDraw: return TEXT("tie_draw");
    case EEnd::TieSeed: return TEXT("tie_seed");
    case EEnd::RingOut: return TEXT("ring_out");
    case EEnd::BothDown: return TEXT("both_down");
    case EEnd::TieLead: return TEXT("tie_lead");
    default: return TEXT("none");
    }
}

LDBrawlBall::EEnd LDBrawlBall::Judge(const ELDBrawlFall (&Fallen)[2], int32& OutScorer)
{
    OutScorer = INDEX_NONE;
    if (Fallen[0] != ELDBrawlFall::None && Fallen[1] != ELDBrawlFall::None) { return EEnd::BothDown; }
    const int32 Down = Fallen[0] != ELDBrawlFall::None ? 0 : 1;
    if (Fallen[Down] == ELDBrawlFall::None) { return EEnd::None; }
    OutScorer = 1 - Down;
    return Fallen[Down] == ELDBrawlFall::RingOut ? EEnd::RingOut : Fallen[Down] == ELDBrawlFall::Left ? EEnd::Left : EEnd::Ko;
}

bool FLDBrawlTournament::Begin(const FLDBrawlRules& InRules, FString& Error)
{
    ++Revision;
    if (InRules.Seats < 2 || InRules.Seats > MaxSeats || InRules.Seats % 2 != 0 || InRules.DuelWins < 1 || InRules.PlacementWins < 1 || InRules.FinalWins < 1
        || InRules.FinalLeaderHead < 0 || InRules.FinalLeaderHead >= InRules.FinalWins)
    {
        Error = TEXT("The brawl table needs an even seat count up to six and positive duel targets.");
        return false;
    }
    Rules = InRules;
    CurrentRound = 0;
    bPaired = false;
    bTallied = false;
    RoundDuels.Reset();
    PlacementDuels.Reset();
    HeadToHead.Reset();
    LastLost.Reset();
    Table.SetNum(Rules.Seats);
    for (int32 Seed = 0; Seed < Rules.Seats; ++Seed) { Table[Seed] = FLDBrawlStanding(); Table[Seed].Seed = Seed; }
    Error.Reset();
    return true;
}

TArray<TPair<int32, int32>> FLDBrawlTournament::RobinPairs(int32 Seats, int32 Round)
{
    // Circle method: seed 0 stays, the others rotate one place a round. Side 0 alternates so nobody always enters first.
    TArray<TPair<int32, int32>> Out;
    if (Seats < 2 || Seats % 2 != 0) { return Out; }
    const int32 Ring = Seats - 1;
    TArray<int32> Order;
    Order.Add(0);
    for (int32 Index = 0; Index < Ring; ++Index) { Order.Add(1 + (Index + Round) % Ring); }
    for (int32 Pair = 0; Pair < Seats / 2; ++Pair)
    {
        const int32 A = Order[Pair];
        const int32 B = Order[Seats - 1 - Pair];
        Out.Add((Round + Pair) % 2 == 0 ? TPair<int32, int32>(A, B) : TPair<int32, int32>(B, A));
    }
    return Out;
}

bool FLDBrawlTournament::PairRound(FString& Error)
{
    ++Revision;
    if (IsOver() || bPaired)
    {
        Error = IsOver() ? TEXT("The brawl table is over.") : TEXT("This round is already paired.");
        return false;
    }
    RoundDuels.Reset();
    if (!IsPlacementRound())
    {
        for (const TPair<int32, int32>& Pair : RobinPairs(Rules.Seats, CurrentRound))
        {
            FLDBrawlDuel& Duel = RoundDuels.AddDefaulted_GetRef();
            Duel.Side[0] = Pair.Key;
            Duel.Side[1] = Pair.Value;
            Duel.Target = Rules.DuelWins;
        }
    }
    else
    {
        const TArray<int32> Ranked = Ranking();
        for (int32 Pair = 0; Pair < Rules.Seats / 2; ++Pair)
        {
            FLDBrawlDuel& Duel = RoundDuels.AddDefaulted_GetRef();
            Duel.Side[0] = Ranked[2 * Pair];
            Duel.Side[1] = Ranked[2 * Pair + 1];
            if (Pair == 0)
            {
                // The championship: first to FinalWins, the standings leader one knockout up.
                Duel.Target = Rules.FinalWins;
                Duel.KOs[0] = Duel.HeadStart = Rules.FinalLeaderHead;
            }
            else { Duel.Target = Rules.PlacementWins; }
        }
    }
    bPaired = true;
    Error.Reset();
    return true;
}

int32 FLDBrawlTournament::DuelOf(int32 Seed) const
{
    if (!bPaired) { return INDEX_NONE; }
    for (int32 Ring = 0; Ring < RoundDuels.Num(); ++Ring) { if (RoundDuels[Ring].SideOf(Seed) != INDEX_NONE) { return Ring; } }
    return INDEX_NONE;
}

int32 FLDBrawlTournament::NextRivalOf(int32 Seed) const
{
    if (CurrentRound + 1 >= Rules.RobinRounds()) { return INDEX_NONE; }
    for (const TPair<int32, int32>& Pair : RobinPairs(Rules.Seats, CurrentRound + 1))
    {
        if (Pair.Key == Seed) { return Pair.Value; }
        if (Pair.Value == Seed) { return Pair.Key; }
    }
    return INDEX_NONE;
}

bool FLDBrawlTournament::ScoreBall(int32 Ring, int32 Scorer, const int32 LifeBp[2], FString& Error, int32* OutScorer,
    const int64* DealtBp)
{
    ++Revision;
    if (OutScorer) { *OutScorer = INDEX_NONE; }
    if (!bPaired || !RoundDuels.IsValidIndex(Ring) || RoundDuels[Ring].IsDone() || (Scorer != INDEX_NONE && Scorer != 0 && Scorer != 1))
    {
        Error = TEXT("A ball scores only in an undecided duel of the paired round.");
        return false;
    }
    FLDBrawlDuel& Duel = RoundDuels[Ring];
    ++Duel.Balls;
    for (int32 Side = 0; Side < 2; ++Side)
    {
        Table[Duel.Side[Side]].LifeBp += FMath::Clamp(LifeBp[Side], 0, 10000);
        Duel.DamageBp[Side] += DealtBp ? FMath::Max<int64>(DealtBp[Side], 0) : 10000 - FMath::Clamp(LifeBp[1 - Side], 0, 10000);
    }
    if (Scorer == INDEX_NONE && ++Duel.Ties >= TieLimit)
    {
        const int32 Won = Duel.KOs[0] - Duel.HeadStart;
        if (Won != Duel.KOs[1]) { Scorer = Won > Duel.KOs[1] ? 0 : 1; }
        else if (Duel.DamageBp[0] != Duel.DamageBp[1]) { Scorer = Duel.DamageBp[0] > Duel.DamageBp[1] ? 0 : 1; }
        else
        {
            Duel.Winner = IsPlacementRound() ? 0 : FLDBrawlDuel::Draw;
            Error.Reset();
            return true;
        }
    }
    if (Scorer != INDEX_NONE)
    {
        if (OutScorer) { *OutScorer = Scorer; }
        ++Duel.KOs[Scorer];
        ++Table[Duel.Side[Scorer]].KOsFor;
        ++Table[Duel.Side[1 - Scorer]].KOsAgainst;
        if (Duel.KOs[Scorer] >= Duel.Target) { Duel.Winner = Scorer; }
    }
    Error.Reset();
    return Duel.IsDone();
}

bool FLDBrawlTournament::IsRoundDone() const
{
    return bPaired && !RoundDuels.IsEmpty() && !RoundDuels.ContainsByPredicate([](const FLDBrawlDuel& Duel) { return !Duel.IsDone(); });
}

bool FLDBrawlTournament::TallyRound(FString& Error)
{
    if (!IsRoundDone())
    {
        Error = TEXT("A round closes only when every duel is decided.");
        return false;
    }
    if (bTallied) { Error.Reset(); return true; }
    ++Revision;
    LastLost.Reset();
    for (const FLDBrawlDuel& Duel : RoundDuels)
    {
        if (Duel.IsDraw())
        {
            // A drawn round-robin duel is played by both and won by neither.
            ++Table[Duel.Side[0]].Played;
            ++Table[Duel.Side[1]].Played;
            ++Table[Duel.Side[0]].Draws;
            ++Table[Duel.Side[1]].Draws;
            continue;
        }
        const int32 Winner = Duel.Side[Duel.Winner];
        const int32 Loser = Duel.Side[1 - Duel.Winner];
        LastLost.Add(Loser);
        if (!IsPlacementRound())
        {
            // Wins and played count the round robin only; the placement round decides the places.
            ++Table[Winner].Played;
            ++Table[Loser].Played;
            ++Table[Winner].Wins;
            HeadToHead.Add(TPair<int32, int32>(Winner, Loser));
        }
    }
    if (IsPlacementRound()) { PlacementDuels = RoundDuels; }
    bTallied = true;
    Error.Reset();
    return true;
}

bool FLDBrawlTournament::CloseRound(FString& Error)
{
    ++Revision;
    if (!TallyRound(Error)) { return false; }
    ++CurrentRound;
    bPaired = false;
    bTallied = false;
    RoundDuels.Reset();
    Error.Reset();
    return true;
}

TArray<int32> FLDBrawlTournament::Ranking() const
{
    TArray<int32> Out;
    for (int32 Seed = 0; Seed < Table.Num(); ++Seed) { Out.Add(Seed); }
    // Head-to-head among the tied: the wins each scored against the others on the same win count.
    TArray<int32> TiedWins;
    TiedWins.SetNumZeroed(Table.Num());
    for (int32 A = 0; A < Table.Num(); ++A)
    {
        for (int32 B = 0; B < Table.Num(); ++B)
        {
            if (A != B && Table[A].Wins == Table[B].Wins && Beat(A, B)) { ++TiedWins[A]; }
        }
    }
    Out.Sort([this, &TiedWins](int32 A, int32 B)
    {
        const FLDBrawlStanding& X = Table[A];
        const FLDBrawlStanding& Y = Table[B];
        if (X.Wins != Y.Wins) { return X.Wins > Y.Wins; }
        if (TiedWins[A] != TiedWins[B]) { return TiedWins[A] > TiedWins[B]; }
        if (X.NetKOs() != Y.NetKOs()) { return X.NetKOs() > Y.NetKOs(); }
        if (X.LifeBp != Y.LifeBp) { return X.LifeBp > Y.LifeBp; }
        return A < B;
    });
    return Out;
}

TArray<int32> FLDBrawlTournament::FinalPlaces() const
{
    TArray<int32> Out;
    if (PlacementDuels.IsEmpty() || PlacementDuels.Num() != Rules.Seats / 2) { return Out; }
    for (const FLDBrawlDuel& Duel : PlacementDuels)
    {
        Out.Add(Duel.Side[Duel.Winner]);
        Out.Add(Duel.Side[1 - Duel.Winner]);
    }
    return Out;
}

int32 LDBrawlWatch::Step(int32 Current, uint8 Open, int32 Rings, bool bNext)
{
    for (int32 Away = 1; Away < Rings; ++Away)
    {
        const int32 Ring = ((Current + (bNext ? Away : -Away)) % Rings + Rings) % Rings;
        if (Open & (1u << Ring)) { return Ring; }
    }
    return Current;
}

int32 LDBrawlWatch::Choose(int32 Own, int32 Current, uint8 Open, int32 Rings, int32 Wanted)
{
    if (Current != INDEX_NONE && (Open & (1u << Current))) { return Current; }
    if (Wanted != INDEX_NONE && Wanted != Own && (Open & (1u << Wanted))) { return Wanted; }
    const int32 Next = Step(Own, Open, Rings, true);
    return Next == Own ? Current : Next;
}
