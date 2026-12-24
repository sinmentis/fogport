#include "Misc/AutomationTest.h"
#include "AI/LDOpponentPolicy.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatDuel.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDTacticalRules.h"
#include "Development/LDDemoRuleset.h"
#include "Development/LDProgressionRules.h"
#include "Framework/LDBrawlRoster.h"
#include "Misc/FileHelper.h"
#include "LDTestApprovedFixture.h"

#if WITH_DEV_AUTOMATION_TESTS

// 淫人王 step 2 (docs/systems/BRAWL_MODE.md「第 2 步」): the brawl ruleset's combat switches as the compiled payload carries
// them, every switch off for the classic catalogs, and the pure duel rules.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlDuelSwitchesTest, "Lockdown.Rules.Brawl.DuelSwitches",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlDuelSwitchesTest::RunTest(const FString&)
{
    TestFalse(TEXT("A catalog without the brawl overlay has every combat switch off"), FLDBrawlCombat().AnyOn());
    TestFalse(TEXT("No catalog reads as the switches off"), LDCombatDuel::Of(nullptr).AnyOn());
    TArray<uint8> Payload;
    if (!TestTrue(TEXT("The brawl payload is on disk"), FFileHelper::LoadFileToArray(Payload, *LDDemoRuleset::PayloadPath(ELDRuleset::Brawl))))
    { return false; }
    FLDBrawlCombat C;
    FString Error;
    if (!TestTrue(FString::Printf(TEXT("The combat section parses: %s"), *Error), LDDemoRuleset::ParseBrawlCombat(Payload, C, Error)))
    { return false; }
    TestTrue(TEXT("Every step-2 switch is on in the brawl"), C.bProjectile && C.bGroundDelay && C.bLock && C.bBasicReach && C.bDashGuard
        && C.bParry && C.bWhiff && C.bStagger && C.bPush && C.bHealth && C.bBrain);
    // The plan's numbers (BRAWL_MODEL.md §7 agrees).
    TestEqual(TEXT("Flight speed"), C.ProjectileSpeedCmPerSec, 1400.);
    TestEqual(TEXT("Ground delay"), C.GroundDelayMs, int64(500));
    TestTrue(TEXT("Lock-on"), C.LockWindupMs == 300 && C.LockSlackCm == 60.);
    // A lock-on's price is its craft rows' damage scale (build.skills, BRAWL_MODEL.md §3); a second cut would charge it twice.
    TestEqual(TEXT("A lock-on takes no second damage cut"), C.LockDamageBp, int64(10000));
    TestEqual(TEXT("Basic slack"), C.BasicSlackCm, 30.);
    TestEqual(TEXT("Dash guard"), C.DashGuardMs, int64(100));
    TestTrue(TEXT("Parry"), C.ParryWindowMs == 400 && C.ParryCooldownMs == 12000 && C.ParryWhiffMs == 350 && C.ParrySlowBp == 3000
        && C.ParrySlowMs == 600);
    TestTrue(TEXT("Whiff"), C.WhiffQWMs == 250 && C.WhiffEMs == 400);
    TestTrue(TEXT("Stagger"), C.StaggerMs == 150 && C.StaggerSlowBp == 3000 && C.StaggerSlowMs == 400 && C.StaggerGapMs == 1500);
    TestTrue(TEXT("Push"), C.AcePushCm == 320. && C.ThirdPushCm == 120. && C.PushFloorBp == 5000 && C.PushPerLostBp == 15000
        && C.PushCardCapBp == 15000);
    TestEqual(TEXT("Health scale"), C.HealthScaleBp, int64(8000));
    TestEqual(TEXT("Every switch is named in the log line"), LDDemoRuleset::DescribeCombat(FLDBrawlCombat()), FString(TEXT("none")));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlBuildRulesTest, "Lockdown.Rules.Brawl.BuildRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlBuildRulesTest::RunTest(const FString&)
{
    // The classic rules are the struct's defaults: no cap below the native x3, no scale, no limit.
    const FLDBrawlBuild Classic;
    TestTrue(TEXT("Classic scales"), Classic.ReleaseGrowthCapBp == 30000 && Classic.FollowupShareBp == 10000 && Classic.SustainBp == 10000
        && Classic.CardDamageBp == 10000 && Classic.HotHandCritBp == 10000 && Classic.CardCostBp == 10000 && Classic.AmpCardCostBp == 10000);
    TestTrue(TEXT("Classic limits"), Classic.AmpsPerRelease == 0 && Classic.AmpsPerSkill == 0 && Classic.SlotCaps[0] == 0
        && Classic.SlotCaps[1] == 0 && Classic.SlotCaps[2] == 0 && Classic.SlotCaps[FLDBrawlBuild::BodySlot] == 0
        && Classic.AmpCards.IsEmpty() && Classic.BodyAmps.IsEmpty() && Classic.BannedCards.IsEmpty());
    TArray<uint8> Payload;
    if (!TestTrue(TEXT("The brawl payload is on disk"), FFileHelper::LoadFileToArray(Payload, *LDDemoRuleset::PayloadPath(ELDRuleset::Brawl))))
    { return false; }
    FLDBrawlBuild B;
    FString Error;
    if (!TestTrue(FString::Printf(TEXT("The build section parses: %s"), *Error), LDDemoRuleset::ParseBrawlBuild(Payload, B, Error)))
    { return false; }
    TestEqual(TEXT("Release growth cap"), B.ReleaseGrowthCapBp, int64(15000));
    TestTrue(TEXT("One amplifier a skill and a release"), B.AmpsPerSkill == 1 && B.AmpsPerRelease == 1);
    TestTrue(TEXT("Three cards a slot"), B.SlotCaps[0] == 3 && B.SlotCaps[1] == 3 && B.SlotCaps[2] == 3 && B.SlotCaps[FLDBrawlBuild::BodySlot] == 3);
    TestTrue(TEXT("The amplifier lists"), B.IsAmp(TEXT("build_all_in")) && B.AmpCards.Contains(TEXT("card_encore"))
        && B.BodyAmps.Contains(TEXT("build_tally")) && !B.IsAmp(TEXT("build_wall")));
    return true;
}

// The build rules acting: the growth cap, whose amplifier a press uses, the sweet spot's crit share and the install limits, each
// beside the classic result of the same input.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlBuildRuntimeTest, "Lockdown.Rules.Brawl.BuildRuntime",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlBuildRuntimeTest::RunTest(const FString&)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(*this, Catalog)) { return false; }
    // Growth: two steps of +0.9 and +0.9.
    LDCombatSourceRules::FLDReleaseGrowth Growth;
    Growth.AllInBp = Growth.ChargeBp = 19000;
    TestEqual(TEXT("Classic, the steps add to x2.8"), LDCombatSourceRules::ReleasePackageBp(10000, Growth), int64(28000));
    Growth.CapBp = 15000;
    bool bCut = false;
    TestEqual(TEXT("The brawl holds them at x1.5"), LDCombatSourceRules::ReleasePackageBp(10000, Growth, &bCut), int64(15000));
    TestTrue(TEXT("and says a bound cut them"), bCut);
    LDCombatSourceRules::FLDReleaseGrowthInput In;
    In.CapBp = 15000;
    TestEqual(TEXT("The input's cap reaches the growth"), LDCombatSourceRules::ReleaseGrowth(FLDDemoAbilityValues(), In).CapBp, int64(15000));

    // The skill's own amplifier.
    FLDBrawlBuild Rules;
    Rules.AmpCards = {TEXT("build_all_in"), TEXT("card_encore")};
    Rules.BodyAmps = {TEXT("build_tally")};
    FLDAttributeProjection Projection;
    const auto Hold = [&Projection](FName Card, ELDCardTargetKind Kind, FName Active)
    {
        FLDInstalledCardTerm& Term = Projection.InstalledCards.AddDefaulted_GetRef();
        Term.CardId = Card;
        Term.TargetKind = Kind;
        Term.Active = Active;
    };
    Hold(TEXT("build_tally"), ELDCardTargetKind::Body, NAME_None);
    Hold(TEXT("build_wall"), ELDCardTargetKind::Skill, TEXT("craft_q_directional"));
    Hold(TEXT("card_encore"), ELDCardTargetKind::Skill, TEXT("craft_w_directional"));
    TestFalse(TEXT("A plain card is no amplifier"), LDCombatSourceRules::HoldsAmp(Rules, Projection, TEXT("craft_q_directional")));
    TestTrue(TEXT("W holds its own"), LDCombatSourceRules::HoldsAmp(Rules, Projection, TEXT("craft_w_directional")));
    TestFalse(TEXT("The innate dash holds none"), LDCombatSourceRules::HoldsAmp(Rules, Projection, NAME_None));

    // The crit share.
    FLDDamageEvaluationInput Hit;
    Hit.Definition.Emplace(int64(10000), int64(0), int64(0), int64(0));
    Hit.HitClass = ELDCombatHitClass::Ability;
    Hit.bCritical = true;
    Hit.TargetResistanceP2 = int64(0);
    Hit.TargetHPP2 = int64(1000000);
    Hit.TargetShieldP2 = int64(0);
    Hit.bTargetProtected = false;
    const int64 CritBp = Catalog->Get().Parameters.CritMultiplierBp;
    const auto Deals = [&Hit, &Catalog]() -> int64
    {
        const FLDDamageEvaluationResult Result = LDTactical::EvaluateDamage(Hit, *Catalog);
        return Result.IsSuccess() ? Result.Value.GetValue().DamageP2 : -1;
    };
    TestEqual(TEXT("A whole crit"), Deals(), CritBp);
    Hit.CritShareBp = 5000;
    TestEqual(TEXT("Half its bonus"), Deals(), 10000 + (CritBp - 10000) / 2);
    Hit.CritShareBp = 10001;
    TestEqual(TEXT("A share past the whole is refused"), Deals(), int64(-1));

    // The install limits.
    FLDDemoContentDefinitions Content = Catalog->Get();
    FLDGrowthBuild Build = LDProgression::StartBuild(Content);
    Build.Level = 8;
    LDProgression::NormalizeBuild(Build);
    FLDCardTarget OnBody;
    OnBody.Kind = ELDCardTargetKind::Body;
    for (uint16 Index = 0; Index < 4; ++Index)
    {
        uint16 Serial = 0;
        TestTrue(TEXT("A card joins the library"), LDProgression::ReceiveCard(Content, Build, TEXT("card_hang_on"), uint16(Index + 2), Serial)
            == ELDGrowthReason::None);
        if (Index < 3) { Build.FindCard(Serial)->Target = OnBody; }
    }
    using LDProgression::EInstallFit;
    TestTrue(TEXT("Classic, the fourth body card fits"), LDProgression::CheckInstall(Content, Build, TEXT("card_hang_on"), OnBody).Fit == EInstallFit::Fits);
    Content.Build.SlotCaps[FLDBrawlBuild::BodySlot] = 3;
    LDProgression::FInstallCheck Check = LDProgression::CheckInstall(Content, Build, TEXT("card_hang_on"), OnBody);
    TestTrue(TEXT("At the cap it is refused with the count"), Check.Fit == EInstallFit::SlotFull && Check.Reason == ELDGrowthReason::SlotFull
        && Check.Held == 3 && Check.Limit == 3 && LDProgression::IsRoomShort(Check.Fit));
    TestTrue(TEXT("Moving one of the three counts it once"),
        LDProgression::CheckInstall(Content, Build, TEXT("card_hang_on"), OnBody, Build.Cards[0].Serial).Fit == EInstallFit::Fits);
    TestTrue(TEXT("A build at its cap is valid"), LDProgression::ValidateBuild(Content, Build) == ELDGrowthReason::None);
    Build.Cards[3].Target = OnBody;
    TestTrue(TEXT("One past it is not"), LDProgression::ValidateBuild(Content, Build) == ELDGrowthReason::DataInvalid);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlDuelRulesTest, "Lockdown.Rules.Brawl.DuelRules",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlDuelRulesTest::RunTest(const FString&)
{
    FLDBrawlCombat On;
    On.bPush = On.bWhiff = On.bProjectile = On.bGroundDelay = On.bLock = true;
    // Push: base x (0.5 + 1.5 x missing share), the cards' growth capped at 1.5 x the base.
    TestEqual(TEXT("A full body is pushed half the distance"), LDCombatDuel::PushCm(On, 320., 320., 100, 100), 160.);
    TestEqual(TEXT("A half body 1.25 times"), LDCombatDuel::PushCm(On, 320., 320., 50, 100), 400.);
    TestEqual(TEXT("A body at nothing twice"), LDCombatDuel::PushCm(On, 320., 320., 0, 100), 640.);
    TestEqual(TEXT("Cards grow a push at most 1.5 times its base"), LDCombatDuel::PushCm(On, 900., 320., 100, 100), 240.);
    TestEqual(TEXT("Off, a push is untouched"), LDCombatDuel::PushCm(FLDBrawlCombat(), 900., 320., 0, 100), 900.);
    TestEqual(TEXT("A Q whiff"), LDCombatDuel::WhiffMs(On, 0), int64(250));
    TestEqual(TEXT("An E whiff"), LDCombatDuel::WhiffMs(On, 2), int64(400));
    TestEqual(TEXT("No whiff off"), LDCombatDuel::WhiffMs(FLDBrawlCombat(), 2), int64(0));
    TestEqual(TEXT("The brawl's own pushes travel at 1,500 cm/s"), LDCombatDuel::PushMs(300.), int64(200));
    // The release shapes.
    {
        FLDCombatActiveTerms Flight;
        Flight.Target.Mode = ELDDemoTargetMode::DirectionProjectile;
        Flight.Target.ProjectileSpeedCmPerSec = {3000, 1};
        Flight.BlankFlightCmPerSec = 2000.;
        LDCombatDuel::ShapeRelease(On, Flight);
        const double Speed = double(Flight.Target.ProjectileSpeedCmPerSec.Numerator) / double(Flight.Target.ProjectileSpeedCmPerSec.Denominator);
        TestEqual(TEXT("A flight keeps its cards' share of its blank's speed (1.5 x 1,400)"), Speed, 2100.);
        TestEqual(TEXT("The blank speed is now the brawl's"), Flight.BlankFlightCmPerSec, 1400.);
        FLDCombatActiveTerms Lock;
        Lock.Target.Mode = ELDDemoTargetMode::Unit;
        Lock.WindupMs = 200;
        LDCombatDuel::ShapeRelease(On, Lock);
        TestTrue(TEXT("A lock-on winds up 0.3 s at least and deals 80%"), Lock.WindupMs == 300 && Lock.PackageScaleBp == 8000);
        FLDCombatActiveTerms Classic = Lock;
        LDCombatDuel::ShapeRelease(FLDBrawlCombat(), Classic);
        TestTrue(TEXT("Off, a release keeps its shape"), Classic.WindupMs == Lock.WindupMs && Classic.PackageScaleBp == Lock.PackageScaleBp);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlDuelBrainTest, "Lockdown.Rules.Brawl.DuelBrain",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlDuelBrainTest::RunTest(const FString&)
{
    // The roster's flaws and normal-difficulty reactions (BRAWL_MODEL.md §6, claude/brawl-model 1f751549).
    const TConstArrayView<FLDBrawlRosterEntry> Roster = LDBrawlRoster::Entries();
    if (!TestEqual(TEXT("Six roster opponents"), Roster.Num(), 6)) { return false; }
    const ELDOpponentDuelFlaw Flaws[] = {ELDOpponentDuelFlaw::EdgeChase, ELDOpponentDuelFlaw::PredictableRoute, ELDOpponentDuelFlaw::EarlyDash,
        ELDOpponentDuelFlaw::StaysHome, ELDOpponentDuelFlaw::FixedParry, ELDOpponentDuelFlaw::DrySpell};
    const int32 Reactions[] = {300, 310, 350, 350, 350, 420};
    for (int32 Index = 0; Index < Roster.Num(); ++Index)
    {
        TestEqual(FString::Printf(TEXT("%s's flaw"), Roster[Index].Name), uint8(LDOpponentPolicy::DuelFlawOf(Roster[Index].Flaw)), uint8(Flaws[Index]));
        TestTrue(FString::Printf(TEXT("%s's reaction"), Roster[Index].Name), Roster[Index].ReactionMeanMs == Reactions[Index]
            && Roster[Index].ReactionSdMs == 80 && Roster[Index].MissBp == 0);
    }
    TestEqual(TEXT("快手's dry spell lasts 3 s"), Roster[5].FlawMs, 3000);
    TestEqual(TEXT("An unknown flaw is none"), uint8(LDOpponentPolicy::DuelFlawOf(TEXT("nope"))), uint8(ELDOpponentDuelFlaw::None));

    // The reaction draw: stable per attack, a normal draw of the mean and spread less half the cadence.
    FLDOpponentDuel Duel;
    Duel.ReactionMeanMs = 300;
    Duel.ReactionSdMs = 80;
    Duel.TickMs = 100;
    const FGuid Self(1, 2, 3, 4);
    TestEqual(TEXT("One attack draws one reaction"), LDOpponentPolicy::DuelReactionMs(Duel, FGuid(9, 9, 9, 9), Self),
        LDOpponentPolicy::DuelReactionMs(Duel, FGuid(9, 9, 9, 9), Self));
    double Sum = 0, Square = 0;
    int64 Min = MAX_int64, Max = 0;
    const int32 Draws = 4000;
    for (int32 Index = 0; Index < Draws; ++Index)
    {
        const int64 Ms = LDOpponentPolicy::DuelReactionMs(Duel, FGuid(0xA1, uint32(Index), uint32(Index * 7919), 5), Self);
        Sum += double(Ms);
        Square += double(Ms) * double(Ms);
        Min = FMath::Min(Min, Ms);
        Max = FMath::Max(Max, Ms);
    }
    const double Mean = Sum / Draws;
    const double Sd = FMath::Sqrt(FMath::Max(Square / Draws - Mean * Mean, 0.));
    TestTrue(FString::Printf(TEXT("The draws centre on 250 ms (mean %.1f)"), Mean), FMath::Abs(Mean - 250.) < 6.);
    TestTrue(FString::Printf(TEXT("and spread about 80 ms (sd %.1f)"), Sd), FMath::Abs(Sd - 80.) < 8.);
    TestTrue(TEXT("within the clamp"), Min >= 300 - 160 - 50 && Max <= 300 + 240 - 50);
    Duel.Flaw = ELDOpponentDuelFlaw::FixedParry;
    TestEqual(TEXT("fixed_parry always reacts at the mean"), LDOpponentPolicy::DuelReactionMs(Duel, FGuid(5, 6, 7, 8), Self), int64(250));

    // What an attack covers and the way out of it.
    FLDOpponentDuelThreat Lock;
    Lock.Kind = ELDOpponentDuelThreatKind::Lock;
    Lock.OriginCm = FVector(200, 0, 0);
    Lock.ReachCm = 300;
    FVector Away;
    double Exit = 0;
    TestTrue(TEXT("A lock-on in reach covers the body"), LDOpponentPolicy::DuelThreatCovers(Lock, FVector::ZeroVector, &Away, &Exit)
        && Away.Equals(FVector(-1, 0, 0)) && FMath::IsNearlyEqual(Exit, 100.));
    TestFalse(TEXT("one past its reach does not"), LDOpponentPolicy::DuelThreatCovers(Lock, FVector(-150, 0, 0)));
    FLDOpponentDuelThreat Flight;
    Flight.Kind = ELDOpponentDuelThreatKind::Flight;
    Flight.OriginCm = FVector(-600, 0, 0);
    Flight.Heading = FVector(1, 0, 0);
    Flight.ReachCm = 900;
    Flight.WidthCm = 70;
    TestTrue(TEXT("A flight on the line covers the body; the way out is sideways"),
        LDOpponentPolicy::DuelThreatCovers(Flight, FVector(0, 20, 0), &Away, &Exit) && Away.Equals(FVector(0, 1, 0))
        && FMath::IsNearlyEqual(Exit, 50.));
    TestFalse(TEXT("one beside its line does not"), LDOpponentPolicy::DuelThreatCovers(Flight, FVector(0, 80, 0)));
    return true;
}

#endif
