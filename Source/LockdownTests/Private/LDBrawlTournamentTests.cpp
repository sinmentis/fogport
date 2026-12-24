#include "Misc/AutomationTest.h"
#include "Framework/LDBrawlLadder.h"
#include "Framework/LDBrawlTournament.h"
#include "Development/LDDemoRuleset.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlRobinTest, "Lockdown.Rules.Brawl.RoundRobin",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlRobinTest::RunTest(const FString&)
{
    // Six seats, five rounds: every pair meets exactly once and nobody plays twice in a round.
    TSet<TPair<int32, int32>> Met;
    for (int32 Round = 0; Round < 5; ++Round)
    {
        TSet<int32> Busy;
        for (const TPair<int32, int32>& Pair : FLDBrawlTournament::RobinPairs(6, Round))
        {
            TestFalse(TEXT("Seat plays once a round"), Busy.Contains(Pair.Key) || Busy.Contains(Pair.Value));
            Busy.Add(Pair.Key);
            Busy.Add(Pair.Value);
            Met.Add(TPair<int32, int32>(FMath::Min(Pair.Key, Pair.Value), FMath::Max(Pair.Key, Pair.Value)));
        }
        TestEqual(TEXT("Three duels a round"), Busy.Num(), 6);
    }
    TestEqual(TEXT("All fifteen pairs meet once"), Met.Num(), 15);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlTableTest, "Lockdown.Rules.Brawl.TableAndChampionship",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlTableTest::RunTest(const FString&)
{
    FLDBrawlRules Rules;
    FLDBrawlTournament Table;
    FString Error;
    if (!TestTrue(TEXT("Begins"), Table.Begin(Rules, Error))) { return false; }
    const int32 Full[2] = {10000, 10000};
    const int32 Half[2] = {5000, 2000};
    // Round robin: the lower seed always wins 2-0, except seat 5 beats seat 4 2-1.
    for (int32 Round = 0; Round < Rules.RobinRounds(); ++Round)
    {
        if (!TestTrue(TEXT("Pairs"), Table.PairRound(Error))) { return false; }
        for (int32 Ring = 0; Ring < Table.Duels().Num(); ++Ring)
        {
            const FLDBrawlDuel Duel = Table.Duels()[Ring];
            int32 Winner = Duel.Side[0] < Duel.Side[1] ? 0 : 1;
            const bool bUpset = FMath::Min(Duel.Side[0], Duel.Side[1]) == 4 && FMath::Max(Duel.Side[0], Duel.Side[1]) == 5;
            if (bUpset)
            {
                Winner = Duel.SideOf(5);
                TestFalse(TEXT("1-0"), Table.ScoreBall(Ring, 1 - Winner, Half, Error));
            }
            // A capped tie replays without a score.
            TestFalse(TEXT("Replay"), Table.ScoreBall(Ring, INDEX_NONE, Full, Error));
            TestFalse(TEXT("First KO"), Table.ScoreBall(Ring, Winner, Half, Error));
            TestTrue(TEXT("Second KO decides"), Table.ScoreBall(Ring, Winner, Full, Error));
        }
        TestTrue(TEXT("Round done"), Table.IsRoundDone());
        if (!TestTrue(TEXT("Counts"), Table.TallyRound(Error))) { return false; }
        const TArray<int32> Shown = Table.Ranking();
        if (!TestTrue(TEXT("Closes"), Table.CloseRound(Error))) { return false; }
        TestTrue(TEXT("The settle's ranking is the final one"), Table.Ranking() == Shown);
    }
    const TArray<int32> Ranked = Table.Ranking();
    TestEqual(TEXT("Seat 0 leads on 5 wins"), Ranked[0], 0);
    TestEqual(TEXT("Seat 1 second"), Ranked[1], 1);
    // Seat 5 took its one win from seat 4, who has none.
    TestEqual(TEXT("Upset winner is fifth"), Ranked[4], 5);
    TestEqual(TEXT("Winless seat is last"), Ranked[5], 4);
    TestTrue(TEXT("Placement round"), Table.IsPlacementRound());
    if (!TestTrue(TEXT("Pairs placement"), Table.PairRound(Error))) { return false; }
    const FLDBrawlDuel Final = Table.Duels()[0];
    TestEqual(TEXT("Championship is first v second"), Final.Side[0], 0);
    TestEqual(TEXT("Championship opponent"), Final.Side[1], 1);
    TestEqual(TEXT("Championship to three"), Final.Target, Rules.FinalWins);
    TestEqual(TEXT("Leader starts one up"), Final.KOs[0], Rules.FinalLeaderHead);
    TestEqual(TEXT("Third v fourth"), Table.Duels()[1].Target, Rules.PlacementWins);
    TestEqual(TEXT("One knockout settles a lower placement duel"), Rules.PlacementWins, 1);
    // The second seed wins the championship 3-1.
    for (int32 Ball = 0; Ball < 3; ++Ball) { Table.ScoreBall(0, 1, Half, Error); }
    TestTrue(TEXT("Championship decided"), Table.Duels()[0].IsDone());
    for (int32 Ring = 1; Ring < 3; ++Ring)
    {
        const uint64 Before = Table.GetRevision();
        TestTrue(TEXT("Decided by its first knockout"), Table.ScoreBall(Ring, 0, Full, Error));
        TestTrue(TEXT("A ball moves the revision"), Table.GetRevision() != Before);
    }
    TestTrue(TEXT("No places before the round counts"), Table.FinalPlaces().IsEmpty());
    // The board is built again only when the table's revision moves (ALDBrawlGameMode::BoardFacts).
    const uint64 BeforeTally = Table.GetRevision();
    if (!TestTrue(TEXT("The placement round counts"), Table.TallyRound(Error))) { return false; }
    const uint64 AfterTally = Table.GetRevision();
    TestTrue(TEXT("A tally moves the revision"), AfterTally != BeforeTally);
    TestTrue(TEXT("Tallied twice, nothing moves"), Table.TallyRound(Error) && Table.GetRevision() == AfterTally);
    TestEqual(TEXT("The settle already shows the champion"), Table.FinalPlaces().Num() > 0 ? Table.FinalPlaces()[0] : -1, 1);
    TestFalse(TEXT("While the round is still open"), Table.IsOver());
    if (!TestTrue(TEXT("Closes placement"), Table.CloseRound(Error))) { return false; }
    TestTrue(TEXT("Over"), Table.IsOver());
    const TArray<int32> Places = Table.FinalPlaces();
    TestEqual(TEXT("Champion is the final's winner"), Places.Num() > 0 ? Places[0] : -1, 1);
    TestEqual(TEXT("Runner-up"), Places.Num() > 1 ? Places[1] : -1, 0);
    TestEqual(TEXT("Placement round adds no wins"), Table.StandingOf(1).Wins, 4);
    TestFalse(TEXT("No ball after the end"), Table.PairRound(Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlLadderTest, "Lockdown.Rules.Brawl.Ladder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlLadderTest::RunTest(const FString&)
{
    FLDBrawlLadder Ladder;
    Ladder.Join({TEXT("甲"), TEXT("乙"), TEXT("丙")});
    Ladder.Join({TEXT("我"), TEXT("乙")});
    TestTrue(TEXT("A newcomer starts at the bottom, once"), Ladder.Names.Num() == 4 && Ladder.PlaceOf(TEXT("我")) == 3);
    TestTrue(TEXT("Beating someone above takes his place"), Ladder.Settle(TEXT("我"), TEXT("乙")) && Ladder.PlaceOf(TEXT("我")) == 1
        && Ladder.PlaceOf(TEXT("乙")) == 3 && Ladder.PlaceOf(TEXT("丙")) == 2);
    TestFalse(TEXT("Beating someone below moves nobody"), Ladder.Settle(TEXT("甲"), TEXT("我")));
    TestFalse(TEXT("Nor does a stranger"), Ladder.Settle(TEXT("丁"), TEXT("甲")));
    FLDBrawlLadder Read;
    TestTrue(TEXT("It reads back what it wrote"), FLDBrawlLadder::FromJson(Ladder.ToJson(), Read) && Read.Names == Ladder.Names);
    TestFalse(TEXT("A name twice is refused"), FLDBrawlLadder::FromJson(TEXT("{\"ladder\":[\"甲\",\"甲\"]}"), Read));
    TestTrue(TEXT("and leaves it as it was"), !FLDBrawlLadder::FromJson(TEXT("half a fi"), Read) && Read.Names == Ladder.Names);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlTieTest, "Lockdown.Rules.Brawl.TieLimit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlTieTest::RunTest(const FString&)
{
    FLDBrawlRules Rules;
    FString Error;
    const int32 Full[2] = {10000, 10000};
    const int32 Ko0[2] = {6000, 0};
    {
        // The first tie is replayed; the second goes to the side with more knockouts (side 0 knocked side 1 out once).
        FLDBrawlTournament Table;
        if (!TestTrue(TEXT("Begins"), Table.Begin(Rules, Error) && Table.PairRound(Error))) { return false; }
        TestFalse(TEXT("A knockout"), Table.ScoreBall(0, 0, Ko0, Error));
        int32 Awarded = 0;
        TestFalse(TEXT("First tie replayed"), Table.ScoreBall(0, INDEX_NONE, Full, Error, &Awarded));
        TestEqual(TEXT("First tie scores nobody"), Awarded, int32(INDEX_NONE));
        TestTrue(TEXT("Second tie decides by the knockouts"), Table.ScoreBall(0, INDEX_NONE, Full, Error, &Awarded));
        TestEqual(TEXT("To the side that leads"), Awarded, 0);
        TestEqual(TEXT("Side 0 wins"), Table.Duels()[0].Winner, 0);
    }
    {
        // A knockout outweighs any damage: side 1 dealt far more over the duel and still trails 0-1.
        FLDBrawlTournament Table;
        if (!TestTrue(TEXT("Begins"), Table.Begin(Rules, Error) && Table.PairRound(Error))) { return false; }
        const int32 Even[2] = {3000, 3000};
        const int64 Heavy[2] = {4000, 15000};
        int32 Awarded = INDEX_NONE;
        Table.ScoreBall(0, 0, Ko0, Error, nullptr, Heavy);
        Table.ScoreBall(0, INDEX_NONE, Even, Error, nullptr, Heavy);
        TestTrue(TEXT("Second tie decides"), Table.ScoreBall(0, INDEX_NONE, Even, Error, &Awarded, Heavy));
        TestEqual(TEXT("To the side ahead on knockouts"), Awarded, 0);
        TestEqual(TEXT("The damage dealt is what the fight took, not the life left"), Table.Duels()[0].DamageBp[1], int64(45000));
    }
    {
        // Level on knockouts, the damage really dealt decides (healed or shielded life counts for the attacker).
        FLDBrawlTournament Table;
        if (!TestTrue(TEXT("Begins"), Table.Begin(Rules, Error) && Table.PairRound(Error))) { return false; }
        const int64 Dealt[2] = {2000, 6000};
        int32 Awarded = INDEX_NONE;
        TestFalse(TEXT("First tie"), Table.ScoreBall(0, INDEX_NONE, Full, Error, nullptr, Dealt));
        TestFalse(TEXT("The second only scores a ball"), Table.ScoreBall(0, INDEX_NONE, Full, Error, &Awarded, Dealt));
        TestEqual(TEXT("To the side that dealt more"), Awarded, 1);
        TestEqual(TEXT("One knockout for side 1"), Table.Duels()[0].KOs[1], 1);
    }
    {
        // The championship's head start is no lead of its own: a tie at 1-0 by the head start goes by damage.
        FLDBrawlTournament Table;
        if (!TestTrue(TEXT("Begins"), Table.Begin(Rules, Error))) { return false; }
        for (int32 Round = 0; Round < Rules.RobinRounds(); ++Round)
        {
            Table.PairRound(Error);
            for (int32 Ring = 0; Ring < Table.Duels().Num(); ++Ring)
            { Table.ScoreBall(Ring, 0, Ko0, Error); Table.ScoreBall(Ring, 0, Ko0, Error); }
            Table.CloseRound(Error);
        }
        if (!TestTrue(TEXT("Pairs placement"), Table.PairRound(Error))) { return false; }
        const int64 Dealt[2] = {1000, 9000};
        int32 Awarded = INDEX_NONE;
        Table.ScoreBall(0, INDEX_NONE, Full, Error, nullptr, Dealt);
        Table.ScoreBall(0, INDEX_NONE, Full, Error, &Awarded, Dealt);
        TestEqual(TEXT("The challenger who dealt more takes the ball"), Awarded, 1);
    }
    {
        // Two full-life ties in the round robin: equal damage draws the duel; both played, neither won.
        FLDBrawlTournament Table;
        if (!TestTrue(TEXT("Begins"), Table.Begin(Rules, Error) && Table.PairRound(Error))) { return false; }
        TestFalse(TEXT("First tie"), Table.ScoreBall(0, INDEX_NONE, Full, Error));
        TestTrue(TEXT("Second tie draws"), Table.ScoreBall(0, INDEX_NONE, Full, Error));
        TestTrue(TEXT("Drawn"), Table.Duels()[0].IsDraw());
        const int32 A = Table.Duels()[0].Side[0], B = Table.Duels()[0].Side[1];
        for (int32 Ring = 1; Ring < Table.Duels().Num(); ++Ring)
        {
            const int32 Win[2] = {10000, 0};
            Table.ScoreBall(Ring, 0, Win, Error);
            Table.ScoreBall(Ring, 0, Win, Error);
        }
        // The settle counts the round before it closes, and closing it does not count it again.
        TestTrue(TEXT("Round counts"), Table.TallyRound(Error) && Table.Round() == 0 && Table.StandingOf(A).Played == 1);
        const TArray<int32> Shown = Table.Ranking();
        if (!TestTrue(TEXT("Round closes"), Table.CloseRound(Error))) { return false; }
        TestEqual(TEXT("On to the next"), Table.Round(), 1);
        TestTrue(TEXT("A tied table ranks the same through the settle"), Table.Ranking() == Shown);
        TestEqual(TEXT("Both played"), Table.StandingOf(A).Played + Table.StandingOf(B).Played, 2);
        TestEqual(TEXT("Both drew"), Table.StandingOf(A).Draws + Table.StandingOf(B).Draws, 2);
        TestEqual(TEXT("Neither won"), Table.StandingOf(A).Wins + Table.StandingOf(B).Wins, 0);
        TestFalse(TEXT("No head-to-head"), Table.Beat(A, B) || Table.Beat(B, A));
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlBallJudgeTest, "Lockdown.Rules.Brawl.BallJudge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlBallJudgeTest::RunTest(const FString&)
{
    using LDBrawlBall::EEnd;
    using EFall = ELDBrawlFall;
    const auto Judged = [this](const TCHAR* What, EFall A, EFall B, EEnd End, int32 Scorer)
    {
        const EFall Fallen[2] = {A, B};
        int32 Got = 7;
        TestTrue(What, LDBrawlBall::Judge(Fallen, Got) == End);
        TestEqual(What, Got, Scorer);
    };
    Judged(TEXT("Side 0 out of life scores for side 1"), EFall::Blood, EFall::None, EEnd::Ko, 1);
    Judged(TEXT("Side 1 over the edge scores for side 0"), EFall::None, EFall::RingOut, EEnd::RingOut, 0);
    Judged(TEXT("A seat that left gives the ball away"), EFall::Left, EFall::None, EEnd::Left, 1);
    Judged(TEXT("Both down in one step is a tie ball"), EFall::Blood, EFall::Blood, EEnd::BothDown, INDEX_NONE);
    Judged(TEXT("Whatever took each of them down"), EFall::RingOut, EFall::Blood, EEnd::BothDown, INDEX_NONE);
    Judged(TEXT("Nobody down ends nothing"), EFall::None, EFall::None, EEnd::None, INDEX_NONE);
    // The board's codes are replicated and read by the HUD and the telemetry summary.
    TestTrue(TEXT("End codes"), uint8(EEnd::Ko) == 1 && uint8(EEnd::Cap) == 2 && uint8(EEnd::CapTie) == 3 && uint8(EEnd::Left) == 4
        && uint8(EEnd::TieSeed) == 7 && uint8(EEnd::RingOut) == 8 && uint8(EEnd::BothDown) == 9
        && uint8(EEnd::TieLead) == 10);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlWatchTest, "Lockdown.Rules.Brawl.Watch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlWatchTest::RunTest(const FString&)
{
    using namespace LDBrawlWatch;
    // The placement round: rings 1 and 2 fight, the finalists of ring 0 wait and watch.
    TestEqual(TEXT("A finalist first watches the duel for third place"), Choose(0, INDEX_NONE, 0b110, 3), 1);
    TestEqual(TEXT("It stays there while that duel is on"), Choose(0, 1, 0b110, 3), 1);
    // In the round robin the duel of the next rival comes first, while it is on.
    TestEqual(TEXT("The next rival's duel"), Choose(0, INDEX_NONE, 0b110, 3, 2), 2);
    TestEqual(TEXT("not once it is over"), Choose(0, INDEX_NONE, 0b010, 3, 2), 1);
    TestEqual(TEXT("nor over the duel already watched"), Choose(0, 1, 0b110, 3, 2), 1);
    {
        FLDBrawlRules Rules;
        FLDBrawlTournament Table;
        FString Error;
        if (!TestTrue(TEXT("Paired"), Table.Begin(Rules, Error) && Table.PairRound(Error))) { return false; }
        for (const TPair<int32, int32>& Pair : FLDBrawlTournament::RobinPairs(Rules.Seats, 1))
        {
            TestTrue(TEXT("The next round's pairing is known"), Table.NextRivalOf(Pair.Key) == Pair.Value && Table.NextRivalOf(Pair.Value) == Pair.Key);
        }
    }
    TestEqual(TEXT("Then it watches the other one"), Choose(0, 1, 0b100, 3), 2);
    TestEqual(TEXT("The loser of ring 1 watches ring 2"), Choose(1, INDEX_NONE, 0b100, 3), 2);
    TestEqual(TEXT("Everyone moves on to the championship"), Choose(1, 2, 0b001, 3), 0);
    TestEqual(TEXT("Nothing open keeps the last ring"), Choose(1, 0, 0, 3), 0);
    TestEqual(TEXT("Nothing open and nothing watched yet: nothing"), Choose(1, INDEX_NONE, 0, 3), int32(INDEX_NONE));
    TestEqual(TEXT("Next"), Step(1, 0b110, 3, true), 2);
    TestEqual(TEXT("Next wraps past the closed ring"), Step(2, 0b110, 3, true), 1);
    TestEqual(TEXT("Previous"), Step(1, 0b111, 3, false), 0);
    TestEqual(TEXT("Previous wraps"), Step(0, 0b111, 3, false), 2);
    TestEqual(TEXT("The only open ring stays"), Step(2, 0b100, 3, true), 2);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlLoadTest, "Lockdown.Rules.Brawl.LoadWait",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlLoadTest::RunTest(const FString&)
{
    using namespace LDBrawlLoad;
    TestFalse(TEXT("Everyone loaded: the fight starts"), Holds(false, 0, 45000));
    TestTrue(TEXT("Someone still loads: it waits"), Holds(true, 0, 45000));
    TestTrue(TEXT("Up to the cap"), Holds(true, 45000, 45000 + MaxWaitMs - 1));
    TestFalse(TEXT("Never past it"), Holds(true, 45000, 45000 + MaxWaitMs));
    TestFalse(TEXT("The last one done ends it early"), Holds(false, 45000, 46000));
    return true;
}

#endif
