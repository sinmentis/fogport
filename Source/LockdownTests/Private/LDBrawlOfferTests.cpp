#include "Misc/AutomationTest.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoRuleset.h"
#include "Development/LDProgressionRules.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDCombatTypes.h"
#include "Framework/LDBrawlStart.h"
#include "LDTestApprovedFixture.h"
#include "Misc/FileHelper.h"
#include "UI/LDBrawlPick.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace BrawlOfferTests
{
// The approved content with the brawl payload's build rules and families, and a level-8 build of three open skills.
bool Setup(FAutomationTestBase& Test, FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    Content = Catalog->Get();
    TArray<uint8> Payload;
    FString Error;
    if (!Test.TestTrue(TEXT("The brawl payload is on disk"), FFileHelper::LoadFileToArray(Payload, *LDDemoRuleset::PayloadPath(ELDRuleset::Brawl)))
        || !Test.TestTrue(FString::Printf(TEXT("Its build section parses: %s"), *Error), LDDemoRuleset::ParseBrawlBuild(Payload, Content.Build, Error)))
    {
        return false;
    }
    Build = LDProgression::StartBuild(Content, 3);
    Build.Level = 8;
    LDProgression::NormalizeBuild(Build);
    return true;
}

LDProgression::FBuildContext Open()
{
    LDProgression::FBuildContext Context;
    Context.Stage = LDProgression::EMatchStage::BrawlPick;
    Context.LifePhase = ELDLifePhase::Alive;
    return Context;
}

const FGuid Secret(0xB4A, 1, 2, 3), Contender(0xB4A, 4, 5, 6);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlFamilyPickTest, "Lockdown.Rules.Brawl.FamilyPick",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlFamilyPickTest::RunTest(const FString&)
{
    using namespace BrawlOfferTests;
    FLDDemoContentDefinitions Content;
    FLDGrowthBuild Start;
    if (!Setup(*this, Content, Start)) { return false; }
    TestEqual(TEXT("Classic content opens with an ordinary offer"), uint8(LDProgression::OpeningSource(FLDDemoContentDefinitions())),
        uint8(ELDCardOfferSource::Opening));
    // Every family: its three deliveries, and its core card on one of them (or the body) at once.
    for (const FLDBrawlFamily& Family : Content.Build.Families)
    {
        FLDGrowthBuild Out;
        FLDProgressionState Progression;
        uint16 Serial = 0;
        bool bInstalled = false;
        const ELDGrowthReason Reason = LDProgression::TakeBrawlFamily(Content, Start, Family, 1, Out, Progression, Serial, bInstalled);
        TestTrue(FString::Printf(TEXT("%s can be taken (%s)"), *Family.Id.ToString(), LDGrowthWire::ReasonName(Reason)),
            Reason == ELDGrowthReason::None);
        TestTrue(FString::Printf(TEXT("%s's core card is installed"), *Family.Id.ToString()), bInstalled && Out.FindCard(Serial)
            && Out.FindCard(Serial)->Id == Family.Core && Out.FindCard(Serial)->IsInstalled());
        for (int32 Slot = 0; Slot < 3; ++Slot)
        {
            const int32 Held = Out.ActiveInSlot(uint8(Slot));
            TestTrue(FString::Printf(TEXT("%s's skill %d"), *Family.Id.ToString(), Slot), Held != INDEX_NONE && Out.Actives[Held].Id == Family.Skills[Slot]);
        }
        TestEqual(TEXT("The family is kept"), Progression.Family, Family.Id);
        // The pick page can tell it apart: how it fights, and an approved name for its core card and each of its skills. The text
        // is read from the content's own rows: the display string table is process-wide and other tests own its state.
        TestFalse(FString::Printf(TEXT("%s says how it fights"), *Family.Id.ToString()), LDBrawlPick::WayOf(Family.Id).IsEmpty());
        for (const FName Id : {Family.Core, Family.Skills[0], Family.Skills[1], Family.Skills[2]})
        {
            const FLDDemoDisplayDefinition* Display = Content.FindDisplay(Id.ToString());
            TestTrue(FString::Printf(TEXT("%s has an approved name"), *Id.ToString()), Display && !Display->NameText.IsEmpty());
        }
    }
    // The first pick: three families, the other offers waiting behind it.
    FLDProgressionState Queue;
    uint16 First = 0, Last = 0;
    LDProgression::QueueCardOffers(Queue, LDProgression::OpeningSource(Content), 1, First, Last);
    LDProgression::QueueCardOffers(Queue, ELDCardOfferSource::Brawl, 3, First, Last);
    bool bDrawn = false;
    LDProgression::RefreshCardOffer(Content, Start, Queue, Secret, Contender, bDrawn);
    if (!TestTrue(TEXT("Only the family choice is drawn"), Queue.CardOffer.IsSet() && Queue.CardOffer->Source == ELDCardOfferSource::BrawlFamily
        && Queue.BankedOffers.IsEmpty() && Queue.CardQueue.Num() == 4)) { return false; }
    const TArray<FName> Options = Queue.CardOffer->Options;
    TestTrue(TEXT("Three different families"), Options.Num() == 3 && TSet<FName>(Options).Num() == 3
        && !Options.ContainsByPredicate([&Content](FName Id) { return !Content.Build.FamilyOfCore(Id); }));
    FLDGrowthBuild Out;
    FLDProgressionState After;
    TestTrue(TEXT("It cannot be skipped"), LDProgression::ApplySkipCards(Content, Start, Queue, Queue.CardOffer->OfferId, Open(), Out, After)
        == ELDGrowthReason::InvalidOption && After.CardQueue.Num() == 4);
    LDProgression::FCardPickOutcome Outcome;
    const ELDGrowthReason Picked = LDProgression::ApplyPickCard(Content, Start, Queue, Queue.CardOffer->OfferId, Options[1], false,
        FLDCardTarget(), Open(), Out, After, Outcome);
    const FLDBrawlFamily* Family = Content.Build.FamilyOfCore(Options[1]);
    TestTrue(FString::Printf(TEXT("Picking a core card takes its family (%s)"), LDGrowthWire::ReasonName(Picked)), Picked == ELDGrowthReason::None
        && Family && After.Family == Family->Id && Outcome.bInstalled && Out.FindCard(Outcome.Serial) && After.CardQueue.Num() == 3);
    LDProgression::RefreshCardOffer(Content, Out, After, Secret, Contender, bDrawn);
    TestTrue(TEXT("Then the other three are drawn"), After.CardOffer.IsSet() && After.CardOffer->Ordinal == 2 && After.BankedOffers.Num() == 2);
    // An opponent's family at the start resolves the same waiting offer, drawn or not.
    FLDProgressionState Waiting;
    LDProgression::QueueCardOffers(Waiting, ELDCardOfferSource::BrawlFamily, 1, First, Last);
    TestTrue(TEXT("An opponent takes its own before the draw"), LDProgression::StartBrawlFamily(Content, Start, Waiting, TEXT("push"), Out, After)
        == ELDGrowthReason::None && After.CardQueue.IsEmpty() && After.Family == TEXT("push") && Out.Cards.Num() == 1);
    TestTrue(TEXT("and after it"), LDProgression::StartBrawlFamily(Content, Start, Queue, TEXT("push"), Out, After) == ELDGrowthReason::None
        && After.CardQueue.Num() == 3 && !After.CardOffer.IsSet() && Out.Cards.Num() == 1);
    TestTrue(TEXT("only once"), LDProgression::StartBrawlFamily(Content, Out, After, TEXT("fists"), Out, After) == ELDGrowthReason::NoCardOffer);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlOfferDirectionTest, "Lockdown.Rules.Brawl.OfferDirection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlOfferDirectionTest::RunTest(const FString&)
{
    using namespace BrawlOfferTests;
    FLDDemoContentDefinitions Content;
    FLDGrowthBuild Start;
    if (!Setup(*this, Content, Start)) { return false; }
    const FLDBrawlFamily* Family = Content.Build.Family(TEXT("zone"));
    if (!TestNotNull(TEXT("The zone family"), Family)) { return false; }
    FLDGrowthBuild Build;
    FLDProgressionState Progression;
    uint16 Serial = 0;
    bool bInstalled = false;
    if (!TestTrue(TEXT("Taken"), LDProgression::TakeBrawlFamily(Content, Start, *Family, 1, Build, Progression, Serial, bInstalled)
        == ELDGrowthReason::None)) { return false; }
    // Over many seeds: a full offer of distinct dealt cards, the first from the family about BRAWL.FamilyBias of the time more
    // often than the pool alone gives.
    constexpr int32 Draws = 600;
    int32 Own = 0, Free = 0, Banned = 0, Short = 0;
    for (uint64 Seed = 1; Seed <= Draws; ++Seed)
    {
        TArray<FName> With, Without;
        LDProgression::DrawCardOfferForSource(Content, Build, ELDCardOfferSource::Brawl, Seed * 7919, 0, With, Family->Id);
        LDProgression::DrawCardOfferForSource(Content, Build, ELDCardOfferSource::Brawl, Seed * 7919, 0, Without);
        Short += With.Num() != Content.Parameters.Cards.OfferSize || TSet<FName>(With).Num() != With.Num() ? 1 : 0;
        for (const FName Id : With) { Banned += Content.Build.BannedCards.Contains(Id) ? 1 : 0; }
        Own += With.Num() > 0 && Family->Cards.Contains(With[0]) ? 1 : 0;
        Free += Without.Num() > 0 && Family->Cards.Contains(Without[0]) ? 1 : 0;
    }
    AddInfo(FString::Printf(TEXT("first card of its own family: %d of %d, %d without a family"), Own, Draws, Free));
    TestTrue(TEXT("Every offer is full and distinct"), Short == 0);
    TestTrue(TEXT("No banned card is offered"), Banned == 0 && Content.Build.BannedCards.Num() == 26);
    // Expected bias + (1 - bias) x the pool's own share; 600 draws put 4 standard deviations at 0.082.
    const double Expected = double(Content.Build.FamilyBiasBp) / 10000. * (1. - double(Free) / Draws) + double(Free) / Draws;
    TestTrue(TEXT("The first card leans to the family by the bias"), FMath::Abs(double(Own) / Draws - Expected) < .1);
    // "差这一张": the ground skill holding one spring trap (its core card) lacks one more for the minefield.
    TestTrue(TEXT("One more trap completes a recipe"), bInstalled && LDProgression::CompletesRecipe(Content, Build, TEXT("build_mine")));
    TestFalse(TEXT("A card of no open recipe does not"), LDProgression::CompletesRecipe(Content, Build, TEXT("card_thick_hide")));
    TestFalse(TEXT("Nothing is one short on an empty build"), LDProgression::CompletesRecipe(Content, Start, TEXT("build_mine")));
    TMap<FName, int64> Weights, Classic;
    LDProgression::CardOfferWeights(Content, Build, 2, 0, Weights);
    FLDDemoContentDefinitions Plain = Content;
    Plain.Build = FLDBrawlBuild();
    LDProgression::CardOfferWeights(Plain, Build, 2, 0, Classic);
    TestTrue(TEXT("The missing card weighs double, in the brawl alone"), Classic.Contains(TEXT("build_mine"))
        && Weights.FindRef(TEXT("build_mine")) == 2 * Classic.FindRef(TEXT("build_mine")));
    // Not every banned card fits this build in the classic pool either: the brawl's pool is that pool without the banned ones.
    int32 Dropped = 0;
    bool bRest = true;
    for (const TPair<FName, int64>& Card : Classic)
    {
        const bool bBanned = Content.Build.BannedCards.Contains(Card.Key);
        Dropped += bBanned ? 1 : 0;
        bRest &= Weights.Contains(Card.Key) != bBanned;
    }
    TestTrue(TEXT("The brawl's pool is the classic one without its banned cards"), Dropped > 0 && bRest && Weights.Num() == Classic.Num() - Dropped);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlEqualStartTest, "Lockdown.Rules.Brawl.EqualStart",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlEqualStartTest::RunTest(const FString&)
{
    using namespace BrawlOfferTests;
    FLDDemoContentDefinitions Content;
    FLDGrowthBuild Start;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!Setup(*this, Content, Start) || !LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    Start.StatPoints = {5, 5, 5, 5, 4};
    const auto Bare = [&](const FLDGrowthBuild& Build)
    {
        FString Stats, Error;
        const bool bRead = LDBrawlStart::BareStats(LDProgression::CombatProjectionInput(&Content, Build), *Catalog, Stats, Error);
        TestTrue(FString::Printf(TEXT("The build projects (%s)"), *Error), bRead);
        return Stats;
    };
    const FString Human = Bare(Start);
    for (const TCHAR* Attribute : {TEXT("max_hp_p2="), TEXT("ad_p2="), TEXT("ap_p2="), TEXT("resist_p2="), TEXT("attack_speed="), TEXT("move_cm_s="),
        TEXT("range_cm="), TEXT("hp_regen="), TEXT("momentum_regen="), TEXT("crit_bp="), TEXT("haste_p2=")})
    {
        TestTrue(FString::Printf(TEXT("The comparison reads %s"), Attribute), Human.Contains(Attribute));
    }
    // A roster opponent of any family, its core card installed, stands on the same attributes as a player without a card.
    for (const FLDBrawlFamily& Family : Content.Build.Families)
    {
        FLDGrowthBuild Build;
        FLDProgressionState Progression;
        uint16 Serial = 0;
        bool bInstalled = false;
        if (!TestTrue(FString::Printf(TEXT("%s is taken"), *Family.Id.ToString()),
            LDProgression::TakeBrawlFamily(Content, Start, Family, 1, Build, Progression, Serial, bInstalled) == ELDGrowthReason::None)) { continue; }
        TestEqual(FString::Printf(TEXT("%s starts equal"), *Family.Id.ToString()), Bare(Build), Human);
    }
    // A body stands on its own build: another life bar or another reach is refused.
    const FLDBuildProjectionInput Input = LDProgression::CombatProjectionInput(&Content, Start);
    const FLDAttributeProjectionResult Own = LDCombatSourceRules::ProjectBuildInput(Input, *Catalog);
    if (TestTrue(TEXT("The start build projects"), Own.IsSuccess()))
    {
        const int64 Life = Own.Value->Final.MaxHPP2;
        const double Range = Own.Value->Final.AttackRangeCm.ToDouble();
        FString Why;
        TestTrue(TEXT("Its own numbers"), LDBrawlStart::StandsOn(Life, Range, Input, *Catalog, Why));
        TestFalse(TEXT("Another life bar"), LDBrawlStart::StandsOn(Life + 1, Range, Input, *Catalog, Why));
        TestFalse(TEXT("Another reach"), LDBrawlStart::StandsOn(Life, Range + 1., Input, *Catalog, Why));
    }
    // One point elsewhere is a difference, whichever stat it is taken from.
    for (int32 Stat = 0; Stat < Start.StatPoints.Num(); ++Stat)
    {
        FLDGrowthBuild Other = Start;
        --Other.StatPoints[Stat];
        ++Other.StatPoints[(Stat + 1) % Start.StatPoints.Num()];
        TestNotEqual(FString::Printf(TEXT("A moved point of stat %d shows"), Stat), Bare(Other), Human);
    }
    // And each attribute alone is one.
    const FLDProjectedAttributes Same;
    const auto Differs = [&](const TCHAR* Name, TFunctionRef<void(FLDProjectedAttributes&)> Change)
    {
        FLDProjectedAttributes Changed;
        Change(Changed);
        TestNotEqual(FString(Name), LDBrawlStart::Describe(Changed), LDBrawlStart::Describe(Same));
    };
    Differs(TEXT("Max HP"), [](FLDProjectedAttributes& V) { ++V.MaxHPP2; });
    Differs(TEXT("AD"), [](FLDProjectedAttributes& V) { ++V.ADP2; });
    Differs(TEXT("AP"), [](FLDProjectedAttributes& V) { ++V.APP2; });
    Differs(TEXT("Resistance"), [](FLDProjectedAttributes& V) { ++V.ResistP2; });
    Differs(TEXT("Attack speed"), [](FLDProjectedAttributes& V) { ++V.AttackSpeed.Numerator; });
    Differs(TEXT("Move speed"), [](FLDProjectedAttributes& V) { ++V.MoveSpeedCmPerSec.Numerator; });
    Differs(TEXT("Attack range"), [](FLDProjectedAttributes& V) { ++V.AttackRangeCm.Numerator; });
    Differs(TEXT("HP regen"), [](FLDProjectedAttributes& V) { ++V.HPRegenPerSec.Numerator; });
    Differs(TEXT("Momentum regen"), [](FLDProjectedAttributes& V) { ++V.MomentumRegenPerSec.Numerator; });
    Differs(TEXT("Crit"), [](FLDProjectedAttributes& V) { ++V.CritChanceBp; });
    Differs(TEXT("Haste"), [](FLDProjectedAttributes& V) { ++V.CooldownHasteP2; });
    return true;
}

#endif
