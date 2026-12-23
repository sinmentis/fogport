#include "Framework/LDBrawl.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Core/LDLog.h"

FLDBrawlRules FLDBrawlRules::FromContent(const FLDDemoContentParameters& Content)
{
    const FLDDemoBrawlParameters& B = Content.Brawl;
    FLDBrawlRules Out;
    Out.Rounds = B.Rounds;
    Out.RoundMs = B.RoundMs;
    Out.OvertimeMs = B.OvertimeMs;
    Out.FinalCapMs = B.FinalCapMs;
    Out.FirstLevel = B.FirstLevel;
    Out.LevelsPerRound = B.LevelsPerRound;
    Out.OffersPerRound = B.OffersPerRound;
    Out.KillPoints = B.KillPoints;
    Out.AssistPoints = B.AssistPoints;
    Out.CrownKillPoints = B.CrownKillPoints;
    Out.AssistWindowMs = B.AssistWindowMs;
    Out.AssistMaxHPBp = B.AssistMaxHPBp;
    Out.RespawnMs = B.RespawnMs;
    Out.RespawnProtectMs = B.RespawnProtectMs;
    Out.FinalLeaderLives = B.FinalLeaderLives;
    Out.FinalLeaderSeats = B.FinalLeaderSeats;
    Out.FinalLives = B.FinalLives;
    Out.ArenaRadiusCm = B.ArenaRadiusCm.ToDouble();
    Out.SpawnRingCm = B.SpawnRingCm.ToDouble();
    return Out;
}

void FLDBrawlState::Begin(const FLDBrawlRules& InRules, TConstArrayView<FGuid> Roster)
{
    Reset();
    Rules = InRules;
    for (const FGuid& Id : Roster) { Seats.AddDefaulted_GetRef().Contender = Id; }
    bActive = true;
}

FLDBrawlState::FSeat* FLDBrawlState::Find(const FGuid& Id)
{
    return Seats.FindByPredicate([&Id](const FSeat& Seat) { return Seat.Contender == Id; });
}

const FLDBrawlState::FSeat* FLDBrawlState::Find(const FGuid& Id) const
{
    return Seats.FindByPredicate([&Id](const FSeat& Seat) { return Seat.Contender == Id; });
}

void FLDBrawlState::EnterPick(int32 InRound)
{
    Round = FMath::Clamp(InRound, 0, Rules.Rounds - 1);
    bInRound = false;
    RoundStartedAtMs = 0;
}

void FLDBrawlState::BeginRound(int32 InRound, int64 AtMs)
{
    Round = FMath::Clamp(InRound, 0, Rules.Rounds - 1);
    bInRound = true;
    RoundStartedAtMs = AtMs;
    for (FSeat& Seat : Seats) { Seat.RoundScore = 0; }
    if (!Rules.IsDeciding(Round)) { return; }
    // The deciding round: the FinalLeaderSeats top scorers (score, then who reached it first) take FinalLeaderLives.
    TArray<int32> Order;
    for (int32 Index = 0; Index < Seats.Num(); ++Index) { Order.Add(Index); }
    Order.StableSort([this](int32 A, int32 B)
    {
        const FSeat& L = Seats[A];
        const FSeat& R = Seats[B];
        if (L.Score != R.Score) { return L.Score > R.Score; }
        return L.ScoredSerial < R.ScoredSerial;
    });
    for (int32 Rank = 0; Rank < Order.Num(); ++Rank)
    {
        FSeat& Seat = Seats[Order[Rank]];
        Seat.Lives = Seat.bLeft ? 0 : Rank < Rules.FinalLeaderSeats ? Rules.FinalLeaderLives : Rules.FinalLives;
        Seat.OutAtMs = Seat.bLeft ? AtMs : 0;
    }
}

void FLDBrawlState::EndRound()
{
    bInRound = false;
}

void FLDBrawlState::AddScore(FSeat& Seat, int32 Points)
{
    if (Points <= 0) { return; }
    Seat.Score += Points;
    Seat.RoundScore += Points;
    Seat.ScoredSerial = ++Serial;
}

