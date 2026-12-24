#include "Misc/AutomationTest.h"
#include "Development/LDDemoRuleset.h"
#include "Misc/FileHelper.h"
#include "World/LDBrawlArena.h"

#if WITH_DEV_AUTOMATION_TESTS

// 淫人王 ring edge (docs/systems/BRAWL_MODE.md「台边」): what holds a body in, where the live boundary runs and who is out.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlRingEdgeTest, "Lockdown.Rules.Brawl.RingEdge",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlRingEdgeTest::RunTest(const FString&)
{
    using namespace LDBrawlArena;
    // The compiled overlay carries the edge's clock.
    TArray<uint8> Payload;
    FLDBrawlRules Rules;
    FString Error;
    if (!TestTrue(TEXT("The brawl payload is on disk"), FFileHelper::LoadFileToArray(Payload, *LDDemoRuleset::PayloadPath(ELDRuleset::Brawl)))
        || !TestTrue(FString::Printf(TEXT("Its rules parse: %s"), *Error), LDDemoRuleset::ParseBrawlRules(Payload, Rules, Error))) { return false; }
    TestEqual(TEXT("The rails drop at 18 s"), Rules.RailDropMs, int64(18000));
    TestEqual(TEXT("The ring shrinks for 17 s"), Rules.ShrinkMs, int64(17000));
    TestEqual(TEXT("It ends at 1.2 m"), Rules.ShrunkRadiusCm, 120.);
    TestEqual(TEXT("The technical cap stands far behind the shrink"), Rules.BallCapMs, int64(60000));
    TestEqual(TEXT("The rules' ring is the built ring"), Rules.ArenaRadiusCm, RingRadiusCm);

    // The boundary: whole until the drop, then an even shrink.
    TestEqual(TEXT("Rails up"), BoundaryAt(-1, Rules.ShrinkMs, Rules.ShrunkRadiusCm), RingRadiusCm);
    TestEqual(TEXT("At the drop"), BoundaryAt(0, Rules.ShrinkMs, Rules.ShrunkRadiusCm), RingRadiusCm);
    TestEqual(TEXT("Half way"), BoundaryAt(8500, Rules.ShrinkMs, Rules.ShrunkRadiusCm), 410.);
    TestEqual(TEXT("At the end"), BoundaryAt(17000, Rules.ShrinkMs, Rules.ShrunkRadiusCm), 120.);
    TestEqual(TEXT("After the end"), BoundaryAt(40000, Rules.ShrinkMs, Rules.ShrunkRadiusCm), 120.);

    // Rails up: the own movement stays inside, sliding along the edge; it never walks out through a gap.
    TestEqual(TEXT("A move inside is untouched"), HoldInside(FVector2D(100., 0.), FVector2D(300., 40.)), FVector2D(300., 40.));
    const FVector2D Gap = HoldInside(FVector2D(0., -600.), FVector2D(0., -900.));
    TestTrue(TEXT("A dash at the north gap ends where a rail would stop it"), Gap.Equals(FVector2D(0., -HoldRadiusCm), .001));
    const FVector2D Slide = HoldInside(FVector2D(0., -HoldRadiusCm), FVector2D(50., -HoldRadiusCm));
    TestTrue(TEXT("Along the edge it slides on"), Slide.X > 49. && FMath::IsNearlyEqual(Slide.Size(), HoldRadiusCm, .001));
    const FVector2D Pushed(0., -690.);
    TestTrue(TEXT("Pushed into the gap's mouth it comes no farther out"), HoldInside(Pushed, FVector2D(0., -720.)).Equals(Pushed, .001));
    TestTrue(TEXT("and may walk back in"), HoldInside(Pushed, FVector2D(0., -650.)).Equals(FVector2D(0., -650.), .001));
    TestTrue(TEXT("Every point the hold allows is still in the ring"), HoldRadiusCm < RingRadiusCm);

    // Out: past the line, by the centre.
    TestTrue(TEXT("On the line is inside"), OutsideCm(FVector2D(700., 0.), RingRadiusCm) <= 0.);
    TestTrue(TEXT("Past it is out"), OutsideCm(FVector2D(701., 0.), RingRadiusCm) > 0.);
    const int32 Life[2] = {5000, 3000};
    const double In[2] = {-50., -1.}, First[2] = {4., -1.}, Second[2] = {-4., 1.}, Both[2] = {4., 30.}, Level[2] = {10., 10.};
    TestEqual(TEXT("Nobody out"), RingOutVictim(In, Life), int32(INDEX_NONE));
    TestEqual(TEXT("Side 0 out"), RingOutVictim(First, Life), 0);
    TestEqual(TEXT("Side 1 out"), RingOutVictim(Second, Life), 1);
    TestEqual(TEXT("Both out: the farther one loses"), RingOutVictim(Both, Life), 1);
    TestEqual(TEXT("Equally far: the one with less life"), RingOutVictim(Level, Life), 1);

    // A spot to walk to is never inside a pillar, and moves no farther than it must.
    const FVector2D Pillar = PillarCentre(0), Out = Pillar.GetSafeNormal();
    TestTrue(TEXT("Open floor stays"), ClearOfPillars(FVector2D(20., 30.), 110., 600.) == FVector2D(20., 30.));
    TestTrue(TEXT("The near side of a pillar"), ClearOfPillars(Pillar + Out * 30., 110., 600.).Equals(Pillar + Out * 110., .01));
    TestTrue(TEXT("The inner side when the outer one is out"), ClearOfPillars(Pillar + Out * 30., 110., 400.).Equals(Pillar - Out * 110., .01));
    TestTrue(TEXT("The pillar's own middle goes inward"), ClearOfPillars(Pillar, 110., 600.).Equals(Pillar - Out * 110., .01));

    // The two ends of the entry diagonal stand inside the hold, with rail behind them and no pillar on them.
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const FVector2D Entry = EntryPoint(Side);
        TestTrue(TEXT("An entry stands inside the hold"), Entry.Size() < HoldRadiusCm);
        TestEqual(TEXT("with rail behind it"), GapAt(FMath::Atan2(Entry.Y, Entry.X)), int32(INDEX_NONE));
        for (int32 Pillar = 0; Pillar < PillarCount; ++Pillar)
        { TestTrue(TEXT("and clear of the pillars"), FVector2D::Distance(Entry, PillarCentre(Pillar)) > PillarRadiusCm + 28. + 50.); }
    }
    return true;
}

#endif
