#include "Misc/AutomationTest.h"
#include "Audio/LDAudioCueTracker.h"
#include "Character/LDBrawlStage.h"
#include "Framework/LDBrawlBoard.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDBrawlHud.h"
#include "World/LDBrawlArena.h"
#include "World/LDBrawlCrowd.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlShowCurvesTest, "Lockdown.Rules.Brawl.Staging",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlShowCurvesTest::RunTest(const FString&)
{
    using namespace LDBrawlShow;
    TestTrue(TEXT("The blow is held first"), ThrowAt(HoldSeconds * .9f, 1.).bHeld && ThrowAt(HoldSeconds * .9f, 1.).Share == 0.);
    const FThrow Mid = ThrowAt(HoldSeconds + FlightSeconds * .4f, 1.), End = ThrowAt(HoldSeconds + FlightSeconds, 1.);
    TestTrue(TEXT("Then the body flies up and along"), !Mid.bHeld && Mid.Share > .3 && Mid.Share < 1. && Mid.LiftCm > ThrowLiftCm * .8 && !Mid.bLanded);
    TestTrue(TEXT("And lies on the floor at the end of its way"), End.bLanded && FMath::IsNearlyEqual(End.Share, 1.) && FMath::IsNearlyZero(End.LiftCm));
    TestTrue(TEXT("A rail stops it short"), FMath::IsNearlyEqual(ThrowAt(3.f, .35).Share, .35) && ThrowAt(3.f, 0.).Share == 0.);
    TestTrue(TEXT("The picture leans in and comes back whole"), PushFactor(-1.f) == 1.f && PushFactor(PushSeconds) == 1.f
        && FMath::IsNearlyEqual(PushFactor(.5f), 1.f - PushShare));
    TestTrue(TEXT("Both bodies count in the focus, the own one more"), Focus(FVector2D(1000., 0.), FVector2D(-1000., 0.)).X > 0.
        && Focus(FVector2D(1000., 0.), FVector2D(-1000., 0.)).X < 200. && Focus(FVector2D::ZeroVector, FVector2D::ZeroVector).IsZero());
    TestTrue(TEXT("Parting bodies widen the picture within its limit"), ArmFor(100.) == 1.f && ArmFor(800.) > 1.f && ArmFor(5000.) == FarArm);
    const FVector Feet(100., 200., 30.);
    const FTransform Near = CrownPose(Feet, 10.f);
    TestTrue(TEXT("The crown's shot ends close and looks at the champion"),
        FMath::IsNearlyEqual(FVector::Dist(Near.GetLocation(), Feet + FVector(0, 0, 118.)), CrownToCm, 1.)
        && FVector::DotProduct(Near.GetRotation().GetForwardVector(), (Feet + FVector(0, 0, 118.) - Near.GetLocation()).GetSafeNormal()) > .999);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlCrowdTest, "Lockdown.Rules.Brawl.Crowd",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlCrowdTest::RunTest(const FString&)
{
    double Highest = 0.;
    for (int32 I = 0; I < LDBrawlCrowd::Count; ++I)
    {
        const FVector2D At = LDBrawlCrowd::Spot(I);
        TestTrue(TEXT("Onlookers stand outside the rail and inside the court"), At.Size() > LDBrawlArena::RingRadiusCm + 100. && At.Size() < LDBrawlArena::CourtHalfCm - 200.);
        for (int32 Gap = 0; Gap < LDBrawlArena::GapCount; ++Gap)
        {
            const FVector2D Out(FMath::Cos(LDBrawlArena::GapAngle(Gap)), FMath::Sin(LDBrawlArena::GapAngle(Gap)));
            TestTrue(TEXT("No onlooker stands in a gap's way out"), FVector2D::DotProduct(At, Out) < 0.
                || FMath::Abs(FVector2D::CrossProduct(Out, At)) > LDBrawlArena::GapWidthCm * .5 + 50.);
        }
        for (int32 Other = 0; Other < I; ++Other) { TestTrue(TEXT("No two share a spot"), FVector2D::Distance(At, LDBrawlCrowd::Spot(Other)) > 45.); }
        TestTrue(TEXT("Feet are down before and after a cheer"), LDBrawlCrowd::HopCm(I, 0.f) == 0. && LDBrawlCrowd::HopCm(I, LDBrawlCrowd::CheerSeconds) == 0.);
        for (float Age = 0.f; Age < LDBrawlCrowd::CheerSeconds; Age += .05f) { Highest = FMath::Max(Highest, LDBrawlCrowd::HopCm(I, Age)); }
    }
    TestTrue(TEXT("Somebody jumps"), Highest > 15. && Highest < 40.);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlAudioGateTest, "Lockdown.Rules.Brawl.AudioGate",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlAudioGateTest::RunTest(const FString&)
{
    // One new kill notice, heard in the classic mode and left to the brawl's own staging in 淫人王.
    for (const bool bBrawl : {false, true})
    {
        FLDAudioCueTracker Tracker;
        FLDPublicMatchView Public;
        Public.Generation = 3;
        Public.Phase = ELDMatchPhase::Development;
        FLDKillFeedView Feed;
        Feed.Generation = 3;
        FLDAudioFrame Frame;
        Frame.Public = &Public;
        Frame.KillFeed = &Feed;
        Frame.Self = FGuid(1, 0, 0, 1);
        Frame.OwnMatch = 3;
        Frame.bBrawl = bBrawl;
        TArray<ELDAudioCue> Cues;
        Tracker.Observe(Frame, Cues);
        Cues.Reset();
        FLDKillNotice& Notice = Feed.Notices.AddDefaulted_GetRef();
        Notice.Serial = 1;
        Notice.Killer = FGuid(1, 0, 0, 2);
        Notice.Victim = FGuid(1, 0, 0, 3);
        Tracker.Observe(Frame, Cues);
        TestEqual(bBrawl ? TEXT("The brawl keeps the classic kill notice out") : TEXT("The classic kill notice sounds"),
            Cues.Contains(ELDAudioCue::KillNotice), !bBrawl);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlHudResultsTest, "Lockdown.Rules.Brawl.HudResults",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlHudResultsTest::RunTest(const FString&)
{
    FLDBrawlBoardView View;
    View.Stage = 4;
    View.Round = 5;
    View.Rounds = 6;
    View.Champion = 1;
    const uint8 Rank[6] = {1, 0, 2, 3, 5, 4};
    for (int32 I = 0; I < 6; ++I)
    {
        FLDBrawlBoardRow& Row = View.Rows.AddDefaulted_GetRef();
        Row.Contender = FGuid(1, 0, 0, I + 1);
        Row.Name = FString::Printf(TEXT("P%d"), I);
        Row.Rank = Rank[I];
        Row.Ring = uint8(I / 2);
        Row.Opponent = uint8(I ^ 1);
        Row.Target = 2;
        Row.bDuelDone = true;
    }
    View.Rows[1].KOs = View.Rows[0].OpponentKOs = 2;
    View.Rows[0].KOs = View.Rows[1].OpponentKOs = 1;
    LDBrawlHud::FInputs In;
    In.View = &View;
    In.Self = View.Rows[0].Contender;
    const LDBrawlHud::FModel M = LDBrawlHud::Build(In);
    TestTrue(TEXT("The champion leads the places"), M.Table[0].Row == 1 && M.Champion.Row == 1 && !M.bSelfChampion);
    TestTrue(TEXT("Each row carries its last duel's score"), M.Table[0].KOs == 2 && M.Table[0].FoeKOs == 1 && M.Table[0].FoeRow == 0 && M.Table[0].Ring == 0
        && M.Table[1].KOs == 1 && M.Table[1].FoeKOs == 2);
    LDBrawlHud::FModel Tie;
    Tie.LastEnd = 10;
    TestTrue(TEXT("A second tie given to the leading side says so"), LDBrawlHud::Ruling(Tie, 0) == TEXT("又打平，你的击倒多")
        && LDBrawlHud::Ruling(Tie, 1) == TEXT("又打平，他的击倒多"));
    for (const FVector2D& Size : {FVector2D(1920., 1080.), FVector2D(1440., 900.)})
    {
        const FBox2D Box = LDBrawlHud::ResultsBox(6, Size);
        TestTrue(TEXT("The places leave the middle to the champion and the bottom to the buttons"), Box.Min.X > Size.X * .54 && Box.Max.X < Size.X
            && Box.Max.Y < Size.Y - 150.);
    }
    return true;
}

#endif
