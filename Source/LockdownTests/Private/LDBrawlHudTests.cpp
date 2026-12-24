#include "Misc/AutomationTest.h"
#include "Audio/LDMusicSelection.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDBrawlHud.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
    // Six seats in round 0, row 0 (the local player) against row 3 in ring 1.
    FLDBrawlBoardView BoardOf(uint8 Stage, uint8 Round)
    {
        FLDBrawlBoardView View;
        View.Stage = Stage;
        View.Round = Round;
        View.Rounds = 6;
        View.BallCapMs = 35000;
        View.RingViews.SetNum(3);
        const uint8 Opponent[6] = {3, 4, 5, 0, 1, 2};
        for (int32 I = 0; I < 6; ++I)
        {
            FLDBrawlBoardRow& Row = View.Rows.AddDefaulted_GetRef();
            Row.Contender = FGuid(1, 0, 0, I + 1);
            Row.Name = FString::Printf(TEXT("P%d"), I);
            Row.Rank = uint8(I);
            Row.Ring = uint8(I % 3);
            Row.Opponent = Opponent[I];
            Row.Target = 2;
        }
        return View;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlHudModelTest, "Lockdown.Rules.Brawl.HudModel",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlHudModelTest::RunTest(const FString&)
{
    FLDBrawlBoardView View = BoardOf(2, 0);
    View.Rows[0].KOs = 1;
    View.Rows[0].OpponentKOs = 0;
    View.RingViews[0].Ball = 3;
    View.RingViews[0].BallStartMs = 10000;
    LDBrawlHud::FInputs In;
    In.View = &View;
    In.Self = View.Rows[0].Contender;
    In.bClock = true;
    In.NowMs = 22000;
    const LDBrawlHud::FModel M = LDBrawlHud::Build(In);
    TestTrue(TEXT("The own duel is found with its opponent"), M.bHasDuel && M.Foe.Row == 3 && M.Me.KOs == 1 && M.Foe.KOs == 0 && M.OwnRing == 0);
    TestTrue(TEXT("The ball clock reads the ring"), M.bBallClock && M.bBallLive && FMath::IsNearlyEqual(M.BallSec, 12.f) && FMath::IsNearlyEqual(M.BallCapSec, 35.f));
    TestEqual(TEXT("The two other rings are listed once each"), M.Others.Num(), 2);
    TestTrue(TEXT("The table is ranked"), M.Table.Num() == 6 && M.Table[0].Rank == 0 && M.Table[5].Rank == 5);
    TestEqual(TEXT("Round titles"), LDBrawlHud::RoundTitle(M), FString(TEXT("第 1 / 5 回合")));
    FLDBrawlBoardView Final = BoardOf(2, 5);
    In.View = &Final;
    const LDBrawlHud::FModel F = LDBrawlHud::Build(In);
    TestTrue(TEXT("Ring 0 of the placement round is the championship"), F.bPlacement && F.bFinal && LDBrawlHud::RoundTitle(F) == TEXT("冠军战"));
    // The championship waits while its ring stands idle in the fight; its finalist watches another ring.
    Final.RingViews[1].Ball = 3;
    Final.RingViews[2].Ball = 4;
    In.WatchFocus = Final.Rows[4].Contender;
    const LDBrawlHud::FModel Waits = LDBrawlHud::Build(In), Seen = LDBrawlHud::BuildWatched(In);
    TestTrue(TEXT("The waiting championship says so and counts the open ring"), Waits.bFinalWaiting && Waits.OpenDuels == 1);
    TestTrue(TEXT("The watched duel keeps its sides whichever is followed, and neither is the player"), Seen.bWatched && Seen.OwnRing == 1 && Seen.Me.Row == 1
        && Seen.Foe.Row == 4 && !Seen.Me.bSelf && !Seen.Foe.bSelf && !Seen.bFinalWaiting && Seen.bBallLive);
    Final.RingViews[0].Ball = 1;
    TestFalse(TEXT("It no longer waits once its bodies are placed"), LDBrawlHud::Build(In).bFinalWaiting);
    In.WatchFocus = FGuid();
    TestTrue(TEXT("Nobody watched: no second model"), LDBrawlHud::BuildWatched(In).Stage == LDBrawlHud::EStage::Hidden);
    // The closed match pairs nobody: the placement scores stay as last seen.
    FLDBrawlBoardView Closed = BoardOf(4, 5);
    for (FLDBrawlBoardRow& Row : Closed.Rows) { Row.Ring = 255; Row.Opponent = 255; }
    In.View = &Closed;
    In.Placed.SetNum(6);
    In.Placed[0].Foe = 3; In.Placed[0].KOs = 3; In.Placed[0].FoeKOs = 1; In.Placed[0].Ring = 0;
    const LDBrawlHud::FModel Over = LDBrawlHud::Build(In);
    TestTrue(TEXT("The results carry the last duel's score"), Over.Table[0].FoeRow == 3 && Over.Table[0].KOs == 3 && Over.Table[0].FoeKOs == 1);
    In.Placed.Reset();
    In.View = nullptr;
    TestTrue(TEXT("No board hides the brawl HUD"), LDBrawlHud::Build(In).Stage == LDBrawlHud::EStage::Hidden);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlHudMomentsTest, "Lockdown.Rules.Brawl.HudMoments",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlHudMomentsTest::RunTest(const FString&)
{
    using LDBrawlHud::EMoment;
    LDBrawlHud::FMoments Moments;
    LDBrawlHud::FInputs In;
    In.bClock = true;
    TArray<ELDAudioCue> Cues;
    auto Observe = [&](const FLDBrawlBoardView& View, int64 NowMs, double Now)
    {
        In.View = &View;
        In.Self = View.Rows[0].Contender;
        In.NowMs = NowMs;
        Cues.Reset();
        Moments.Observe(LDBrawlHud::Build(In), Now, Cues);
    };
    // Joining in a pick window reveals the opponent, with its sound.
    FLDBrawlBoardView Pick = BoardOf(1, 0);
    Observe(Pick, 1000, 1.);
    TestTrue(TEXT("The first pick window reveals the opponent"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlReveal}) && Moments.Current(1.5) == EMoment::Reveal);
    Observe(Pick, 2000, 2.);
    TestTrue(TEXT("The reveal fires once per round"), Cues.IsEmpty());
    // The fight: the ball counts down 3, 2, 1, then goes live with the bell.
    FLDBrawlBoardView Fight = BoardOf(2, 0);
    Fight.RingViews[0].Ball = 2;
    Fight.RingViews[0].LiveAtMs = 6000;
    Observe(Fight, 3500, 3.5);
    TestTrue(TEXT("Three seconds out ticks"), Cues == TArray<ELDAudioCue>({ELDAudioCue::CountdownTick}));
    Observe(Fight, 3600, 3.6);
    TestTrue(TEXT("The same second ticks once"), Cues.IsEmpty());
    Observe(Fight, 5000, 5.);
    Observe(Fight, 5999, 5.999);
    TestTrue(TEXT("The last millisecond before the bell is not a fourth tick"), Cues.IsEmpty());
    Fight.RingViews[0].Ball = 3;
    Fight.RingViews[0].BallStartMs = 6000;
    Observe(Fight, 6000, 6.);
    TestTrue(TEXT("The ball goes live with the bell"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlBell}) && Moments.Current(6.2) == EMoment::BallLive);
    // A knockout for the local player, then the duel decided.
    Fight.Rows[0].KOs = 1;
    Fight.Rows[3].OpponentKOs = 1;
    Observe(Fight, 9000, 9.);
    TestTrue(TEXT("A ball for me"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlScoreFor}) && Moments.LastScorer() == 0);
    Fight.Rows[0].OpponentKOs = 1;
    Fight.RingViews[0].Ball = 2;
    Fight.RingViews[0].LiveAtMs = 14000;
    Observe(Fight, 12000, 12.);
    TestTrue(TEXT("A ball against me, its sting alone over the reset"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlScoreAgainst}) && Moments.LastScorer() == 1);
    Observe(Fight, 13100, 13.1);
    TestTrue(TEXT("The reset's next second ticks"), Cues == TArray<ELDAudioCue>({ELDAudioCue::CountdownTick}));
    Fight.RingViews[0].Ball = 3;
    Fight.RingViews[0].BallStartMs = 14000;
    Fight.Rows[0].KOs = 2;
    Fight.Rows[0].bDuelDone = true;
    Observe(Fight, 15000, 15.);
    TestTrue(TEXT("The winning ball sounds the won duel alone"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlDuelWon}));
    Observe(Fight, 16000, 16.);
    TestTrue(TEXT("The won duel sounds once"), Cues.IsEmpty());
    // The settle brings the table, the crown the champion's sting.
    FLDBrawlBoardView Settle = BoardOf(3, 0);
    Observe(Settle, 17000, 17.);
    TestTrue(TEXT("The settle opens the table"), Cues == TArray<ELDAudioCue>({ELDAudioCue::UIScoreboard}));
    FLDBrawlBoardView Over = BoardOf(4, 5);
    Over.Champion = 0;
    Observe(Over, 99000, 99.);
    TestTrue(TEXT("The local champion hears the champion's sting"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlChampion}));
    LDBrawlHud::FMoments Other;
    Over.Champion = 2;
    In.View = &Over;
    Cues.Reset();
    Other.Observe(LDBrawlHud::Build(In), 1., Cues);
    TestTrue(TEXT("Anyone else crowned lights the sign"), Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlCrowned}));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlHudTiesTest, "Lockdown.Rules.Brawl.HudTies",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlHudTiesTest::RunTest(const FString&)
{
    using LDBrawlHud::EMoment;
    using LDBrawlHud::EOutcome;
    LDBrawlHud::FInputs In;
    In.bClock = true;
    LDBrawlHud::FMoments Moments;
    TArray<ELDAudioCue> Cues;
    double Now = 0.;
    const auto See = [&](const FLDBrawlBoardView& View)
    {
        In.View = &View; In.Self = View.Rows[0].Contender; Now += 10.; Cues.Reset();
        const LDBrawlHud::FModel M = LDBrawlHud::Build(In);
        Moments.Observe(M, Now, Cues);
        return M;
    };
    // The first tie at the cap is replayed: said on screen, no ball for anyone, the duel goes on.
    FLDBrawlBoardView Fight = BoardOf(2, 0);
    Fight.RingViews[0].Ball = 3;
    See(Fight);
    Fight.RingViews[0].LastEnd = 3;
    Fight.RingViews[0].Balls = 1;
    LDBrawlHud::FModel M = See(Fight);
    TestTrue(TEXT("A replayed tie is its own moment, silent"), Moments.Current(Now) == EMoment::BallTied && Cues.IsEmpty() && M.Outcome == EOutcome::None);
    TestEqual(TEXT("A replayed tie says so"), LDBrawlHud::Ruling(M, INDEX_NONE), FString(TEXT("时间到，血量一样，这一球重打")));
    // The second one goes to the side with more duel damage.
    FLDBrawlBoardView Damage = Fight;
    Damage.RingViews[0].LastEnd = 5;
    Damage.RingViews[0].Balls = 2;
    Damage.Rows[0].OpponentKOs = 1;
    Damage.Rows[3].KOs = 1;
    M = See(Damage);
    TestTrue(TEXT("A ball by damage is a ball against me"), Moments.Current(Now) == EMoment::ScoreAgainst && Moments.LastScorer() == 1);
    TestEqual(TEXT("Its ruling names the damage"), LDBrawlHud::Ruling(M, 1), FString(TEXT("又打平，这一场他的伤害多")));
    TestTrue(TEXT("A knockout needs no ruling"), LDBrawlHud::Ruling(LDBrawlHud::FModel(), 0).IsEmpty());
    // Off the ring is a ball for the other side; both down at once is a replayed tie, as at the cap.
    LDBrawlHud::FModel Out;
    Out.LastEnd = 8;
    TestTrue(TEXT("Ring out names who fell"), LDBrawlHud::Ruling(Out, 0) == TEXT("他出圈了") && LDBrawlHud::Ruling(Out, 1) == TEXT("你出圈了"));
    {
        FLDBrawlBoardView Both = BoardOf(2, 0);
        LDBrawlHud::FMoments Apart;
        LDBrawlHud::FInputs At;
        At.bClock = true; At.View = &Both; At.Self = Both.Rows[0].Contender;
        Cues.Reset();
        Apart.Observe(LDBrawlHud::Build(At), 1., Cues);
        Both.RingViews[0].LastEnd = 9;
        Both.RingViews[0].Balls = 1;
        const LDBrawlHud::FModel Down = LDBrawlHud::Build(At);
        Apart.Observe(Down, 2., Cues);
        TestTrue(TEXT("Both down is a replayed ball"), Apart.Current(2.) == EMoment::BallTied && Cues.IsEmpty()
            && LDBrawlHud::Ruling(Down, INDEX_NONE) == TEXT("两人同时倒下，这一球重打"));
    }
    // Equal damage draws the duel, whatever the knockouts were: neither won nor lost. The records wait for the server, which
    // enters the round as its settle starts (Lockdown.Rules.Brawl.TieLimit covers that).
    FLDBrawlBoardView Drawn = Damage;
    Drawn.RingViews[0].LastEnd = 6;
    Drawn.RingViews[0].Balls = 3;
    Drawn.RingViews[0].Ball = 4;
    Drawn.Rows[0].bDuelDone = Drawn.Rows[3].bDuelDone = true;
    M = See(Drawn);
    TestTrue(TEXT("A drawn duel is neither won nor lost"), M.Outcome == EOutcome::Drawn && Moments.Current(Now) == EMoment::DuelDrawn
        && Cues == TArray<ELDAudioCue>({ELDAudioCue::BrawlBell}));
    TestTrue(TEXT("The records add nothing of their own"), LDBrawlHud::Record(M.Me) == TEXT("0胜0负") && LDBrawlHud::Record(M.Foe) == TEXT("0胜0负"));
    // The settle's table is the server's entered round, counted once: rows 1 and 2 beat 4 and 5, rows 0 and 3 drew.
    FLDBrawlBoardView Settle = Drawn;
    Settle.Stage = 3;
    for (const int32 Winner : {1, 2})
    {
        const int32 Loser = Winner + 3;
        Settle.Rows[Winner].KOs = 2; Settle.Rows[Loser].OpponentKOs = 2;
        Settle.Rows[Winner].NetKOs = 2; Settle.Rows[Loser].NetKOs = -2;
        Settle.Rows[Winner].bDuelDone = Settle.Rows[Loser].bDuelDone = true;
        Settle.Rows[Winner].Wins = 1;
        Settle.Rows[Winner].BeatMask = uint8(1u << Loser); Settle.Rows[Loser].LostMask = uint8(1u << Winner);
    }
    const uint8 Ranks[6] = {2, 0, 1, 3, 4, 5};
    for (int32 I = 0; I < 6; ++I) { Settle.Rows[I].Played = 1; Settle.Rows[I].Rank = Ranks[I]; }
    M = See(Settle);
    TestTrue(TEXT("The settle's table is in the server's order"), M.Table[0].Row == 1 && M.Table[1].Row == 2 && M.Table[2].Row == 0 && M.Table[5].Row == 5);
    TestTrue(TEXT("The entered round is counted once"), M.Table[0].Wins == 1 && M.Table[0].Losses == 0 && M.Table[0].Draws == 0 && M.Table[0].Beat(M.Table[4])
        && M.Table[5].Wins == 0 && M.Table[5].Losses == 1 && M.Table[5].Draws == 0);
    TestTrue(TEXT("The draw is in both records"), LDBrawlHud::Record(M.Me) == TEXT("0胜1平0负") && LDBrawlHud::Record(M.Foe) == TEXT("0胜1平0负"));
    // The championship never draws: the higher standing when it was paired takes it, not the live ranks its knockouts moved.
    FLDBrawlBoardView Final = BoardOf(2, 5);
    Final.RingViews[0].LastEnd = 7;
    Final.RingViews[0].Balls = 4;
    Final.Rows[0].KOs = Final.Rows[0].OpponentKOs = Final.Rows[3].KOs = Final.Rows[3].OpponentKOs = 1;
    Final.Rows[0].bDuelDone = Final.Rows[3].bDuelDone = true;
    Final.Rows[0].Rank = 1; Final.Rows[3].Rank = 0;
    In.PairedRanks = {0, 2, 3, 1, 4, 5};
    M = See(Final);
    TestTrue(TEXT("The title by standing"), M.Outcome == EOutcome::Won && LDBrawlHud::Ruling(M, 0) == TEXT("又打平，伤害也一样，你名次高"));
    TestTrue(TEXT("The placement round is not in the records"), LDBrawlHud::Record(M.Me) == TEXT("0胜0负"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlHudEdgeTest, "Lockdown.Rules.Brawl.HudEdge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlHudEdgeTest::RunTest(const FString&)
{
    using LDBrawlHud::EEdge;
    using LDBrawlHud::EMoment;
    FLDBrawlBoardView View = BoardOf(2, 0);
    View.RailDropMs = 18000;
    View.ShrinkMs = 17000;
    View.RingViews[0].Ball = 3;
    View.RingViews[0].BallStartMs = 2000;
    View.RingViews[0].RailDropAtMs = 20000;
    LDBrawlHud::FInputs In;
    In.View = &View;
    In.Self = View.Rows[0].Contender;
    In.bClock = true;
    LDBrawlHud::FMoments Moments;
    TArray<ELDAudioCue> Cues;
    const auto At = [&](int64 NowMs)
    {
        In.NowMs = NowMs;
        const LDBrawlHud::FModel M = LDBrawlHud::Build(In);
        Cues.Reset();
        Moments.Observe(M, double(NowMs) / 1000., Cues);
        return M;
    };
    LDBrawlHud::FModel M = At(8000);
    TestTrue(TEXT("The clock counts to the rails"), M.Edge == EEdge::RailsUp && FMath::IsNearlyEqual(M.EdgeLeft, 12.f) && FMath::IsNearlyEqual(M.EdgeSpan, 18.f));
    M = At(17500);
    TestTrue(TEXT("Their last three seconds tick"), Cues == TArray<ELDAudioCue>({ELDAudioCue::CountdownTick}));
    M = At(20000);
    TestTrue(TEXT("Then it counts the shrinking, and the drop has its word"), M.Edge == EEdge::Shrinking && FMath::IsNearlyEqual(M.EdgeLeft, 17.f)
        && Moments.Current(20.1) == EMoment::RailsDown);
    M = At(24000);
    TestTrue(TEXT("The word comes once"), Moments.StartedAt(EMoment::RailsDown) == 20. && Moments.Current(24.) == EMoment::None);
    M = At(37000);
    TestTrue(TEXT("The smallest ring has no time left"), M.Edge == EEdge::Shrunk && M.EdgeLeft == 0.f);
    // The next ball starts with its rails up again; one that starts with them down says so with the bell, not twice.
    View.RingViews[0].Ball = 2;
    View.RingViews[0].RailDropAtMs = 0;
    View.RingViews[0].LiveAtMs = 41000;
    TestTrue(TEXT("No edge between balls"), At(38000).Edge == EEdge::None);
    View.RingViews[0].Ball = 3;
    View.RingViews[0].BallStartMs = View.RingViews[0].RailDropAtMs = 41000;
    M = At(41000);
    TestTrue(TEXT("A hurried ball opens with the bell alone"), M.Edge == EEdge::Shrinking && Moments.Current(41.1) == EMoment::BallLive);
    // The street ladder's places on the results.
    LDBrawlHud::FSide Side;
    TestTrue(TEXT("A match that did not count moves nobody"), LDBrawlHud::LadderMove(Side).IsEmpty());
    Side.LadderFrom = 5; Side.LadderTo = 3;
    TestEqual(TEXT("Two places up"), LDBrawlHud::LadderMove(Side), FString(TEXT("▲2")));
    Side.LadderTo = 6;
    TestEqual(TEXT("One place down"), LDBrawlHud::LadderMove(Side), FString(TEXT("▼1")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlHudParryTest, "Lockdown.Rules.Brawl.HudParry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlHudParryTest::RunTest(const FString&)
{
    FLDBrawlBoardView Fight = BoardOf(2, 0);
    LDBrawlHud::FMoments Moments;
    LDBrawlHud::FInputs In;
    In.View = &Fight;
    In.Self = Fight.Rows[0].Contender;
    In.bClock = true;
    In.bParry = true;
    TArray<ELDAudioCue> Cues;
    auto Observe = [&](int64 NowMs, double Now) { In.NowMs = NowMs; Cues.Reset(); const LDBrawlHud::FModel M = LDBrawlHud::Build(In); Moments.Observe(M, Now, Cues); return M; };
    LDBrawlHud::FModel M = Observe(1000, 1.);
    TestTrue(TEXT("A ready parry"), M.bParry && M.ParryReadyIn == 0.f && !M.bParryOpen && Cues.IsEmpty());
    // Pressed: the window opens for 0.4 s and the 12 s cooldown starts.
    In.ParryUntilMs = 1400; In.ParryReadyAtMs = 13000;
    M = Observe(1100, 1.1);
    TestTrue(TEXT("The window is open, the cooldown counts"), M.bParryOpen && FMath::IsNearlyEqual(M.ParryReadyIn, 11.9f, .01f)
        && FMath::IsNearlyEqual(Moments.ParryCooldownSec(), 11.9f, .01f));
    // It closes into the act lock: a whiff, with the lockout's sound.
    In.ParryUntilMs = 0; In.ActLockUntilMs = 1750;
    M = Observe(1400, 1.4);
    TestTrue(TEXT("A whiff locks and sounds"), M.ActLockIn > 0.f && Moments.ParryWhiffAge(1.5) >= 0. && Cues == TArray<ELDAudioCue>({ELDAudioCue::LockoutOn}));
    // Its recovery drains; a longer one over it starts full, and none is empty.
    TestTrue(TEXT("The lock starts full"), FMath::IsNearlyEqual(Moments.ActLockShare(), 1.f, .001f));
    Observe(1575, 1.575);
    TestTrue(TEXT("Half of it is gone"), FMath::IsNearlyEqual(Moments.ActLockShare(), .5f, .01f));
    In.ActLockUntilMs = 2000;
    Observe(1600, 1.6);
    TestTrue(TEXT("A longer lock starts it again"), FMath::IsNearlyEqual(Moments.ActLockShare(), 1.f, .001f));
    // Ready again: the slot pings once.
    In.ActLockUntilMs = 0;
    Observe(12000, 12.);
    TestEqual(TEXT("No lock, nothing left"), Moments.ActLockShare(), 0.f);
    M = Observe(13000, 13.);
    TestTrue(TEXT("Ready again pings"), M.ParryReadyIn == 0.f && Cues == TArray<ELDAudioCue>({ELDAudioCue::UISlotReady}));
    // A window that closes with no lock caught something: silent here (the world plays SelfParry).
    In.ParryUntilMs = 13400; In.ParryReadyAtMs = 25000;
    Observe(13100, 13.1);
    In.ParryUntilMs = 0;
    Observe(13300, 13.3);
    TestTrue(TEXT("The catch waits for the lock"), Moments.ParryCaughtAge(13.3) < 0.);
    Observe(13500, 13.5);
    TestTrue(TEXT("A catch is shown, silent"), Moments.ParryCaughtAge(13.5) >= 0. && Cues.IsEmpty());
    // A refused press flashes the slot once; its reason is the ordinary notice.
    TestTrue(TEXT("Nothing refused yet"), Moments.ParryRefusedAge(13.5) < 0.);
    In.ParryRefusals = 1;
    Observe(13600, 13.6);
    TestTrue(TEXT("A refused press flashes, silent"), FMath::IsNearlyEqual(Moments.ParryRefusedAge(13.7), .1, 1e-6) && Cues.IsEmpty());
    Observe(13700, 13.7);
    TestTrue(TEXT("Once"), FMath::IsNearlyEqual(Moments.ParryRefusedAge(13.8), .2, 1e-6));
    // Outside the brawl the owner view has no parry and the slot is not there.
    In.bParry = false;
    TestFalse(TEXT("No parry, no slot"), LDBrawlHud::Build(In).bParry);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlMusicTest, "Lockdown.Rules.Brawl.Music",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlMusicTest::RunTest(const FString&)
{
    FLDPublicMatchView Public;
    Public.Generation = 7;
    Public.Phase = ELDMatchPhase::Development;
    FLDMusicInput Input;
    Input.Public = &Public;
    TestFalse(TEXT("Without a board the classic rules decide (no field start: undecided)"), LDAudio::SelectMusic(Input).bDecided);
    FLDBrawlBoardView Board = BoardOf(1, 0);
    Input.Brawl = &Board;
    TestTrue(TEXT("A pick window plays the rest loop"), LDAudio::SelectMusic(Input).Track == ELDMusicTrack::Rest);
    Board.Stage = 2;
    TestTrue(TEXT("A round's fight plays its farm loop"), LDAudio::SelectMusic(Input).Track == LDAudio::FarmTrack(7, 0));
    Board.Round = 5;
    TestTrue(TEXT("The placement round plays the final loop"), LDAudio::SelectMusic(Input).Track == ELDMusicTrack::Final);
    Board.Stage = 4;
    TestTrue(TEXT("The crown is silent"), LDAudio::SelectMusic(Input).bDecided && LDAudio::SelectMusic(Input).Track == ELDMusicTrack::None);
    Public.Phase = ELDMatchPhase::Results;
    TestTrue(TEXT("Results keep the classic silence"), LDAudio::SelectMusic(Input).Track == ELDMusicTrack::None);
    Input.bClock = true;
    Input.EndedAtMs = 100000;
    Input.NowMs = Input.EndedAtMs + LDAudio::BrawlCrownAloneMs - 1;
    TestTrue(TEXT("The crown's sting stands alone"), LDAudio::SelectMusic(Input).Track == ELDMusicTrack::None);
    ++Input.NowMs;
    TestTrue(TEXT("Then the menu loop comes in under the results"), LDAudio::SelectMusic(Input).Track == ELDMusicTrack::Menu);
    Input.Brawl = nullptr;
    TestTrue(TEXT("Classic results stay silent"), LDAudio::SelectMusic(Input).Track == ELDMusicTrack::None);
    return true;
}

#endif