void FLDBrawlState::RefreshCrown()
{
    // The crown never moves in the deciding round (it carries no bounty there: docs/brawl/STEP0_MODEL.md).
    if (IsDeciding()) { return; }
    const FSeat* Best = nullptr;
    for (const FSeat& Seat : Seats)
    {
        if (Seat.Score <= 0) { continue; }
        if (!Best || Seat.Score > Best->Score || (Seat.Score == Best->Score && Seat.ScoredSerial < Best->ScoredSerial)) { Best = &Seat; }
    }
    // A tie with the holder keeps the holder.
    const FSeat* Holder = Find(Crown);
    if (Holder && Best && Holder->Score == Best->Score) { return; }
    Crown = Best ? Best->Contender : FGuid();
}

FLDBrawlKO FLDBrawlState::NoteKO(const FGuid& Victim, const FGuid& Killer, TConstArrayView<FGuid> Assisters, int64 AtMs)
{
    FLDBrawlKO Out;
    Out.Victim = Victim;
    FSeat* Dead = Find(Victim);
    if (!bActive || !bInRound || !Dead) { return Out; }
    const bool bDeciding = Rules.IsDeciding(Round);
    ++Dead->Deaths;
    if (bDeciding && Dead->Lives > 0)
    {
        --Dead->Lives;
        if (Dead->Lives == 0)
        {
            Dead->OutAtMs = AtMs;
            Out.bEliminated = true;
        }
    }
    Out.LivesLeft = Dead->Lives;
    if (FSeat* Credit = Killer != Victim ? Find(Killer) : nullptr)
    {
        Out.Killer = Killer;
        Out.bCrownKill = !bDeciding && Crown.IsValid() && Crown == Victim;
        Out.KillerPoints = Out.bCrownKill ? Rules.CrownKillPoints : Rules.KillPoints;
        ++Credit->Kills;
        AddScore(*Credit, Out.KillerPoints);
    }
    for (const FGuid& Id : Assisters)
    {
        FSeat* Helper = Id != Victim && Id != Killer ? Find(Id) : nullptr;
        if (!Helper) { continue; }
        ++Helper->Assists;
        AddScore(*Helper, Rules.AssistPoints);
        Out.Assisters.Add(Id);
    }
    RefreshCrown();
    return Out;
}

void FLDBrawlState::NoteLeft(const FGuid& Contender, int64 AtMs)
{
    FSeat* Seat = Find(Contender);
    if (!Seat || Seat->bLeft) { return; }
    Seat->bLeft = true;
    if (IsDeciding() && Seat->Lives > 0)
    {
        Seat->Lives = 0;
        Seat->OutAtMs = AtMs;
    }
    if (Crown == Contender)
    {
        Crown.Invalidate();
        RefreshCrown();
    }
}

bool FLDBrawlState::RespawnsAfterDeath(const FGuid& Victim, int64 AtMs) const
{
    const FSeat* Seat = Find(Victim);
    if (!bActive || !bInRound || !Seat || Seat->bLeft) { return false; }
    if (Rules.IsDeciding(Round)) { return Seat->Lives > 0; }
    return AtMs < RoundStartedAtMs + Rules.RoundMs;
}

bool FLDBrawlState::IsDecided(int64 AtMs) const
{
    if (!IsDeciding() || bSettled) { return false; }
    int32 Standing = 0;
    for (const FSeat& Seat : Seats) { Standing += Seat.Lives > 0 && !Seat.bLeft ? 1 : 0; }
    return Standing <= 1 || AtMs >= RoundStartedAtMs + Rules.FinalCapMs;
}

FGuid FLDBrawlState::Settle(int64 AtMs)
{
    TArray<int32> Order;
    for (int32 Index = 0; Index < Seats.Num(); ++Index) { Order.Add(Index); }
    // Standing seats first (more lives, then more score, then who reached it first); then the fallen, the last out first.
    Order.StableSort([this](int32 A, int32 B)
    {
        const FSeat& L = Seats[A];
        const FSeat& R = Seats[B];
        const bool bLStands = L.Lives > 0 && !L.bLeft;
        const bool bRStands = R.Lives > 0 && !R.bLeft;
        if (bLStands != bRStands) { return bLStands; }
        if (bLStands && L.Lives != R.Lives) { return L.Lives > R.Lives; }
        if (!bLStands && L.bLeft != R.bLeft) { return !L.bLeft; }
        if (!bLStands && L.OutAtMs != R.OutAtMs) { return L.OutAtMs > R.OutAtMs; }
        if (L.Score != R.Score) { return L.Score > R.Score; }
        return L.ScoredSerial < R.ScoredSerial;
    });
    FGuid Winner;
    for (int32 Rank = 0; Rank < Order.Num(); ++Rank)
    {
        FSeat& Seat = Seats[Order[Rank]];
        Seat.Place = uint8(Rank + 1);
        if (!Winner.IsValid() && !Seat.bLeft) { Winner = Seat.Contender; }
    }
    bSettled = true;
    bInRound = false;
    return Winner;
}

