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
    // Ready again: the slot pings once.
    In.ActLockUntilMs = 0;
    Observe(12000, 12.);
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
    return true;
}

#endif