int32 FLDBrawlState::ScoreOf(const FGuid& Id) const
{
    const FSeat* Seat = Find(Id);
    return Seat ? Seat->Score : 0;
}

int32 FLDBrawlState::LivesOf(const FGuid& Id) const
{
    const FSeat* Seat = Find(Id);
    return Seat ? Seat->Lives : -1;
}

FLDBrawlView FLDBrawlState::MakeView(int32 Level) const
{
    FLDBrawlView View;
    View.bActive = bActive;
    if (!bActive) { return View; }
    View.Round = uint8(Round + 1);
    View.Rounds = uint8(Rules.Rounds);
    View.bDeciding = Rules.IsDeciding(Round);
    View.Crown = Crown;
    View.RespawnsStopAtMs = RespawnsStopAtMs();
    View.CapAtMs = CapAtMs();
    View.Level = uint8(FMath::Clamp(Level, 0, 255));
    for (const FSeat& Seat : Seats)
    {
        FLDBrawlSeatView& Row = View.Seats.AddDefaulted_GetRef();
        Row.Contender = Seat.Contender;
        Row.Score = Seat.Score;
        Row.RoundScore = Seat.RoundScore;
        Row.Kills = Seat.Kills;
        Row.Assists = Seat.Assists;
        Row.Deaths = Seat.Deaths;
        Row.Lives = int8(FMath::Clamp(Seat.Lives, -1, 127));
        Row.Place = Seat.Place;
    }
    return View;
}

FString FLDBrawlState::RoundScoresText() const
{
    return FString::JoinBy(Seats, TEXT(","), [](const FSeat& Seat)
    {
        return FString::Printf(TEXT("%s:%d/%d/k%u/a%u/d%u"), *LDLog::Id(Seat.Contender), Seat.RoundScore, Seat.Score, Seat.Kills,
            Seat.Assists, Seat.Deaths);
    });
}

TArray<FGuid> LDBrawl::Assisters(const FLDBrawlRules& Rules, const FGuid& Victim, const FGuid& Killer, int64 MaxHealthP2,
    TConstArrayView<TTuple<FGuid, int32, int64>> Hits)
{
    TMap<FGuid, int64> Dealt;
    for (const TTuple<FGuid, int32, int64>& Hit : Hits)
    {
        const FGuid& Attacker = Hit.Get<0>();
        if (!Attacker.IsValid() || Attacker == Victim || Attacker == Killer || int64(Hit.Get<1>()) > Rules.AssistWindowMs) { continue; }
        Dealt.FindOrAdd(Attacker) += FMath::Max<int64>(0, Hit.Get<2>());
    }
    TArray<FGuid> Out;
    const int64 Need = MaxHealthP2 * Rules.AssistMaxHPBp / 10000;
    for (const TPair<FGuid, int64>& Pair : Dealt)
    {
        if (Pair.Value >= FMath::Max<int64>(1, Need)) { Out.Add(Pair.Key); }
    }
    Out.Sort();
    return Out;
}

FVector LDBrawl::RingPoint(const FVector& Centre, double RadiusCm, int32 Index, int32 Count)
{
    // L_Demo north is world -Y; the first point is north of the flagpole, then clockwise seen from above (+X east).
    const double Angle = 2. * PI * double(Index) / double(FMath::Max(1, Count));
    return Centre + FVector(FMath::Sin(Angle) * RadiusCm, -FMath::Cos(Angle) * RadiusCm, 0.);
}

int32 LDBrawl::FarthestRingPoint(const FVector& Centre, double RadiusCm, int32 Count, TConstArrayView<FVector> Others)
{
    int32 Best = 0;
    double BestNearest = -1.;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        const FVector Point = RingPoint(Centre, RadiusCm, Index, Count);
        double Nearest = MAX_dbl;
        for (const FVector& Foot : Others) { Nearest = FMath::Min(Nearest, FVector::Dist2D(Point, Foot)); }
        if (Nearest > BestNearest + 1e-6)
        {
            BestNearest = Nearest;
            Best = Index;
        }
    }
    return Best;
}
