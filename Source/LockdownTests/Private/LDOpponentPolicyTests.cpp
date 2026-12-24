#include "AI/LDOpponentPolicy.h"
#include "Framework/LDDemoEntry.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AI/LDOpponentFrame.h"
#include "AI/LDOpponentController.h"
#include "AI/LDOpponentRequests.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDSkillCraft.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDTacticalRules.h"
#include "Development/LDBreakoutPresets.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDProgressionRules.h"
#include "Algo/Accumulate.h"
#include "Algo/Count.h"
#include "Algo/Reverse.h"
#include "Misc/AutomationTest.h"
#include "Navigation/LDOrderTypes.h"
#include "Region/LDMapGeometry.h"
#include "LDTestApprovedFixture.h"
#include "Vision/LDViewTypes.h"
#include "World/LDFieldEscort.h"

namespace
{
// One decision from a fresh policy state.
FLDOpponentDecision LDOpponentPolicyTestDecide(const FLDOpponentDecisionFrame& Frame, const FLDDemoContentSnapshot& Catalog)
{
    FLDOpponentPolicyState State;
    return LDOpponentPolicy::Decide(Frame, Catalog, State);
}
}

namespace LDOpponentPolicyTests
{
namespace
{
// Reads the producer-exported approved_base only; there is no live-data fallback.
bool ReadApprovedFixture(FAutomationTestBase& Test, TSharedPtr<const FLDDemoContentSnapshot>& Out)
{
    if (!LDTestApprovedFixture::Read(Test, Out))
    {
        return false;
    }
    const auto& AI = Out->Get().Parameters.AI;
    return Test.TestTrue(TEXT("Fixture carries the approved first-play AI parameters"),
        AI.RetreatHPBp == 2500 && AI.ResumeFarmHPBp == 4500 && AI.HighCampEntryHPBp == 8000
        && AI.HighCampReserveHPBp == 3500 && AI.LowCampReserveHPBp == 1500 && AI.CaptureReactionBudgetMs == 2000
        && AI.DecisionIntervalMs == 250 && AI.RetryMaxAttempts == 3 && AI.RetryInitialBackoffMs == 250
        && AI.RetryMaxBackoffMs == 500 && AI.ExploreRevisitIntervalMs == 20000 && AI.EngagementBudgetMs == 40000);
}

bool ProjectLevel(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, uint8 Level, FLDProjectedAttributes& Out)
{
    const auto Result = LDAttributeProjection::Project(FLDAttributeBuildValues(Level, {}), Catalog);
    if (!Test.TestTrue(FString::Printf(TEXT("Level %u bare projection succeeds"), Level), Result.IsSuccess())) { return false; }
    Out = Result.Value->Final;
    return true;
}

const FLDDemoMonsterDefinition* Monster(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, const TCHAR* Id)
{
    const FLDDemoMonsterDefinition* Out = nullptr;
    FString Error;
    if (!Catalog.FindMonster(Id, Out, Error) || !Out) { Test.AddError(Error); }
    return Out;
}

bool CheckCamp(FAutomationTestBase& Test, const FString& Label, const FLDCampCostEstimate& Actual,
    ELDCampCostStatus Status, int64 ClearMs, int64 PlayerHits, int64 Retaliations, int64 TakenP2, int64 RemainingP2)
{
    return Test.TestTrue(Label + FString::Printf(TEXT(" (status %u clear %lld hits %lld/%lld taken %lld remaining %lld: %s)"),
        uint8(Actual.Status), Actual.ClearMs, Actual.PlayerHits, Actual.RetaliationHits, Actual.DamageTakenP2,
        Actual.RemainingHpP2, *Actual.Error),
        Actual.Status == Status && Actual.ClearMs == ClearMs && Actual.PlayerHits == PlayerHits
        && Actual.RetaliationHits == Retaliations && Actual.DamageTakenP2 == TakenP2 && Actual.RemainingHpP2 == RemainingP2);
}

bool RunCampCost(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    FLDProjectedAttributes L1, L10;
    const auto* Low = Monster(Test, *Catalog, TEXT("monster_scavenger"));
    const auto* High = Monster(Test, *Catalog, TEXT("monster_guardian"));
    if (!ProjectLevel(Test, *Catalog, 1, L1) || !ProjectLevel(Test, *Catalog, 10, L10) || !Low || !High) { return false; }
    const int64 Budget = Catalog->Get().Parameters.AI.EngagementBudgetMs;
    FLDCampCostInput Input;
    Input.CurrentHpP2 = Input.MaxHpP2 = L1.MaxHPP2;
    Input.Attributes = L1;
    Input.EngagementBudgetMs = Budget;
    bool bGood = Test.TestEqual(TEXT("Level 1 bare MaxHP is the approved 860"), L1.MaxHPP2, int64(86000));
    // Approved basic-only baseline (camp rebalance v2, PO 2026-12-11: Low HP 120, High HP 945 and attack 35): small 3 x 2 hits
    // at L1; a bare L1 body cannot clear the middle camp (its retaliation exhausts the HP first).
    // Clear time is the first windup plus the remaining basic intervals; each living member retaliates independently.
    bGood &= CheckCamp(Test, TEXT("L1 small camp: 6 player hits, 9 member retaliations"),
        LDOpponentPolicy::EstimateCampCost(Input, *Low, *Catalog), ELDCampCostStatus::Ok, 6065, 6, 9, 10674, 75326);
    bGood &= CheckCamp(Test, TEXT("L1 middle camp is not feasible for a bare body"),
        LDOpponentPolicy::EstimateCampCost(Input, *High, *Catalog), ELDCampCostStatus::NotFeasible, 39021, 34, 37, 109742, 0);
    FLDCampCostInput Ten = Input;
    Ten.CurrentHpP2 = Ten.MaxHpP2 = L10.MaxHPP2;
    Ten.Attributes = L10;
    bGood &= CheckCamp(Test, TEXT("L10 low camp uses projected attack speed and windup"),
        LDOpponentPolicy::EstimateCampCost(Ten, *Low, *Catalog), ELDCampCostStatus::Ok, 5143, 6, 8, 8816, L10.MaxHPP2 - 8816);
    bGood &= CheckCamp(Test, TEXT("L10 high camp"),
        LDOpponentPolicy::EstimateCampCost(Ten, *High, *Catalog), ELDCampCostStatus::Ok, 23107, 24, 22, 60610, L10.MaxHPP2 - 60610);

    bGood &= Test.TestEqual(TEXT("A retaliation landing exactly at the death time counts"),
        LDOpponentPolicy::RetaliationHits(0, 350, 1250, 350), int64(1));
    bGood &= Test.TestEqual(TEXT("One millisecond earlier it does not land"), LDOpponentPolicy::RetaliationHits(0, 349, 1250, 350), int64(0));
    bGood &= Test.TestEqual(TEXT("Retaliation cadence"), LDOpponentPolicy::RetaliationHits(0, 1600, 1250, 350), int64(2));
    bGood &= Test.TestEqual(TEXT("A member dead before retaliation starts never strikes"),
        LDOpponentPolicy::RetaliationHits(100, 99, 1250, 350), int64(0));

    FLDCampCostInput Exhausted = Input;
    Exhausted.CurrentHpP2 = 10674;
    bGood &= CheckCamp(Test, TEXT("Predicted HP exhaustion is NotFeasible, never a win"),
        LDOpponentPolicy::EstimateCampCost(Exhausted, *Low, *Catalog), ELDCampCostStatus::NotFeasible, 6065, 6, 9, 10674, 0);
    Exhausted.CurrentHpP2 = 10675;
    bGood &= CheckCamp(Test, TEXT("One P2 more survives with one P2"),
        LDOpponentPolicy::EstimateCampCost(Exhausted, *Low, *Catalog), ELDCampCostStatus::Ok, 6065, 6, 9, 10674, 1);
    FLDCampCostInput Zero = Input;
    Zero.Attributes.ADP2 = 0;
    bGood &= Test.TestTrue(TEXT("No effective damage is NotFeasible; no minimum damage is invented"),
        LDOpponentPolicy::EstimateCampCost(Zero, *Low, *Catalog).Status == ELDCampCostStatus::NotFeasible);
    FLDCampCostInput Slow = Input;
    Slow.Attributes.ADP2 = 100;
    bGood &= Test.TestTrue(TEXT("Clearing beyond the engagement budget is NotFeasible"),
        LDOpponentPolicy::EstimateCampCost(Slow, *Low, *Catalog).Status == ELDCampCostStatus::NotFeasible);
    FLDCampCostInput Waiting = Input;
    Waiting.BasicReadyInMs = 1000;
    bGood &= Test.TestEqual(TEXT("A pending basic readiness delays the whole schedule"),
        LDOpponentPolicy::EstimateCampCost(Waiting, *Low, *Catalog).ClearMs, int64(7065));
    FLDCampCostInput Domain = Input;
    Domain.Attributes.AttackSpeed.Numerator = 1;
    Domain.Attributes.AttackSpeed.Denominator = 10;
    bGood &= Test.TestTrue(TEXT("Attack speed outside the catalog domain is EstimateUnavailable"),
        LDOpponentPolicy::EstimateCampCost(Domain, *Low, *Catalog).Status == ELDCampCostStatus::EstimateUnavailable);
    FLDCampCostInput Overfull = Input;
    Overfull.CurrentHpP2 = Overfull.MaxHpP2 + 1;
    bGood &= Test.TestTrue(TEXT("An impossible HP pool is EstimateUnavailable"),
        LDOpponentPolicy::EstimateCampCost(Overfull, *Low, *Catalog).Status == ELDCampCostStatus::EstimateUnavailable);
    return bGood;
}

bool BaseFrame(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, FLDOpponentDecisionFrame& Out);

FLDOpponentActive Active(const TCHAR* Definition, uint8 Slot)
{
    FLDOpponentActive Out;
    Out.DefinitionId = Definition;
    Out.Slot = Slot;
    return Out;
}

// The slot's default crafted delivery as an own skill (LDProgression::DefaultDelivery).
FLDOpponentActive DefaultSkill(const FLDDemoContentSnapshot& Catalog, uint8 Slot)
{
    return Active(*LDProgression::DefaultDelivery(Catalog.Get(), Slot).ToString(), Slot);
}

// The camp cost counts the own skills and build (OwnOutput), the members' expected camp cards and the measured correction.
bool RunCampCostBuild(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    FLDProjectedAttributes L10;
    const auto* High = Monster(Test, *Catalog, TEXT("monster_guardian"));
    if (!ProjectLevel(Test, *Catalog, 10, L10) || !High) { return false; }
    FLDOpponentSelf Self;
    Self.Level = 10;
    Self.Attributes = L10;
    Self.HpP2 = Self.MaxHpP2 = L10.MaxHPP2;
    FString Error;
    FLDOwnOutput Bare, Skilled, Idle;
    bool bGood = Test.TestTrue(TEXT("A bare body's output resolves"), LDOpponentPolicy::OwnOutput(Self, *Catalog, High->ResistP2, Bare, Error))
        && Test.TestTrue(TEXT("Its basic deals damage"), Bare.PlainPerMs > 0 && Bare.TotalPerMs > 0);
    for (uint8 Slot = 0; Slot < 3; ++Slot) { Self.Actives.Add(DefaultSkill(*Catalog, Slot)); }
    bGood &= Test.TestTrue(TEXT("Skills resolve"), LDOpponentPolicy::OwnOutput(Self, *Catalog, High->ResistP2, Skilled, Error));
    bGood &= Test.TestEqual(TEXT("Skills leave the plain basic alone"), Skilled.PlainPerMs, Bare.PlainPerMs);
    bGood &= Test.TestTrue(FString::Printf(TEXT("Attacking skills add output (%f > %f)"), Skilled.TotalPerMs, Bare.TotalPerMs),
        Skilled.TotalPerMs > Bare.TotalPerMs && Skilled.ScaleBp() > Bare.ScaleBp());
    for (FLDOpponentActive& Skill : Self.Actives) { Skill.bNonAttack = true; }
    bGood &= Test.TestTrue(TEXT("Non-attack slots resolve"), LDOpponentPolicy::OwnOutput(Self, *Catalog, High->ResistP2, Idle, Error));
    bGood &= Test.TestEqual(TEXT("Non-attack slots add nothing"), Idle.TotalPerMs, Bare.TotalPerMs);

    FLDCampCostInput Ten;
    Ten.CurrentHpP2 = Ten.MaxHpP2 = L10.MaxHPP2;
    Ten.Attributes = L10;
    Ten.EngagementBudgetMs = Catalog->Get().Parameters.AI.EngagementBudgetMs;
    const auto Base = LDOpponentPolicy::EstimateCampCost(Ten, *High, *Catalog);
    FLDCampCostInput Fast = Ten;
    Fast.OutputScaleBp = Skilled.ScaleBp();
    const auto Faster = LDOpponentPolicy::EstimateCampCost(Fast, *High, *Catalog);
    bGood &= Test.TestTrue(TEXT("The build's output shortens the clear and the damage taken"), Base.Status == ELDCampCostStatus::Ok
        && Faster.Status == ELDCampCostStatus::Ok && Faster.ClearMs < Base.ClearMs && Faster.DamageTakenP2 <= Base.DamageTakenP2);

    FLDCampCostInput Reflect = Ten;
    Reflect.ReflectBp = 2500;
    const auto Reflected = LDOpponentPolicy::EstimateCampCost(Reflect, *High, *Catalog);
    bGood &= Test.TestTrue(TEXT("Reflection adds damage taken, not clear time"),
        Reflected.ClearMs == Base.ClearMs && Reflected.DamageTakenP2 > Base.DamageTakenP2);
    FLDCampCostInput Leech = Ten;
    Leech.LeechBp = 10000;
    const auto Leeched = LDOpponentPolicy::EstimateCampCost(Leech, *High, *Catalog);
    bGood &= Test.TestTrue(TEXT("Leech needs more hits"), Leeched.PlayerHits > Base.PlayerHits && Leeched.ClearMs > Base.ClearMs);
    FLDCampCostInput Stand = Ten;
    Stand.ExtraMsPerMember = 2000;
    const auto Stood = LDOpponentPolicy::EstimateCampCost(Stand, *High, *Catalog);
    bGood &= Test.TestEqual(TEXT("A last stand per member adds its duration per member"),
        Stood.ClearMs, Base.ClearMs + 2000 * int64(High->CountPerCamp));
    bGood &= Test.TestTrue(TEXT("Standing members keep retaliating"), Stood.DamageTakenP2 > Base.DamageTakenP2);
    FLDCampCostInput Haste = Ten;
    Haste.AttackSpeedBp = 10000;
    bGood &= Test.TestTrue(TEXT("Member attack speed adds retaliations"),
        LDOpponentPolicy::EstimateCampCost(Haste, *High, *Catalog).RetaliationHits > Base.RetaliationHits);

    const FLDCampCardExpectation None = LDOpponentPolicy::CampCardExpectation(Catalog->Get(), ELDDemoCampTier::Low, High->ResistP2);
    bGood &= Test.TestTrue(TEXT("A low camp draws no cards"), None.ReflectBp == 0 && None.LeechBp == 0 && None.ExtraMsPerMember == 0
        && None.AttackSpeedBp == 0 && None.ChaseResistPerStackBp == 0);
    if (LDCampGrowth::CardCount(Catalog->Get().Parameters, ELDDemoCampTier::Elite) > 0)
    {
        const FLDCampCardExpectation Elite =
            LDOpponentPolicy::CampCardExpectation(Catalog->Get(), ELDDemoCampTier::Elite, High->ResistP2);
        // Phase 2E 揍人续命 heals only a contender's third punch: a camp member's copy leeches nothing.
        bGood &= Test.TestTrue(TEXT("An elite camp expects reflection and a last stand, and no leech"),
            Elite.ReflectBp > 0 && Elite.LeechBp == 0 && Elite.ExtraMsPerMember > 0);
        FLDDemoContentDefinitions Whole = Catalog->Get();
        Whole.Parameters.CampThornsShareBp = 10000;
        const int64 Full = LDOpponentPolicy::CampCardExpectation(Whole, ELDDemoCampTier::Elite, High->ResistP2).ReflectBp;
        bGood &= Test.TestEqual(TEXT("Camp reflection is scaled by CAMP.ThornsShare"), Elite.ReflectBp,
            Full * Catalog->Get().Parameters.CampThornsShareBp / 10000);
    }

    FLDOpponentPolicyState State;
    bGood &= Test.TestEqual(TEXT("No observation keeps the analytic output"), LDOpponentPolicy::OutputCorrectionBp(State), int64(10000));
    State.OutputObservedP2 = State.OutputPredictedP2 = 60000;
    bGood &= Test.TestEqual(TEXT("A matching observation keeps it"), LDOpponentPolicy::OutputCorrectionBp(State), int64(10000));
    State.OutputObservedP2 = 1e9;
    State.OutputPredictedP2 = 0;
    bGood &= Test.TestEqual(TEXT("The correction stops at x2"), LDOpponentPolicy::OutputCorrectionBp(State), int64(20000));
    State.OutputObservedP2 = 0;
    State.OutputPredictedP2 = 1e9;
    bGood &= Test.TestEqual(TEXT("The correction stops at x0.5"), LDOpponentPolicy::OutputCorrectionBp(State), int64(5000));
    State.OutputObservedP2 = 30000;
    State.OutputPredictedP2 = 0;
    bGood &= Test.TestEqual(TEXT("The prior damps a short sample"), LDOpponentPolicy::OutputCorrectionBp(State), int64(20000));
    State.OutputObservedP2 = 0;
    State.OutputPredictedP2 = 30000;
    bGood &= Test.TestEqual(TEXT("The prior damps a short miss"), LDOpponentPolicy::OutputCorrectionBp(State), int64(5000));
    return bGood;
}

// The first passive (any card that is no build card) whose keys include one of Keys, or null.
const FLDDemoCardDefinition* PassiveWith(const FLDDemoContentSnapshot& Catalog, uint32 Keys, const FString& Except = FString())
{
    return Catalog.Get().Cards.FindByPredicate([Keys, &Except](const FLDDemoCardDefinition& Row)
        { return Row.Form != ELDCardForm::Build && (Row.VocabMask & Keys) != 0 && Row.Id != Except; });
}

// One stat row per stat in the stats' design order, with the given allocated points by stat id.
TArray<FLDOpponentStatPoints> StatRows(const FLDDemoContentSnapshot& Catalog, const TMap<FString, int32>& Points)
{
    TArray<FLDOpponentStatPoints> Out;
    for (const FLDDemoStatDefinition* Stat : Catalog.Get().StatsInDesignOrder())
    {
        FLDOpponentStatPoints Row;
        Row.StatId = Stat->Id;
        Row.Points = Points.FindRef(Stat->Id);
        Out.Add(Row);
    }
    return Out;
}

// An allocation (one count per stat in design order) by stat id.
TMap<FString, int32> ById(const FLDDemoContentSnapshot& Catalog, const TArray<uint8>& Counts)
{
    TMap<FString, int32> Out;
    const TArray<const FLDDemoStatDefinition*> Stats = Catalog.Get().StatsInDesignOrder();
    for (int32 Index = 0; Index < Stats.Num() && Index < Counts.Num(); ++Index)
    {
        if (Counts[Index] > 0) { Out.Add(Stats[Index]->Id, Counts[Index]); }
    }
    return Out;
}

bool SameCounts(const TMap<FString, int32>& Actual, const TMap<FString, int32>& Expected)
{
    if (Actual.Num() != Expected.Num()) { return false; }
    for (const auto& Pair : Expected) { if (Actual.FindRef(Pair.Key) != Pair.Value) { return false; } }
    return true;
}

bool RunChoiceOrder(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    FString Error;
    bool bGood = Test.TestFalse(TEXT("The default deliveries are crafted rows"),
        LDProgression::DefaultDelivery(C.Get(), 0).IsNone() || LDProgression::DefaultDelivery(C.Get(), 1).IsNone()
        || LDProgression::DefaultDelivery(C.Get(), 2).IsNone());

    // Points: the primary stat (the larger learned AD/AP damage coefficient) reaches its first, second and top milestone
    // tiers, then the secondary its first and second; installed cards' points count.
    const auto& Stats = C.Get().Stats;
    if (!Test.TestTrue(TEXT("The approved catalog has the five #198 stats"), Stats.Num() == 5)) { return false; }
    const FString Physique(TEXT("stat_physique")), Skin(TEXT("stat_thick_skin")), Strength(TEXT("stat_strength")),
        Brains(TEXT("stat_brains")), Agility(TEXT("stat_agility"));
    FLDOpponentSelf Spender;
    Spender.StatPoints = StatRows(C, {});
    Spender.UnspentPoints = 3;
    TArray<uint8> Counts;
    const FLDDemoMilestoneParameters& Tiers = C.Get().Parameters.Milestone;
    const int32 T1 = int32(Tiers.Tier1Points), T2 = int32(Tiers.Tier2Points), T3 = int32(Tiers.Tier3Points);
    bGood &= Test.TestTrue(TEXT("Without an AP active, pursue the basic-attack strength milestone"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && Counts.Num() == Stats.Num()
        && SameCounts(ById(C, Counts), {{Strength, 3}}));
    Spender.UnspentPoints = 1;
    bGood &= Test.TestTrue(TEXT("The primary stat receives the next point"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && Counts == TArray<uint8>({0, 0, 1, 0, 0}));
    Spender.StatPoints = StatRows(C, {{Strength, T1 - 1}});
    Spender.UnspentPoints = 2;
    bGood &= Test.TestTrue(TEXT("Past the first tier the primary goes on toward its second"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && SameCounts(ById(C, Counts), {{Strength, 2}}));
    Spender.StatPoints = StatRows(C, {{Strength, T2 - 1}});
    bGood &= Test.TestTrue(TEXT("At the primary's second tier physique takes its first tier before the primary's top tier"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && SameCounts(ById(C, Counts), {{Strength, 1}, {Physique, 1}}));
    Spender.StatPoints = StatRows(C, {{Strength, T2}, {Physique, T1}});
    bGood &= Test.TestTrue(TEXT("With physique's first tier held the primary goes on toward its top tier"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error) && SameCounts(ById(C, Counts), {{Strength, 2}}));
    Spender.StatPoints = StatRows(C, {{Strength, T3 - 1}, {Physique, T1}});
    bGood &= Test.TestTrue(TEXT("Once the primary's top tier is held the secondary takes its first tier"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error)
        && SameCounts(ById(C, Counts), {{Physique, 1}, {Strength, 1}}));
    // An installed card's stat point counts toward the tier: one fewer point reaches it.
    {
        // Every vocabulary the policy weighs a stat by (RelevantStats).
        const uint32 Weighted = (1u << uint32(ELDCardVocab::BasicHit)) | (1u << uint32(ELDCardVocab::Combo3))
            | (1u << uint32(ELDCardVocab::AttackSpeed)) | (1u << uint32(ELDCardVocab::Crit)) | (1u << uint32(ELDCardVocab::Dash))
            | (1u << uint32(ELDCardVocab::DashContact)) | (1u << uint32(ELDCardVocab::MoveSpeed)) | (1u << uint32(ELDCardVocab::Reaction))
            | (1u << uint32(ELDCardVocab::Element)) | (1u << uint32(ELDCardVocab::SkillCast)) | (1u << uint32(ELDCardVocab::MaxHP))
            | (1u << uint32(ELDCardVocab::Heal)) | (1u << uint32(ELDCardVocab::Shield)) | (1u << uint32(ELDCardVocab::Armor));
        const FLDDemoCardDefinition* Neutral = nullptr;
        for (const FLDDemoCardDefinition& Row : C.Get().Cards)
        {
            if (!Neutral && Row.Form != ELDCardForm::Build && Row.GetStat() == ELDDemoStatId::StatStrength && (Row.VocabMask & Weighted) == 0)
            { Neutral = &Row; }
        }
        if (Test.TestTrue(TEXT("The catalog has a strength card that weighs no stat"), Neutral != nullptr))
        {
            FLDOpponentSelf Carded = Spender;
            FLDOpponentCard& Copy = Carded.Cards.AddDefaulted_GetRef();
            Copy.Serial = 1;
            Copy.DefinitionId = Neutral->Id;
            Copy.TargetKind = ELDCardTargetKind::Body;
            Carded.StatPoints = StatRows(C, {{Strength, T3 - 2}, {Physique, T1}});
            bGood &= Test.TestTrue(TEXT("A strength card's point completes the top tier with one allocated point"),
                LDOpponentPolicy::AllocatePoints(Carded, C, Counts, Error)
                && SameCounts(ById(C, Counts), {{Physique, 1}, {Strength, 1}}));
        }
    }
    // A crafted skill whose composed terms scale with AP (its row, or one build card installed on it) pursues brains.
    {
        FLDOpponentSelf ApSelf;
        bool bFound = false;
        for (const FLDDemoAbilityDefinition& Row : C.Get().Abilities)
        {
            if (bFound) { continue; }
            const uint8 RowSlot = uint8(LDProgression::CraftedSlot(Row));
            for (const FLDDemoCardDefinition& Card : C.Get().Cards)
            {
                if (Card.Form != ELDCardForm::Build || !LDSkillCraft::Fits(Row.Target.Mode, Card)) { continue; }
                // Up to three copies of one AP card: the face's own skill power follows the build's lean, so the cards must lean.
                for (uint16 Copies = 1; Copies <= 3 && !bFound; ++Copies)
                {
                    FLDOpponentSelf Try;
                    Try.Actives = {Active(*Row.Id, RowSlot)};
                    for (uint16 Serial = 1; Serial <= Copies; ++Serial)
                    {
                        FLDOpponentCard& Copy = Try.Cards.AddDefaulted_GetRef();
                        Copy.Serial = Serial;
                        Copy.DefinitionId = Card.Id;
                        Copy.TargetKind = ELDCardTargetKind::Skill;
                        Copy.TargetActive = Row.Id;
                    }
                    FLDOpponentActiveTerms Terms;
                    if (!LDOpponentPolicy::EffectiveActive(Try, Try.Actives[0], C, Terms, Error)) { continue; }
                    int64 AP = 0, AD = 0;
                    for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects) { AP += Effect.APRatioBp; AD += Effect.ADRatioBp; }
                    for (const FLDDemoEffectDefinition& Effect : Row.Values.Effects)
                    { AP -= Effect.GetOp() == ELDDemoEffectOp::Damage ? Effect.APRatioBp : 0; }
                    if (AP > AD) { ApSelf = Try; bFound = true; }
                }
                if (bFound) { break; }
            }
        }
        if (Test.TestTrue(TEXT("The catalog composes a crafted skill that scales with AP"), bFound))
        {
            ApSelf.StatPoints = StatRows(C, {{Physique, 4}, {Skin, 3}, {Strength, 1}, {Agility, 7}});
            ApSelf.UnspentPoints = 4;
            bGood &= Test.TestTrue(TEXT("An AP-heavy crafted skill pursues the brains milestone first"),
                LDOpponentPolicy::AllocatePoints(ApSelf, C, Counts, Error) && ById(C, Counts).FindRef(Brains) == 4);
        }
    }
    // Agility is unblocked: WantsRespec never mistakenly refunds Agility points, and basic/speed/crit cards make Agility and
    // Strength the primary and secondary milestone stats instead of spreading evenly across four stats.
    {
        FLDOpponentSelf AgilityHolder;
        AgilityHolder.Actives = {DefaultSkill(C, 0)};
        AgilityHolder.StatPoints = StatRows(C, {{Agility, 7}, {Strength, 4}});
        FString RespecErr;
        bGood &= Test.TestFalse(TEXT("WantsRespec does not mistakenly refund StatAgility"),
            LDOpponentPolicy::WantsRespec(AgilityHolder, C, RespecErr));

        FLDOpponentSelf BasicArchetype;
        BasicArchetype.Actives = {DefaultSkill(C, 0)};
        // Two passives of the basic attack, attack speed or crit (the basic/speed archetype).
        const uint32 BasicKeys = (1u << uint32(ELDCardVocab::BasicHit)) | (1u << uint32(ELDCardVocab::Combo3))
            | (1u << uint32(ELDCardVocab::AttackSpeed)) | (1u << uint32(ELDCardVocab::Crit));
        const FLDDemoCardDefinition* BasicA = PassiveWith(C, BasicKeys);
        const FLDDemoCardDefinition* BasicB = BasicA ? PassiveWith(C, BasicKeys, BasicA->Id) : nullptr;
        if (!Test.TestTrue(TEXT("The catalog has two basic-attack passives"), BasicA && BasicB)) { return false; }
        FLDOpponentCard BasicOne;
        BasicOne.Serial = 1;
        BasicOne.DefinitionId = BasicA->Id;
        BasicOne.TargetKind = ELDCardTargetKind::Body;
        FLDOpponentCard BasicTwo = BasicOne;
        BasicTwo.Serial = 2;
        BasicTwo.DefinitionId = BasicB->Id;
        BasicArchetype.Cards = {BasicOne, BasicTwo};
        // B01 T04-04: a full workshop swaps its least fitting passive for a stored one that adds more (PassiveGain), and
        // never the other way round.
        {
            FLDOpponentSelf Probe;
            Probe.Actives = {DefaultSkill(C, 0)};
            Probe.CardCapacity = 1;
            const FLDDemoCardDefinition* Fits = nullptr;
            const FLDDemoCardDefinition* Misfit = nullptr;
            double Best = -1., Worst = TNumericLimits<double>::Max();
            for (const FLDDemoCardDefinition& Row : C.Get().Cards)
            {
                const double Gain = LDOpponentPolicy::PassiveGain(Probe, C, Row.Id);
                if (Row.Form == ELDCardForm::Build || Gain < 0.) { continue; }
                if (Gain > Best) { Best = Gain; Fits = &Row; }
                if (Gain < Worst) { Worst = Gain; Misfit = &Row; }
            }
            if (Best <= Worst) { Misfit = nullptr; }
            if (Test.TestTrue(TEXT("The catalog has a fitting and a misfit card for the swap"), Fits && Misfit))
            {
                FLDOpponentSelf Full = Probe;
                Full.CardCapacity = 1;
                FLDOpponentCard Installed;
                Installed.Serial = 1;
                Installed.DefinitionId = Misfit->Id;
                FLDCardTarget Place;
                LDOpponentPolicy::CardTarget(Probe, C, Misfit->Id, Place);
                Installed.TargetKind = Place.Kind;
                Installed.TargetActive = Place.Active.IsNone() ? FString() : Place.Active.ToString();
                FLDOpponentCard Stored;
                Stored.Serial = 2;
                Stored.DefinitionId = Fits->Id;
                Full.Cards = {Installed, Stored};
                uint16 Off = 0;
                bGood &= Test.TestTrue(TEXT("The misfit card comes off for the fitting one"),
                    LDOpponentPolicy::SelectCardSwap(Full, C, NAME_None, Off) && Off == 1);
                FLDOpponentSelf Freed = Full;
                Freed.Cards[0].TargetKind = ELDCardTargetKind::None;
                Freed.Cards[0].TargetActive.Reset();
                uint16 In = 0;
                FLDCardTarget InPlace;
                bGood &= Test.TestTrue(TEXT("and the fitting card takes the freed slot, not the one taken off"),
                    LDOpponentPolicy::SelectCardInstall(Freed, C, In, InPlace) && In == 2);
                Swap(Full.Cards[0].DefinitionId, Full.Cards[1].DefinitionId);
                bGood &= Test.TestFalse(TEXT("A fitting card is never swapped for a misfit"),
                    LDOpponentPolicy::SelectCardSwap(Full, C, NAME_None, Off));
            }
        }
        BasicArchetype.StatPoints = StatRows(C, {{Agility, T2}});
        BasicArchetype.UnspentPoints = 10;
        TArray<uint8> DualCounts;
        bGood &= Test.TestTrue(TEXT("With Agility at its second tier, the basic/AS archetype puts all 10 points into Strength"),
            LDOpponentPolicy::AllocatePoints(BasicArchetype, C, DualCounts, Error)
            && SameCounts(ById(C, DualCounts), {{Strength, 10}}));
        BasicArchetype.StatPoints = StatRows(C, {{Strength, T2}, {Physique, T1}});
        BasicArchetype.UnspentPoints = 10;
        bGood &= Test.TestTrue(TEXT("With its primary Strength at the second tier and physique at its first, the basic/AS archetype pushes Strength toward its third tier before Agility"),
            LDOpponentPolicy::AllocatePoints(BasicArchetype, C, DualCounts, Error)
            && SameCounts(ById(C, DualCounts), {{Strength, 10}}));

        // A crafted skill scales with skill power alone, so its spender pursues the Brains milestone.
        const FLDDemoAbilityDefinition* AdaptiveAb = C.Get().Abilities.FindByPredicate([](const FLDDemoAbilityDefinition& A)
        {
            return A.Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& E) { return E.APRatioBp > 0 && E.ADRatioBp == 0; });
        });
        if (AdaptiveAb)
        {
            FLDOpponentSelf AdaptiveSpender;
            AdaptiveSpender.Actives = {Active(*AdaptiveAb->Id, uint8(FMath::Max(LDProgression::CraftedSlot(*AdaptiveAb), 0)))};
            AdaptiveSpender.StatPoints = StatRows(C, {{Brains, 2}});
            AdaptiveSpender.UnspentPoints = 5;
            TArray<uint8> AdaptiveCounts;
            bGood &= Test.TestTrue(TEXT("A skill-power active recognizes existing Brains investment and focuses the Brains milestone"),
                LDOpponentPolicy::AllocatePoints(AdaptiveSpender, C, AdaptiveCounts, Error)
                && SameCounts(ById(C, AdaptiveCounts), {{Brains, 5}}));
        }
    }
    Spender.UnspentPoints = 0;
    bGood &= Test.TestFalse(TEXT("No unspent points: nothing to allocate"), LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error));
    Spender.UnspentPoints = 1;
    Swap(Spender.StatPoints[0], Spender.StatPoints[1]);
    bGood &= Test.TestFalse(TEXT("Stat rows out of design order are refused"), LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error));
    Spender.StatPoints.Pop();
    bGood &= Test.TestFalse(TEXT("Missing stat rows are refused"), LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error));

    // The delivery/allocate step follows the growth domain's gates (the same for people and AI): points at any time of a
    // running match, a delivery only in a rest or while dead.
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(Test, C, Frame)) { return false; }
    Frame.Self.Actives.Reset();
    Frame.Self.StatPoints = StatRows(C, {});
    Frame.Self.UnspentPoints = 2;
    FLDOpponentPolicyState State;
    FLDOpponentBuildIntent Intent;
    bGood &= Test.TestTrue(TEXT("Alive on the field: no delivery change, the points are allocated"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::AllocatePoints);
    Frame.Self.Phase = ELDLifePhase::Dead;
    bGood &= Test.TestTrue(TEXT("Dead: the delivery is placed too"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::SetDelivery);
    Frame.Self.Actives = {DefaultSkill(C, 0)};
    bGood &= Test.TestTrue(TEXT("Dead with the unlocked slots held: points are allocated"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::AllocatePoints
        && ById(C, Intent.PointCounts).FindRef(Agility) == 0 && Algo::Accumulate(Intent.PointCounts, 0) == 2);
    Frame.Self.Actives.Reset();
    Frame.Self.Phase = ELDLifePhase::Alive;
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    bGood &= Test.TestTrue(TEXT("The rest build window places deliveries as well"),
        LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent) && Intent.Kind == ELDOpponentBuildKind::SetDelivery);
    Frame.bBuildChangeInFlight = true;
    bGood &= Test.TestFalse(TEXT("One build request at a time"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent));
    Frame.bBuildChangeInFlight = false;
    Frame.Public.Phase = ELDMatchPhase::Results;
    bGood &= Test.TestFalse(TEXT("Closed phase: nothing"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent));
    return bGood;
}

bool RunCaptureUrgency(FAutomationTestBase& Test)
{
    FLDCaptureUrgencyInput Input;
    Input.NowMs = 100000;
    Input.DueAtMs = 110000;
    Input.PathCm = 3000.;
    Input.MoveSpeedCmPerSec.Numerator = 600;
    Input.MoveSpeedCmPerSec.Denominator = 1;
    Input.ReactionBudgetMs = 2000;
    bool bGood = Test.TestFalse(TEXT("5 s walk + 2 s budget leaves slack against 10 s"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.DueAtMs = 107000;
    bGood &= Test.TestTrue(TEXT("Exactly the walk plus budget is urgent"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.DueAtMs = 110000;
    Input.MoveBlockedUntilMs = 104000;
    bGood &= Test.TestTrue(TEXT("Remaining control time is part of the estimate"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.MoveBlockedUntilMs = 0;
    Input.MoveSpeedCmPerSec.Numerator = 0;
    bGood &= Test.TestTrue(TEXT("Zero speed is urgent without dividing by zero"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.MoveSpeedCmPerSec.Numerator = 600;
    Input.PathCm.Reset();
    bGood &= Test.TestTrue(TEXT("An unanswered path is conservatively urgent"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.bInside = true;
    Input.DueAtMs = 103000;
    bGood &= Test.TestFalse(TEXT("Inside the circle only the reaction budget counts"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    Input.DueAtMs = Input.NowMs;
    bGood &= Test.TestTrue(TEXT("A reached deadline is urgent"), LDOpponentPolicy::IsCaptureDefenseUrgent(Input));
    return bGood;
}

bool RunRetryBounds(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& AI = Catalog->Get().Parameters.AI;
    FLDOpponentRetryLedger Ledger;
    FLDOpponentRetryKey Key;
    Key.Category = ELDOpponentFailure::Path;
    Key.POI = TEXT("l1");
    bool bGood = Test.TestTrue(TEXT("A fresh key may be attempted"), Ledger.CanAttempt(Key, 1, 0));
    Ledger.RecordFailure(Key, 1, 0, AI);
    bGood &= Test.TestFalse(TEXT("First failure waits the initial backoff"), Ledger.CanAttempt(Key, 1, 249));
    bGood &= Test.TestTrue(TEXT("Initial backoff elapses"), Ledger.CanAttempt(Key, 1, 250));
    Ledger.RecordFailure(Key, 1, 250, AI);
    bGood &= Test.TestFalse(TEXT("Second failure doubles to the cap"), Ledger.CanAttempt(Key, 1, 749));
    bGood &= Test.TestTrue(TEXT("Capped backoff elapses"), Ledger.CanAttempt(Key, 1, 750));
    Ledger.RecordFailure(Key, 1, 750, AI);
    bGood &= Test.TestTrue(TEXT("The third attempt, counting the first, exhausts the key"),
        Ledger.IsSuppressed(Key, 1) && !Ledger.CanAttempt(Key, 1, MAX_int64));
    bGood &= Test.TestTrue(TEXT("A changed condition fingerprint lifts the suppression"), Ledger.CanAttempt(Key, 2, 750));
    FLDOpponentRetryKey Other = Key;
    Other.POI = TEXT("l2");
    Ledger.RecordFailure(Other, 1, 0, AI);
    Ledger.RecordSuccess(Other);
    bGood &= Test.TestTrue(TEXT("A final success clears the key"), Ledger.CanAttempt(Other, 1, 0));
    for (int32 Index = 0; Index < 4 * FLDOpponentRetryLedger::Capacity; ++Index)
    {
        FLDOpponentRetryKey Many;
        Many.Category = ELDOpponentFailure::Activation;
        Many.Target = FGuid(0xC0, 0, 0, uint32(Index + 1));
        Ledger.RecordFailure(Many, 1, Index, AI);
    }
    bGood &= Test.TestTrue(TEXT("Failure memory stays bounded in a long match"), Ledger.Num() <= FLDOpponentRetryLedger::Capacity);
    return bGood;
}

FLDOpponentPOI POI(const TCHAR* Id, ELDOpponentPOIKind Kind, double X, double Y, const TCHAR* MonsterId = TEXT(""),
    ELDDemoCampTier Tier = ELDDemoCampTier::Low)
{
    FLDOpponentPOI Out;
    Out.Id = Id;
    Out.Kind = Kind;
    Out.SurfaceId = TEXT("ground");
    Out.FootCm = FVector(X, Y, 0);
    Out.MonsterId = MonsterId;
    Out.Tier = Tier;
    return Out;
}

FLDOpponentUnit Unit(uint32 Handle, ELDOpponentUnitKind Kind, double X, double Y, const TCHAR* MonsterId = TEXT(""))
{
    FLDOpponentUnit Out;
    Out.Handle = FGuid(0xD0, 0, 0, Handle);
    Out.Epoch = 1;
    Out.Kind = Kind;
    Out.ContenderId = Kind == ELDOpponentUnitKind::Contender ? FGuid(0xE0, 0, 0, Handle) : FGuid();
    Out.MonsterId = MonsterId;
    Out.FootCm = FVector(X, Y, 0);
    Out.HpP2 = 50000;
    Out.MaxHpP2 = 62000;
    return Out;
}

bool BaseFrame(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, FLDOpponentDecisionFrame& Out)
{
    Out = {};
    Out.Generation = 7;
    Out.ViewRevision = 1;
    auto& Self = Out.Self;
    Self.ContenderId = FGuid(0xE0, 0, 0, 999);
    Self.Phase = ELDLifePhase::Alive;
    Self.Life = 1;
    if (!ProjectLevel(Test, Catalog, 1, Self.Attributes)) { return false; }
    Self.HpP2 = Self.MaxHpP2 = Self.Attributes.MaxHPP2;
    Self.MaxMomentumP2 = 10000;
    Self.MomentumP2 = 10000;
    Self.BuildRevision = 1;
    // The level's unlocked Q holds its default crafted delivery, so no frame starts with a delivery to place.
    Self.Actives = {DefaultSkill(Catalog, 0)};
    Out.Public.Phase = ELDMatchPhase::Development;
    Out.Public.NowMs = 10000;
    Out.POIs = {
        POI(TEXT("capture"), ELDOpponentPOIKind::Capture, 0, 3000),
        POI(TEXT("l1"), ELDOpponentPOIKind::Camp, 2000, 0, TEXT("monster_scavenger")),
        POI(TEXT("l2"), ELDOpponentPOIKind::Camp, 0, -2500, TEXT("monster_scavenger")),
        POI(TEXT("l3"), ELDOpponentPOIKind::Camp, -2000, -2000, TEXT("monster_scavenger")),
        POI(TEXT("h1"), ELDOpponentPOIKind::Camp, 1500, 1500, TEXT("monster_guardian"), ELDDemoCampTier::High),
        POI(TEXT("h2"), ELDOpponentPOIKind::Camp, -2500, 2500, TEXT("monster_guardian"), ELDDemoCampTier::High),
        POI(TEXT("s00"), ELDOpponentPOIKind::Spawn, 4000, 4000)};
    return true;
}

// The frame without its camps, so an errand's mechanics are checked without a camp paying more per second.
void WithoutCamps(FLDOpponentDecisionFrame& Frame)
{
    Frame.POIs.RemoveAll([](const FLDOpponentPOI& POI) { return POI.Kind == ELDOpponentPOIKind::Camp; });
}

// The final field over Base (App Spec §2.2): the open turf on the capture place (0, 3000) with radius 450, the delivery
// gate far west and no emblem out yet.
void FinalFrame(FLDOpponentDecisionFrame& Frame)
{
    Frame.Public.Phase = ELDMatchPhase::CaptureOpen;
    Frame.Public.Timeline.Stage = ELDMatchStage::FinalField;
    Frame.Public.TurfState = ELDCircleState::Empty;
    Frame.Public.TurfCentreCm = FVector(0, 3000, 0);
    Frame.Public.TurfRadiusCm = 450;
    Frame.Public.SprayMs = 8000;
    FLDDeliveryGateView Gate;
    Gate.CentreCm = FVector(-9000, 0, 0);
    Gate.RadiusCm = 250;
    Frame.Public.Gates = {Gate};
    Frame.POIs.RemoveAll([](const FLDOpponentPOI& Place) { return Place.Kind != ELDOpponentPOIKind::Capture; });
}

// A contender's public spray on the final turf, running since SinceMs.
FLDSprayView RunningSpray(const FGuid& Contender, int64 SinceMs)
{
    FLDSprayView Row;
    Row.Contender = Contender;
    Row.bRunning = true;
    Row.SinceMs = SinceMs;
    return Row;
}

// A crafted skill carrying a build card with Op: the first slot (Q, W, E) and delivery (Modes order) a build card with Op
// fits, as Self's only skill with that card installed and a ready source. False when the catalog composes none.
bool CraftedWithOp(const FLDDemoContentSnapshot& Catalog, ELDDemoEffectOp Op, std::initializer_list<ELDDemoTargetMode> Modes,
    FLDOpponentSelf& Self)
{
    for (uint8 Slot = 0; Slot < 3; ++Slot)
    {
        for (const ELDDemoTargetMode Mode : Modes)
        {
            const FName Row = LDProgression::CraftedRow(Catalog.Get(), Slot, Mode);
            if (Row.IsNone()) { continue; }
            const FLDDemoCardDefinition* Card = Catalog.Get().Cards.FindByPredicate([Mode, Op](const FLDDemoCardDefinition& Each)
            {
                return Each.Form == ELDCardForm::Build && LDSkillCraft::Fits(Mode, Each)
                    && Each.Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp() == Op; });
            });
            if (!Card) { continue; }
            Self.Actives = {Active(*Row.ToString(), Slot)};
            FLDOpponentCard Copy;
            Copy.Serial = 1;
            Copy.DefinitionId = Card->Id;
            Copy.TargetKind = ELDCardTargetKind::Skill;
            Copy.TargetActive = Row.ToString();
            Self.Cards = {Copy};
            FLDOpponentSource Source;
            Source.Slot = ELDOpponentSourceSlot(Slot);
            Source.DefinitionId = Row.ToString();
            Source.bReady = true;
            Self.Sources = {Source};
            return true;
        }
    }
    return false;
}

bool Expect(FAutomationTestBase& Test, const FString& Label, const FLDOpponentDecision& Decision, ELDOpponentMode Mode,
    ELDOpponentBodyKind Body, FName POIId = NAME_None)
{
    return Test.TestTrue(Label + FString::Printf(TEXT(" (mode %u reason %u body %u poi %s)"), uint8(Decision.Mode),
        uint8(Decision.Reason), uint8(Decision.Body.Kind), *Decision.Body.POI.ToString()),
        Decision.Mode == Mode && Decision.Body.Kind == Body && (POIId.IsNone() || Decision.Body.POI == POIId));
}

bool RunPriorities(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame) { return LDOpponentPolicyTestDecide(Frame, C); };

    auto Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::Lobby;
    auto Decision = Decide(Frame);
    bool bGood = Expect(Test, TEXT("Outside a running match nothing is proposed"), Decision, EMode::Stopped, EBody::None)
        && Test.TestTrue(TEXT("No build change outside a running match"), Decision.Build.Kind == ELDOpponentBuildKind::None);
    // #198: in a rest, build steps only, from the adapter's drawn time, while the rest build window is open.
    Frame = Base;
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A rest with nothing to build walks toward the camp it would farm"), Decision, EMode::Explore,
            EBody::MoveGround, TEXT("l1"))
        && Test.TestTrue(TEXT("Nor a build change with nothing to build"), Decision.Build.Kind == ELDOpponentBuildKind::None);
    Frame.Self.Actives.Reset();
    Frame.Self.OpeningPickAtMs = Frame.Public.NowMs + 1;
    Decision = Decide(Frame);
    bGood &= Test.TestTrue(TEXT("Before the drawn time no delivery is placed"), Decision.Build.Kind == ELDOpponentBuildKind::None);
    Frame.Public.NowMs += 1;
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("The opening build never moves"), Decision, EMode::Choose, EBody::None)
        && Test.TestTrue(TEXT("The empty Q takes a delivery"),
            Decision.Build.Kind == ELDOpponentBuildKind::SetDelivery && Decision.Build.Slot == 0);
    Frame.bBuildChangeInFlight = true;
    bGood &= Test.TestTrue(TEXT("An in-flight delivery is not resubmitted"),
        Decide(Frame).Build.Kind == ELDOpponentBuildKind::None);

    Frame = Base;
    Frame.Self.Phase = ELDLifePhase::Dead;
    Frame.Self.Actives.Reset();
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("Dead: no body intent"), Decision, EMode::DeadWaiting, EBody::None)
        && Test.TestTrue(TEXT("Dead: an empty slot still takes its delivery"), Decision.Build.Kind == ELDOpponentBuildKind::SetDelivery);
    Frame.bBuildChangeInFlight = true;
    bGood &= Test.TestTrue(TEXT("A delivery awaiting its receipt is not proposed again"),
        Decide(Frame).Build.Kind == ELDOpponentBuildKind::None);

    Decision = Decide(Base);
    bGood &= Expect(Test, TEXT("A bare start farms the nearest feasible low camp, not a high camp"), Decision,
        EMode::Farm, EBody::MoveGround, TEXT("l1"));
    auto Shuffled = Base;
    Algo::Reverse(Shuffled.POIs);
    bGood &= Expect(Test, TEXT("Public POI order does not change the decision"), Decide(Shuffled), EMode::Farm, EBody::MoveGround,
        TEXT("l1"));

    // A living field body never changes a delivery; it farms on.
    Frame = Base;
    Frame.Self.Actives.Reset();
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A living field body farms"), Decision, EMode::Farm, EBody::MoveGround, TEXT("l1"))
        && Test.TestTrue(TEXT("No delivery is placed in the field"), Decision.Build.Kind == ELDOpponentBuildKind::None);

    Frame = Base;
    Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A visible member of the chosen camp is attacked"), Decision, EMode::Farm, EBody::AttackUnit)
        && Test.TestTrue(TEXT("Attack uses the observer-local handle"), Decision.Body.Handle == Frame.Units[0].Handle);

    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A rival inside the approved acquisition radius is engaged first"), Decision, EMode::Engage,
        EBody::AttackUnit);
    Frame.Units[0].FootCm = FVector(1000, 0, 0);
    bGood &= Expect(Test, TEXT("A rival beyond the acquisition radius does not divert farming"), Decide(Frame), EMode::Farm,
        EBody::MoveGround, TEXT("l1"));
    Frame.Units[0].FootCm = FVector(300, 0, 0);
    Frame.Units[0].bProtected = true;
    bGood &= Expect(Test, TEXT("A protected rival is not targeted"), Decide(Frame), EMode::Farm, EBody::MoveGround, TEXT("l1"));

    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    Decision = Decide(Frame);
    const FLDOpponentPOI* Retreat = Frame.POIs.FindByPredicate([&](const FLDOpponentPOI& P) { return P.Id == Decision.Body.POI; });
    bGood &= Expect(Test, TEXT("Below the retreat line with a visible threat the AI disengages"), Decision, EMode::Disengage,
        EBody::MoveGround) && Test.TestTrue(TEXT("The retreat leads away from the threat"), Retreat && Retreat->FootCm.X < 0)
        && Test.TestTrue(TEXT("The retreat never targets the circle as ground"), Retreat && Retreat->Kind != ELDOpponentPOIKind::Capture);
    Frame.Units.Reset();
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("l1");
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("Recovering without threats stops investing and waits on regeneration"), Decision,
        EMode::Disengage, EBody::Stop) && Test.TestTrue(TEXT("Recovery reason"), Decision.Reason == ELDOpponentReason::Recover);

    {
        // A committed escape keeps its place while that still leads away, finishes its walk once the pursuer drops
        // out of sight, waits on arrival and moves on only when seen again.
        FLDOpponentPolicyState Escape;
        Frame = Base;
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        const auto First = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Units[0].FootCm = FVector(300, -100, 0);
        Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Frame.Order.Status = ELDOpponentOrderStatus::Active;
        Frame.Order.POI = First.Body.POI;
        const auto Fresh = Decide(Frame);
        const auto Kept = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Units.Reset();
        const auto Unseen = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Order.Status = ELDOpponentOrderStatus::Completed;
        const auto Arrived = LDOpponentPolicy::Decide(Frame, C, Escape);
        Frame.Self.FootCm = FVector(-2000, -2000, 0);
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, -1700, -2000)};
        const auto Again = LDOpponentPolicy::Decide(Frame, C, Escape);
        bGood &= Expect(Test, TEXT("The escape takes the widest lead beyond the pursuer's sight"), First, EMode::Disengage,
            EBody::MoveGround, TEXT("l3"));
        bGood &= Expect(Test, TEXT("A fresh ranking after the pursuer moved would prefer another place"), Fresh,
            EMode::Disengage, EBody::MoveGround, TEXT("h2"));
        bGood &= Expect(Test, TEXT("The committed escape keeps walking instead of re-ranking every decision"), Kept,
            EMode::Disengage, EBody::Keep, TEXT("l3"));
        bGood &= Expect(Test, TEXT("A pursuer dropping out of sight does not stop the escape"), Unseen, EMode::Disengage,
            EBody::Keep, TEXT("l3"));
        bGood &= Expect(Test, TEXT("Arrived and unseen, the body waits on regeneration"), Arrived, EMode::Disengage,
            EBody::None);
        bGood &= Expect(Test, TEXT("Seen again at the reached place, the escape moves on"), Again, EMode::Disengage,
            EBody::MoveGround, TEXT("h2"));
    }
    Frame = Base;
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("l1");
    bGood &= Expect(Test, TEXT("A still-valid order is kept, not re-sent"), Decide(Frame), EMode::Farm, EBody::Keep, TEXT("l1"));
    auto Explore = Base;
    Explore.POIs = {POI(TEXT("capture"), ELDOpponentPOIKind::Capture, 0, 3000), POI(TEXT("s00"), ELDOpponentPOIKind::Spawn, 4000, 4000)};
    bGood &= Expect(Test, TEXT("Exploring never walks onto the capture anchor, even when it is the nearest place"), Decide(Explore),
        EMode::Explore, EBody::MoveGround, TEXT("s00"));
    Frame.Order.Kind = ELDOpponentOrderKind::Action;
    bGood &= Expect(Test, TEXT("A live accepted action is never cancelled by a new body intent"), Decide(Frame), EMode::Farm,
        EBody::Keep);
    Frame.Order.Kind = ELDOpponentOrderKind::AttackUnit;
    Frame.Order.Handle = FGuid(0xD0, 0, 0, 77);
    Frame.Order.Epoch = 1;
    Frame.Order.POI = NAME_None;
    bGood &= Expect(Test, TEXT("A target missing from the authorized frame is never re-attacked"), Decide(Frame), EMode::Farm,
        EBody::MoveGround, TEXT("l1"));

    Frame = Base;
    const FName BoltRow = LDProgression::CraftedRow(C.Get(), 2, ELDDemoTargetMode::DirectionProjectile);
    Frame.Self.Actives = {Active(*BoltRow.ToString(), 2)};
    FLDOpponentSource Bolt;
    Bolt.Slot = ELDOpponentSourceSlot::E;
    Bolt.DefinitionId = BoltRow.ToString();
    Bolt.bReady = true;
    Frame.Self.Sources = {Bolt};
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A ready damaging crafted projectile is released at a visible target in range"), Decision, EMode::Engage,
        EBody::Activate) && Test.TestTrue(TEXT("Direction toward the visible target"),
            Decision.Body.Source == ELDOpponentSourceSlot::E && Decision.Body.TargetMode == ELDDemoTargetMode::DirectionProjectile
            && Decision.Body.Direction.Equals(FVector(1, 0, 0), 1.e-6));
    Frame.Self.Sources[0].bReady = false;
    bGood &= Expect(Test, TEXT("Without authority readiness the basic attack order continues"), Decide(Frame), EMode::Engage,
        EBody::AttackUnit);

    // Lead aim: two sightings 250 ms apart show the target walking +Y at the base move speed; the flight then goes where the
    // target will be and meets it (projectile radius plus body radius), where an aim at its foot would trail it.
    {
        const FLDDemoAbilityDefinition* BoltAbility = nullptr;
        FString Error;
        if (!Test.TestTrue(TEXT("The crafted E flight is in the catalog"), C.FindAbility(BoltRow.ToString(), BoltAbility, Error) && BoltAbility))
        { return false; }
        const double Speed = LDCombatSourceRules::FlightSpeedCmPerSec(BoltAbility->Target, BoltAbility->Values);
        const double Walk = double(C.Get().Parameters.MoveSpeedCmPerSec.Base.Numerator) / double(FMath::Max<int64>(C.Get().Parameters.MoveSpeedCmPerSec.Base.Denominator, 1));
        const double Reach = double(BoltAbility->Target.RangeCm.Numerator) / double(FMath::Max<int64>(BoltAbility->Target.RangeCm.Denominator, 1));
        const double Tolerance = double(BoltAbility->Target.ProjectileRadiusCm.Numerator) / double(FMath::Max<int64>(BoltAbility->Target.ProjectileRadiusCm.Denominator, 1))
            + double(C.Get().Parameters.CollisionRadiusCm.Numerator) / double(FMath::Max<int64>(C.Get().Parameters.CollisionRadiusCm.Denominator, 1));
        // Inside the acquire radius (twice the basic reach) so the rival is engaged.
        const double X = FMath::Min(Reach - 100., 480.);
        Frame = Base;
        Frame.Self.Actives = {Active(*BoltRow.ToString(), 2)};
        Frame.Self.Sources = {Bolt};
        FLDOpponentPolicyState Seen;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, X, 0)};
        LDOpponentPolicy::Decide(Frame, C, Seen);
        Frame.Public.NowMs += 250;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, X, Walk * .25)};
        const FLDOpponentDecision Led = LDOpponentPolicy::Decide(Frame, C, Seen);
        const FLDOpponentDecision Plain = Decide(Frame);
        bGood &= Test.TestTrue(TEXT("The sightings show the walk"),
            LDOpponentPolicy::SightedVelocity(Seen, Frame.Units[0]).Equals(FVector(0, Walk, 0), 1.e-3));
        // The closest the flight (leaving after the windup) comes to the walking target's centre within its reach.
        const auto Closest = [&](const FVector& Direction)
        {
            double Best = TNumericLimits<double>::Max();
            for (double T = 0.; T <= double(BoltAbility->WindupMs) / 1000. + Reach / Speed; T += .001)
            {
                const double Flown = FMath::Max(0., T - double(BoltAbility->WindupMs) / 1000.) * Speed;
                if (Flown <= 0.) { continue; }
                Best = FMath::Min(Best, FVector::Dist2D(Direction * Flown, FVector(X, Walk * (.25 + T), 0)));
            }
            return Best;
        };
        bGood &= Test.TestTrue(TEXT("Both release the flight"), Led.Body.Kind == EBody::Activate && Plain.Body.Kind == EBody::Activate
            && Led.Body.TargetMode == ELDDemoTargetMode::DirectionProjectile);
        bGood &= Test.TestTrue(TEXT("The lead aims ahead of the walking target"), Led.Body.Direction.Y > Plain.Body.Direction.Y + 1.e-3);
        bGood &= Test.TestTrue(FString::Printf(TEXT("The led flight meets the target (closest %.1f cm, tolerance %.1f cm)"),
            Closest(Led.Body.Direction), Tolerance), Closest(Led.Body.Direction) <= Tolerance);
        bGood &= Test.TestTrue(TEXT("and passes closer than an aim at its foot"), Closest(Led.Body.Direction) < Closest(Plain.Body.Direction));
        Frame.Units[0].Epoch = 2;
        bGood &= Test.TestTrue(TEXT("A new visibility interval forgets the earlier sighting"),
            (LDOpponentPolicy::ObserveMotion(Frame, Seen), LDOpponentPolicy::SightedVelocity(Seen, Frame.Units[0]).IsNearlyZero()));
        // At the edge of its reach a sprinting target (400 cm/s) slips an aim at its foot; the lead point still meets it.
        const FVector Far(Reach - 40., 0, 0), Sprint(0, 400, 0);
        const FVector Point = LDOpponentPolicy::LeadPoint(FVector::ZeroVector, Far, Sprint, BoltAbility->WindupMs, Speed);
        const auto Meets = [&](const FVector& Direction)
        {
            double Best = TNumericLimits<double>::Max();
            for (double T = double(BoltAbility->WindupMs) / 1000.; T <= double(BoltAbility->WindupMs) / 1000. + Reach / Speed; T += .001)
            { Best = FMath::Min(Best, FVector::Dist2D(Direction * (T - double(BoltAbility->WindupMs) / 1000.) * Speed, Far + Sprint * T)); }
            return Best;
        };
        bGood &= Test.TestTrue(TEXT("A sprinting target at the reach's edge: the lead meets it, the foot aim misses"),
            Meets(Point.GetSafeNormal2D()) <= Tolerance && Meets(Far.GetSafeNormal2D()) > Tolerance);
    }

    FLDOpponentPolicyState State;
    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    LDOpponentPolicy::Decide(Frame, C, State);
    Frame.Public.NowMs += Catalog->Get().Parameters.AI.EngagementBudgetMs + 1;
    bGood &= Expect(Test, TEXT("An engagement past its budget is abandoned, not reset by new frames"),
        LDOpponentPolicy::Decide(Frame, C, State), EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame.Generation = 8;
    bGood &= Expect(Test, TEXT("A new match starts from clean strategy state"), LDOpponentPolicy::Decide(Frame, C, State),
        EMode::Engage, EBody::AttackUnit);
    return bGood;
}

bool RunPickFights(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame) { return LDOpponentPolicyTestDecide(Frame, C); };
    const int64 SelfHp = Base.Self.HpP2;

    auto Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Frame.Units[0].HpP2 = SelfHp + 1;
    Frame.Units[0].MaxHpP2 = Frame.Self.MaxHpP2 - 1;
    bool bGood = Expect(Test, TEXT("A rival with more health now but a smaller pool is neither fought nor fled"), Decide(Frame),
        EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame.Units[0].MaxHpP2 = Frame.Self.MaxHpP2 * 2;
    Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2.GetValue() * 9 / 10;
    auto Decision = Decide(Frame);
    bGood &= Expect(Test, TEXT("A rival stronger on both health bars is stepped away from"), Decision, EMode::Disengage,
        EBody::MoveGround) && Test.TestTrue(TEXT("Avoid reason"), Decision.Reason == ELDOpponentReason::AvoidStronger);
    // Review1-C 围猎: the same pool at most AI.OpenWeakTargetHPRatio (70%) of its health, the trending leader, or a rival
    // already fighting a third contender is no stronger rival to flee. Review1-D: only for a body not itself at a
    // disadvantage (a rival pool at most AI.ArenaOutmatchMaxHPRatio 1.6x of the own, own health at least AI.ResumeFarmHPRatio).
    {
        auto Soft = Frame;
        Soft.Units[0].MaxHpP2 = Soft.Self.MaxHpP2 * 3 / 2;
        Soft.Units[0].HpP2 = Soft.Units[0].MaxHpP2.GetValue() * 9 / 10;
        bGood &= Test.TestTrue(TEXT("A rival 1.5x the pool and stronger on both bars is stepped away from"),
            Decide(Soft).Reason == ELDOpponentReason::AvoidStronger);
        auto Worn = Soft;
        Worn.Units[0].HpP2 = Worn.Units[0].MaxHpP2.GetValue() * 69 / 100;
        bGood &= Test.TestTrue(TEXT("A bigger pool at 69% of its health is not fled"), Worn.Units[0].HpP2.GetValue() > SelfHp
            && Decide(Worn).Reason != ELDOpponentReason::AvoidStronger);
        auto Leader = Soft;
        Leader.Public.Leader = Leader.Units[0].ContenderId;
        Leader.Public.LeaderLevel = 6;
        bGood &= Test.TestTrue(TEXT("The trending leader is not fled"), Decide(Leader).Reason != ELDOpponentReason::AvoidStronger);
        auto Brawl = Soft;
        Brawl.Units.Add(Unit(3, ELDOpponentUnitKind::Contender, 400, 150));
        bGood &= Test.TestTrue(TEXT("A rival fighting a third contender is not fled"), Decide(Brawl).Reason != ELDOpponentReason::AvoidStronger);
        // Review1-D regression: a weak body still flees them all (the brawl's third contender is weaker than the own body and
        // would draw a healthy one into a fight of its own, so it is only checked under the resume line).
        for (auto* Case : {&Worn, &Leader})
        {
            auto Outmatched = *Case;
            Outmatched.Units[0].MaxHpP2 = Outmatched.Self.MaxHpP2 * 2;
            Outmatched.Units[0].HpP2 = FMath::Max<int64>(Outmatched.Units[0].HpP2.GetValue(), SelfHp + 1);
            bGood &= Test.TestTrue(TEXT("A rival above 1.6x the own pool is fled even when soft"),
                Decide(Outmatched).Reason == ELDOpponentReason::AvoidStronger);
        }
        for (auto* Case : {&Worn, &Leader, &Brawl})
        {
            auto Hurt = *Case;
            Hurt.Self.HpP2 = Hurt.Self.MaxHpP2 * (C.Get().Parameters.AI.ResumeFarmHPBp - 100) / 10000;
            bGood &= Test.TestTrue(TEXT("Under the resume line a soft rival stronger on both bars is fled"),
                Decide(Hurt).Reason == ELDOpponentReason::AvoidStronger);
        }
    }
    Frame.Units[0].FootCm = FVector(1000, 0, 0);
    bGood &= Expect(Test, TEXT("A stronger rival beyond the acquisition radius does not divert farming"), Decide(Frame),
        EMode::Farm, EBody::MoveGround, TEXT("l1"));

    Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    Frame.Units[0].HpP2 = SelfHp / 4;
    bGood &= Expect(Test, TEXT("A weaker rival is engaged"), Decide(Frame), EMode::Engage, EBody::AttackUnit);
    const int64 ResumeBp = C.Get().Parameters.AI.ResumeFarmHPBp;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 * (ResumeBp - 1) / 10000;
    Frame.Units[0].HpP2 = 1;
    bGood &= Expect(Test, TEXT("Below the resume line no new fight is opened"), Decide(Frame), EMode::Farm, EBody::MoveGround,
        TEXT("l1"));
    return bGood;
}

bool RunCampValue(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(Test, C, Frame) || !ProjectLevel(Test, C, 10, Frame.Self.Attributes)) { return false; }
    Frame.Self.Level = 10;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 = Frame.Self.Attributes.MaxHPP2;
    FLDOpponentPolicyState State;
    bool bGood = Expect(Test, TEXT("A grown body takes the high camp worth more XP per second over a nearer low camp"),
        LDOpponentPolicy::Decide(Frame, C, State), EMode::Farm, EBody::MoveGround, TEXT("h1"));
    Frame.Self.Level = 1;
    State = {};
    bGood &= Expect(Test, TEXT("Without a level gained the high camps stay closed"), LDOpponentPolicy::Decide(Frame, C, State),
        EMode::Farm, EBody::MoveGround, TEXT("l1"));
    return bGood;
}

FLDDemoWorldAnchor Anchor(const TCHAR* Id, ELDDemoWorldAnchorKind Kind, int64 X, int64 Y, int32 Members = 0)
{
    FLDDemoWorldAnchor Out;
    Out.Id = Id;
    Out.Kind = Kind;
    Out.SurfaceId = TEXT("ground");
    Out.PositionCm.X.Numerator = X;
    Out.PositionCm.Y.Numerator = Y;
    for (int32 Index = 0; Index < Members; ++Index)
    {
        FLDDemoWorldMemberHome Home;
        Home.Id = FString::Printf(TEXT("%s_m%d"), Id, Index);
        Home.PositionCm.X.Numerator = X + 100 * Index;
        Home.PositionCm.Y.Numerator = Y;
        Out.Members.Add(MoveTemp(Home));
    }
    return Out;
}

FLDObservedUnitView ObservedContender(uint32 Handle, double X, uint8 Status)
{
    FLDObservedUnitView Out;
    Out.Handle = FGuid(0xF0, 0, 0, Handle);
    Out.ObservationEpoch = 1;
    Out.StateRevision = 1;
    Out.AuthorizedFieldMask = LDObservation::ContenderFields;
    Out.Kind = ELDObservedUnitKind::Contender;
    Out.FeetCm = FVector(X, 0, 0);
    Out.ContenderId = FGuid(0xF1, 0, 0, Handle);
    Out.Level = 3;
    Out.Health.CurrentP2 = 50000;
    Out.Health.MaxP2 = 62000;
    Out.MomentumBar = 90;
    if (Status)
    {
        FLDObservedStatus Protection;
        Protection.StatusId = Status;
        Protection.ExpiresAtServerMs = 5000;
        Out.Statuses.Add(Protection);
    }
    return Out;
}

FLDObservedUnitView ObservedMember(uint32 Handle, uint8 Creature, bool bReturning)
{
    FLDObservedUnitView Out;
    Out.Handle = FGuid(0xF0, 0, 0, Handle);
    Out.ObservationEpoch = 2;
    Out.StateRevision = 1;
    Out.AuthorizedFieldMask = LDObservation::CampFields;
    Out.Kind = ELDObservedUnitKind::CampMember;
    Out.FeetCm = FVector(2000, 0, 0);
    Out.CreatureId = Creature;
    Out.Health.CurrentP2 = Out.Health.MaxP2 = 42000;
    if (bReturning)
    {
        FLDObservedStatus Returning;
        Returning.StatusId = uint8(ELDDemoStatusId::CampReturning);
        Out.Statuses.Add(Returning);
    }
    return Out;
}

bool RunProjections(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    FString Error;

    // The approved ids, at synthetic positions: every camp of the catalog, one spawn, three airdrops, two dorms.
    const auto& Refs = C.Get().World;
    FLDDemoWorldGeometry World;
    World.Anchors = {Anchor(*Refs.CaptureId, ELDDemoWorldAnchorKind::Capture, 0, 3000),
        Anchor(*Refs.SpawnIds[0], ELDDemoWorldAnchorKind::Spawn, 10, 20),
        Anchor(TEXT("airdrop_ne"), ELDDemoWorldAnchorKind::Airdrop, 1940, 2670),
        Anchor(TEXT("airdrop_nw"), ELDDemoWorldAnchorKind::Airdrop, -1940, 2670),
        Anchor(TEXT("airdrop_s"), ELDDemoWorldAnchorKind::Airdrop, 0, -3300),
        // D26: Boss patrol points are not places a body goes; the projection leaves them out.
        Anchor(TEXT("boss_patrol_1"), ELDDemoWorldAnchorKind::BossWaypoint, 2400, 2400),
        Anchor(TEXT("rest_spawn_0"), ELDDemoWorldAnchorKind::RestSpawn, 6500, -500),
        Anchor(TEXT("rest_service_1"), ELDDemoWorldAnchorKind::RestService, 6700, 700),
        Anchor(TEXT("dorm_nw"), ELDDemoWorldAnchorKind::Dorm, -4400, 4400), Anchor(TEXT("dorm_se"), ELDDemoWorldAnchorKind::Dorm, 4400, -4400)};
    FString HighId, LowId, EliteId, AncientId, MidId, UpperId;
    for (int32 Index = 0; Index < C.Get().Camps.Num(); ++Index)
    {
        const FLDDemoCampPlacement& Camp = C.Get().Camps[Index];
        const auto* Definition=Monster(Test,C,*Camp.MonsterId);
        if(!Definition){return false;}
        FString& Seen = Definition->Tier==ELDDemoCampTier::Low ? LowId : Definition->Tier==ELDDemoCampTier::Elite ? EliteId
            : Definition->Tier==ELDDemoCampTier::Ancient ? AncientId : Definition->Tier==ELDDemoCampTier::Mid ? MidId
            : Definition->Tier==ELDDemoCampTier::Upper ? UpperId : HighId;
        if (Seen.IsEmpty()) { Seen = Camp.AnchorId; }
        World.Anchors.Add(Anchor(*Camp.AnchorId, ELDDemoWorldAnchorKind::Camp, 300 * Index, -2000, int32(Definition->CountPerCamp)));
    }
    TArray<FLDOpponentPOI> POIs;
    const bool bReadPOIs = LDOpponentFrame::ReadPublicPOIs(World, C, POIs, Error);
    bool bGood = Test.TestTrue(TEXT("Approved anchors and the camp roster form the public places: ") + Error, bReadPOIs);
    bGood &= Test.TestEqual(TEXT("The public projection has the camps, flagpole, spawn and three drops"),
        POIs.Num(), C.Get().Camps.Num() + 5);
    bGood &= Test.TestFalse(TEXT("Rest-only anchors never become field destinations"), POIs.ContainsByPredicate(
        [](const FLDOpponentPOI& P) { return P.Id == TEXT("rest_spawn_0") || P.Id == TEXT("rest_service_1"); }));
    const auto* DropPOI = POIs.FindByPredicate([](const FLDOpponentPOI& P) { return P.Id == TEXT("airdrop_s"); });
    bGood &= Test.TestTrue(TEXT("D26: each airdrop point is a public place"),
        DropPOI && DropPOI->Kind == ELDOpponentPOIKind::Airdrop && DropPOI->FootCm.Equals(FVector(0, -3300, 0)));
    bGood &= Test.TestFalse(TEXT("Both retired dorms are omitted from the public recovery targets"), POIs.ContainsByPredicate(
        [](const FLDOpponentPOI& P) { return P.Id == TEXT("dorm_nw") || P.Id == TEXT("dorm_se"); }));
    const auto* High = POIs.FindByPredicate([&HighId](const FLDOpponentPOI& P) { return P.Id == FName(*HighId); });
    const auto* Low = POIs.FindByPredicate([&LowId](const FLDOpponentPOI& P) { return P.Id == FName(*LowId); });
    const auto* Elite = POIs.FindByPredicate([&EliteId](const FLDOpponentPOI& P) { return P.Id == FName(*EliteId); });
    const auto* Ancient=POIs.FindByPredicate([&AncientId](const FLDOpponentPOI& P){return P.Id==FName(*AncientId);});
    const auto* Mid=POIs.FindByPredicate([&MidId](const FLDOpponentPOI& P){return P.Id==FName(*MidId);});
    const auto* Upper=POIs.FindByPredicate([&UpperId](const FLDOpponentPOI& P){return P.Id==FName(*UpperId);});
    const auto* Spawn = POIs.FindByPredicate([&Refs](const FLDOpponentPOI& P) { return P.Id == FName(*Refs.SpawnIds[0]); });
    bGood &= Test.TestTrue(TEXT("Camp tier and creature come from the public catalog"),
        High && High->Kind == ELDOpponentPOIKind::Camp && High->Tier == ELDDemoCampTier::High && High->MonsterId == TEXT("monster_guardian")
        && Low && Low->Tier == ELDDemoCampTier::Low && Low->MonsterId == TEXT("monster_scavenger")
        && Elite && Elite->Tier == ELDDemoCampTier::Elite && Elite->MonsterId == TEXT("monster_advisor")
        && Ancient && Ancient->Tier==ELDDemoCampTier::Ancient && Ancient->MonsterId==TEXT("monster_director")
        && Mid && Mid->Tier==ELDDemoCampTier::Mid && Mid->MonsterId==TEXT("monster_rider")
        && Upper && Upper->Tier==ELDDemoCampTier::Upper && Upper->MonsterId==TEXT("monster_cook")
        && Spawn && Spawn->Kind == ELDOpponentPOIKind::Spawn && Spawn->FootCm.Equals(FVector(10, 20, 0)) && Spawn->SurfaceId == TEXT("ground"));
    const auto Without = [&World](ELDDemoWorldAnchorKind Kind, int32 Count)
    {
        auto Out = World;
        for (int32 Index = Out.Anchors.Num() - 1; Index >= 0 && Count > 0; --Index)
        {
            if (Out.Anchors[Index].Kind == Kind) { Out.Anchors.RemoveAt(Index); --Count; }
        }
        return Out;
    };
    bGood &= Test.TestTrue(TEXT("An authored world without dorms is accepted"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Dorm, 2), C, POIs, Error));
    bGood &= Test.TestTrue(TEXT("A world without fallback airdrop anchors still resolves"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Airdrop, 3), C, POIs, Error));
    // The classic map plays on its own scene's geometry: a scene layout with every approved camp. Only the brawl arena has none.
    auto ClassicScene = World;
    ClassicScene.bSceneLayout = true;
    bGood &= Test.TestTrue(TEXT("The classic scene layout keeps its camps"), LDOpponentFrame::ReadPublicPOIs(ClassicScene, C, POIs, Error)
        && POIs.FilterByPredicate([](const FLDOpponentPOI& P) { return P.Kind == ELDOpponentPOIKind::Camp; }).Num() == C.Get().Camps.Num());
    auto Arena = Without(ELDDemoWorldAnchorKind::Camp, MAX_int32);
    Arena.bSceneLayout = true;
    bGood &= Test.TestFalse(TEXT("A classic scene without camps is refused"), LDOpponentFrame::ReadPublicPOIs(Arena, C, POIs, Error));
    Arena.MapId = LDDemoEntry::BrawlWorldId;
    bGood &= Test.TestTrue(TEXT("The brawl arena has no camps"), LDOpponentFrame::ReadPublicPOIs(Arena, C, POIs, Error));
    auto Unplaced = World;
    Unplaced.Anchors.Add(Anchor(TEXT("x9"), ELDDemoWorldAnchorKind::Camp, 0, 0, 2));
    bGood &= Test.TestFalse(TEXT("A camp anchor outside the approved roster is refused"), LDOpponentFrame::ReadPublicPOIs(Unplaced, C, POIs, Error));
    bGood &= Test.TestFalse(TEXT("A world missing an approved camp is refused"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Camp, 1), C, POIs, Error));
    bGood &= Test.TestFalse(TEXT("A world without its capture place is refused"),
        LDOpponentFrame::ReadPublicPOIs(Without(ELDDemoWorldAnchorKind::Capture, 1), C, POIs, Error));
    auto Unknown = World;
    Unknown.Anchors.Add(Anchor(TEXT("s99"), ELDDemoWorldAnchorKind::Spawn, 0, 0));
    bGood &= Test.TestFalse(TEXT("An unapproved public anchor is refused"), LDOpponentFrame::ReadPublicPOIs(Unknown, C, POIs, Error));
    auto Duplicate = World;
    Duplicate.Anchors.Add(Anchor(*Refs.SpawnIds[0], ELDDemoWorldAnchorKind::Spawn, 0, 0));
    bGood &= Test.TestFalse(TEXT("Duplicate public ids are refused"), LDOpponentFrame::ReadPublicPOIs(Duplicate, C, POIs, Error));

    FLDWorldView View;
    View.Schema = LDObservation::Schema;
    View.MatchGeneration = 7;
    View.Generation = 1;
    View.Revision = 1;
    View.WorldMapId = TEXT("demo_world");
    View.WorldLayoutRevision = 1;
    View.WorldGeometryRevision = 1;
    View.SampledAtServerSec = 1.;
    View.Footprint.SourceStatus = ELDObservationSource::ActiveBody;
    View.Footprint.RadiusCm = 1400;
    View.Footprint.CurrentBits.SetNumZeroed(LDObservation::CoverageBytes);
    View.Units = {ObservedContender(1, 100, uint8(ELDDemoStatusId::RespawnProtection)),
        ObservedMember(2, uint8(ELDDemoMonsterId::MonsterGuardian), true)};
    TArray<FLDOpponentUnit> Units;
    bGood &= Test.TestTrue(TEXT("A valid authorized frame maps: ") + Error,
        LDOpponentFrame::ReadObservedUnits(View, 7, C, Units, Error) && Units.Num() == 2);
    if (Units.Num() == 2)
    {
        bGood &= Test.TestTrue(TEXT("Contender identity, health and protection"),
            Units[0].Kind == ELDOpponentUnitKind::Contender && Units[0].ContenderId == View.Units[0].ContenderId
            && Units[0].Handle == View.Units[0].Handle && Units[0].HpP2.Get(0) == 50000 && Units[0].bProtected && !Units[0].bReturning);
        bGood &= Test.TestTrue(TEXT("Camp member creature and the public Returning cue"),
            Units[1].Kind == ELDOpponentUnitKind::CampMember && Units[1].MonsterId == TEXT("monster_guardian")
            && Units[1].Epoch == 2 && Units[1].bReturning && !Units[1].bProtected && Units[1].MaxHpP2.Get(0) == 42000);
    }
    bGood &= Test.TestFalse(TEXT("A frame of another match is refused"), LDOpponentFrame::ReadObservedUnits(View, 8, C, Units, Error));
    auto Malformed = View;
    Malformed.Schema = 0;
    bGood &= Test.TestFalse(TEXT("A malformed frame is refused, never read as empty"),
        LDOpponentFrame::ReadObservedUnits(Malformed, 7, C, Units, Error) || Units.Num() != 0);

    FLDProgressionView Progression;
    Progression.bValid = true;
    Progression.Generation = 7;
    Progression.Level = 3;
    Progression.BuildRevision = 9;
    Progression.UnspentPoints = 4;
    FLDActiveSlotView Bolt;
    Bolt.DefinitionId = TEXT("craft_q_targeted");
    Bolt.Slot = 0;
    Progression.Actives = {Bolt};
    for (const auto& Stat : C.Get().Stats)
    {
        FLDStatPointsView Row;
        Row.StatId = FName(*Stat.Id);
        Row.Points = Stat.Id == TEXT("stat_strength") ? 2 : 0;
        Progression.StatPoints.Add(Row);
    }
    FLDOpponentSelf Self;
    const auto Expected = LDAttributeProjection::Project(FLDAttributeBuildValues(3,
        {FLDStatPointsValue(TEXT("stat_strength"), 2)}), C);
    bGood &= Test.TestTrue(TEXT("Own build maps through the shared attribute projection: ") + Error,
        Expected.IsSuccess() && LDOpponentFrame::ReadOwnBuild(Progression, TArray<FLDDemoStatBonus>(), C, Self, Error)
        && Self.Attributes.ADP2 == Expected.Value->Final.ADP2 && Self.Attributes.ResistP2 == Expected.Value->Final.ResistP2
        && Self.Attributes.AttackSpeed.Numerator * Expected.Value->Final.AttackSpeed.Denominator
            == Expected.Value->Final.AttackSpeed.Numerator * Self.Attributes.AttackSpeed.Denominator
        && Self.BuildRevision == 9 && Self.Level == 3 && Self.UnspentPoints == 4
        && Self.Actives.Num() == 1 && Self.Actives[0].Slot == 0 && Self.StatPoints.Num() == C.Get().Stats.Num());
    {
        // A read reuses the projection of the previous one only while every projection input is unchanged.
        LDOpponentFrame::FOwnProjectionCache Cache;
        FLDOpponentSelf First, Again, Grown, Fed;
        auto More = Progression;
        for (auto& Row : More.StatPoints) { if (Row.StatId == TEXT("stat_strength")) { Row.Points = 3; } }
        const auto Stronger = LDAttributeProjection::Project(FLDAttributeBuildValues(3, {FLDStatPointsValue(TEXT("stat_strength"), 3)}), C);
        FLDDemoStatBonus Health;
        Health.Stat = ELDDemoBonusStat::MaxHPFlat;
        Health.Amount = 5000;
        bGood &= Test.TestTrue(TEXT("A repeated read reuses its projection and a changed build projects again: ") + Error,
            Stronger.IsSuccess() && LDOpponentFrame::ReadOwnBuild(Progression, {}, C, First, Error, &Cache)
            && LDOpponentFrame::ReadOwnBuild(Progression, {}, C, Again, Error, &Cache)
            && Again.Attributes.ADP2 == First.Attributes.ADP2 && Again.Attributes.MaxHPP2 == First.Attributes.MaxHPP2
            && LDOpponentFrame::ReadOwnBuild(More, {}, C, Grown, Error, &Cache) && Grown.Attributes.ADP2 == Stronger.Value->Final.ADP2
            && Grown.Attributes.ADP2 != First.Attributes.ADP2
            && LDOpponentFrame::ReadOwnBuild(More, {Health}, C, Fed, Error, &Cache) && Fed.Attributes.MaxHPP2 > Grown.Attributes.MaxHPP2);
    }
    auto Unpublished = Progression;
    Unpublished.bValid = false;
    bGood &= Test.TestFalse(TEXT("An unpublished progression view is refused"), LDOpponentFrame::ReadOwnBuild(Unpublished, TArray<FLDDemoStatBonus>(), C, Self, Error));
    auto Levelless = Progression;
    Levelless.Level = 0;
    bGood &= Test.TestFalse(TEXT("A progression view without a level is refused"), LDOpponentFrame::ReadOwnBuild(Levelless, TArray<FLDDemoStatBonus>(), C, Self, Error));
    {
        // A game build prints each id with whichever spelling registered first; the editor keeps these spellings, so
        // this exercises the mapping back to the lowercase content ids that the policy compares as text.
        auto Cased = Progression;
        Cased.Actives[0].DefinitionId = TEXT("Craft_Q_Targeted");
        for (auto& Row : Cased.StatPoints) { if (Row.StatId == TEXT("stat_strength")) { Row.StatId = TEXT("Stat_Strength"); } }
        FLDOpponentSelf CasedSelf;
        bGood &= Test.TestTrue(TEXT("Ids printed in another casing map to the lowercase content ids and the same build: ") + Error,
            Expected.IsSuccess() && LDOpponentFrame::ReadOwnBuild(Cased, TArray<FLDDemoStatBonus>(), C, CasedSelf, Error)
            && CasedSelf.Actives.Num() == 1 && CasedSelf.Actives[0].DefinitionId == TEXT("craft_q_targeted")
            && CasedSelf.Attributes.ADP2 == Expected.Value->Final.ADP2 && CasedSelf.Attributes.ResistP2 == Expected.Value->Final.ResistP2);
    }
    {
        // Packaged-casing variants: canonical ids reach the same catalog entries and make exactly the canonical decisions.
        bGood &= Test.TestTrue(TEXT("Canonical ids are the lowercase content ids; an absent id is empty"),
            LDOpponentFrame::CanonicalId(FName(TEXT("Attr_Protein"))) == TEXT("attr_protein")
            && LDOpponentFrame::CanonicalId(FName(TEXT("Monster_Scavenger"))) == TEXT("monster_scavenger")
            && LDOpponentFrame::CanonicalId(NAME_None).IsEmpty());
        FLDOpponentDecisionFrame CaseBase;
        if (!BaseFrame(Test, C, CaseBase)) { return false; }
        auto CaseCanonFrame = CaseBase;
        CaseCanonFrame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
        auto CaseMappedFrame = CaseCanonFrame;
        for (auto& Place : CaseMappedFrame.POIs)
        {
            if (Place.MonsterId == TEXT("monster_scavenger"))
            {
                Place.MonsterId = LDOpponentFrame::CanonicalId(FName(TEXT("Monster_Scavenger")));
            }
        }
        FLDOpponentPolicyState CaseCanonState, CaseMappedState;
        const auto CaseCanonDecision = LDOpponentPolicy::Decide(CaseCanonFrame, C, CaseCanonState);
        const auto CaseMappedDecision = LDOpponentPolicy::Decide(CaseMappedFrame, C, CaseMappedState);
        bGood &= Test.TestTrue(TEXT("A camp monster printed as Monster_Scavenger still owns its visible member, which is attacked as for the content id"),
            CaseCanonDecision.Mode == ELDOpponentMode::Farm && CaseCanonDecision.Body.Kind == ELDOpponentBodyKind::AttackUnit
            && CaseCanonDecision.Body.Handle == CaseCanonFrame.Units[0].Handle
            && CaseMappedDecision.Mode == CaseCanonDecision.Mode && CaseMappedDecision.Body.Kind == CaseCanonDecision.Body.Kind
            && CaseMappedDecision.Body.Handle == CaseCanonDecision.Body.Handle && CaseMappedDecision.Body.POI == CaseCanonDecision.Body.POI);
    }

    FLDCombatOwnerView Combat;
    Combat.bHasBody = true;
    Combat.HPP2 = 30000;
    Combat.MaxHPP2 = 62000;
    Combat.MomentumP2 = 10000;
    Combat.MaxMomentumP2 = 28000;
    Combat.NextAttackAtMs = 12345;
    Combat.bRooted = true;
    FLDCombatStatusView Root;
    Root.StatusId = uint8(ELDDemoStatusId::Root);
    Root.ExpiresAtMs = 10700;
    Combat.Statuses = {Root};
    const auto Entry = [](ELDCombatEntry Slot, ELDCombatSourceKind Kind, const TCHAR* Id, int64 ReadyAt, ELDCombatReject Why)
    {
        FLDCombatEntryView Out;
        Out.Entry = Slot;
        Out.SourceKind = Kind;
        Out.DefinitionId = Id;
        Out.ReadyAtMs = ReadyAt;
        Out.Unavailable = Why;
        return Out;
    };
    Combat.Entries = {Entry(ELDCombatEntry::Q, ELDCombatSourceKind::Learned, TEXT("craft_q_targeted"), 9000, ELDCombatReject::None),
        Entry(ELDCombatEntry::W, ELDCombatSourceKind::Learned, TEXT("craft_w_ground"), 15000, ELDCombatReject::Cooldown),
        Entry(ELDCombatEntry::E, ELDCombatSourceKind::Learned, TEXT("craft_e_directional"), 9000, ELDCombatReject::None),
        Entry(ELDCombatEntry::Dash, ELDCombatSourceKind::Innate, TEXT("innate_dash"), 0, ELDCombatReject::ControlBlocked)};
    Combat.Entries.Last().RangeCm = 450;
    bGood &= Test.TestTrue(TEXT("Own combat view maps resources, readiness, the innate dash reach and Root: ") + Error,
        LDOpponentFrame::ReadOwnCombat(Combat, 10000, Self, Error) && Self.HpP2 == 30000 && Self.MaxMomentumP2 == 28000
        && Self.BasicReadyAtMs == 12345 && Self.MoveBlockedUntilMs == 10700 && Self.Sources.Num() == 4
        && Self.Sources[0].Slot == ELDOpponentSourceSlot::Q && Self.Sources[0].bReady
        && Self.Sources[1].Slot == ELDOpponentSourceSlot::W && !Self.Sources[1].bReady
        && Self.Sources[2].Slot == ELDOpponentSourceSlot::E && Self.Sources[2].bReady
        && Self.Sources[3].Slot == ELDOpponentSourceSlot::Dash && !Self.Sources[3].bReady && Self.Sources[3].RangeCm == 450);
    {
        auto Cased = Combat;
        Cased.Entries[0].DefinitionId = TEXT("Craft_Q_Targeted");
        FLDOpponentSelf CasedSelf;
        bGood &= Test.TestTrue(TEXT("A source id printed in another casing maps to its lowercase content id"),
            LDOpponentFrame::ReadOwnCombat(Cased, 10000, CasedSelf, Error) && CasedSelf.Sources.Num() == 4
            && CasedSelf.Sources[0].DefinitionId == TEXT("craft_q_targeted"));
    }
    Combat.Statuses.Reset();
    bGood &= Test.TestTrue(TEXT("Rooted without a timed status still blocks movement now"),
        LDOpponentFrame::ReadOwnCombat(Combat, 10000, Self, Error) && Self.MoveBlockedUntilMs > 10000);
    Combat.bHasBody = false;
    bGood &= Test.TestFalse(TEXT("No living body is an explicit failure"), LDOpponentFrame::ReadOwnCombat(Combat, 10000, Self, Error));

    bGood &= Test.TestTrue(TEXT("Order receipts map to the policy's order states"),
        LDOpponentFrame::OrderStatus(ELDOrderStatus::Queued) == ELDOpponentOrderStatus::Pending
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Activated) == ELDOpponentOrderStatus::Active
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Progress) == ELDOpponentOrderStatus::Active
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Completed) == ELDOpponentOrderStatus::Completed
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Cancelled) == ELDOpponentOrderStatus::Cancelled
        && LDOpponentFrame::OrderStatus(ELDOrderStatus::Rejected) == ELDOpponentOrderStatus::Failed);
    return bGood;
}

bool KeyIs(const FLDOpponentRetryKey& Key, ELDOpponentFailure Category, FName Place, const FGuid& Target, uint8 Slot = 0)
{
    return Key.Category == Category && Key.POI == Place && Key.Target == Target && Key.Slot == Slot;
}

bool RunOutcomes(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    const auto& AI = C.Get().Parameters.AI;
    using EBody = ELDOpponentBodyKind;
    using EFailure = ELDOpponentFailure;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }

    FLDOpponentPolicyState State;
    auto Decision = LDOpponentPolicy::Decide(Base, C, State);
    bool bGood = Test.TestTrue(TEXT("A camp move carries its public path key"),
        Decision.Body.Kind == EBody::MoveGround && KeyIs(Decision.Body.Key, EFailure::Path, TEXT("l1"), FGuid()));

    auto Frame = Base;
    Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger")),
        Unit(2, ELDOpponentUnitKind::CampMember, 2100, 0, TEXT("monster_scavenger"))};
    Frame.Units[1].HpP2 = 60000;
    const FGuid First = Frame.Units[0].Handle, Second = Frame.Units[1].Handle;
    State = FLDOpponentPolicyState();
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("An attack carries the handle's engagement key"), Decision.Body.Kind == EBody::AttackUnit
        && Decision.Body.Handle == First && KeyIs(Decision.Body.Key, EFailure::Engagement, NAME_None, First));
    LDOpponentPolicy::RecordOutcome(State, Decision.Body.Key, ELDOpponentOutcome::Failed, Frame.Self, Frame.Public.NowMs, AI);
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A refused attack waits out its backoff instead of re-sending each decision"),
        Decision.Body.Kind == EBody::None);
    auto Moving = Frame;
    Moving.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Moving.Order.Status = ELDOpponentOrderStatus::Active;
    Moving.Order.POI = TEXT("l1");
    FLDOpponentPolicyState MovingState = State;
    bGood &= Test.TestTrue(TEXT("During that backoff a live approach keeps moving instead of being stopped"),
        LDOpponentPolicy::Decide(Moving, C, MovingState).Body.Kind == EBody::Keep);
    Frame.Public.NowMs += AI.RetryInitialBackoffMs;
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("After the backoff the same visible target is attacked again"),
        Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == First);
    LDOpponentPolicy::RecordOutcome(State, Decision.Body.Key, ELDOpponentOutcome::TargetLost, Frame.Self, Frame.Public.NowMs, AI);
    bGood &= Test.TestTrue(TEXT("A lost target is released at once"), !State.TargetHandle.IsValid());
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A lost handle is not re-picked; another visible member is attacked"),
        Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == Second && State.TargetHandle == Second);

    Frame = Base;
    FLDOpponentSource Bolt;
    Bolt.Slot = ELDOpponentSourceSlot::Q;
    Bolt.DefinitionId = Frame.Self.Actives[0].DefinitionId;
    Bolt.bReady = true;
    Frame.Self.Sources = {Bolt};
    Frame.Units = {Unit(3, ELDOpponentUnitKind::Contender, 300, 0)};
    State = FLDOpponentPolicyState();
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("An activation carries its source slot and visible target"), Decision.Body.Kind == EBody::Activate
        && KeyIs(Decision.Body.Key, EFailure::Activation, NAME_None, Frame.Units[0].Handle, uint8(ELDOpponentSourceSlot::Q)));
    LDOpponentPolicy::RecordOutcome(State, Decision.Body.Key, ELDOpponentOutcome::TargetLost, Frame.Self, Frame.Public.NowMs, AI);
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A unit lost to an activation is not chased by a basic attack order either"),
        Decision.Body.Kind == EBody::MoveGround && Decision.Body.POI == TEXT("l1"));

    // Deliveries are placed in the death wait (or a rest).
    Frame = Base;
    Frame.Self.Actives.Reset();
    Frame.Self.Phase = ELDLifePhase::Dead;
    State = FLDOpponentPolicyState();
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("A delivery carries its row key"), Decision.Build.Kind == ELDOpponentBuildKind::SetDelivery
        && KeyIs(Decision.Build.Key, EFailure::Build, FName(*Decision.Build.Option), FGuid(), uint8(ELDOpponentBuildKind::SetDelivery)));
    const FLDOpponentRetryKey ChoiceKey = Decision.Build.Key;
    for (int64 Attempt = 0; Attempt < AI.RetryMaxAttempts; ++Attempt)
    {
        LDOpponentPolicy::RecordOutcome(State, ChoiceKey, ELDOpponentOutcome::Failed, Frame.Self, Frame.Public.NowMs, AI);
    }
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Test.TestTrue(TEXT("An exhausted delivery is not proposed again for this build revision"),
        Decision.Build.Kind == ELDOpponentBuildKind::None);
    auto Revised = Frame;
    Revised.Self.BuildRevision += 1;
    FLDOpponentPolicyState RevisedState = State;
    bGood &= Test.TestTrue(TEXT("A new build revision gives the delivery a fresh budget"),
        LDOpponentPolicy::Decide(Revised, C, RevisedState).Build.Kind == ELDOpponentBuildKind::SetDelivery);
    LDOpponentPolicy::RecordOutcome(State, ChoiceKey, ELDOpponentOutcome::Succeeded, Frame.Self, Frame.Public.NowMs, AI);
    bGood &= Test.TestTrue(TEXT("A final success clears the delivery key"),
        LDOpponentPolicy::Decide(Frame, C, State).Build.Kind == ELDOpponentBuildKind::SetDelivery);
    return bGood;
}

bool RunRequests(FAutomationTestBase& Test)
{
    using EBody = ELDOpponentBodyKind;
    using ESettle = ELDOpponentSettle;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FString Error;
    FLDMoveIdentity Last, Next;
    bool bGood = Test.TestTrue(TEXT("The first order of a life is Order 1 at Epoch 0"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, false, Next) && Next.Match == 7 && Next.Life == 1 && Next.Order == 1
        && Next.Epoch == 0);
    Last = Next;
    bGood &= Test.TestTrue(TEXT("A Stop advances both Order and Epoch"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, true, Next) && Next.Order == 2 && Next.Epoch == 1);
    Last = Next;
    bGood &= Test.TestTrue(TEXT("A later order keeps the Stop epoch"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, false, Next) && Next.Order == 3 && Next.Epoch == 1);
    Last = Next;
    bGood &= Test.TestTrue(TEXT("A new life restarts the per-life sequence"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 2, false, Next) && Next.Life == 2 && Next.Order == 1 && Next.Epoch == 0);
    Last.Order = MAX_uint32;
    bGood &= Test.TestFalse(TEXT("An exhausted order space is refused, never wrapped"),
        LDOpponentRequests::NextMoveIdentity(Last, 7, 1, false, Next));
    bGood &= Test.TestFalse(TEXT("No identity without a match and a life"),
        LDOpponentRequests::NextMoveIdentity(FLDMoveIdentity(), 0, 1, false, Next));

    const TArray<FLDOpponentPOI> Places = {POI(TEXT("l1"), ELDOpponentPOIKind::Camp, 2000, 0, TEXT("monster_scavenger"))};
    FLDMoveIdentity Identity;
    Identity.Match = 7;
    Identity.Life = 1;
    Identity.Order = 4;
    FLDSpatialOrderRequest Order;
    FLDOpponentBodyIntent Move;
    Move.Kind = EBody::MoveGround;
    Move.POI = TEXT("l1");
    bGood &= Test.TestTrue(TEXT("MoveGround targets the public anchor on its registered surface: ") + Error,
        LDOpponentRequests::BuildOrder(Move, Places, Identity, Order, Error) && Order.Kind == ELDSpatialOrderKind::MoveGround
        && Order.Identity == Identity && FVector(Order.GroundCm) == FVector(2000, 0, 0) && Order.SurfaceHint == FName(TEXT("ground")));
    FLDOpponentBodyIntent Attack;
    Attack.Kind = EBody::AttackUnit;
    Attack.Handle = FGuid(0xD0, 0, 0, 1);
    Attack.Epoch = 3;
    bGood &= Test.TestTrue(TEXT("AttackUnit carries only the observer-local handle"),
        LDOpponentRequests::BuildOrder(Attack, Places, Identity, Order, Error) && Order.Kind == ELDSpatialOrderKind::AttackUnit
        && Order.Observed == Attack.Handle && Order.ObservationEpoch == 3 && FVector(Order.GroundCm).IsZero() && Order.SurfaceHint.IsNone());
    Attack.Epoch = 0;
    bGood &= Test.TestFalse(TEXT("A handle without its observation epoch is refused"),
        LDOpponentRequests::BuildOrder(Attack, Places, Identity, Order, Error));
    Move.POI = TEXT("nowhere");
    bGood &= Test.TestFalse(TEXT("An unknown place is refused"), LDOpponentRequests::BuildOrder(Move, Places, Identity, Order, Error));
    Move.POI = TEXT("l1");
    bGood &= Test.TestFalse(TEXT("Order 0 is never a valid identity"),
        LDOpponentRequests::BuildOrder(Move, Places, FLDMoveIdentity(), Order, Error));
    FLDOpponentBodyIntent Stop;
    Stop.Kind = EBody::Stop;
    bGood &= Test.TestFalse(TEXT("Stop is a cancel, not an order"), LDOpponentRequests::BuildOrder(Stop, Places, Identity, Order, Error));
    FLDOpponentBodyIntent Activation;
    Activation.Kind = EBody::Activate;
    Activation.POI = TEXT("l1");
    bGood &= Test.TestFalse(TEXT("An activation is a combat action, not a spatial order"),
        LDOpponentRequests::BuildOrder(Activation, Places, Identity, Order, Error));

    FLDCombatActionRequest Action;
    FLDOpponentBodyIntent Cast;
    Cast.Kind = EBody::Activate;
    Cast.Source = ELDOpponentSourceSlot::W;
    Cast.TargetMode = ELDDemoTargetMode::Self;
    bGood &= Test.TestTrue(TEXT("A self activation of the W slot: ") + Error,
        LDOpponentRequests::BuildAction(Cast, 7, 1, 5, 11, Action, Error) && Action.Entry == ELDCombatEntry::W
        && Action.Target.Kind == ELDCombatTargetKind::Self && Action.Generation == 7 && Action.Life == 1
        && Action.DirectSequence == 5 && Action.ExpectedSourceRevision == 11);
    Cast.Source = ELDOpponentSourceSlot::Q;
    Cast.TargetMode = ELDDemoTargetMode::Unit;
    Cast.Handle = FGuid(0xD0, 0, 0, 2);
    Cast.Epoch = 4;
    bGood &= Test.TestTrue(TEXT("A unit activation names the observer-local handle"),
        LDOpponentRequests::BuildAction(Cast, 7, 1, 6, 11, Action, Error) && Action.Entry == ELDCombatEntry::Q
        && Action.Target.Kind == ELDCombatTargetKind::Unit && Action.Target.Observed == Cast.Handle
        && Action.Target.ObservationEpoch == 4);
    Cast.Epoch = 0;
    bGood &= Test.TestFalse(TEXT("A unit activation without its observation epoch is refused"),
        LDOpponentRequests::BuildAction(Cast, 7, 1, 6, 11, Action, Error));
    Cast.Source = ELDOpponentSourceSlot::Dash;
    Cast.TargetMode = ELDDemoTargetMode::DirectionDash;
    Cast.Direction = FVector(0, 3, 4);
    bGood &= Test.TestTrue(TEXT("The innate dash goes out on the D entry with a planar normalized direction"),
        LDOpponentRequests::BuildAction(Cast, 7, 1, 7, 11, Action, Error) && Action.Entry == ELDCombatEntry::Dash
        && Action.Target.Kind == ELDCombatTargetKind::Direction && FVector(Action.Target.Direction).Equals(FVector(0, 1, 0), 1.e-4));
    Cast.Direction = FVector(0, 0, 1);
    bGood &= Test.TestFalse(TEXT("A vertical-only direction is refused"), LDOpponentRequests::BuildAction(Cast, 7, 1, 8, 11, Action, Error));
    Cast.Direction = FVector(1, 0, 0);
    bGood &= Test.TestFalse(TEXT("A direct sequence is required"), LDOpponentRequests::BuildAction(Cast, 7, 1, 0, 11, Action, Error));
    // #147: a ground zone names its requested point.
    Cast.Source = ELDOpponentSourceSlot::Q;
    Cast.TargetMode = ELDDemoTargetMode::GroundPoint;
    Cast.Point = FVector(120, -340, 0);
    bGood &= Test.TestTrue(TEXT("A ground activation sends the requested point: ") + Error,
        LDOpponentRequests::BuildAction(Cast, 7, 1, 9, 11, Action, Error) && Action.Entry == ELDCombatEntry::Q
        && Action.Target.Kind == ELDCombatTargetKind::Point && FVector(Action.Target.Point).Equals(Cast.Point, 1.)
        && !Action.Target.Observed.IsValid());

    FLDProgressionView Progression;
    Progression.bValid = true;
    Progression.Generation = 7;
    Progression.Life = 1;
    Progression.LifePhase = ELDLifePhase::Dead;
    Progression.BuildRevision = 9;
    Progression.CatalogDigest.Bytes[0] = 0xAB;
    FLDActiveSlotView Bolt;
    Bolt.DefinitionId = TEXT("craft_w_ground");
    Bolt.Slot = 1;
    Progression.Actives = {Bolt};
    Progression.UnspentPoints = 3;
    for (int32 Index = 0; Index < 5; ++Index)
    {
        FLDStatPointsView Row;
        Row.StatId = FName(*FString::Printf(TEXT("stat_%d"), Index));
        Progression.StatPoints.Add(Row);
    }
    FLDOpponentBuildIntent Deliver;
    Deliver.Kind = ELDOpponentBuildKind::SetDelivery;
    Deliver.Slot = 0;
    Deliver.Option = TEXT("craft_q_targeted");
    FLDBuildCommand Command;
    FName Decoded;
    bGood &= Test.TestTrue(TEXT("A delivery names its row and slot and echoes the life phase and revisions: ") + Error,
        LDOpponentRequests::BuildCommand(Deliver, Progression, C, 3, Command, Error) && Command.Kind == ELDBuildCommandKind::SetDelivery
        && Command.Generation == 7 && Command.Life == 1 && Command.ExpectedLifePhase == ELDLifePhase::Dead && Command.RequestId == 3
        && Command.Option.Decode(Decoded) && Decoded == FName(TEXT("craft_q_targeted")) && Command.Slot == 0
        && Command.ExpectedBuildRevision == 9 && Command.CatalogDigest == Progression.CatalogDigest && Command.PointCounts.IsEmpty());
    Deliver.Slot = 3;
    bGood &= Test.TestFalse(TEXT("A slot beyond E is refused"), LDOpponentRequests::BuildCommand(Deliver, Progression, C, 3, Command, Error));
    Deliver.Slot = 0;
    Deliver.Option.Reset();
    bGood &= Test.TestFalse(TEXT("A delivery without a row is refused"), LDOpponentRequests::BuildCommand(Deliver, Progression, C, 3, Command, Error));
    Deliver.Option = TEXT("craft_q_targeted");
    bGood &= Test.TestFalse(TEXT("Request id 0 is never sent"), LDOpponentRequests::BuildCommand(Deliver, Progression, C, 0, Command, Error));

    FLDOpponentBuildIntent Allocate;
    Allocate.Kind = ELDOpponentBuildKind::AllocatePoints;
    Allocate.PointCounts = {1, 1, 1, 0, 0};
    bGood &= Test.TestTrue(TEXT("An allocation carries one count per stat: ") + Error,
        LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error) && Command.Kind == ELDBuildCommandKind::AllocatePoints
        && Command.PointCounts == Allocate.PointCounts);
    Allocate.PointCounts = {2, 1, 1, 0, 0};
    bGood &= Test.TestFalse(TEXT("More than the unspent points is refused"),
        LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error));
    Allocate.PointCounts = {0, 0, 0, 0, 0};
    bGood &= Test.TestFalse(TEXT("An empty allocation is refused"), LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error));
    Allocate.PointCounts = {1, 1};
    bGood &= Test.TestFalse(TEXT("An allocation missing stats is refused"),
        LDOpponentRequests::BuildCommand(Allocate, Progression, C, 5, Command, Error));

    // Spec §6: card moves and the current card offer, each built from the own latest view with its current guards; a stale
    // subject is refused.
    FLDCardInstanceView Hide;
    Hide.Serial = 1;
    Hide.DefinitionId = TEXT("card_hang_on");
    Hide.Target.Kind = ELDCardTargetKind::Body;
    FLDCardInstanceView Stored;
    Stored.Serial = 2;
    Stored.DefinitionId = TEXT("card_thick_hide");
    Progression.Cards = {Hide, Stored};
    FLDOpponentBuildIntent Uninstall;
    Uninstall.Kind = ELDOpponentBuildKind::UninstallCard;
    Uninstall.CardSerial = 1;
    bGood &= Test.TestTrue(TEXT("An uninstall names the installed copy with the current guards: ") + Error,
        LDOpponentRequests::BuildCommand(Uninstall, Progression, C, 6, Command, Error)
        && Command.Kind == ELDBuildCommandKind::UninstallCard && Command.CardSerial == 1
        && Command.ExpectedBuildRevision == 9 && Command.RequestId == 6);
    Uninstall.CardSerial = 2;
    bGood &= Test.TestFalse(TEXT("A stored copy is not uninstalled"), LDOpponentRequests::BuildCommand(Uninstall, Progression, C, 6, Command, Error));
    Uninstall.CardSerial = 9;
    bGood &= Test.TestFalse(TEXT("An unowned copy is not uninstalled"), LDOpponentRequests::BuildCommand(Uninstall, Progression, C, 6, Command, Error));
    FLDOpponentBuildIntent Install;
    Install.Kind = ELDOpponentBuildKind::InstallCard;
    Install.CardSerial = 2;
    Install.CardTarget = ELDCardTargetKind::Body;
    bGood &= Test.TestTrue(TEXT("A stored copy goes on its place (growth judges the gate): ") + Error,
        LDOpponentRequests::BuildCommand(Install, Progression, C, 7, Command, Error) && Command.Kind == ELDBuildCommandKind::InstallCard
        && Command.CardSerial == 2 && Command.CardTarget == ELDCardTargetKind::Body && Command.TargetDefinition == FLDDefinitionWire());
    Install.CardTarget = ELDCardTargetKind::Skill;
    Install.TargetId = TEXT("craft_e_directional");
    bGood &= Test.TestFalse(TEXT("A skill place names a learned skill"), LDOpponentRequests::BuildCommand(Install, Progression, C, 7, Command, Error));
    Install.CardSerial = 1;
    Install.CardTarget = ELDCardTargetKind::Body;
    Install.TargetId.Reset();
    bGood &= Test.TestFalse(TEXT("An installed copy is not installed again"), LDOpponentRequests::BuildCommand(Install, Progression, C, 7, Command, Error));
    Progression.bHasCardOffer = true;
    Progression.CardOffer.OfferId = FGuid(0x289, 1, 2, 3);
    Progression.CardOffer.OfferRevision = 4;
    Progression.CardOffer.Options = {TEXT("card_hang_on"), TEXT("card_thick_hide"), TEXT("card_kill_streak")};
    FLDOpponentBuildIntent Pick;
    Pick.Kind = ELDOpponentBuildKind::PickCard;
    Pick.OfferId = Progression.CardOffer.OfferId;
    Pick.OfferRevision = 4;
    Pick.Option = TEXT("card_kill_streak");
    Pick.CardTarget = ELDCardTargetKind::Body;
    bGood &= Test.TestTrue(TEXT("A pick with a place asks to install in the same commit: ") + Error,
        LDOpponentRequests::BuildCommand(Pick, Progression, C, 7, Command, Error) && Command.Kind == ELDBuildCommandKind::PickCard
        && Command.bInstallIfPossible && Command.OfferRevision == 4 && Command.Option.Decode(Decoded) && Decoded == FName(TEXT("card_kill_streak")));
    Pick.OfferRevision = 3;
    bGood &= Test.TestFalse(TEXT("A pick against an older offer revision is refused"),
        LDOpponentRequests::BuildCommand(Pick, Progression, C, 7, Command, Error));
    Pick.OfferRevision = 4;
    Pick.Option = TEXT("card_not_offered");
    bGood &= Test.TestFalse(TEXT("A card outside the offer is refused"), LDOpponentRequests::BuildCommand(Pick, Progression, C, 7, Command, Error));
    FLDOpponentBuildIntent Shop;
    Shop.Kind = ELDOpponentBuildKind::ShopBuy;
    Shop.Slot = FLDBuildCommand::ShopSkillPointSlot;
    Shop.OfferRevision = 6;
    bGood &= Test.TestFalse(TEXT("A shop purchase without a stocked shelf is refused"),
        LDOpponentRequests::BuildCommand(Shop, Progression, C, 8, Command, Error));
    FLDProgressionView Stocked = Progression;
    Stocked.Shop.bStocked = true;
    Stocked.Shop.Revision = 6;
    bGood &= Test.TestTrue(TEXT("A shop purchase names the shelf revision and slot: ") + Error,
        LDOpponentRequests::BuildCommand(Shop, Stocked, C, 8, Command, Error) && Command.Kind == ELDBuildCommandKind::ShopBuy
        && Command.OfferRevision == 6 && Command.Slot == FLDBuildCommand::ShopSkillPointSlot && !Command.OfferId.IsValid()
        && Command.ExpectedBuildRevision == 9 && Command.Life == 1 && Command.CardSerial == 0 && Command.PointCounts.IsEmpty());
    Stocked.Shop.Revision = 7;
    bGood &= Test.TestFalse(TEXT("A purchase against a restocked shelf is refused"),
        LDOpponentRequests::BuildCommand(Shop, Stocked, C, 8, Command, Error));
    FLDOpponentBuildIntent Respec;
    Respec.Kind = ELDOpponentBuildKind::Respec;
    bGood &= Test.TestTrue(TEXT("A respec carries only the guards: ") + Error,
        LDOpponentRequests::BuildCommand(Respec, Progression, C, 9, Command, Error) && Command.Kind == ELDBuildCommandKind::Respec
        && Command.ExpectedBuildRevision == 9 && Command.PointCounts.IsEmpty() && Command.CardSerial == 0);
    bGood &= Test.TestFalse(TEXT("Request id 0 is never sent for a rest service either"),
        LDOpponentRequests::BuildCommand(Respec, Progression, C, 0, Command, Error));
    const auto OrderAt = [](ELDOrderStatus Status, ELDOrderFailure Failure)
    {
        FLDOrderReceipt Out;
        Out.Status = Status;
        Out.Failure = Failure;
        return LDOpponentRequests::SettleOrder(Out);
    };
    bGood &= Test.TestTrue(TEXT("Order receipts settle by the recovery table"),
        OrderAt(ELDOrderStatus::Queued, ELDOrderFailure::None) == ESettle::InFlight
        && OrderAt(ELDOrderStatus::Progress, ELDOrderFailure::None) == ESettle::InFlight
        && OrderAt(ELDOrderStatus::Completed, ELDOrderFailure::None) == ESettle::Succeeded
        && OrderAt(ELDOrderStatus::Completed, ELDOrderFailure::TargetDied) == ESettle::TargetLost
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::TargetUnavailable) == ESettle::TargetLost
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::TargetDied) == ESettle::TargetLost
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::NoCompletePath) == ESettle::Failed
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::PathBlocked) == ESettle::Failed
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::StaleOrder) == ESettle::Failed
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::Superseded) == ESettle::Dropped
        && OrderAt(ELDOrderStatus::Cancelled, ELDOrderFailure::Stopped) == ESettle::Dropped
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::Dead) == ESettle::Dropped
        && OrderAt(ELDOrderStatus::Rejected, ELDOrderFailure::MatchEnded) == ESettle::Dropped);
    const auto ActionAt = [](ELDCombatPhase Phase, ELDCombatReject Reject)
    {
        FLDCombatActionReceipt Out;
        Out.Phase = Phase;
        Out.Reject = Reject;
        return LDOpponentRequests::SettleAction(Out);
    };
    bGood &= Test.TestTrue(TEXT("Action receipts settle by the recovery table"),
        ActionAt(ELDCombatPhase::Queued, ELDCombatReject::None) == ESettle::InFlight
        && ActionAt(ELDCombatPhase::Accepted, ELDCombatReject::None) == ESettle::InFlight
        && ActionAt(ELDCombatPhase::Finished, ELDCombatReject::None) == ESettle::Succeeded
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::TargetUnavailable) == ESettle::TargetLost
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::Cooldown) == ESettle::Failed
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::MomentumShort) == ESettle::Failed
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::StaleSource) == ESettle::Failed
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::Cancelled) == ESettle::Dropped
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::Dead) == ESettle::Dropped
        && ActionAt(ELDCombatPhase::Rejected, ELDCombatReject::MatchClosed) == ESettle::Dropped);

    FLDSubmitResult Submit;
    Submit.Family = ELDGrowthFamily::Build;
    Submit.Status = ELDAdmissionStatus::AcceptedPending;
    bGood &= Test.TestTrue(TEXT("An accepted pending submit stays in flight"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::InFlight);
    Submit.Status = ELDAdmissionStatus::AdmissionRejected;
    Submit.Reason = LDGrowthWire::Raw(ELDGrowthReason::OutOfOrder);
    bGood &= Test.TestTrue(TEXT("An admission refusal is a bounded failure"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Failed);
    Submit.Reason = LDGrowthWire::Raw(ELDGrowthReason::OldLife);
    bGood &= Test.TestTrue(TEXT("A request of an older life is dropped"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Dropped);
    Submit.Reason = LDGrowthWire::Raw(ELDGrowthReason::PhaseClosed);
    bGood &= Test.TestTrue(TEXT("A closed build phase is re-read, not retried"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Dropped);
    Submit.Status = ELDAdmissionStatus::Final;
    bGood &= Test.TestTrue(TEXT("A final answer without its receipt is a failure"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Failed);
    Submit.bHasBuildReceipt = true;
    Submit.BuildReceipt.Header.Outcome = ELDReceiptOutcome::Applied;
    bGood &= Test.TestTrue(TEXT("A replayed applied build command succeeded"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Succeeded);
    Submit.BuildReceipt.Header.Outcome = ELDReceiptOutcome::Rejected;
    Submit.BuildReceipt.Header.Reason = LDGrowthWire::Raw(ELDGrowthReason::BuildStale);
    bGood &= Test.TestTrue(TEXT("A stale guard is a bounded failure"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Failed);
    Submit.BuildReceipt.Header.Reason = LDGrowthWire::Raw(ELDGrowthReason::NoCardOffer);
    bGood &= Test.TestTrue(TEXT("An already resolved card offer is re-read, not retried"), LDOpponentRequests::SettleSubmit(Submit) == ESettle::Dropped);
    FLDBuildReceiptQueryResult BuildQuery;
    BuildQuery.Lookup = ELDReceiptLookup::Pending;
    bGood &= Test.TestTrue(TEXT("A pending lookup stays in flight"), LDOpponentRequests::SettleBuildQuery(BuildQuery) == ESettle::InFlight);
    BuildQuery.Lookup = ELDReceiptLookup::Final;
    BuildQuery.bHasReceipt = true;
    BuildQuery.Receipt.Header.Outcome = ELDReceiptOutcome::Applied;
    bGood &= Test.TestTrue(TEXT("A final applied lookup succeeded"), LDOpponentRequests::SettleBuildQuery(BuildQuery) == ESettle::Succeeded);
    BuildQuery.Lookup = ELDReceiptLookup::ReceiptExpired;
    bGood &= Test.TestTrue(TEXT("An expired record is never read as success"), LDOpponentRequests::SettleBuildQuery(BuildQuery) == ESettle::Dropped);
    ELDOpponentOutcome Outcome = ELDOpponentOutcome::Failed;
    bGood &= Test.TestTrue(TEXT("Final settlements teach the failure memory; in-flight and dropped ones do not"),
        LDOpponentRequests::ToOutcome(ESettle::Succeeded, Outcome) && Outcome == ELDOpponentOutcome::Succeeded
        && LDOpponentRequests::ToOutcome(ESettle::TargetLost, Outcome) && Outcome == ELDOpponentOutcome::TargetLost
        && LDOpponentRequests::ToOutcome(ESettle::Failed, Outcome) && Outcome == ELDOpponentOutcome::Failed
        && !LDOpponentRequests::ToOutcome(ESettle::InFlight, Outcome) && !LDOpponentRequests::ToOutcome(ESettle::Dropped, Outcome));
    return bGood;
}

// D19: the AI uses the innate D dash to close on a fleeing rival, to escape and to reach the turf before a rival's spray
// completes; never on a camp member, while it cools, or when walking suffices. Reach comes from the authority's read of the D entry.
bool RunInnateDash(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const auto& DashValues = C.Get().Character.Dash.Values;
    if (!Test.TestTrue(TEXT("The approved character has one dash effect"), DashValues.Effects.Num() == 1)) { return false; }
    const auto& Distance = DashValues.Effects[0].DistanceCm;
    const double Reach = double(Distance.Numerator) / double(Distance.Denominator);
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);
    FLDOpponentSource Dash;
    Dash.Slot = ELDOpponentSourceSlot::Dash;
    Dash.DefinitionId = TEXT("innate_dash");
    Dash.bReady = true;
    Dash.RangeCm = FMath::RoundToInt32(Reach);
    Base.Self.Sources = {Dash};
    const auto IsDash = [](const FLDOpponentDecision& Decision)
    { return Decision.Body.Kind == ELDOpponentBodyKind::Activate && Decision.Body.Source == ELDOpponentSourceSlot::Dash
        && Decision.Body.TargetMode == ELDDemoTargetMode::DirectionDash; };

    // Chase: the engaged rival first stands within reach, then keeps beyond half a dash past attack range.
    FLDOpponentPolicyState Chase;
    auto Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack + 10, 0)};
    const auto Near = LDOpponentPolicy::Decide(Frame, C, Chase);
    bool bGood = Expect(Test, TEXT("A rival within half a dash of attack range is attacked, not dashed at"), Near, EMode::Engage,
        EBody::AttackUnit);
    Frame.Units[0].FootCm = FVector(Attack + .75 * Reach, 0, 0);
    // 冲刺预留: a healthy rival is walked after, the dash kept for his telegraphs; one within a kill is dashed at.
    {
        FLDOpponentPolicyState Kept = Chase;
        const auto Healthy = LDOpponentPolicy::Decide(Frame, C, Kept);
        bGood &= Test.TestTrue(TEXT("A fleeing healthy rival one dash away keeps the dash for dodging"),
            Healthy.Mode == EMode::Engage && !IsDash(Healthy));
    }
    Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2.Get(Frame.Self.MaxHpP2) * LDOpponentPolicy::DashChaseExecuteBp / 10000;
    const auto Fleeing = LDOpponentPolicy::Decide(Frame, C, Chase);
    bGood &= Test.TestTrue(TEXT("A fleeing engaged rival within a kill and one dash away is closed with the dash toward it"),
        Fleeing.Mode == EMode::Engage && IsDash(Fleeing) && Fleeing.Body.Direction.Equals(FVector(1, 0, 0), 1.e-4));
    auto Cooling = Frame;
    Cooling.Self.Sources[0].bReady = false;
    FLDOpponentPolicyState CoolingState = Chase;
    bGood &= Test.TestFalse(TEXT("A cooling dash is never proposed"), IsDash(LDOpponentPolicy::Decide(Cooling, C, CoolingState)));
    auto Far = Frame;
    Far.Units[0].FootCm = FVector(Attack + Reach + 50, 0, 0);
    FLDOpponentPolicyState FarState = Chase;
    bGood &= Test.TestFalse(TEXT("A rival beyond one dash past attack range is walked after"),
        IsDash(LDOpponentPolicy::Decide(Far, C, FarState)));

    // Camp members are farmed on foot even when the dash is ready and would reach.
    Frame = Base;
    Frame.Self.FootCm = FVector(2000 - Attack - .75 * Reach, 100, 0);
    Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
    FLDOpponentPolicyState Farm;
    const auto Farming = LDOpponentPolicy::Decide(Frame, C, Farm);
    bGood &= Test.TestFalse(TEXT("A camp member is never chased with the dash"), IsDash(Farming));

    // Retreat: a low body seen by a threat dashes toward its escape place, away from the threat.
    Frame = Base;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
    FLDOpponentPolicyState Escape;
    const auto Escaping = LDOpponentPolicy::Decide(Frame, C, Escape);
    bGood &= Test.TestTrue(TEXT("A low body escaping a visible threat dashes away from it"),
        Escaping.Mode == EMode::Disengage && IsDash(Escaping) && Escaping.Body.Direction.X < 0);

    // The final turf: a rival's spray completing before the walk in spends the dash toward the turf.
    Frame = Base;
    FinalFrame(Frame);
    Frame.Public.TurfState = ELDCircleState::Spraying;
    Frame.Public.Sprays = {RunningSpray(FGuid(0xE0, 0, 0, 5), Frame.Public.NowMs - Frame.Public.SprayMs + 5000)};
    Frame.CapturePathCm = 3000.;
    FLDOpponentPolicyState Defence;
    const auto Urgent = LDOpponentPolicy::Decide(Frame, C, Defence);
    bGood &= Test.TestTrue(TEXT("A rival spray about to complete dashes the body toward the turf"),
        IsDash(Urgent) && Urgent.Body.Direction.Equals(FVector(0, 1, 0), 1.e-4));
    Frame.Public.SprayMs = 60000;
    Frame.Public.Sprays[0].SinceMs = Frame.Public.NowMs;
    FLDOpponentPolicyState Calm;
    bGood &= Test.TestFalse(TEXT("A turf trip that walking still makes keeps the dash"),
        IsDash(LDOpponentPolicy::Decide(Frame, C, Calm)));
    return bGood;
}

// OPPONENT_AI.md「威胁档案」「恢复中清野」「残血收尾」「回头拼」「终局重整」: the strategy keeps what the own body saw a rival do
// to it, farms the climb back from the retreat line, finishes a nearly cleared camp, turns on a beaten pursuer in reach and
// does not walk into a turf held by a rival it would lose to alone.
bool RunHumanLikeTactics(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);

    // Pure parts: equal kill times are an even fight; the dossier blends the seen rate with the mirror prior.
    bool bGood = Test.TestEqual(TEXT("Equal kill times are an even fight"), LDOpponentPolicy::DuelWinChance(1000., 1000.), .5);
    bGood &= Test.TestEqual(TEXT("An unknown kill time is no fight"), LDOpponentPolicy::DuelWinChance(0., 1000.), 0.);
    {
        FLDOpponentPolicyState State;
        bGood &= Test.TestEqual(TEXT("An unseen rival reads as the prior"), LDOpponentPolicy::RivalDamagePerMs(State, FGuid(0xE0, 0, 0, 2), 3.), 3.);
        auto Frame = Base;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack, 0)};
        LDOpponentPolicy::ObserveThreats(Frame, State, 2. * Attack, C.Get().Boss.Id);
        Frame.Public.NowMs += 250;
        Frame.Self.HpP2 -= 10000;
        LDOpponentPolicy::ObserveThreats(Frame, State, 2. * Attack, C.Get().Boss.Id);
        const FLDOpponentDossier* Row = State.Dossiers.FindByPredicate([](const FLDOpponentDossier& Each)
            { return Each.Contender == FGuid(0xE0, 0, 0, 2); });
        bGood &= Test.TestTrue(TEXT("A drop with only one rival near is his"), Row && Row->DamageP2 == 10000. && Row->ExposureMs == 250.);
        bGood &= Test.TestEqual(TEXT("His rate blends the seen damage with the prior's weight"),
            LDOpponentPolicy::RivalDamagePerMs(State, FGuid(0xE0, 0, 0, 2), 0.), 10000. / (250. + LDOpponentPolicy::ThreatPriorWeightMs));
        Frame.Units.Add(Unit(1, ELDOpponentUnitKind::CampMember, 0, Attack, TEXT("monster_scavenger")));
        Frame.Public.NowMs += 250;
        Frame.Self.HpP2 -= 10000;
        LDOpponentPolicy::ObserveThreats(Frame, State, 2. * Attack, C.Get().Boss.Id);
        bGood &= Test.TestTrue(TEXT("A drop with a camp member near is nobody's"), Row && Row->DamageP2 == 10000.);
    }

    // 威胁档案: an even rival on the bars is engaged, but not after he has been seen to tear the own body apart.
    {
        auto Frame = Base;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        FLDOpponentPolicyState Fresh;
        bGood &= Test.TestTrue(TEXT("An unknown rival in reach is engaged"), LDOpponentPolicy::Decide(Frame, C, Fresh).Mode == EMode::Engage);
        FLDOpponentPolicyState Burnt;
        Burnt.Generation = Frame.Generation;
        Burnt.Life = Frame.Self.Life;
        FLDOpponentDossier& Row = Burnt.Dossiers.AddDefaulted_GetRef();
        Row.Contender = Frame.Units[0].ContenderId;
        Row.DamageP2 = double(Frame.Self.MaxHpP2) * 4.;
        Row.ExposureMs = 2000.;
        const auto Avoid = LDOpponentPolicy::Decide(Frame, C, Burnt);
        bGood &= Test.TestTrue(TEXT("A rival seen to kill the own body in half a second is stepped away from"),
            Avoid.Mode == EMode::Disengage && Avoid.Reason == ELDOpponentReason::AvoidStronger);
    }

    // 同场对照: a legacy seat plays as before the dossier and opens on the same rival.
    {
        auto Frame = Base;
        Frame.Self.TacticsOff = LDOpponentTactic::All;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        FLDOpponentPolicyState Burnt;
        Burnt.Generation = Frame.Generation;
        Burnt.Life = Frame.Self.Life;
        FLDOpponentDossier& Row = Burnt.Dossiers.AddDefaulted_GetRef();
        Row.Contender = Frame.Units[0].ContenderId;
        Row.DamageP2 = double(Frame.Self.MaxHpP2) * 4.;
        Row.ExposureMs = 2000.;
        bGood &= Test.TestTrue(TEXT("A legacy seat engages the rival whatever the dossier says"),
            LDOpponentPolicy::Decide(Frame, C, Burnt).Mode == EMode::Engage);
    }

    // 集火: of two rivals in reach, the nearly dead one is hit, even standing farther.
    {
        auto Frame = Base;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack * .4, 0), Unit(3, ELDOpponentUnitKind::Contender, 0, Attack * .9)};
        Frame.Units[0].HpP2 = Frame.Self.HpP2 / 2;
        Frame.Units[0].MaxHpP2 = Frame.Self.MaxHpP2;
        Frame.Units[1].HpP2 = Frame.Self.HpP2 / 10;
        Frame.Units[1].MaxHpP2 = Frame.Self.MaxHpP2;
        FLDOpponentPolicyState State;
        const auto Focus = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Test.TestTrue(TEXT("The rival nearest a kill is the one fought"), Focus.Mode == EMode::Engage
            && State.TargetHandle == Frame.Units[1].Handle);
    }

    // 战斗个性: the archetypes order the same thresholds, and one rival is farmed past by one and stepped away from by another.
    {
        const auto Balanced = LDOpponentPolicy::PersonaTerms(ELDOpponentPersona::Balanced);
        const auto Berserker = LDOpponentPolicy::PersonaTerms(ELDOpponentPersona::Berserker);
        const auto Survivor = LDOpponentPolicy::PersonaTerms(ELDOpponentPersona::Survivor);
        bGood &= Test.TestTrue(TEXT("Balanced plays the strategy's own lines"), Balanced.OpenWinBp == LDOpponentPolicy::ThreatOpenWinBp
            && Balanced.AvoidWinBp == LDOpponentPolicy::ThreatAvoidWinBp && Balanced.LeadBp == 10000);
        bGood &= Test.TestTrue(TEXT("The berserker opens on worse odds and leaves later than the survivor"),
            Berserker.OpenWinBp < Balanced.OpenWinBp && Balanced.OpenWinBp < Survivor.OpenWinBp
            && Berserker.BailWinBp < Survivor.BailWinBp && Berserker.LeadBp < Survivor.LeadBp);
        // A rival with the own health now on a pool 2.33 times the own: the mirror gives 1 / (1 + 2.33) = 30%.
        auto Frame = Base;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        Frame.Units[0].HpP2 = Frame.Self.HpP2;
        Frame.Units[0].MaxHpP2 = Frame.Self.MaxHpP2 * 233 / 100;
        FLDOpponentPolicyState Calm;
        bGood &= Test.TestTrue(TEXT("At 30% the balanced body neither fights nor flees"),
            LDOpponentPolicy::Decide(Frame, C, Calm).Mode == EMode::Farm);
        Frame.Self.Persona = ELDOpponentPersona::Survivor;
        FLDOpponentPolicyState Wary;
        const auto Away = LDOpponentPolicy::Decide(Frame, C, Wary);
        bGood &= Test.TestTrue(TEXT("At 30% the survivor steps away"), Away.Mode == EMode::Disengage
            && Away.Reason == ELDOpponentReason::AvoidStronger);
        Frame.Self.TacticsOff = LDOpponentTactic::Persona;
        FLDOpponentPolicyState Plain;
        bGood &= Test.TestTrue(TEXT("With personas off the survivor seat plays balanced"),
            LDOpponentPolicy::Decide(Frame, C, Plain).Mode == EMode::Farm);
    }

    // 记仇: a death right after a rival's blamed hits is his kill, and his rate is never read below a share of it again.
    {
        FLDOpponentPolicyState State;
        FLDOpponentDossier& Killer = State.Dossiers.AddDefaulted_GetRef();
        Killer.Contender = FGuid(0xE0, 0, 0, 2);
        Killer.ExposureMs = 2000.;
        Killer.StreakStartMs = 7500;
        Killer.LastHurtMs = 9500;
        FLDOpponentDossier& Bystander = State.Dossiers.AddDefaulted_GetRef();
        Bystander.Contender = FGuid(0xE0, 0, 0, 3);
        Bystander.ExposureMs = 2000.;
        Bystander.LastHurtMs = 1000;
        LDOpponentPolicy::NoteDeath(State, 10000, 40000);
        bGood &= Test.TestTrue(TEXT("The rival who hit last is charged with the kill"), State.Dossiers[0].Kills == 1
            && State.Dossiers[0].KillPerMs == 40000. / 2000. && State.Dossiers[1].Kills == 0);
        bGood &= Test.TestEqual(TEXT("His rate is at least the grudge's share of that kill"),
            LDOpponentPolicy::RivalDamagePerMs(State, FGuid(0xE0, 0, 0, 2), 0.), 20. * LDOpponentPolicy::GrudgeWeight);
    }

    // 预判撤退 / 对拼中止损: above the retreat line, a body that will not last the lead at the rate it is hurt leaves a fight
    // it is not winning; a fight under way that has turned under the bail line is left too. Without the tactic it stays.
    {
        auto Frame = Base;
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 * 40 / 100;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2 = Frame.Self.MaxHpP2;
        const auto Hurt = [&Frame]()
        {
            FLDOpponentPolicyState State;
            State.Generation = Frame.Generation;
            State.Life = Frame.Self.Life;
            // Losing the health it has left every second, by the smoothed rate. The latest sample lost nothing, so the
            // dossier is not fed: the mirror's 29% stays above the avoid line and the control isolates foresight.
            State.HurtPerMs = double(Frame.Self.HpP2) / 1000.;
            State.ThreatHpAtMs = Frame.Public.NowMs - 250;
            State.ThreatHpP2 = Frame.Self.HpP2;
            return State;
        };
        FLDOpponentPolicyState Dying = Hurt();
        const auto Leave = LDOpponentPolicy::Decide(Frame, C, Dying);
        bGood &= Test.TestTrue(TEXT("A body a second from death in a losing trade leaves at 40% health"),
            Leave.Mode == EMode::Disengage && Leave.Reason == ELDOpponentReason::Recover && Leave.Trace.bBailed);
        auto Off = Frame;
        Off.Self.TacticsOff = LDOpponentTactic::Foresight;
        FLDOpponentPolicyState Stays = Hurt();
        bGood &= Test.TestTrue(TEXT("Without foresight it waits for the retreat line"),
            LDOpponentPolicy::Decide(Off, C, Stays).Mode != EMode::Disengage);
        auto Final = Frame;
        Final.Public.Timeline.Stage = ELDMatchStage::FinalField;
        FLDOpponentPolicyState Holds = Hurt();
        bGood &= Test.TestFalse(TEXT("The final never retreats early"), LDOpponentPolicy::Decide(Final, C, Holds).Trace.bBailed);
        // A fight under way against a rival three times the own pool.
        Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2 = Frame.Self.MaxHpP2 * 3;
        const auto Fighting = [&Frame]()
        {
            FLDOpponentPolicyState State;
            State.Generation = Frame.Generation;
            State.Life = Frame.Self.Life;
            State.TargetHandle = Frame.Units[0].Handle;
            State.TargetEpoch = Frame.Units[0].Epoch;
            State.TargetEngagedAtMs = Frame.Public.NowMs - 1000;
            return State;
        };
        FLDOpponentPolicyState Turned = Fighting();
        bGood &= Test.TestTrue(TEXT("A fight that has turned under the bail line is left"),
            LDOpponentPolicy::Decide(Frame, C, Turned).Mode == EMode::Disengage);
        Off = Frame;
        Off.Self.TacticsOff = LDOpponentTactic::Foresight;
        FLDOpponentPolicyState Kept = Fighting();
        bGood &= Test.TestTrue(TEXT("Without foresight the fight is kept"), LDOpponentPolicy::Decide(Off, C, Kept).Mode == EMode::Engage);
    }

    // 决策追踪: a decision explains itself: the errands weighed (the farm among them) and the odds against the nearest rival.
    {
        auto Frame = Base;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 300, 0)};
        FLDOpponentPolicyState State;
        const auto Decision = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Test.TestTrue(TEXT("The trace lists the farm among the errands weighed and the odds against the rival"),
            Decision.Trace.Errands.ContainsByPredicate([](const TPair<uint8, double>& Each) { return Each.Key == 255; })
            && Decision.Trace.NearestWinBp > 0 && Decision.Trace.NearestWinBp < 10000);
    }

    // 顺手输出: walking in to the turf past a rival in reach, the ready Q goes at him; a legacy seat only walks.
    {
        auto Frame = Base;
        FinalFrame(Frame);
        Frame.Self.FootCm = Frame.Public.TurfCentreCm + FVector(0, Frame.Public.TurfRadiusCm + 600, 0);
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Frame.Self.FootCm.X + 150, Frame.Self.FootCm.Y)};
        FLDOpponentSource Bolt;
        Bolt.Slot = ELDOpponentSourceSlot::Q;
        Bolt.DefinitionId = Frame.Self.Actives[0].DefinitionId;
        Bolt.bReady = true;
        Bolt.RangeCm = 420;
        Frame.Self.Sources = {Bolt};
        FLDOpponentPolicyState State;
        const auto Poke = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Test.TestTrue(TEXT("A rival in reach on the walk in takes the ready Q"), Poke.Body.Kind == EBody::Activate
            && Poke.Body.Source == ELDOpponentSourceSlot::Q);
        Frame.Self.TacticsOff = LDOpponentTactic::Poke;
        FLDOpponentPolicyState Off;
        bGood &= Test.TestTrue(TEXT("Without it the walk goes on"), LDOpponentPolicy::Decide(Frame, C, Off).Body.Kind != EBody::Activate);
    }

    // 走位优先: a warning the body can walk out of in time is walked out of, the ready dash kept.
    {
        auto Frame = Base;
        WithoutCamps(Frame);
        FLDOpponentSource Dash;
        Dash.Slot = ELDOpponentSourceSlot::Dash;
        Dash.DefinitionId = TEXT("innate_dash");
        Dash.bReady = true;
        Dash.RangeCm = 450;
        Frame.Self.Sources.Add(Dash);
        FLDOpponentWarning Disc;
        Disc.Handle = FGuid(0xF4, 0, 0, 7);
        Disc.CentreCm = FVector(-20, 0, 0);
        Disc.RadiusCm = 120;
        Disc.RemainingMs = 3000;
        Frame.Warnings = {Disc};
        FLDOpponentPolicyState State;
        const TOptional<FLDOpponentBodyIntent> Dodge = LDOpponentPolicy::DodgeWarning(Frame, C, State);
        bGood &= Test.TestTrue(TEXT("A warning with time to walk out is walked out of"), Dodge.IsSet() && Dodge->Kind == EBody::MoveGround
            && FVector::Dist2D(Dodge->Point, Disc.CentreCm) > Disc.RadiusCm);
        Frame.Warnings[0].RemainingMs = 100;
        FLDOpponentPolicyState Late;
        const TOptional<FLDOpponentBodyIntent> Dashed = LDOpponentPolicy::DodgeWarning(Frame, C, Late);
        bGood &= Test.TestTrue(TEXT("One about to land is dashed out of"), Dashed.IsSet() && Dashed->Kind == EBody::Activate
            && Dashed->Source == ELDOpponentSourceSlot::Dash);
    }

    // 淫人王 step 2, the duel brain: a lock-on winding up on the own body waits out the drawn reaction time, then is walked out
    // of when the walk beats the blow, else parried (no dash here); fixed_parry parries at its fixed moment even when the blow
    // lands after the window; a brawl duel never retreats.
    {
        auto Frame = Base;
        WithoutCamps(Frame);
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 200, 0)};
        FLDOpponentDuel& Duel = Frame.Self.Duel;
        Duel.bOn = true;
        Duel.Family = ELDOpponentDuelFamily::Fists;
        Duel.ReactionMeanMs = 300;
        Duel.ReactionSdMs = 0;
        Duel.TickMs = 100;
        Duel.PreferCm = 150;
        Duel.RingCentreCm = FVector::ZeroVector;
        Duel.RingRadiusCm = 700;
        Duel.bParry = true;
        Duel.ParryWindowMs = 400;
        FLDOpponentDuelThreat Lock;
        Lock.Kind = ELDOpponentDuelThreatKind::Lock;
        Lock.Handle = FGuid(0xD7, 0, 0, 1);
        Lock.OriginCm = FVector(200, 0, 0);
        Lock.ReachCm = 300;
        Lock.StartAtMs = Frame.Public.NowMs;
        Lock.ImpactInMs = 900;
        Frame.DuelThreats = {Lock};
        FLDOpponentPolicyState State;
        const auto Early = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Test.TestTrue(TEXT("Before its reaction time the lock is not answered yet"), Early.DuelAnswer == 0 && !Early.bDuelParry
            && State.Duel.WakeAtMs == Frame.Public.NowMs + 250 && Early.Mode == EMode::Engage);
        auto Seen = Frame;
        Seen.Public.NowMs += 250;
        Seen.DuelThreats[0].ImpactInMs = 650;
        const auto Walked = LDOpponentPolicy::Decide(Seen, C, State);
        bGood &= Test.TestTrue(TEXT("With time enough it walks out of the lock's reach"), Walked.DuelAnswer == 1 && !Walked.bDuelParry
            && Walked.Body.Kind == EBody::MoveGround && FVector::Dist2D(Walked.Body.Point, Lock.OriginCm) > Lock.ReachCm);
        FLDOpponentPolicyState Late;
        auto Close = Frame;
        Close.DuelThreats[0].ImpactInMs = 250;
        Close.DuelThreats[0].StartAtMs = Frame.Public.NowMs - 300;
        const auto Parried = LDOpponentPolicy::Decide(Close, C, Late);
        bGood &= Test.TestTrue(TEXT("Too late to walk and no dash: the parry"), Parried.DuelAnswer == 3 && Parried.bDuelParry);
        Close.Self.Duel.ParryReadyAtMs = Close.Public.NowMs + 5000;
        FLDOpponentPolicyState Spent;
        const auto Taken = LDOpponentPolicy::Decide(Close, C, Spent);
        bGood &= Test.TestTrue(TEXT("With the parry cooling it is too late"), Taken.DuelAnswer == 5 && !Taken.bDuelParry);
        auto Fixed = Frame;
        Fixed.Self.Duel.Flaw = ELDOpponentDuelFlaw::FixedParry;
        Fixed.Public.NowMs += 250;
        Fixed.DuelThreats[0].ImpactInMs = 650;
        FLDOpponentPolicyState Baited;
        LDOpponentPolicy::Decide(Frame, C, Baited);
        const auto Bait = LDOpponentPolicy::Decide(Fixed, C, Baited);
        bGood &= Test.TestTrue(TEXT("fixed_parry parries at its fixed moment, the blow still 650 ms away"), Bait.bDuelParry);
        auto Low = Frame;
        Low.DuelThreats.Reset();
        Low.Self.HpP2 = Low.Self.MaxHpP2 / 5;
        // Outside a live ball (pick window, countdown, after a knockout) nothing is sent: no attack, no parry, no walk to a camp.
        auto Waiting = Frame;
        Waiting.Self.Duel.bLive = false;
        FLDOpponentPolicyState Waits;
        const auto Idle = LDOpponentPolicy::Decide(Waiting, C, Waits);
        bGood &= Test.TestTrue(TEXT("Between balls a duelist stands still"), !Idle.bDuelParry && Idle.Mode == EMode::Engage
            && (Idle.Body.Kind == EBody::None || Idle.Body.Kind == EBody::Stop));
        FLDOpponentPolicyState Stays;
        bGood &= Test.TestTrue(TEXT("A low body in a duel fights on"), LDOpponentPolicy::Decide(Low, C, Stays).Mode == EMode::Engage);
        // An open rival is gone in on after half a reaction by a body that takes the moment, and left alone by one that never does.
        auto Open = Frame;
        Open.DuelThreats.Reset();
        Open.Self.Duel.PunishBp = 10000;
        Open.Units = {Unit(2, ELDOpponentUnitKind::Contender, 450, 0)};
        Open.Units[0].bDuelOpen = true;
        FLDOpponentPolicyState Taker;
        LDOpponentPolicy::Decide(Open, C, Taker);
        bGood &= Test.TestTrue(TEXT("The open moment is taken a little later"), Taker.Duel.bPunish
            && Taker.Duel.PunishAtMs == Open.Public.NowMs + 100 && Taker.Duel.WakeAtMs == Taker.Duel.PunishAtMs);
        Open.Public.NowMs += 100;
        const auto Punished = LDOpponentPolicy::Decide(Open, C, Taker);
        bGood &= Test.TestTrue(TEXT("and it goes in"), Punished.Body.Kind == EBody::AttackUnit || Punished.Body.Kind == EBody::Activate
            || Punished.Body.Kind == EBody::Keep);
        Open.Self.Duel.PunishBp = 0;
        FLDOpponentPolicyState Passive;
        LDOpponentPolicy::Decide(Open, C, Passive);
        bGood &= Test.TestTrue(TEXT("A body that never punishes draws no"), Passive.Duel.FoeOpenSinceMs == Open.Public.NowMs && !Passive.Duel.bPunish);
        // Its own miss leaves it open: it neither casts nor punches, it gets away.
        auto Missed = Frame;
        Missed.DuelThreats.Reset();
        Missed.Self.Duel.ActLockUntilMs = Missed.Public.NowMs + 500;
        FLDOpponentPolicyState Sorry;
        const auto Backing = LDOpponentPolicy::Decide(Missed, C, Sorry);
        bGood &= Test.TestTrue(TEXT("In its own recovery it walks away"), Backing.Body.Kind == EBody::MoveGround
            && FVector::Dist2D(Backing.Body.Point, Missed.Units[0].FootCm) > 200.);
        // A windup that goes before its release is remembered as a feint of that skill; one that ran out, or a body that was
        // pushed out of it, is not. A new rival starts clean.
        auto Bluff = Frame;
        Bluff.DuelThreats.Reset();
        Bluff.Units[0].DuelCast = 7;
        Bluff.Units[0].DuelCastLeftMs = 500;
        FLDOpponentPolicyState Watch;
        LDOpponentPolicy::Decide(Bluff, C, Watch);
        Bluff.Public.NowMs += 200;
        Bluff.Units[0].DuelCast = 0;
        LDOpponentPolicy::Decide(Bluff, C, Watch);
        bGood &= Test.TestTrue(TEXT("A windup cut short is remembered"), Watch.DuelFeints.FindRef(7) == 1);
        Bluff.Units[0].DuelCast = 7;
        LDOpponentPolicy::Decide(Bluff, C, Watch);
        Bluff.Public.NowMs += 500;
        Bluff.Units[0].DuelCast = 0;
        LDOpponentPolicy::Decide(Bluff, C, Watch);
        bGood &= Test.TestTrue(TEXT("One that ran out is not"), Watch.DuelFeints.FindRef(7) == 1);
        // A push moves him as fast as a dash and spends none.
        auto Pushed = Frame;
        Pushed.DuelThreats.Reset();
        FLDOpponentPolicyState Sees;
        LDOpponentPolicy::Decide(Pushed, C, Sees);
        Pushed.Public.NowMs += 100;
        Pushed.Units[0].FootCm = FVector(500, 0, 0);
        Pushed.Units[0].bShoved = true;
        auto Dashed = Pushed;
        Dashed.Units[0].bShoved = false;
        FLDOpponentPolicyState SeesDash = Sees;
        LDOpponentPolicy::Decide(Pushed, C, Sees);
        LDOpponentPolicy::Decide(Dashed, C, SeesDash);
        bGood &= Test.TestTrue(TEXT("A push is not read as the rival's dash; a dash is"), Sees.Duel.FoeDashAtMs < 0
            && SeesDash.Duel.FoeDashAtMs == Dashed.Public.NowMs);
        // With the rails down and the edge upon it, it walks in before it fights on.
        auto Edge = Frame;
        Edge.DuelThreats.Reset();
        Edge.Self.Duel.bRailsDown = true;
        Edge.Self.FootCm = FVector(0, 680, 0);
        FLDOpponentPolicyState Rim;
        const auto In = LDOpponentPolicy::Decide(Edge, C, Rim);
        bGood &= Test.TestTrue(TEXT("The edge upon it, it walks in"), In.Body.Kind == EBody::MoveGround && In.Body.Point.Size2D() < 560.);
        // A bluff is cut at its share of the windup.
        auto Cut = Frame;
        Cut.DuelThreats.Reset();
        Cut.Order.Kind = ELDOpponentOrderKind::Action;
        Cut.Order.Status = ELDOpponentOrderStatus::Active;
        Cut.Self.Duel.WindupFromMs = Cut.Public.NowMs - 100;
        Cut.Self.Duel.WindupUntilMs = Cut.Public.NowMs + 400;
        FLDOpponentPolicyState Bluffs;
        LDOpponentPolicy::Decide(Cut, C, Bluffs);
        Bluffs.Duel.bFeint = true;
        Bluffs.Duel.CastAtMs = Cut.Public.NowMs - 100;
        bGood &= Test.TestTrue(TEXT("The bluff runs on at first"), !LDOpponentPolicy::Decide(Cut, C, Bluffs).bDuelFeint
            && Bluffs.Duel.WakeAtMs == Cut.Public.NowMs + 200);
        Cut.Public.NowMs += 200;
        bGood &= Test.TestTrue(TEXT("and is cut short of its release"), LDOpponentPolicy::Decide(Cut, C, Bluffs).bDuelFeint);
        // stays_home holds its spot, but a rival who keeps away for DuelHomePatienceMs still gets a fight: it moves next to him.
        auto Home = Frame;
        Home.DuelThreats.Reset();
        Home.Self.Duel.Flaw = ELDOpponentDuelFlaw::StaysHome;
        Home.Self.Duel.Family = ELDOpponentDuelFamily::Zone;
        Home.Self.Duel.PreferCm = 450;
        Home.Units = {Unit(2, ELDOpponentUnitKind::Contender, 0, 650)};
        FLDOpponentPolicyState Holder;
        const auto Held = LDOpponentPolicy::Decide(Home, C, Holder);
        bGood &= Test.TestTrue(TEXT("stays_home holds its spot at first"), Held.Body.Kind != EBody::MoveGround && Held.Body.Kind != EBody::AttackUnit);
        Home.Public.NowMs += LDOpponentPolicy::DuelHomePatienceMs;
        const auto Moved = LDOpponentPolicy::Decide(Home, C, Holder);
        bGood &= Test.TestTrue(TEXT("and goes for a rival who keeps away"), Moved.Body.Kind == EBody::AttackUnit
            && Moved.Body.Handle == Home.Units[0].Handle);
        // A ranged family's rhythm: nothing to cast, it comes in to punch (that fills its bar); right after a cast it steps back;
        // a cast that is up but out of reach is walked into its reach, not waited for at the family's distance.
        auto Far = Frame;
        Far.DuelThreats.Reset();
        Far.Self.Duel.Family = ELDOpponentDuelFamily::Element;
        Far.Self.Duel.PreferCm = 550;
        FLDOpponentPolicyState Empty;
        bGood &= Test.TestTrue(TEXT("With nothing to cast a ranged body comes in to punch"),
            LDOpponentPolicy::Decide(Far, C, Empty).Body.Kind == EBody::AttackUnit);
        Empty.Duel.CastAtMs = Far.Public.NowMs;
        const auto Kite = LDOpponentPolicy::Decide(Far, C, Empty);
        bGood &= Test.TestTrue(TEXT("Right after a cast it steps back"), Kite.Body.Kind == EBody::MoveGround
            && FVector::Dist2D(Kite.Body.Point, Far.Units[0].FootCm) > 200.);
        FLDOpponentSource Short;
        Short.Slot = ELDOpponentSourceSlot::Q;
        Short.DefinitionId = Far.Self.Actives[0].DefinitionId;
        Short.bReady = true;
        Short.RangeCm = 420;
        Far.Self.Sources = {Short};
        Far.Units[0].FootCm = FVector(0, 600, 0);
        FLDOpponentPolicyState Reaching;
        const auto StepIn = LDOpponentPolicy::Decide(Far, C, Reaching);
        bGood &= Test.TestTrue(TEXT("A cast out of reach is walked into reach"), StepIn.Body.Kind == EBody::MoveGround
            && FVector::Dist2D(StepIn.Body.Point, Far.Units[0].FootCm) < Short.RangeCm);
    }

    // 回头拼: a recovering body with a nearly dead pursuer in attack range turns on him.
    {
        auto Frame = Base;
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Attack - 10, 0)};
        Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2.GetValue() / 20;
        FLDOpponentPolicyState State;
        bGood &= Test.TestTrue(TEXT("A beaten pursuer in reach is fought, not run from"),
            LDOpponentPolicy::Decide(Frame, C, State).Mode == EMode::Engage);
        Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2;
        FLDOpponentPolicyState Healthy;
        bGood &= Test.TestTrue(TEXT("A healthy pursuer in reach is still run from"),
            LDOpponentPolicy::Decide(Frame, C, Healthy).Mode == EMode::Disengage);
    }

    // 恢复中清野: between the retreat and resume lines, with nothing hostile in sight, the body farms instead of standing still.
    {
        auto Frame = Base;
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 * (C.Get().Parameters.AI.ResumeFarmHPBp - 100) / 10000;
        FLDOpponentPolicyState State;
        State.Generation = Frame.Generation;
        State.Life = Frame.Self.Life;
        State.bRecovering = true;
        const auto Farm = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Expect(Test, TEXT("A recovering body with nothing hostile in sight farms the low camp"), Farm, EMode::Farm,
            EBody::MoveGround, TEXT("l1"));
        Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Frame.Order.Status = ELDOpponentOrderStatus::Active;
        Frame.Order.POI = TEXT("l1");
        Frame.Self.FootCm = FVector(1900, 100, 0);
        Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
        const auto Fight = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Test.TestTrue(TEXT("The camp it chose is fought, not fled as a threat"), Fight.Mode == EMode::Farm);
        Frame.Order.Status = ELDOpponentOrderStatus::None;
        State.VisitEngagedAtMs = Frame.Public.NowMs;
        bGood &= Test.TestTrue(TEXT("Its engaged camp's members are no threat to the recovery farm"),
            LDOpponentPolicy::Decide(Frame, C, State).Mode == EMode::Farm);
        Frame.Units.Add(Unit(2, ELDOpponentUnitKind::Contender, 2600, 100));
        bGood &= Test.TestTrue(TEXT("A rival in sight ends the recovery farm"),
            LDOpponentPolicy::Decide(Frame, C, State).Mode == EMode::Disengage);
    }

    // 残血收尾: falling under the retreat line with the camp's last member nearly down finishes it while nothing hostile is seen.
    {
        auto Frame = Base;
        Frame.Self.FootCm = FVector(1900, 100, 0);
        Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
        Frame.Units = {Unit(1, ELDOpponentUnitKind::CampMember, 2000, 100, TEXT("monster_scavenger"))};
        Frame.Units[0].HpP2 = Frame.Units[0].MaxHpP2.GetValue() / 10;
        FLDOpponentPolicyState State;
        State.Generation = Frame.Generation;
        State.Life = Frame.Self.Life;
        State.VisitPOI = TEXT("l1");
        State.VisitEngagedAtMs = Frame.Public.NowMs - 1000;
        State.TargetHandle = Frame.Units[0].Handle;
        State.TargetEpoch = Frame.Units[0].Epoch;
        FLDOpponentPolicyState Seen = State;
        bGood &= Test.TestTrue(TEXT("The last member nearly down is finished"), LDOpponentPolicy::Decide(Frame, C, State).Mode == EMode::Farm);
        Frame.Units.Add(Unit(2, ELDOpponentUnitKind::Contender, 2600, 100));
        bGood &= Test.TestTrue(TEXT("With a rival in sight the body retreats as before"),
            LDOpponentPolicy::Decide(Frame, C, Seen).Mode == EMode::Disengage);
    }

    // 终局重整: outside the turf, a rival inside it who would win alone is waited out at the edge until a third body takes him
    // on or the wait runs out.
    {
        auto Frame = Base;
        FinalFrame(Frame);
        const FVector Centre = Frame.Public.TurfCentreCm;
        const double Radius = Frame.Public.TurfRadiusCm;
        Frame.Self.FootCm = Centre + FVector(0, Radius + 900, 0);
        FLDOpponentUnit Holder = Unit(2, ELDOpponentUnitKind::Contender, Centre.X, Centre.Y);
        Holder.MaxHpP2 = Frame.Self.MaxHpP2 * 3;
        Holder.HpP2 = Holder.MaxHpP2;
        Frame.Units = {Holder};
        FLDOpponentPolicyState State;
        const auto Hold = LDOpponentPolicy::Decide(Frame, C, State);
        const bool bOutside = Hold.Body.Kind == EBody::MoveGround && FVector::Dist2D(Hold.Body.Point, Centre) > Radius;
        bGood &= Test.TestTrue(TEXT("A turf held by a rival who wins alone is waited out beyond its edge"),
            Hold.Mode == EMode::Contest && bOutside);
        auto Brawl = Frame;
        Brawl.Units.Add(Unit(3, ELDOpponentUnitKind::Contender, Centre.X + 100, Centre.Y));
        FLDOpponentPolicyState Join;
        const auto Joined = LDOpponentPolicy::Decide(Brawl, C, Join);
        bGood &= Test.TestTrue(TEXT("Once a third body takes him on the turf is walked into"),
            Joined.Body.Kind == EBody::MoveGround && FVector::Dist2D(Joined.Body.Point, Centre) < Radius);
        FLDOpponentPolicyState Waited;
        Waited.Generation = Frame.Generation;
        Waited.Life = Frame.Self.Life;
        Waited.FinalHoldSinceMs = Frame.Public.NowMs - LDOpponentPolicy::FinalHoldMaxMs - 1;
        const auto Late = LDOpponentPolicy::Decide(Frame, C, Waited);
        bGood &= Test.TestTrue(TEXT("A healthy body that waited its longest goes in"),
            Late.Body.Kind == EBody::MoveGround && FVector::Dist2D(Late.Body.Point, Centre) < Radius);
    }
    return bGood;
}

bool RunRecoveryEscapeKept(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(Test, C, Frame)) { return false; }
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    const FLDOpponentUnit Pursuer = Unit(2, ELDOpponentUnitKind::Contender, 300, 0);
    FLDOpponentPolicyState State;
    Frame.Units = {Pursuer};
    const auto Fled = LDOpponentPolicy::Decide(Frame, C, State);
    bool bGood = Expect(Test, TEXT("Below the retreat line a visible threat comes first"),
        Fled, EMode::Disengage, EBody::MoveGround, TEXT("l3"));
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = Fled.Body.POI;
    bool bKept = true;
    for (int32 Glimpse = 0; Glimpse < 6; ++Glimpse)
    {
        Frame.Units.Reset();
        if (Glimpse % 2) { Frame.Units.Add(Pursuer); }
        const auto Step = LDOpponentPolicy::Decide(Frame, C, State);
        bKept &= Expect(Test, FString::Printf(TEXT("Glimpse %d: the escape under way keeps walking instead of re-ranking or turning to an errand"),
            Glimpse), Step, EMode::Disengage, EBody::Keep, TEXT("l3"));
    }
    bGood &= bKept;
    Frame.Units.Reset();
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    const auto Arrived = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= Expect(Test, TEXT("Arrived and unseen, the recovering body waits on regeneration"), Arrived, EMode::Disengage,
        EBody::None) && Test.TestTrue(TEXT("Waiting is a recovery decision"), Arrived.Reason == ELDOpponentReason::Recover);
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("l1");
    Frame.Units = {Pursuer};
    bGood &= Expect(Test, TEXT("A threat seen on a later walk starts a new escape"),
        LDOpponentPolicy::Decide(Frame, C, State), EMode::Disengage, EBody::MoveGround);
    return bGood;
}

// 连体婴: a body tied to a rival cannot walk away from it (the rope reels it back every step), so instead of running it fights
// the partner, even below its retreat line; a rope to somebody else changes nothing.
bool RunTetherPartner(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(Test, C, Frame)) { return false; }
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    const FLDOpponentUnit Partner = Unit(2, ELDOpponentUnitKind::Contender, 300, 0);
    const FLDOpponentUnit Stranger = Unit(3, ELDOpponentUnitKind::Contender, 450, 200);
    Frame.Units = {Partner};
    Frame.Public.Daily = ELDDailyModifier::Tether;
    FLDOpponentPolicyState Untied;
    bool bGood = Test.TestTrue(TEXT("Untied and below the retreat line the body runs"), LDOpponentPolicy::Decide(Frame, C, Untied).Mode
        == EMode::Disengage);
    FLDDailyTetherView Rope;
    Rope.A = Partner.ContenderId;
    Rope.B = Frame.Self.ContenderId;
    Rope.EndsAtMs = 60000;
    Rope.LengthCm = 600.f;
    Frame.Public.Tethers = {Rope};
    FLDOpponentPolicyState Tied;
    const FLDOpponentDecision Fight = LDOpponentPolicy::Decide(Frame, C, Tied);
    bGood &= Test.TestTrue(FString::Printf(TEXT("Tied, it fights its partner instead of running (mode %u)"), uint8(Fight.Mode)),
        Fight.Mode == EMode::Engage && Fight.Body.Handle == Partner.Handle);
    Frame.Units = {Stranger, Partner};
    FLDOpponentPolicyState Crowded;
    const FLDOpponentDecision Kept = LDOpponentPolicy::Decide(Frame, C, Crowded);
    bGood &= Test.TestTrue(TEXT("with another rival in sight too"), Kept.Mode == EMode::Engage && Kept.Body.Handle == Partner.Handle);
    Rope.B = Stranger.ContenderId;
    Frame.Public.Tethers = {Rope};
    FLDOpponentPolicyState Others;
    bGood &= Test.TestTrue(TEXT("A rope between two others leaves the body's own choice alone"),
        LDOpponentPolicy::Decide(Frame, C, Others).Mode == EMode::Disengage);
    return bGood;
}

bool RunAirdrop(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, -3300));
    Base.Self.FootCm = FVector(500, -500, 0);

    auto Frame = Base;
    FLDOpponentPolicyState Farmer;
    bool bGood = Expect(Test, TEXT("Without a public drop the healthy body farms"),
        LDOpponentPolicy::Decide(Frame, C, Farmer), EMode::Farm, EBody::MoveGround);
    {
        // Utility errands: the wait for the landing is part of the drop's time. Phase 2D made the first-field drop 220 XP + 2
        // points (~293 XP at L1, ~6.5 XP/s over the 45 s wait), which already outpays an L1 clear of the scavenger camp
        // beside the point, so the body holds the point; without the drop it farms that camp.
        auto Early = Base;
        Early.Public.AirdropPOI = TEXT("airdrop_s");
        Early.Self.FootCm = FVector(20, -3300, 0);
        Early.Public.FieldNowMs = 0;
        FLDOpponentPolicyState Idle;
        bGood &= Test.TestEqual(TEXT("Phase 2D: 45 s before the landing the head prize outpays the L1 camp beside the point"),
            LDOpponentPolicy::Decide(Early, C, Idle).Mode, EMode::Airdrop);
        auto NoDrop = Early;
        NoDrop.Public.AirdropPOI = NAME_None;
        FLDOpponentPolicyState Farming;
        bGood &= Test.TestEqual(TEXT("Without the drop the same body farms the camp beside the point"),
            LDOpponentPolicy::Decide(NoDrop, C, Farming).Mode, EMode::Farm);
    }
    // The mechanics below hold a drop about to land, which pays more per second than any camp.
    Base.Public.FieldNowMs = C.Get().Parameters.AirdropLandMs[0] - 1000;
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    FLDOpponentPolicyState Runner;
    const auto Run = LDOpponentPolicy::Decide(Frame, C, Runner);
    bGood &= Expect(Test, TEXT("D26: an announced drop draws a healthy body to its public point"), Run, EMode::Airdrop,
        EBody::MoveGround, TEXT("airdrop_s"))
        && Test.TestTrue(TEXT("Going for the drop is its own reason"), Run.Reason == ELDOpponentReason::ContestAirdrop);
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = TEXT("airdrop_s");
    bGood &= Expect(Test, TEXT("The walk to the drop keeps its order"), LDOpponentPolicy::Decide(Frame, C, Runner),
        EMode::Airdrop, EBody::Keep, TEXT("airdrop_s"));
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Self.FootCm = FVector(20, -3300, 0);
    FLDOpponentPolicyState Waiter;
    bGood &= Expect(Test, TEXT("On the point the body waits for the landing instead of re-ordering the walk"),
        LDOpponentPolicy::Decide(Frame, C, Waiter), EMode::Airdrop, EBody::None);
    Frame.Public.bAirdropLanded = true;
    bGood &= Expect(Test, TEXT("A landed drop under the body is held the same way until the authority grants it"),
        LDOpponentPolicy::Decide(Frame, C, Waiter), EMode::Airdrop, EBody::None);
    {
        // A crowded or kept-clear point ends the walk short of the middle: inside the pickup radius the body never
        // re-orders it, while a live walk there still finishes and a body outside the radius still walks in.
        const double Radius = C.Get().Parameters.AirdropPickupRadiusCm.Numerator / double(C.Get().Parameters.AirdropPickupRadiusCm.Denominator);
        auto Short = Base;
        Short.Public.AirdropPOI = TEXT("airdrop_s");
        Short.Self.FootCm = FVector(Radius * .7, -3300, 0);
        FLDOpponentPolicyState Stopped;
        bGood &= Expect(Test, TEXT("A walk that ended inside the pickup radius is not ordered again"),
            LDOpponentPolicy::Decide(Short, C, Stopped), EMode::Airdrop, EBody::None);
        Short.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Short.Order.Status = ELDOpponentOrderStatus::Active;
        Short.Order.POI = TEXT("airdrop_s");
        bGood &= Expect(Test, TEXT("A live walk inside the pickup radius keeps going to the middle"),
            LDOpponentPolicy::Decide(Short, C, Stopped), EMode::Airdrop, EBody::Keep, TEXT("airdrop_s"));
        Short.Order.POI = TEXT("elsewhere");
        bGood &= Expect(Test, TEXT("A live walk elsewhere stops inside the pickup radius"),
            LDOpponentPolicy::Decide(Short, C, Stopped), EMode::Airdrop, EBody::Stop);
        FLDOpponentPolicyState Held;
        LDOpponentPolicy::RecordWalkAdmission(Held, FLDOpponentRetryKey(), true, Short.Self, Short.Public.NowMs, C.Get().Parameters.AI);
        bGood &= Expect(Test, TEXT("Held walking does not keep a walk elsewhere inside the pickup radius"),
            LDOpponentPolicy::Decide(Short, C, Held), EMode::Airdrop, EBody::Stop);
        Short = Base;
        Short.Public.AirdropPOI = TEXT("airdrop_s");
        Short.Self.FootCm = FVector(Radius * 1.3, -3300, 0);
        FLDOpponentPolicyState Outside;
        bGood &= Expect(Test, TEXT("Outside the pickup radius the body walks in"),
            LDOpponentPolicy::Decide(Short, C, Outside), EMode::Airdrop, EBody::MoveGround, TEXT("airdrop_s"));
    }
    {
        // Review1-D: a visible rival nearer to the drop with a pool above AI.ArenaOutmatchMaxHPRatio (1.6x) of the own takes
        // it from this body (the arena's outmatch rule); an even rival there does not.
        auto Even = Base;
        Even.Public.AirdropPOI = TEXT("airdrop_s");
        Even.Units = {Unit(2, ELDOpponentUnitKind::Contender, 0, -3000)};
        Even.Units[0].MaxHpP2 = Even.Units[0].HpP2 = Even.Self.MaxHpP2;
        FLDOpponentPolicyState EvenState;
        bGood &= Test.TestTrue(TEXT("An even rival nearer to the drop does not turn the body away"),
            LDOpponentPolicy::Decide(Even, C, EvenState).Reason == ELDOpponentReason::ContestAirdrop);
        auto Outmatched = Even;
        Outmatched.Units[0].MaxHpP2 = Outmatched.Units[0].HpP2 = Outmatched.Self.MaxHpP2 * 2;
        FLDOpponentPolicyState OutmatchedState;
        bGood &= Test.TestTrue(TEXT("A rival above 1.6x the own pool nearer to the drop turns the body away from it"),
            LDOpponentPolicy::Decide(Outmatched, C, OutmatchedState).Reason != ELDOpponentReason::ContestAirdrop);
        auto Hurt = Outmatched;
        Hurt.Self.HpP2 = Hurt.Self.MaxHpP2 / 5;
        FLDOpponentPolicyState HurtState;
        bGood &= Test.TestTrue(TEXT("Nor does a hurt body take that drop to recover"),
            LDOpponentPolicy::Decide(Hurt, C, HurtState).Reason != ELDOpponentReason::ContestAirdrop);
    }

    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestTrue(TEXT("An injured body uses the airdrop as a recovery opportunity"),
        LDOpponentPolicy::Decide(Frame, C, Hurt).Reason == ELDOpponentReason::ContestAirdrop);
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("unknown_point");
    FLDOpponentPolicyState Stray;
    bGood &= Test.TestTrue(TEXT("A drop that names no public airdrop point is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Stray).Reason != ELDOpponentReason::ContestAirdrop);

    // #198 outer §5: a camp marker adds its tier's attribute points (valued per PointXP) to its camp's farm rate, under the
    // ordinary camp entry rules; it no longer outranks a better rate by itself.
    Frame = Base;
    FLDOpponentPolicyState Plain;
    bGood &= Expect(Test, TEXT("Without a marker the nearest camp is farmed"), LDOpponentPolicy::Decide(Frame, C, Plain),
        EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame.Public.MarkedCamps = {TEXT("l3")};
    FLDOpponentPolicyState Marked;
    bGood &= Expect(Test, TEXT("A marker on a Low camp pays no points, so it does not pull the farm off the best rate"),
        LDOpponentPolicy::Decide(Frame, C, Marked), EMode::Farm, EBody::MoveGround, TEXT("l1"));
    Frame.Public.MarkedCamps = {TEXT("h2")};
    FLDOpponentPolicyState Weak;
    bGood &= Expect(Test, TEXT("A body below the high-camp entry does not enter a marked High camp"),
        LDOpponentPolicy::Decide(Frame, C, Weak), EMode::Farm, EBody::MoveGround, TEXT("l1"));
    if (!ProjectLevel(Test, C, 10, Frame.Self.Attributes)) { return false; }
    Frame.Self.Level = 10;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 = Frame.Self.Attributes.MaxHPP2;
    FLDOpponentPolicyState Grown;
    bGood &= Expect(Test, TEXT("A marked High camp's points outweigh the walk past a nearer unmarked High camp"),
        LDOpponentPolicy::Decide(Frame, C, Grown), EMode::Farm, EBody::MoveGround, TEXT("h2"));
    Frame.Public.MarkedCamps.Reset();
    FLDOpponentPolicyState Unmarked;
    bGood &= Expect(Test, TEXT("Without the marker the nearer High camp pays more per second"),
        LDOpponentPolicy::Decide(Frame, C, Unmarked), EMode::Farm, EBody::MoveGround, TEXT("h1"));
    // D3: the own commission's camps add their route's reward the same way; a done, void or expired camp adds nothing.
    {
        auto Own = Frame;
        Own.Self.Commission.Segment = 2;
        Own.Self.Commission.Phase = ELDCommissionPhase::Open;
        Own.Self.Commission.EliteRewardXP = 393;
        Own.Self.Commission.MidRewardXP = 235;
        Own.Self.Commission.EndsAtT = Own.Public.FieldNowMs + 60000;
        FLDCommissionCampView Camp;
        Camp.CampId = TEXT("h2");
        Own.Self.Commission.Camps = {Camp};
        FLDOpponentPolicyState Commissioned;
        bGood &= Expect(Test, TEXT("A commissioned High camp's reward outweighs the walk past a nearer High camp"),
            LDOpponentPolicy::Decide(Own, C, Commissioned), EMode::Farm, EBody::MoveGround, TEXT("h2"));
        Own.Self.Commission.Camps[0].bDone = true;
        FLDOpponentPolicyState Done;
        bGood &= Expect(Test, TEXT("A commission camp already cleared adds nothing"),
            LDOpponentPolicy::Decide(Own, C, Done), EMode::Farm, EBody::MoveGround, TEXT("h1"));
        Own.Self.Commission.Camps[0].bDone = false;
        Own.Self.Commission.EndsAtT = Own.Public.FieldNowMs;
        FLDOpponentPolicyState Expired;
        bGood &= Expect(Test, TEXT("A commission past its segment's end adds nothing"),
            LDOpponentPolicy::Decide(Own, C, Expired), EMode::Farm, EBody::MoveGround, TEXT("h1"));
    }
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Public.MarkedCamps = {TEXT("l3")};
    FLDOpponentPolicyState Both;
    bGood &= Test.TestTrue(TEXT("A live airdrop outranks farming a marked camp"),
        LDOpponentPolicy::Decide(Frame, C, Both).Reason == ELDOpponentReason::ContestAirdrop);

    return bGood;
}

bool RunHuntLeader(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, -3300));
    Base.Self.FootCm = FVector(500, -500, 0);
    Base.Self.Level = uint8(C.Get().Parameters.LeaderMinLevel);
    Base.Public.Leader = FGuid(0xE0, 0, 0, 7);
    Base.Public.LeaderCircleCentreCm = FVector(1400, 1400, 0);
    auto IsHunt = [](const FLDOpponentDecision& D) { return D.Reason == ELDOpponentReason::HuntLeader; };

    auto Frame = Base;
    FLDOpponentPolicyState Hunter;
    const auto Hunt = LDOpponentPolicy::Decide(Frame, C, Hunter);
    bool bGood = Expect(Test, TEXT("D27: a strong healthy body walks to the public place nearest the leader's circle"), Hunt,
        EMode::Explore, EBody::MoveGround, TEXT("h1"))
        && Test.TestTrue(TEXT("Hunting the leader is its own reason"), IsHunt(Hunt));
    Frame = Base;
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    Frame.Order.POI = TEXT("h1");
    FLDOpponentPolicyState Arrived;
    const auto Again = LDOpponentPolicy::Decide(Frame, C, Arrived);
    bGood &= Test.TestFalse(TEXT("D27: a hunt place just reached is not ordered again at every decision"),
        Again.Body.Kind == EBody::MoveGround && Again.Body.POI == FName(TEXT("h1")));
    // A second public place inside the circle: after h1 the hunt walks on to it, and while that walk is pending or under
    // way the place just reached is not ordered again (no turnback).
    auto Wider = Base;
    Wider.POIs.Add(POI(TEXT("s01"), ELDOpponentPOIKind::Spawn, 1400, 600));
    Frame = Wider;
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    Frame.Order.POI = TEXT("h1");
    FLDOpponentPolicyState Onward;
    const auto Next = LDOpponentPolicy::Decide(Frame, C, Onward);
    bGood &= Expect(Test, TEXT("D27: after the nearest place the hunt walks on to the next one in the circle"), Next,
        EMode::Explore, EBody::MoveGround, TEXT("s01"));
    for (const ELDOpponentOrderStatus Walking : {ELDOpponentOrderStatus::Pending, ELDOpponentOrderStatus::Active})
    {
        Frame = Wider;
        Frame.Public.NowMs += 250;
        Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Frame.Order.Status = Walking;
        Frame.Order.POI = TEXT("s01");
        const auto During = LDOpponentPolicy::Decide(Frame, C, Onward);
        bGood &= Test.TestFalse(FString::Printf(TEXT("D27: the walk to the next place (status %u) is not turned back to the place just reached"),
            uint8(Walking)), During.Body.Kind == EBody::MoveGround && During.Body.POI == FName(TEXT("h1")));
    }
    Frame = Base;
    Frame.Self.Level = uint8(C.Get().Parameters.LeaderMinLevel - 1);
    FLDOpponentPolicyState Weak;
    bGood &= Test.TestFalse(TEXT("A body below the notice's minimum level does not hunt"), IsHunt(LDOpponentPolicy::Decide(Frame, C, Weak)));
    Frame = Base;
    Frame.Public.Leader = Frame.Self.ContenderId;
    FLDOpponentPolicyState Named;
    bGood &= Test.TestFalse(TEXT("The named leader does not hunt itself"), IsHunt(LDOpponentPolicy::Decide(Frame, C, Named)));
    Frame = Base;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestFalse(TEXT("A hurt body does not hunt"), IsHunt(LDOpponentPolicy::Decide(Frame, C, Hurt)));
    Frame = Base;
    Frame.Public.LeaderCircleCentreCm = FVector(-3000, 0, 0);
    FLDOpponentPolicyState Empty;
    bGood &= Test.TestFalse(TEXT("A circle with no public place inside gives no place to hunt"),
        IsHunt(LDOpponentPolicy::Decide(Frame, C, Empty)));
    Frame = Base;
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.Public.FieldNowMs = C.Get().Parameters.AirdropLandMs[0] - 1000;
    Frame.Self.FootCm = FVector(0, -2800, 0);
    FLDOpponentPolicyState Both;
    bGood &= Test.TestTrue(TEXT("A drop beside the body about to land pays more per second than the hunt"),
        LDOpponentPolicy::Decide(Frame, C, Both).Reason == ELDOpponentReason::ContestAirdrop);
    Frame = Base;
    Frame.Public.Leader.Invalidate();
    FLDOpponentPolicyState Nobody;
    bGood &= Expect(Test, TEXT("Without a named leader the body farms"), LDOpponentPolicy::Decide(Frame, C, Nobody),
        EMode::Farm, EBody::MoveGround);
    return bGood;
}

bool RunAvoidBoss(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.Self.FootCm = FVector(500, -500, 0);
    // Below AI.HighCampEntryHPRatio (a healthy body contests the Boss instead) but above the recovery threshold.
    Base.Self.HpP2 = Base.Self.MaxHpP2 * 6 / 10;
    const TCHAR* Dean = *C.Get().Boss.Id;
    auto IsAvoid = [](const FLDOpponentDecision& D) { return D.Reason == ELDOpponentReason::AvoidBoss; };

    auto Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    FLDOpponentPolicyState Near;
    const auto Step = LDOpponentPolicy::Decide(Frame, C, Near);
    bool bGood = Expect(Test, TEXT("D26: a worn body inside the Boss's acquire band steps away from it"), Step,
        EMode::Disengage, EBody::MoveGround)
        && Test.TestTrue(TEXT("Stepping away from the Boss is its own reason"), IsAvoid(Step))
        && Test.TestTrue(TEXT("It walks away from the Boss, not past it"),
            FVector::DotProduct((Frame.POIs.FindByPredicate([&Step](const FLDOpponentPOI& P) { return P.Id == Step.Body.POI; })->FootCm
                - Frame.Self.FootCm).GetSafeNormal2D(), (Frame.Self.FootCm - FVector(700, -400, 0)).GetSafeNormal2D()) >= 0);
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 2500, -500, Dean)};
    FLDOpponentPolicyState Far;
    bGood &= Test.TestFalse(TEXT("Out of the band a worn body carries on"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Far)));
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
    FLDOpponentPolicyState Hurt;
    bGood &= Expect(Test, TEXT("A hurt body near the Boss escapes as recovery"), LDOpponentPolicy::Decide(Frame, C, Hurt),
        EMode::Disengage, EBody::MoveGround);
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, TEXT("monster_scavenger"))};
    FLDOpponentPolicyState Camp;
    bGood &= Test.TestFalse(TEXT("A camp member is not the Boss"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Camp)));
    // A healthy body (at least AI.HighCampEntryHPRatio) contests a seen Boss.
    Frame = Base;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    FLDOpponentPolicyState Healthy;
    const auto Fight = LDOpponentPolicy::Decide(Frame, C, Healthy);
    bGood &= Test.TestTrue(TEXT("A healthy body fights the Boss instead of stepping away"),
        Fight.Mode == EMode::Engage && Fight.Reason == ELDOpponentReason::EngageTarget && !IsAvoid(Fight));
    return bGood;
}

// #160: the Opponent scenario saw a body flip every decision between stepping away from the Boss and the errand that led
// back to it (Farm against AvoidBoss), a new order each time.
bool RunBossEscapeKept(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.Self.FootCm = FVector(500, -500, 0);
    // Below AI.HighCampEntryHPRatio (a healthy body contests the Boss instead) but above the recovery threshold.
    Base.Self.HpP2 = Base.Self.MaxHpP2 * 6 / 10;
    const TCHAR* Dean = *C.Get().Boss.Id;
    auto IsAvoid = [](const FLDOpponentDecision& D) { return D.Reason == ELDOpponentReason::AvoidBoss; };

    auto Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    FLDOpponentPolicyState State;
    const auto Step = LDOpponentPolicy::Decide(Frame, C, State);
    bool bGood = Expect(Test, TEXT("Inside the band the body walks away from the Boss"), Step, EMode::Disengage, EBody::MoveGround)
        && Test.TestTrue(TEXT("The walk away is an escape from the Boss"), State.bEscapingBoss);
    const FName Retreat = Step.Body.POI;
    // The walk is under way, the body has left the band and the Boss is still in sight: without the escape this frame
    // turns back to farming (the Far case of AvoidBoss).
    auto Away = Base;
    Away.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 2500, -500, Dean)};
    Away.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Away.Order.POI = Retreat;
    for (const ELDOpponentOrderStatus Walking : {ELDOpponentOrderStatus::Pending, ELDOpponentOrderStatus::Active})
    {
        Frame = Away;
        Frame.Public.NowMs += 250;
        Frame.Order.Status = Walking;
        const auto During = LDOpponentPolicy::Decide(Frame, C, State);
        bGood &= Expect(Test, FString::Printf(TEXT("Out of the band the escape (status %u) walks on to its place"), uint8(Walking)),
            During, EMode::Disengage, EBody::Keep, Retreat) && Test.TestTrue(TEXT("Still an escape from the Boss"), IsAvoid(During));
    }
    FLDOpponentPolicyState Fresh;
    Frame = Away;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    bGood &= Test.TestFalse(TEXT("A body that was not escaping carries on out of the band"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Fresh)));
    // The walk arrived: the escape is over even with the Boss in sight.
    FLDOpponentPolicyState Arrived = State;
    Frame = Away;
    Frame.Order.Status = ELDOpponentOrderStatus::Completed;
    bGood &= Test.TestFalse(TEXT("An escape ends when its walk has arrived"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Arrived)))
        && Test.TestFalse(TEXT("The arrived escape is forgotten"), Arrived.bEscapingBoss);
    // The Boss went out of sight: the errand resumes.
    FLDOpponentPolicyState Unseen = State;
    Frame = Away;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Units.Reset();
    bGood &= Test.TestFalse(TEXT("An escape ends once the Boss is out of sight"), IsAvoid(LDOpponentPolicy::Decide(Frame, C, Unseen)))
        && Test.TestFalse(TEXT("The unseen Boss's escape is forgotten"), Unseen.bEscapingBoss);
    // Back inside the band the body steps away again and keeps its place while that still leads away.
    FLDOpponentPolicyState Again = State;
    Frame = Base;
    Frame.Units = {Unit(9, ELDOpponentUnitKind::CampMember, 700, -400, Dean)};
    Frame.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Frame.Order.Status = ELDOpponentOrderStatus::Active;
    Frame.Order.POI = Retreat;
    bGood &= Expect(Test, TEXT("Inside the band a live escape is kept, not re-ordered"), LDOpponentPolicy::Decide(Frame, C, Again),
        EMode::Disengage, EBody::Keep, Retreat);
    return bGood;
}

// #160: a body standing where navigation refuses every walk (NotGrounded) sent a new walk to another place on every
// decision, 80 body requests in 30 s, and spent every place's retry budget.
bool RunWalkRefusals(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    const auto& AI = C.Get().Parameters.AI;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    auto Goal = [](const TCHAR* POI)
    {
        FLDOpponentRetryKey Key;
        Key.Category = ELDOpponentFailure::Path;
        Key.POI = POI;
        return Key;
    };
    auto Walks = [](const FLDOpponentDecision& D)
    {
        return D.Body.Kind == EBody::MoveGround || D.Body.Kind == EBody::AttackUnit;
    };
    auto Frame = Base;
    FLDOpponentPolicyState State;
    const auto First = LDOpponentPolicy::Decide(Frame, C, State);
    bool bGood = Expect(Test, TEXT("The healthy body walks to farm"), First, EMode::Farm, EBody::MoveGround);
    LDOpponentPolicy::RecordWalkAdmission(State, First.Body.Key, true, Frame.Self, Frame.Public.NowMs, AI);
    Frame.Public.NowMs += 1;
    bGood &= Test.TestFalse(TEXT("Right after a refused walk no other walk is sent"), Walks(LDOpponentPolicy::Decide(Frame, C, State)));
    // Refusals of different places from the same standing point spend the body's walking budget.
    int64 Now = Frame.Public.NowMs;
    for (const TCHAR* Place : {TEXT("l2"), TEXT("l3"), TEXT("h1"), TEXT("s00")})
    {
        Now += AI.RetryMaxBackoffMs + 1;
        LDOpponentPolicy::RecordWalkAdmission(State, Goal(Place), true, Frame.Self, Now, AI);
    }
    Frame.Public.NowMs = Now + 60000;
    bGood &= Test.TestFalse(TEXT("After the retry budget no walk is sent from where the body stands"), Walks(LDOpponentPolicy::Decide(Frame, C, State)));
    const double Reach = double(Frame.Self.Attributes.AttackRangeCm.Numerator) / double(Frame.Self.Attributes.AttackRangeCm.Denominator);
    bGood &= Test.TestFalse(TEXT("No attack chase either"), [&]
    {
        auto Fight = Frame;
        Fight.Units = {Unit(4, ELDOpponentUnitKind::Contender, Reach * 1.5, 0)};
        FLDOpponentPolicyState Copy = State;
        return Walks(LDOpponentPolicy::Decide(Fight, C, Copy));
    }());
    bGood &= Test.TestTrue(TEXT("A target already in reach is still attacked where the body stands"), [&]
    {
        auto Fight = Frame;
        Fight.Units = {Unit(4, ELDOpponentUnitKind::Contender, Reach * .5, 0)};
        FLDOpponentPolicyState Copy = State;
        const auto Decision = LDOpponentPolicy::Decide(Fight, C, Copy);
        return Decision.Body.Kind == EBody::AttackUnit || Decision.Body.Kind == EBody::Activate;
    }());
    FLDOpponentPolicyState Moved = State;
    auto Elsewhere = Frame;
    Elsewhere.Self.FootCm += FVector(40, 0, 0);
    bGood &= Test.TestTrue(TEXT("Once the body has moved it walks again"), Walks(LDOpponentPolicy::Decide(Elsewhere, C, Moved)));
    FLDOpponentPolicyState Respawned = State;
    auto NextLife = Frame;
    NextLife.Self.Life += 1;
    bGood &= Test.TestTrue(TEXT("A new life walks again"), Walks(LDOpponentPolicy::Decide(NextLife, C, Respawned)));
    // The same place refused again is that place's own failure, not the body's.
    FLDOpponentPolicyState Same;
    Frame = Base;
    for (int32 Attempt = 0; Attempt < 4; ++Attempt)
    {
        LDOpponentPolicy::RecordWalkAdmission(Same, Goal(TEXT("l2")), true, Frame.Self, Frame.Public.NowMs, AI);
        Frame.Public.NowMs += AI.RetryMaxBackoffMs + 1;
    }
    bGood &= Test.TestTrue(TEXT("One place refused repeatedly does not stop the body walking elsewhere"), Walks(LDOpponentPolicy::Decide(Frame, C, Same)));
    // An admitted walk clears the count at once.
    FLDOpponentPolicyState Cleared;
    Frame = Base;
    LDOpponentPolicy::RecordWalkAdmission(Cleared, Goal(TEXT("l2")), true, Frame.Self, Frame.Public.NowMs, AI);
    LDOpponentPolicy::RecordWalkAdmission(Cleared, Goal(TEXT("l3")), true, Frame.Self, Frame.Public.NowMs, AI);
    LDOpponentPolicy::RecordWalkAdmission(Cleared, Goal(TEXT("l1")), false, Frame.Self, Frame.Public.NowMs, AI);
    bGood &= Test.TestTrue(TEXT("An admitted walk lets the next walk go at once"), Walks(LDOpponentPolicy::Decide(Frame, C, Cleared)));
    return bGood;
}

// P6 spec §10.3: a healthy body within the approved reach goes for a live mini flag or the arena (the flagpole), from the
// public objective only; announced counts as live, a won or expired objective draws nobody.
bool RunObjective(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("mini_flag_0"), ELDOpponentPOIKind::MiniFlag, 1000, -1500));
    Base.Self.FootCm = FVector(500, -500, 0);
    WithoutCamps(Base);
    bool bGood = Test.TestEqual(TEXT("The approved reach is 2500 cm"), double(C.Get().Parameters.AI.ObjectiveReachCm.Numerator)
        / double(FMath::Max<int64>(1, C.Get().Parameters.AI.ObjectiveReachCm.Denominator)), 2500.)
        && Test.TestEqual(TEXT("The approved entry health is 60 %"), C.Get().Parameters.AI.ObjectiveEntryHPBp, int64(6000));

    auto Frame = Base;
    Frame.Public.Objectives.SetNum(1);
    Frame.Public.Objectives[0].Serial = 1;
    Frame.Public.Objectives[0].Kind = ELDObjectiveKind::MiniFlag;
    Frame.Public.Objectives[0].Phase = ELDObjectivePhase::Open;
    Frame.Public.Objectives[0].AnchorId = TEXT("mini_flag_0");
    Frame.Public.Objectives[0].CentreCm = FVector(1000, -1500, 0);
    Frame.Public.Objectives[0].RadiusCm = 200.f;
    FLDOpponentPolicyState Runner;
    const auto Run = LDOpponentPolicy::Decide(Frame, C, Runner);
    bGood &= Expect(Test, TEXT("An open mini flag in reach draws a healthy body to its point"), Run, EMode::Objective,
        EBody::MoveGround, TEXT("mini_flag_0"))
        && Test.TestTrue(TEXT("Going for the objective is its own reason"), Run.Reason == ELDOpponentReason::ContestObjective);
    Frame.Public.Objectives[0].Phase = ELDObjectivePhase::Announced;
    FLDOpponentPolicyState Early;
    bGood &= Test.TestTrue(TEXT("An announced objective draws the body ahead of its opening"),
        LDOpponentPolicy::Decide(Frame, C, Early).Reason == ELDOpponentReason::ContestObjective);
    Frame.Public.Objectives[0].Phase = ELDObjectivePhase::Open;
    Frame.Self.FootCm = FVector(1020, -1490, 0);
    FLDOpponentPolicyState Holder;
    bGood &= Expect(Test, TEXT("On the point the body holds inside the circle instead of re-ordering the walk"),
        LDOpponentPolicy::Decide(Frame, C, Holder), EMode::Objective, EBody::None);

    Frame.Self.FootCm = FVector(-2500, 2500, 0);
    FLDOpponentPolicyState Far;
    bGood &= Test.TestTrue(TEXT("Beyond the reach the objective is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Far).Reason != ELDOpponentReason::ContestObjective);
    Frame.Self.FootCm = Base.Self.FootCm;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 2;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestTrue(TEXT("Below the entry health the objective is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Hurt).Reason != ELDOpponentReason::ContestObjective);
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    for (const ELDObjectivePhase Over : {ELDObjectivePhase::Won, ELDObjectivePhase::Expired})
    {
        Frame.Public.Objectives[0].Phase = Over;
        FLDOpponentPolicyState Done;
        bGood &= Test.TestTrue(TEXT("A won or expired objective draws nobody"),
            LDOpponentPolicy::Decide(Frame, C, Done).Reason != ELDOpponentReason::ContestObjective);
    }
    Frame.Public.Objectives[0].Phase = ELDObjectivePhase::Open;
    Frame.Public.Objectives[0].AnchorId = TEXT("l1");
    FLDOpponentPolicyState Stray;
    bGood &= Test.TestTrue(TEXT("A mini flag that names no public mini flag point is ignored"),
        LDOpponentPolicy::Decide(Frame, C, Stray).Reason != ELDOpponentReason::ContestObjective);

    // The arena surrounds the flagpole: its place is the capture point.
    Frame = Base;
    Frame.Self.FootCm = FVector(0, 1500, 0);
    Frame.Public.Objectives.SetNum(1);
    Frame.Public.Objectives[0].Serial = 2;
    Frame.Public.Objectives[0].Kind = ELDObjectiveKind::Arena;
    Frame.Public.Objectives[0].Phase = ELDObjectivePhase::Open;
    Frame.Public.Objectives[0].CentreCm = FVector(0, 3000, 0);
    Frame.Public.Objectives[0].RadiusCm = 900.f;
    Frame.Public.Objectives[0].ClosesAtT = Frame.Public.FieldNowMs + C.Get().Parameters.Objective.ArenaMs;
    FLDOpponentPolicyState Arena;
    bGood &= Expect(Test, TEXT("An open arena in reach draws the body to the flagpole"), LDOpponentPolicy::Decide(Frame, C, Arena),
        EMode::Objective, EBody::MoveGround, TEXT("capture"));
    {
        auto Farming = Frame;
        Farming.Self.FootCm = FVector(0, -1800, 0);
        FLDOpponentPolicyState Farmer;
        Farmer.Generation = Farming.Generation;
        Farmer.Life = Farming.Self.Life;
        Farmer.VisitPOI = TEXT("camp_mid");
        Farmer.VisitEngagedAtMs = Farming.Public.NowMs;
        bGood &= Expect(Test, TEXT("A healthy farmer can leave a camp for a reachable arena beyond local pickup range"),
            LDOpponentPolicy::Decide(Farming, C, Farmer), EMode::Objective, EBody::MoveGround, TEXT("capture"));
        auto Closing = Frame;
        Closing.Public.FieldNowMs = Closing.Public.Objectives[0].ClosesAtT - 1;
        FLDOpponentPolicyState Late;
        bGood &= Test.TestTrue(TEXT("A body outside does not commit to a ring it cannot reach before the bell"),
            LDOpponentPolicy::Decide(Closing, C, Late).Reason != ELDOpponentReason::ContestObjective);
        auto Trapped = Frame;
        Trapped.Self.FootCm = FVector(0, 2130, 0);
        Trapped.Self.HpP2 = Trapped.Self.MaxHpP2 / 8;
        auto Bystander = Unit(1, ELDOpponentUnitKind::Contender, 0, 2080);
        Bystander.HpP2 = 1;
        const auto Rival = Unit(2, ELDOpponentUnitKind::Contender, 0, 2240);
        Trapped.Units = {Bystander, Rival};
        FLDOpponentPolicyState Fighter;
        const auto Fight = LDOpponentPolicy::Decide(Trapped, C, Fighter);
        bGood &= Test.TestTrue(TEXT("Even on low HP, an entrant engages the rival inside, not the closer weaker outsider"),
            Fight.Reason == ELDOpponentReason::ContestObjective && Fighter.TargetHandle == Rival.Handle);
        Trapped.Units = {Bystander};
        LDOpponentPolicy::Decide(Trapped, C, Fighter);
        bGood &= Test.TestFalse(TEXT("Losing sight of the rival does not start a chase out of the ring"), Fighter.TargetHandle.IsValid());
    }
    Frame.Public.AirdropPOI = TEXT("airdrop_s");
    Frame.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, 1000));
    Frame.Public.FieldNowMs = C.Get().Parameters.AirdropLandMs[0] - 1000;
    Frame.Public.Objectives[0].ClosesAtT = Frame.Public.FieldNowMs + C.Get().Parameters.Objective.ArenaMs;
    FLDOpponentPolicyState Drop;
    bGood &= Test.TestTrue(TEXT("A drop about to land pays more per second than holding the arena"),
        LDOpponentPolicy::Decide(Frame, C, Drop).Reason == ELDOpponentReason::ContestAirdrop);
    // Review1-C: the arena adds its 2-point 参与保底 and caps the expected stay at AI.ArenaStayCapSec (18 s). L1 (a point is
    // 110 / 3 XP): 400 XP + the two-entrant 5 points and the 2 floor points (~657 XP) over the walk plus at most 18 s, against
    // a first-field drop of 220 XP + 2 points (~293 XP) in 10 s (break-even ~22.4 s).
    bGood &= Test.TestEqual(TEXT("The approved arena stay cap is 18 s"), C.Get().Parameters.AI.ArenaStayCapMs, int64(18000));
    Frame.Self.Level = 1;
    Frame.Public.FieldNowMs = C.Get().Parameters.AirdropLandMs[0] - 10000;
    Frame.Public.Objectives[0].ClosesAtT = Frame.Public.FieldNowMs + 60000;
    FLDOpponentPolicyState Patient;
    bGood &= Test.TestTrue(TEXT("With a minute left the capped stay beside the cage still beats the drop"),
        LDOpponentPolicy::Decide(Frame, C, Patient).Reason == ELDOpponentReason::ContestObjective);
    auto Remote = Frame;
    Remote.Self.FootCm = FVector(0, -4000, 0);
    Remote.POIs.Last().FootCm = FVector(0, -3600, 0);
    FLDOpponentPolicyState Distant;
    bGood &= Test.TestTrue(TEXT("A long walk to the cage loses to a drop landing beside the body"),
        LDOpponentPolicy::Decide(Remote, C, Distant).Reason == ELDOpponentReason::ContestAirdrop);
    // Outside the cage only a rival whose pool is above 1.6x the own turns the body away (the own health is above the line).
    auto Watched = Frame;
    Watched.Public.AirdropPOI = NAME_None;
    Watched.Units = {Unit(2, ELDOpponentUnitKind::Contender, 0, 3200)};
    Watched.Units[0].MaxHpP2 = Watched.Self.MaxHpP2 * 3 / 2;
    Watched.Units[0].HpP2 = Watched.Units[0].MaxHpP2;
    FLDOpponentPolicyState Bold;
    bGood &= Test.TestTrue(TEXT("A rival inside with more health now and a 1.5x pool does not turn the body away"),
        LDOpponentPolicy::Decide(Watched, C, Bold).Reason == ELDOpponentReason::ContestObjective);
    Watched.Units[0].MaxHpP2 = Watched.Self.MaxHpP2 * 17 / 10;
    Watched.Units[0].HpP2 = Watched.Units[0].MaxHpP2;
    FLDOpponentPolicyState Wary;
    bGood &= Test.TestTrue(TEXT("A 1.7x pool inside does"), LDOpponentPolicy::Decide(Watched, C, Wary).Reason != ELDOpponentReason::ContestObjective);
    // The cold-zone locker is the far end's choice: a body bound for the cage keeps to it while the locker is farther.
    auto Cold = Frame;
    Cold.Public.AirdropPOI = NAME_None;
    FLDOpponentPOI& Locker = Cold.POIs.Add_GetRef(POI(TEXT("locker_cold"), ELDOpponentPOIKind::Locker, 0, -1500));
    Locker.bColdLocker = true;
    FLDOpponentPolicyState Bound;
    bGood &= Test.TestTrue(TEXT("A far cold locker does not pull a body bound for the cage"),
        LDOpponentPolicy::Decide(Cold, C, Bound).Reason == ELDOpponentReason::ContestObjective);
    Cold.Self.FootCm = FVector(0, 300, 0);
    FLDOpponentPolicyState Corner;
    bGood &= Test.TestTrue(TEXT("Nearer the locker than the cage, the body takes the locker"),
        LDOpponentPolicy::Decide(Cold, C, Corner).Reason == ELDOpponentReason::OpenLocker);
    Cold.Units = {Unit(2, ELDOpponentUnitKind::Contender, 0, -1400), Unit(3, ELDOpponentUnitKind::Contender, 100, -1450)};
    for (FLDOpponentUnit& Each : Cold.Units) { Each.bProtected = true; }
    FLDOpponentPolicyState Raced;
    bGood &= Test.TestTrue(TEXT("Two rivals nearer the locker divide its rate: the body goes for the cage"),
        LDOpponentPolicy::Decide(Cold, C, Raced).Reason == ELDOpponentReason::ContestObjective);
    // A Boss outside the cage that is not upon the body (beyond its own attack range) does not stop the trip to the arena.
    auto Trip = Frame;
    Trip.Public.AirdropPOI = NAME_None;
    FLDOpponentUnit Boss = Unit(7, ELDOpponentUnitKind::CampMember, 400, 1500, *C.Get().Boss.Id);
    Boss.HpP2 = Boss.MaxHpP2 = 550000;
    Trip.Units = {Boss};
    const auto OnTheWay = [&](const FLDOpponentDecisionFrame& At)
    {
        FLDOpponentPolicyState Going;
        Going.Generation = At.Generation;
        Going.Life = At.Self.Life;
        Going.Mode = EMode::Objective;
        return LDOpponentPolicy::Decide(At, C, Going);
    };
    bGood &= Test.TestTrue(TEXT("A Boss in its band but out of reach does not stop a body bound for the cage"),
        OnTheWay(Trip).Reason == ELDOpponentReason::ContestObjective);
    Trip.Units[0].FootCm = FVector(150, 1500, 0);
    bGood &= Test.TestTrue(TEXT("A Boss upon the body still does"), OnTheWay(Trip).Reason != ELDOpponentReason::ContestObjective);
    return bGood;
}

// #305 spec §11.3: a healthy body chases a visible second-hand dealer and opens a public locker (holding on it to channel).
bool RunExplore(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(Test, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(Test, C, Base)) { return false; }
    Base.Self.FootCm = FVector(500, -500, 0);
    WithoutCamps(Base);
    bool bGood = true;

    auto Frame = Base;
    Frame.POIs.Add(POI(TEXT("locker_3"), ELDOpponentPOIKind::Locker, 1500, -500));
    FLDOpponentPolicyState Walker;
    const auto Walk = LDOpponentPolicy::Decide(Frame, C, Walker);
    bGood &= Expect(Test, TEXT("A public locker in reach draws a healthy body"), Walk, EMode::Objective, EBody::MoveGround, TEXT("locker_3"))
        && Test.TestTrue(TEXT("Opening a locker is its own reason"), Walk.Reason == ELDOpponentReason::OpenLocker);
    Frame.Self.FootCm = FVector(1510, -500, 0);
    FLDOpponentPolicyState Stander;
    bGood &= Expect(Test, TEXT("On the locker the body holds still to channel the pickup"), LDOpponentPolicy::Decide(Frame, C, Stander),
        EMode::Objective, EBody::None);
    {
        // A walk that ended short of the middle, still inside the locker's radius, is not ordered again.
        const auto& Radius = C.Get().Parameters.Explore.LockerRadiusCm;
        Frame.Self.FootCm = FVector(1500 + Radius.Numerator / double(Radius.Denominator) * .7, -500, 0);
        FLDOpponentPolicyState Short;
        bGood &= Expect(Test, TEXT("Inside the locker radius a walk that ended short is not ordered again"),
            LDOpponentPolicy::Decide(Frame, C, Short), EMode::Objective, EBody::None);
        // A live walk to the locker that leads out of the straight-line reach (round a ramp) keeps the locker.
        auto Round = Base;
        Round.POIs.Add(POI(TEXT("locker_3"), ELDOpponentPOIKind::Locker, 1500, -500));
        const auto& Reach = C.Get().Parameters.AI.ObjectiveReachCm;
        Round.Self.FootCm = FVector(1500 - Reach.Numerator / double(Reach.Denominator) - 200, -500, 0);
        Round.Order.Kind = ELDOpponentOrderKind::MoveGround;
        Round.Order.Status = ELDOpponentOrderStatus::Active;
        Round.Order.POI = TEXT("locker_3");
        FLDOpponentPolicyState Rounding;
        bGood &= Expect(Test, TEXT("A live walk to the locker beyond the straight-line reach keeps going"),
            LDOpponentPolicy::Decide(Round, C, Rounding), EMode::Objective, EBody::Keep, TEXT("locker_3"));
    }
    Frame.Self.FootCm = Base.Self.FootCm;
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 2;
    FLDOpponentPolicyState Hurt;
    bGood &= Test.TestTrue(TEXT("Below the entry health a locker waits"),
        LDOpponentPolicy::Decide(Frame, C, Hurt).Reason != ELDOpponentReason::OpenLocker);

    Frame = Base;
    FLDOpponentUnit Dealer = Unit(77, ELDOpponentUnitKind::CampMember, 1200, -300);
    Dealer.bPeddler = true;
    Frame.Units.Add(Dealer);
    Frame.POIs.Add(POI(TEXT("locker_3"), ELDOpponentPOIKind::Locker, 1500, -500));
    FLDOpponentPolicyState Hunter;
    const auto Chase = LDOpponentPolicy::Decide(Frame, C, Hunter);
    bGood &= Test.TestTrue(TEXT("The visible dealer is chased ahead of a locker"), Chase.Reason == ELDOpponentReason::ChaseDealer
        && Chase.Body.Handle == Dealer.Handle);
    return bGood;
}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentExploreTest, "Lockdown.Rules.DemoOpponentPolicy.Explore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentExploreTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunExplore(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentObjectiveTest, "Lockdown.Rules.DemoOpponentPolicy.Objective",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentObjectiveTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunObjective(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentAirdropTest, "Lockdown.Rules.DemoOpponentPolicy.Airdrop",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentAirdropTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunAirdrop(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentHuntLeaderTest, "Lockdown.Rules.DemoOpponentPolicy.HuntLeader",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentHuntLeaderTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunHuntLeader(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentAvoidBossTest, "Lockdown.Rules.DemoOpponentPolicy.AvoidBoss",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentAvoidBossTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunAvoidBoss(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBossEscapeKeptTest, "Lockdown.Rules.DemoOpponentPolicy.BossEscapeKept",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBossEscapeKeptTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunBossEscapeKept(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentWalkRefusalsTest, "Lockdown.Rules.DemoOpponentPolicy.WalkRefusals",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentWalkRefusalsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunWalkRefusals(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRecoveryEscapeKeptTest, "Lockdown.Rules.DemoOpponentPolicy.RecoveryEscapeKept",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRecoveryEscapeKeptTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunRecoveryEscapeKept(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentTetherPartnerTest, "Lockdown.Rules.DemoOpponentPolicy.TetherPartner",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentTetherPartnerTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunTetherPartner(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentInnateDashTest, "Lockdown.Rules.DemoOpponentPolicy.InnateDash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentInnateDashTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunInnateDash(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentHumanLikeTacticsTest, "Lockdown.Rules.DemoOpponentPolicy.HumanLikeTactics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentHumanLikeTacticsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunHumanLikeTactics(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCampCostTest, "Lockdown.Rules.DemoOpponentPolicy.CampCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCampCostTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunCampCost(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCampCostBuildTest, "Lockdown.Rules.DemoOpponentPolicy.CampCostBuild",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCampCostBuildTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunCampCostBuild(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentChoiceOrderTest, "Lockdown.Rules.DemoOpponentPolicy.ChoiceOrder",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentChoiceOrderTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunChoiceOrder(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCaptureUrgencyTest, "Lockdown.Rules.DemoOpponentPolicy.CaptureUrgency",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCaptureUrgencyTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunCaptureUrgency(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRetryBoundsTest, "Lockdown.Rules.DemoOpponentPolicy.RetryBounds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRetryBoundsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunRetryBounds(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentPrioritiesTest, "Lockdown.Rules.DemoOpponentPolicy.Priorities",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentPrioritiesTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunPriorities(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentPickFightsTest, "Lockdown.Rules.DemoOpponentPolicy.PickFights",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentPickFightsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunPickFights(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCampValueTest, "Lockdown.Rules.DemoOpponentPolicy.CampValue",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCampValueTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunCampValue(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentProjectionsTest, "Lockdown.Rules.DemoOpponentPolicy.Projections",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentProjectionsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunProjections(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentOutcomesTest, "Lockdown.Rules.DemoOpponentPolicy.Outcomes",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentOutcomesTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunOutcomes(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRequestsTest, "Lockdown.Rules.DemoOpponentPolicy.Requests",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRequestsTest::RunTest(const FString& Parameters)
{
    return LDOpponentPolicyTests::RunRequests(*this);
}

namespace LDOpponentComponentTests
{
namespace
{
// A rest build window frame of the shared base frame, with one zero stat row per stat.
bool RestFrame(FAutomationTestBase& Test, const FLDDemoContentSnapshot& C, FLDOpponentDecisionFrame& Out)
{
    if (!LDOpponentPolicyTests::BaseFrame(Test, C, Out)) { return false; }
    Out.Public.Phase = ELDMatchPhase::Rest;
    Out.Public.Timeline.Stage = ELDMatchStage::Rest;
    Out.Public.Timeline.Step = ELDRestStep::Build;
    // A mid rest (R1).
    Out.Public.Timeline.RestIndex = 1;
    Out.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {});
    return true;
}
// Spec §13 rest shop: the build-card offer first (while affordable and not bought out; the AI saves for it), then the
// best-scoring affordable card that adds to the build; never a sale.
bool RunShopBuy(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoShopParameters& Terms = C.Get().Parameters.Shop;
    // The shelf prices a card under the build-card offer, so the cheaper-card fallbacks below stay reachable whatever the
    // approved prices.
    const int32 CardShelfPrice = FMath::Min<int32>(Terms.CardPrice, int32(Terms.SkillPointPrice) - 1);
    FLDOpponentDecisionFrame Mid;
    if (!RestFrame(Test, C, Mid)) { return false; }
    Mid.Self.Actives = {LDOpponentPolicyTests::DefaultSkill(C, 0)};
    Mid.Self.CardCapacity = 4;
    // Two passives that add to this build (PassiveGain above 0).
    TArray<FName> Wanted;
    for (const FLDDemoCardDefinition& Row : C.Get().Cards)
    {
        if (Wanted.Num() < 2 && Row.Form != ELDCardForm::Build && LDOpponentPolicy::PassiveGain(Mid.Self, C, Row.Id) > 0.)
        { Wanted.Add(FName(*Row.Id)); }
    }
    if (!Test.TestTrue(TEXT("The catalog has two passives this build uses"), Wanted.Num() == 2)) { return false; }
    FLDShopView& Shop = Mid.Self.Shop;
    Shop.bStocked = true;
    Shop.Revision = 3;
    Shop.SkillPointPrice = Terms.SkillPointPrice;
    Shop.SkillPointsMax = Terms.SkillPointMaxPerMatch;
    Shop.Slots = {{ELDShopItemKind::Card, Wanted[0], CardShelfPrice, false}, {ELDShopItemKind::Card, Wanted[1], CardShelfPrice, false}};
    Mid.Self.UnspentPoints = Terms.SkillPointPrice;
    uint8 Slot = 0;
    bool bGood = Test.TestTrue(TEXT("With the build-card offer's price the AI buys it"),
        LDOpponentPolicy::SelectShopBuy(Mid.Self, C, NAME_None, Slot) && Slot == FLDBuildCommand::ShopSkillPointSlot);
    FLDOpponentPolicyState Fresh;
    const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Mid, C, Fresh);
    bGood &= Test.TestTrue(TEXT("The rest decision sends that purchase with the shelf revision"),
        Decision.Build.Kind == ELDOpponentBuildKind::ShopBuy && Decision.Build.Slot == FLDBuildCommand::ShopSkillPointSlot
        && Decision.Build.OfferRevision == 3);
    auto Saving = Mid;
    Saving.Self.UnspentPoints = Terms.SkillPointPrice - 1;
    bGood &= Test.TestTrue(TEXT("Short of the build-card offer the AI buys an affordable card instead"),
        LDOpponentPolicy::SelectShopBuy(Saving.Self, C, NAME_None, Slot) && Slot <= 1);
    Saving.Self.UnspentPoints = CardShelfPrice - 1;
    bGood &= Test.TestFalse(TEXT("Short of every price the AI buys nothing"), LDOpponentPolicy::SelectShopBuy(Saving.Self, C, NAME_None, Slot));
    auto Cards = Mid;
    Cards.Self.Shop.SkillPointsBought = Terms.SkillPointMaxPerMatch;
    Cards.Self.UnspentPoints = CardShelfPrice;
    bGood &= Test.TestTrue(TEXT("Once the build-card offers are bought out the AI buys a card"),
        LDOpponentPolicy::SelectShopBuy(Cards.Self, C, NAME_None, Slot) && Slot <= 1);
    // A sold slot is never chosen.
    Cards.Self.Shop.Slots[0].bSold = true;
    bGood &= Test.TestTrue(TEXT("A sold slot is skipped"), LDOpponentPolicy::SelectShopBuy(Cards.Self, C, NAME_None, Slot) && Slot == 1);
    Cards.Self.Shop.Slots[1].bSold = true;
    bGood &= Test.TestFalse(TEXT("Nothing affordable left: no purchase"), LDOpponentPolicy::SelectShopBuy(Cards.Self, C, NAME_None, Slot));
    // B02 A13: short of the skill point with nothing else affordable, the AI takes spare points back to buy it (the shop
    // step then buys), never the points of a reached milestone tier.
    const FString Strength(TEXT("stat_strength"));
    auto Funded = Mid;
    Funded.Self.UnspentPoints = Terms.SkillPointPrice - 2;
    const int32 TopPoints = int32(C.Get().Parameters.Milestone.Tier3Points);
    Funded.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {{Strength, TopPoints + 3}});
    TArray<uint8> Counts;
    FString Why;
    const int32 StrengthIndex = C.Get().StatsInDesignOrder().IndexOfByPredicate(
        [&Strength](const FLDDemoStatDefinition* Stat) { return Stat->Id == Strength; });
    bGood &= Test.TestTrue(TEXT("Spare points past the strength top tier fund the build-card offer: ") + Why,
        LDOpponentPolicy::ShopRespecPoints(Funded.Self, C, NAME_None, Counts, Why) && Counts.IsValidIndex(StrengthIndex)
        && Counts[StrengthIndex] == 2 && Algo::Accumulate(Counts, 0) == 2);
    FLDOpponentPolicyState FundedState;
    const FLDOpponentDecision Funding = LDOpponentPolicy::Decide(Funded, C, FundedState);
    bGood &= Test.TestTrue(TEXT("The rest decision sends those single points back"),
        Funding.Build.Kind == ELDOpponentBuildKind::Respec && Funding.Build.PointCounts == Counts);
    auto Reached = Funded;
    Reached.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {{Strength, TopPoints}});
    bGood &= Test.TestFalse(TEXT("A reached tier's points never fund a purchase"),
        LDOpponentPolicy::ShopRespecPoints(Reached.Self, C, NAME_None, Counts, Why));
    // Spare points short of the build-card offer still fund a wanted card further down the shop order.
    auto CardOnly = Mid;
    CardOnly.Self.UnspentPoints = 0;
    CardOnly.Self.StatPoints = LDOpponentPolicyTests::StatRows(C,
        {{Strength, TopPoints + int32(CardShelfPrice)}});
    bGood &= Test.TestTrue(TEXT("Spare points short of the build-card offer fund a wanted card: ") + Why,
        LDOpponentPolicy::ShopRespecPoints(CardOnly.Self, C, NAME_None, Counts, Why) && Counts.IsValidIndex(StrengthIndex)
        && Counts[StrengthIndex] == CardShelfPrice && Algo::Accumulate(Counts, 0) == int32(CardShelfPrice));
    auto Affordable = Funded;
    Affordable.Self.UnspentPoints = CardShelfPrice;
    bGood &= Test.TestFalse(TEXT("With an affordable purchase there is no respec"),
        LDOpponentPolicy::ShopRespecPoints(Affordable.Self, C, NAME_None, Counts, Why));
    auto Field = Mid;
    Field.Public.Phase = ELDMatchPhase::Development;
    Field.Public.Timeline.Stage = ELDMatchStage::Field;
    FLDOpponentPolicyState FieldState;
    bGood &= Test.TestTrue(TEXT("The field never shops"),
        LDOpponentPolicy::Decide(Field, C, FieldState).Build.Kind != ELDOpponentBuildKind::ShopBuy);
    return bGood;
}

bool RunRestRebuilds(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    using EBuild = ELDOpponentBuildKind;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Frame;
    if (!RestFrame(Test, C, Frame)) { return false; }
    // A build without AP scaling and with points in brains wants a respec; the workshop sends it wherever the body stands.
    // The default skill is adaptive and follows the larger of strength and brains, so strength leads here.
    Frame.Self.Actives = {LDOpponentPolicyTests::DefaultSkill(C, 0)};
    Frame.Self.StatPoints = LDOpponentPolicyTests::StatRows(C, {{TEXT("stat_strength"), 3}, {TEXT("stat_brains"), 2}});
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Input) { return LDOpponentPolicyTestDecide(Input, C); };
    FLDOpponentDecision Decision = Decide(Frame);
    bool bGood = Test.TestTrue(TEXT("In the rest build window the respec is sent at once, without a walk"),
        Decision.Build.Kind == EBuild::Respec && Decision.Body.Kind != EBody::MoveGround);
    return bGood;
}
// A rest on the city map is combat-free: in the build window, once nothing is left to build, the body walks toward the camp
// it would farm first (where its next field life stands) and never engages anything; nothing moves outside the window.
bool RunRestRoam(FAutomationTestBase& Test)
{
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!LDTestApprovedFixture::Read(Test, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EReason = ELDOpponentReason;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!RestFrame(Test, C, Base)) { return false; }
    const FLDOpponentUnit Rival = LDOpponentPolicyTests::Unit(7, ELDOpponentUnitKind::Contender, 60, 0);
    Base.Public.Roster = {Base.Self.ContenderId, Rival.ContenderId};
    Base.Units = {Rival};
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame) { return LDOpponentPolicyTestDecide(Frame, C); };
    const auto IsCamp = [&Base](FName POI)
    {
        return Base.POIs.ContainsByPredicate([POI](const FLDOpponentPOI& Place) { return Place.Id == POI && Place.Kind == ELDOpponentPOIKind::Camp; });
    };
    FLDOpponentDecision Decision = Decide(Base);
    bool bGood = Test.TestTrue(TEXT("Nothing to build: the body walks toward a camp, never at the rival in sight"),
        Decision.Mode == EMode::Explore && Decision.Reason == EReason::RestRoam && Decision.Body.Kind == EBody::MoveGround
        && IsCamp(Decision.Body.POI) && Decision.Build.Kind == ELDOpponentBuildKind::None);
    auto Building = Base;
    Building.Self.UnspentPoints = 2;
    Decision = Decide(Building);
    bGood &= Test.TestTrue(TEXT("Something to build comes first, without a body intent"),
        Decision.Mode == EMode::Choose && Decision.Build.Kind == ELDOpponentBuildKind::AllocatePoints && Decision.Body.Kind == EBody::None);
    auto Channel = Base;
    Channel.Self.bChanneling = true;
    auto InFlight = Base;
    InFlight.bBuildChangeInFlight = true;
    auto Early = Base;
    Early.Self.OpeningPickAtMs = Early.Public.NowMs + 1;
    auto Returning = Base;
    Returning.Public.Timeline.Step = ELDRestStep::Return;
    auto DeadBody = Base;
    DeadBody.Self.Phase = ELDLifePhase::Dead;
    bGood &= Test.TestTrue(TEXT("A channel is never cut"), Decide(Channel).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("A build in flight holds the walk"), Decide(InFlight).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("Before the drawn moment nothing"), Decide(Early).Body.Kind == EBody::None)
        && Test.TestTrue(TEXT("The return countdown still allows walking toward a camp"), Decide(Returning).Body.Kind == EBody::MoveGround)
        && Test.TestTrue(TEXT("A dead body never walks"), Decide(DeadBody).Body.Kind == EBody::None);
    Returning.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Returning.Order.Status = ELDOpponentOrderStatus::Active;
    Returning.Order.POI = Decide(Base).Body.POI;
    bGood &= Test.TestTrue(TEXT("The return countdown keeps an active walk"), Decide(Returning).Body.Kind == EBody::Keep);
    return bGood;
}
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentShopBuyTest, "Lockdown.Rules.DemoOpponentPolicy.ShopBuy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentShopBuyTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunShopBuy(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRestRebuildsTest, "Lockdown.Rules.DemoOpponentPolicy.RestRebuilds",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRestRebuildsTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunRestRebuilds(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRestRoamTest, "Lockdown.Rules.DemoOpponentPolicy.RestRoam",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRestRoamTest::RunTest(const FString& Parameters)
{
    return LDOpponentComponentTests::RunRestRoam(*this);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentGroundPathCostTest, "Lockdown.Rules.DemoOpponentPolicy.GroundPathCost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentGroundPathCostTest::RunTest(const FString& Parameters)
{
    FLDOpponentGround Enemy;
    Enemy.Kind = 3;
    Enemy.bEnemy = true;
    Enemy.View.Kind = 3;
    Enemy.View.Shape = ELDObservedGroundShape::Circle;
    Enemy.View.CentreCm = FVector(500, 0, 0);
    Enemy.View.RadiusCm = 200;
    FLDOpponentGround Own = Enemy;
    Own.bEnemy = false;
    const TArray<FVector> Straight = {FVector(0, 0, 0), FVector(1000, 0, 0)};
    const double Clean = LDOpponentPolicy::GroundWeightedCm(Straight, {}, 30000);
    const double Through = LDOpponentPolicy::GroundWeightedCm(Straight, {Enemy}, 30000);
    const double ThroughOwn = LDOpponentPolicy::GroundWeightedCm(Straight, {Own}, 30000);
    TestTrue(TEXT("A clean walk costs its length"), FMath::IsNearlyEqual(Clean, 1000., 1.));
    // 400 cm inside the circle weigh 1200: 600 outside + 1200 = 1800.
    TestTrue(FString::Printf(TEXT("The 400 cm inside an enemy fire field weigh three times (%.1f)"), Through),
        FMath::IsNearlyEqual(Through, 1800., 26.));
    TestTrue(TEXT("An own ground state adds nothing"), FMath::IsNearlyEqual(ThroughOwn, 1000., 1.));
    TArray<FVector> Detours;
    LDOpponentPolicy::GroundDetours(Straight[0], Straight[1], {Enemy}, Detours);
    TestTrue(TEXT("One detour on either side, just outside the footprint"), Detours.Num() == 2
        && FMath::IsNearlyEqual(FMath::Abs(Detours[0].Y), 200. + LDOpponentPolicy::GroundDetourMarginCm, 1.)
        && Detours[0].Y * Detours[1].Y < 0 && FMath::IsNearlyEqual(Detours[0].X, 500., 1.));
    const double Around = LDOpponentPolicy::GroundWeightedCm({Straight[0], Detours[0], Straight[1]}, {Enemy}, 30000);
    TestTrue(FString::Printf(TEXT("Going around (%.1f) is cheaper than through (%.1f)"), Around, Through), Around < Through);
    LDOpponentPolicy::GroundDetours(Straight[0], Straight[1], {Own}, Detours);
    TestTrue(TEXT("No detour around an own ground state"), Detours.IsEmpty());
    FLDOpponentGround Aside = Enemy;
    Aside.View.CentreCm = FVector(500, 600, 0);
    LDOpponentPolicy::GroundDetours(Straight[0], Straight[1], {Aside}, Detours);
    TestTrue(TEXT("No detour around a ground state off the way"), Detours.IsEmpty());
    return true;
}

// B01 T03-02 (seed c001): a walk whose route runs into a camp member standing at its home goes round it; a body at the
// walk's end or off the route is not in the way.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBodyDetoursTest, "Lockdown.Rules.DemoOpponentPolicy.BodyDetours",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBodyDetoursTest::RunTest(const FString& Parameters)
{
    using FBody = LDOpponentPolicy::FBodyDisc;
    const double Walker = 40;
    const TArray<FVector> Route = {FVector(0, 0, 0), FVector(600, 0, 0), FVector(600, 2000, 0)};
    FVector Along;
    const TArray<FBody> InWay = {{FVector(900, 0, 0), 50}, {FVector(300, 60, 0), 50}};
    TestEqual(TEXT("The nearest body on the route blocks it"),
        LDOpponentPolicy::BlockingBody(Route, InWay, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), 1);
    TestTrue(TEXT("along its segment"), Along.Equals(FVector(1, 0, 0), 1.e-6));
    TestEqual(TEXT("A body beside the route by more than both radii is not in the way"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(300, 95, 0), 50}}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along),
        int32(INDEX_NONE));
    TestEqual(TEXT("A body on the second segment blocks it"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(620, 500, 0), 50}}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), 0);
    TestTrue(TEXT("along that segment"), Along.Equals(FVector(0, 1, 0), 1.e-6));
    TestEqual(TEXT("A body beyond the lookahead is left for a later walk"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(600, 1500, 0), 50}}, Walker, 1000., Along), int32(INDEX_NONE));
    TestEqual(TEXT("A body at the walk's end is its destination"),
        LDOpponentPolicy::BlockingBody(Route, {FBody{FVector(600, 1950, 0), 50}}, Walker, 5000., Along), int32(INDEX_NONE));
    TArray<FVector> Detours;
    LDOpponentPolicy::BodyDetours(InWay[1], FVector(1, 0, 0), Walker, Detours);
    TestTrue(TEXT("Three widening steps on either side, beside the body"), Detours.Num() == 6
        && FMath::IsNearlyEqual(Detours[0].Y, 60. + 90. + LDOpponentPolicy::GroundDetourMarginCm, 1.e-6)
        && FMath::IsNearlyEqual(Detours[1].Y, 60. - 90. - LDOpponentPolicy::GroundDetourMarginCm, 1.e-6)
        && FMath::IsNearlyEqual(Detours[5].Y, 60. - 90. - 3 * LDOpponentPolicy::GroundDetourMarginCm, 1.e-6)
        && FMath::IsNearlyEqual(Detours[0].X, 300., 1.e-6));
    for (const FVector& Waypoint : Detours)
    {
        TestEqual(TEXT("A detour leg clears the body it goes round"), LDOpponentPolicy::BlockingBody(
            {FVector(0, 0, 0), Waypoint, FVector(600, 0, 0)}, {InWay[1]}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along),
            int32(INDEX_NONE));
    }
    // A walker pressed against a body (inside both radii) is blocked by a leg into it, not by one sliding past it.
    const FBody Touching{FVector(80, 0, 0), 50};
    TestEqual(TEXT("Pressed against a body, a leg into it is blocked"), LDOpponentPolicy::BlockingBody(
        {FVector(0, 0, 0), FVector(600, 0, 0)}, {Touching}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), 0);
    TestEqual(TEXT("and a leg sliding past it to the side is not"), LDOpponentPolicy::BlockingBody(
        {FVector(0, 0, 0), FVector(80, 260, 0)}, {Touching}, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), int32(INDEX_NONE));
    // L_Demo telemetry 2026-12-08: a walker on a low ledge over a camp member at the ledge's foot, 36 cm from its centre,
    // walks a straight route that turns only slightly from it. The route grazes past it, so no blocker is found, yet the
    // native capsule never moves; a stalled walk pressed against a body ahead is walled off by it.
    {
        const FVector Foot(-1278.5, -5554.7, 1561.6), Goal(-562.2, -5651.9, 1516.6);
        const TArray<FBody> Ledge = {{FVector(-1259, -5585, 1526), 40}, {FVector(-1400, -5480, 1526), 40}};
        const double WalkerHeight = 180.;
        TestEqual(TEXT("The wedged walker's route grazes past the body"), LDOpponentPolicy::BlockingBody(
            {Foot, Goal}, Ledge, Walker, LDOpponentPolicy::BodyLookaheadCm, Along), int32(INDEX_NONE));
        TestEqual(TEXT("Stalled against it, the body ahead walls the walk"),
            LDOpponentPolicy::StalledAgainstBody(Foot, Foot + FVector(3, -2, 0), Goal, Ledge, Walker, WalkerHeight), 0);
        TestEqual(TEXT("A body on a separate floor below does not wall the walk"), LDOpponentPolicy::StalledAgainstBody(
            Foot, Foot, Goal, {FBody{Ledge[0].CentreCm - FVector(0, 0, WalkerHeight), 40}}, Walker, WalkerHeight), int32(INDEX_NONE));
        TestEqual(TEXT("nor one on a separate floor above"), LDOpponentPolicy::StalledAgainstBody(
            Foot, Foot, Goal, {FBody{FVector(Ledge[0].CentreCm.X, Ledge[0].CentreCm.Y, Foot.Z + WalkerHeight), 40}}, Walker,
            WalkerHeight), int32(INDEX_NONE));
        TestEqual(TEXT("A walker still moving is not stalled"), LDOpponentPolicy::StalledAgainstBody(
            Foot, Foot - FVector(LDOpponentPolicy::BodyGrazeCm + 1, 0, 0), Goal, Ledge, Walker, WalkerHeight), int32(INDEX_NONE));
        TestEqual(TEXT("A pressed body behind the walk does not wall it"), LDOpponentPolicy::StalledAgainstBody(
            Foot, Foot, Foot - (Goal - Foot), {Ledge[0]}, Walker, WalkerHeight), int32(INDEX_NONE));
        TestEqual(TEXT("A body beyond pressing distance does not wall it"), LDOpponentPolicy::StalledAgainstBody(
            Foot, Foot, Goal, {FBody{Foot + FVector(40 + Walker + LDOpponentPolicy::BodyPressedCm + 1, 0, 0), 40}}, Walker, WalkerHeight),
            int32(INDEX_NONE));
    }

    // With no way round, the walk's walling camp member is fought through.
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    Frame.Units = {Unit(4, ELDOpponentUnitKind::CampMember, 120, 0, TEXT("monster_scavenger"))};
    Frame.WallingHandle = Frame.Units[0].Handle;
    Frame.WallingEpoch = Frame.Units[0].Epoch;
    FLDOpponentPolicyState Walled;
    const auto Through = LDOpponentPolicy::Decide(Frame, *Catalog, Walled);
    TestTrue(TEXT("The walling member is engaged"), Through.Mode == ELDOpponentMode::Engage
        && (Through.Body.Kind == ELDOpponentBodyKind::AttackUnit || Through.Body.Kind == ELDOpponentBodyKind::Activate)
        && (Through.Body.Kind != ELDOpponentBodyKind::AttackUnit || Through.Body.Handle == Frame.Units[0].Handle));
    Frame.WallingEpoch = Frame.Units[0].Epoch + 1;
    TestNull(TEXT("A walling report of another visibility interval names nobody"), LDOpponentPolicy::WallingUnit(Frame));
    return true;
}

// B01 T04-02: a rival's visible line or cone windup reaches the AI as a warning of that active's outline along the caster's
// facing until its release; the own cast, a finished cue and other target modes add none.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCastWarningsTest, "Lockdown.Rules.DemoOpponentPolicy.CastWarnings",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCastWarningsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    const auto ByMode = [&C](ELDDemoTargetMode Mode)
    { return C.Get().Abilities.FindByPredicate([Mode](const FLDDemoAbilityDefinition& Row) { return Row.Target.Mode == Mode; }); };
    const FLDDemoAbilityDefinition* Line = ByMode(ELDDemoTargetMode::DirectionLine);
    const FLDDemoAbilityDefinition* Cone = ByMode(ELDDemoTargetMode::DirectionCone);
    const FLDDemoAbilityDefinition* Targeted = C.Get().Abilities.FindByPredicate([&C](const FLDDemoAbilityDefinition& Row)
        { return FName(*Row.Id) == LDProgression::DefaultDelivery(C.Get(), 0); });
    if (!TestTrue(TEXT("The default Q delivery is approved"), Targeted != nullptr)) { return false; }
    const auto Cm = [](const FLDDemoRational& Value) { return double(Value.Numerator) / double(Value.Denominator); };
    const auto Casting = [](uint32 Handle, const FLDDemoAbilityDefinition& Ability, double X, uint16 Facing, uint16 Age, uint16 Delay)
    {
        FLDObservedUnitView Out;
        Out.Handle = FGuid(0xF2, 0, 0, Handle);
        Out.Kind = ELDObservedUnitKind::Contender;
        Out.ContenderId = FGuid(0xF3, 0, 0, Handle);
        Out.FeetCm = FVector(X, 0, 0);
        Out.Facing = Facing;
        Out.ActionCue = ELDObservedActionCue::Cast;
        Out.ActionAbility = Ability.NativeId;
        Out.ActionCueAgeMs = Age;
        Out.ActionCueImpactDelayMs = Delay;
        return Out;
    };
    FLDWorldView View;
    if (!Line || !Cone)
    {
        // The crafted deliveries have no line or cone: their casts warn of nothing.
        View.Units = {Casting(4, *Targeted, 1200, 0, 0, 300)};
        View.SampledAtAuthorityMs = 10000;
        TArray<FLDOpponentWarning> None;
        LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, None);
        return TestEqual(TEXT("Without a line or cone delivery no cast warns"), None.Num(), 0);
    }
    View.Units = {Casting(1, *Line, 100, 0, 100, 400), Casting(2, *Cone, 500, 16384, 50, 300),
        Casting(3, *Line, 900, 0, 400, 400), Casting(4, *Targeted, 1200, 0, 0, 300), Casting(5, *Line, 1500, 0, 0, 300)};
    TArray<FLDOpponentWarning> Warnings;
    View.SampledAtAuthorityMs = 10000;
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Warnings);
    if (!TestEqual(TEXT("Only the rivals' pending line and cone windups warn"), Warnings.Num(), 2)) { return false; }
    TestTrue(TEXT("The line runs from the caster's foot along its facing for its reach and half width, until release"),
        Warnings[0].CentreCm.Equals(FVector(100, 0, 0), 1.e-3)
        && Warnings[0].Heading.Equals(FVector(1, 0, 0), 1.e-3) && FMath::IsNearlyEqual(Warnings[0].LengthCm, Cm(Line->Target.RangeCm), 1.e-3)
        && FMath::IsNearlyEqual(Warnings[0].RadiusCm, Cm(Line->Target.LineHalfWidthCm), 1.e-3) && Warnings[0].RemainingMs == 300);
    TestTrue(TEXT("The cone carries its angle and reach along the caster's facing"),
        Warnings[1].Heading.Equals(FVector(0, 1, 0), 1.e-3) && FMath::IsNearlyEqual(Warnings[1].AngleDegrees, Cm(Cone->Target.AngleDegrees), 1.e-3)
        && FMath::IsNearlyEqual(Warnings[1].LengthCm, Cm(Cone->Target.RangeCm), 1.e-3) && Warnings[1].RemainingMs == 250);
    // A rival in sight keeps one unit handle across casts; each cast is its own warning, stable while it winds up.
    const FGuid FirstCast = Warnings[0].Handle;
    TArray<FLDOpponentWarning> Later;
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Later);
    TestTrue(TEXT("Rereading the same snapshot keeps every warning identity"), Later.Num() == 2
        && Later[0].Handle == FirstCast && Later[1].Handle == Warnings[1].Handle);
    View.Units = {Casting(1, *Line, 100, 0, 250, 400)};
    View.SampledAtAuthorityMs = 10150;
    Later.Reset();
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Later);
    TestTrue(TEXT("A later sample of the same windup keeps its warning identity"), Later.Num() == 1 && Later[0].Handle == FirstCast);
    View.Units = {Casting(1, *Line, 100, 0, 100, 400)};
    View.SampledAtAuthorityMs = 12000;
    Later.Reset();
    LDOpponentFrame::ReadCastWarnings(View, FGuid(0xF3, 0, 0, 5), C, Later);
    TestTrue(TEXT("The caster's next cast is a new warning"), Later.Num() == 1 && Later[0].Handle != FirstCast
        && Later[0].Handle != View.Units[0].Handle);
    return true;
}

// B01 M-12: with auto-empower on, a Q/W/E host is kept below the threshold and cast at it; the switch off (or another host)
// leaves the casts as they were. A ready cast shorter than basic-attack reach is stepped into (both switch states).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentEmpowerHostTest, "Lockdown.Rules.DemoOpponentPolicy.EmpowerHost",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentEmpowerHostTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    FLDOpponentSource Elbow;
    Elbow.Slot = ELDOpponentSourceSlot::Q;
    Elbow.DefinitionId = Base.Self.Actives[0].DefinitionId;
    Elbow.bReady = true;
    // The targeted Q reaches 420 cm (SourceData craft_q_targeted); a long-arm basic (隔空抽你) fights from beyond it.
    constexpr double Reach = 420.;
    Elbow.RangeCm = Reach;
    Base.Self.Sources = {Elbow};
    Base.Self.Attributes.AttackRangeCm.Numerator = int64(Reach) + 100;
    Base.Self.Attributes.AttackRangeCm.Denominator = 1;
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);
    const auto Engage = [&](int64 ThresholdP2, ELDCombatEntry Host, int64 MomentumP2, double Gap)
    {
        auto Frame = Base;
        Frame.Self.EmpowerThresholdP2 = ThresholdP2;
        Frame.Self.EmpowerHost = Host;
        Frame.Self.MomentumP2 = MomentumP2;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Gap, 0)};
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, *Catalog, State, Frame.Units[0]);
    };
    const auto CastsQ = [](const FLDOpponentBodyIntent& Body) { return Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q; };
    bool bGood = TestTrue(TEXT("Off: a ready Q in reach is cast at any bar"), CastsQ(Engage(0, ELDCombatEntry::None, 3000, 150)));
    bGood &= TestFalse(TEXT("On, Q hosts: below the threshold the Q is kept"), CastsQ(Engage(6000, ELDCombatEntry::Q, 3000, 150)));
    bGood &= TestTrue(TEXT("On, Q hosts: at the threshold the Q is cast (empowered)"), CastsQ(Engage(6000, ELDCombatEntry::Q, 6000, 150)));
    bGood &= TestTrue(TEXT("On, the basic hosts: the Q is cast at any bar"), CastsQ(Engage(6000, ELDCombatEntry::Basic, 3000, 150)));
    {
        // A lull settles the bar below the threshold: the kept host goes unempowered after EmpowerHoldMaxMs.
        auto Lull = Base;
        Lull.Self.EmpowerThresholdP2 = 6000;
        Lull.Self.EmpowerHost = ELDCombatEntry::Q;
        Lull.Self.MomentumP2 = 5000;
        Lull.Units = {Unit(2, ELDOpponentUnitKind::Contender, 150, 0)};
        FLDOpponentPolicyState Kept;
        bGood &= TestFalse(TEXT("A ready host is kept at first"), CastsQ(LDOpponentPolicy::EngageUnit(Lull, *Catalog, Kept, Lull.Units[0])));
        Lull.Public.NowMs += LDOpponentPolicy::EmpowerHoldMaxMs;
        bGood &= TestTrue(TEXT("and cast once the hold has lasted EmpowerHoldMaxMs"),
            CastsQ(LDOpponentPolicy::EngageUnit(Lull, *Catalog, Kept, Lull.Units[0])));
    }
    // Fighting at basic reach just beyond the Q's reach.
    const double Gap = FMath::Min(Attack + 20., Reach + LDOpponentPolicy::CloseInSlackCm);
    if (!TestTrue(TEXT("The long-arm basic reach stands beyond the Q"), Gap > Reach)) { return false; }
    const FLDOpponentBodyIntent Step = Engage(0, ELDCombatEntry::None, 3000, Gap);
    bGood &= TestTrue(TEXT("A ready cast just out of reach is stepped into on the ground, to inside its reach"),
        Step.Kind == EBody::MoveGround && Step.Surface == TEXT("ground")
        && FMath::IsNearlyEqual(FVector::Dist2D(Step.Point, FVector(Gap, 0, 0)), Reach - LDOpponentPolicy::CloseInMarginCm, 1.));
    bGood &= TestTrue(TEXT("A kept host is not stepped in for"), Engage(6000, ELDCombatEntry::Q, 3000, Gap).Kind != EBody::MoveGround);
    {
        // A D host: armed, it dashes through the rival within reach before any other cast; below the threshold the Q goes.
        FLDOpponentSource Dash;
        Dash.Slot = ELDOpponentSourceSlot::Dash;
        Dash.DefinitionId = TEXT("innate_dash");
        Dash.bReady = true;
        Dash.RangeCm = 450;
        Base.Self.Sources.Add(Dash);
        const FLDOpponentBodyIntent Through = Engage(6000, ELDCombatEntry::Dash, 6000, 150);
        bGood &= TestTrue(TEXT("An armed D host dashes through the rival in reach"), Through.Kind == EBody::Activate
            && Through.Source == ELDOpponentSourceSlot::Dash && Through.Direction.Equals(FVector(1, 0, 0), 1.e-4));
        bGood &= TestTrue(TEXT("Below the threshold the D host waits and the Q is cast"), CastsQ(Engage(6000, ELDCombatEntry::Dash, 3000, 150)));
        bGood &= TestTrue(TEXT("Off, the dash is not spent on a rival in reach"), CastsQ(Engage(0, ELDCombatEntry::None, 6000, 150)));
    }
    return bGood;
}

// B01 X1: a dodge leaves the warning's outline by a way no visible body stands on; the plain way out (outward from a disc)
// can run into the rival who cast it at the edge, where the dash stops still inside.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentDodgeWayTest, "Lockdown.Rules.DemoOpponentPolicy.DodgeWay",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentDodgeWayTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    FLDOpponentSource Dash;
    Dash.Slot = ELDOpponentSourceSlot::Dash;
    Dash.DefinitionId = TEXT("innate_dash");
    Dash.bReady = true;
    Dash.RangeCm = 450;
    Frame.Self.Sources = {Dash};
    FLDOpponentWarning Disc;
    Disc.Handle = FGuid(0xF4, 0, 0, 1);
    Disc.CentreCm = FVector(-50, 0, 0);
    Disc.RadiusCm = 200;
    Disc.RemainingMs = 300;
    Frame.Warnings = {Disc};
    const auto Way = [&](const FLDOpponentDecisionFrame& At)
    {
        FLDOpponentPolicyState State;
        const TOptional<FLDOpponentBodyIntent> Dodge = LDOpponentPolicy::DodgeWarning(At, *Catalog, State);
        return Dodge.IsSet() && Dodge->Source == ELDOpponentSourceSlot::Dash ? Dodge->Direction : FVector::ZeroVector;
    };
    const FVector Open = Way(Frame);
    bool bGood = TestTrue(TEXT("Nobody in the way: straight out of the disc"), Open.Equals(FVector(1, 0, 0), 1.e-4));
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, 150, 0)};
    const FVector Round = Way(Frame);
    bGood &= TestTrue(TEXT("The rival on the way out: another way that leaves the disc within the dash and passes clear of it"),
        !Round.IsNearlyZero() && FVector::DotProduct(Round, FVector(1, 0, 0)) < .75
        && FVector::Dist2D(Round * 450., Disc.CentreCm) > Disc.RadiusCm + LDOpponentPolicy::DodgeClearanceCm
        && FMath::PointDistToSegment(Frame.Units[0].FootCm, FVector::ZeroVector, Round * 450.) >= LDOpponentPolicy::DodgeClearanceCm);
    return bGood;
}

// Turf Rush (App Spec §2.2): the carrier walks the emblem to the one gate and channels there; the emblem on the ground is
// taken while it can still be reached before it expires; a rival carrier is chased when seen, waited for at the gate when
// his marker is nearer it, and cut off at his marker otherwise; with no emblem out the body sprays in the turf, fights only
// rivals inside it (the one closest to completing first), controls a sprayer on the way in and never retreats.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentTurfRushTest, "Lockdown.Rules.DemoOpponentPolicy.TurfRush",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentTurfRushTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    using EReason = ELDOpponentReason;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    FinalFrame(Frame);
    const FVector Turf = Frame.Public.TurfCentreCm;
    const FLDDeliveryGateView Gate = Frame.Public.Gates[0];
    const double Attack = double(Frame.Self.Attributes.AttackRangeCm.Numerator) / double(Frame.Self.Attributes.AttackRangeCm.Denominator);
    const auto Decide = [&Catalog](const FLDOpponentDecisionFrame& Input) { return LDOpponentPolicyTestDecide(Input, *Catalog); };
    const auto WalksTo = [](const FLDOpponentDecision& Decision, const FVector& Point)
    { return Decision.Body.Kind == EBody::MoveGround && Decision.Body.Point.Equals(Point, 1.e-3); };
    const auto Says = [this](const TCHAR* Label, const FLDOpponentDecision& Decision, bool bBody, EReason Reason)
    {
        return TestTrue(FString::Printf(TEXT("%s (mode %u reason %u body %u)"), Label, uint8(Decision.Mode), uint8(Decision.Reason),
            uint8(Decision.Body.Kind)), bBody && Decision.Mode == ELDOpponentMode::Contest && Decision.Reason == Reason);
    };
    const auto WithEmblem = [&Frame](const FGuid& Carrier, const FVector& At, int64 LifeLeftMs)
    {
        auto Out = Frame;
        FLDEmblemView& Row = Out.Public.Emblems.AddDefaulted_GetRef();
        Row.Serial = 1;
        Row.Carrier = Carrier;
        Row.PositionCm = At;
        Row.ExpireAtMs = Frame.Public.NowMs + LifeLeftMs;
        Out.Public.TurfState = ELDCircleState::Closed;
        return Out;
    };

    // Carrying: to the gate, then channel there hitting only what stands in attack range.
    auto Carrier = WithEmblem(Frame.Self.ContenderId, Frame.Self.FootCm, 60000);
    auto Decision = Decide(Carrier);
    bool bGood = Says(TEXT("A carrier walks to the delivery gate"), Decision, WalksTo(Decision, Gate.CentreCm), EReason::CarryEmblem);
    Carrier.Self.FootCm = Gate.CentreCm;
    Carrier.Units = {Unit(2, ELDOpponentUnitKind::Contender, Gate.CentreCm.X + Attack - 10., Gate.CentreCm.Y)};
    Decision = Decide(Carrier);
    const bool bInGate = Attack - 10. <= Gate.RadiusCm;
    bGood &= Says(TEXT("A channelling carrier hits a rival within attack range"), Decision,
        bInGate ? Decision.Body.Kind != EBody::None && !WalksTo(Decision, Gate.CentreCm)
            : Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == Carrier.Units[0].Handle, EReason::CarryEmblem);
    // A rival standing in the gate holds the delivery read, so the carrier clears him even beyond attack range.
    auto Squatted = Carrier;
    Squatted.Self.FootCm = Gate.CentreCm - FVector(Gate.RadiusCm * .8, 0., 0.);
    Squatted.Units = {Unit(2, ELDOpponentUnitKind::Contender, Gate.CentreCm.X + Gate.RadiusCm * .8, Gate.CentreCm.Y)};
    Decision = Decide(Squatted);
    bGood &= Says(TEXT("A carrier in the gate goes for a rival standing in it"), Decision,
        Decision.Body.Kind != EBody::None && !WalksTo(Decision, Gate.CentreCm), EReason::CarryEmblem);
    Squatted.Units[0].bProtected = true;
    Decision = Decide(Squatted);
    bGood &= Says(TEXT("A protected rival in the gate does not hold the read, so the carrier keeps to the centre"), Decision,
        WalksTo(Decision, Gate.CentreCm), EReason::CarryEmblem);
    Carrier.Units[0].FootCm.X = Gate.CentreCm.X + Attack + 200.;
    Decision = Decide(Carrier);
    bGood &= Says(TEXT("A channelling carrier never leaves the gate for a rival beyond reach"), Decision,
        Decision.Body.Kind == EBody::None, EReason::CarryEmblem);

    // The emblem on the ground: taken while reachable before it expires.
    const FVector DropAt(2000, 0, 0);
    auto Dropped = WithEmblem(FGuid(), DropAt, 60000);
    Decision = Decide(Dropped);
    bGood &= Says(TEXT("A body walks onto the emblem on the ground"), Decision, WalksTo(Decision, DropAt), EReason::TakeEmblem);
    Dropped.Public.Emblems[0].ExpireAtMs = Frame.Public.NowMs + 100;
    Decision = Decide(Dropped);
    bGood &= Says(TEXT("An emblem that expires before the body could reach it is left; the body goes to the turf"), Decision,
        WalksTo(Decision, Turf), EReason::ContestCapture);

    // A rival carrier: chased while seen; unseen, waited for at the gate or cut off at his marker.
    const FGuid Rival = FGuid(0xE0, 0, 0, 3);
    auto Seen = WithEmblem(Rival, FVector(600, 0, 0), 60000);
    Seen.Units = {Unit(3, ELDOpponentUnitKind::Contender, 600, 0)};
    Decision = Decide(Seen);
    bGood &= Says(TEXT("A visible rival carrier is engaged"), Decision,
        Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == Seen.Units[0].Handle, EReason::ChaseCarrier);
    auto Ahead = WithEmblem(Rival, FVector(-8000, 0, 0), 60000);
    Decision = Decide(Ahead);
    bGood &= Says(TEXT("An unseen carrier nearer the gate is awaited at the gate"), Decision, WalksTo(Decision, Gate.CentreCm),
        EReason::AmbushGate);
    auto Behind = WithEmblem(Rival, FVector(2000, 0, 0), 60000);
    Behind.Self.FootCm = FVector(-5000, 0, 0);
    Decision = Decide(Behind);
    bGood &= Says(TEXT("An unseen carrier farther from the gate is cut off at his marker"), Decision,
        WalksTo(Decision, Behind.Public.Emblems[0].PositionCm), EReason::ChaseCarrier);
    Behind.GatePathCm = 12000.;
    Decision = Decide(Behind);
    bGood &= Says(TEXT("The own walk to the gate, not the straight line, decides the ambush"), Decision,
        WalksTo(Decision, Gate.CentreCm), EReason::AmbushGate);

    // No emblem: the turf.
    Decision = Decide(Frame);
    bGood &= Says(TEXT("With no emblem out the body walks to the open turf"), Decision, WalksTo(Decision, Turf), EReason::ContestCapture);
    auto Closed = Frame;
    Closed.Public.TurfState = ELDCircleState::Closed;
    Decision = Decide(Closed);
    bGood &= Says(TEXT("A closed turf with nothing else to play for is waited by"), Decision, WalksTo(Decision, Turf),
        EReason::ContestCapture);
    auto Hurt = Frame;
    Hurt.Self.HpP2 = Hurt.Self.MaxHpP2 / 5;
    Hurt.Units = {Unit(4, ELDOpponentUnitKind::Contender, 300, 0)};
    Decision = Decide(Hurt);
    bGood &= Says(TEXT("A low body in the final keeps playing for the turf instead of retreating"), Decision,
        WalksTo(Decision, Turf), EReason::ContestCapture);

    // Inside the turf: the rival closest to completing his spray is fought first; a rival outside is never chased.
    auto Inside = Frame;
    Inside.Public.TurfState = ELDCircleState::Spraying;
    Inside.Self.FootCm = Turf;
    Inside.Units = {Unit(5, ELDOpponentUnitKind::Contender, Turf.X, Turf.Y + 100.), Unit(6, ELDOpponentUnitKind::Contender, Turf.X, Turf.Y + 350.)};
    Inside.Public.Sprays = {RunningSpray(FGuid(0xE0, 0, 0, 5), Frame.Public.NowMs - 1000),
        RunningSpray(FGuid(0xE0, 0, 0, 6), Frame.Public.NowMs - 6000), RunningSpray(Frame.Self.ContenderId, Frame.Public.NowMs - 3000)};
    Decision = Decide(Inside);
    bGood &= Says(TEXT("Inside the turf the rival closest to completing his spray is fought, not the nearer one"), Decision,
        Decision.Body.Kind == EBody::AttackUnit && Decision.Body.Handle == Inside.Units[1].Handle, EReason::ContestCapture);
    Inside.Units = {Unit(7, ELDOpponentUnitKind::Contender, Turf.X, Turf.Y - 550.)};
    Decision = Decide(Inside);
    bGood &= Says(TEXT("A sprayer standing inside does not chase a rival outside the turf"), Decision,
        Decision.Body.Kind == EBody::None, EReason::ContestCapture);

    // A ready stun on a rival spraying inside the turf: from inside it is fought with, on the way in it drops his spray.
    auto Stun = Frame;
    Stun.Public.TurfState = ELDCircleState::Spraying;
    if (!TestTrue(TEXT("The catalog composes a crafted targeted stun"),
        CraftedWithOp(*Catalog, ELDDemoEffectOp::Stun, {ELDDemoTargetMode::Unit}, Stun.Self))) { return false; }
    const ELDOpponentSourceSlot StunSlot = Stun.Self.Sources[0].Slot;
    Stun.Self.FootCm = FVector(Turf.X, Turf.Y - 600., 0);
    Stun.Units = {Unit(8, ELDOpponentUnitKind::Contender, Turf.X, Turf.Y - 440.)};
    Stun.Public.Sprays = {RunningSpray(FGuid(0xE0, 0, 0, 8), Frame.Public.NowMs - 2000)};
    Decision = Decide(Stun);
    bGood &= Says(TEXT("On the way in a ready stun drops a rival's spray within its reach"), Decision,
        Decision.Body.Kind == EBody::Activate && Decision.Body.Source == StunSlot && Decision.Body.Handle == Stun.Units[0].Handle,
        EReason::ContestCapture);
    Stun.Public.Sprays.Reset();
    // 顺手输出 (OPPONENT_AI.md): a rival without a spray in a ready skill's reach takes it on the way in; the walk is not turned
    // into a chase, and without the tactic the body only walks in.
    Decision = Decide(Stun);
    bGood &= Says(TEXT("A rival without a spray in reach takes the ready skill on the way in"), Decision,
        Decision.Body.Kind == EBody::Activate && Decision.Body.Source == StunSlot, EReason::ContestCapture);
    Stun.Self.TacticsOff = LDOpponentTactic::Poke;
    Decision = Decide(Stun);
    bGood &= Says(TEXT("Without it a rival without a spray is not fought on the way in"), Decision, WalksTo(Decision, Turf), EReason::ContestCapture);
    return bGood;
}

// B01 T04-03: a camp-clear recovery orb in sight is a place the AI walks onto when it misses at least AI.OrbDetourMissingRatio
// of its health or momentum.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRecoveryOrbTest, "Lockdown.Rules.DemoOpponentPolicy.RecoveryOrb",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentRecoveryOrbTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    FLDWorldView View;
    FLDObservedRecoveryOrb Orb;
    Orb.Serial = 7;
    Orb.PositionCm = FVector(800, 0, 0);
    View.RecoveryOrbs = {Orb};
    const int32 Before = Frame.POIs.Num();
    LDOpponentFrame::ReadRecoveryOrbs(View, TEXT("demo_ground"), Frame.POIs);
    if (!TestEqual(TEXT("The orb in sight is one more place"), Frame.POIs.Num(), Before + 1)) { return false; }
    const FLDOpponentPOI& Place = Frame.POIs.Last();
    TestTrue(TEXT("on the given surface where the orb lies"), Place.Kind == ELDOpponentPOIKind::RecoveryOrb
        && Place.SurfaceId == FName(TEXT("demo_ground")) && Place.FootCm.Equals(Orb.PositionCm, 1.e-3));
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 * 7 / 10;
    FLDOpponentPolicyState Hurt;
    const auto Walk = LDOpponentPolicy::Decide(Frame, *Catalog, Hurt);
    TestTrue(TEXT("A body missing health walks onto the orb"), Walk.Body.Kind == ELDOpponentBodyKind::MoveGround && Walk.Body.POI == Place.Id);
    Frame.Self.HpP2 = Frame.Self.MaxHpP2 * 9 / 10;
    FLDOpponentPolicyState Scratched;
    TestTrue(TEXT("A body missing less than AI.OrbDetourMissingRatio keeps its errand"),
        Catalog->Get().Parameters.AI.OrbDetourMissingBp == 2000 && LDOpponentPolicy::Decide(Frame, *Catalog, Scratched).Body.POI != Place.Id);
    Frame.Self.HpP2 = Frame.Self.MaxHpP2;
    const int64 RestP2 = Catalog->Get().Parameters.Momentum.StartP2;
    Frame.Self.MomentumP2 = RestP2 - Frame.Self.MaxMomentumP2 / 4;
    FLDOpponentPolicyState Spent;
    TestTrue(TEXT("A healthy body spent well below the resting momentum walks onto the orb"),
        LDOpponentPolicy::Decide(Frame, *Catalog, Spent).Body.POI == Place.Id);
    Frame.Self.MomentumP2 = RestP2;
    FLDOpponentPolicyState Resting;
    TestTrue(TEXT("Momentum at its resting bar is not worth the walk: it would drift back there"),
        LDOpponentPolicy::Decide(Frame, *Catalog, Resting).Body.POI != Place.Id);
    Frame.Self.MomentumP2 = Frame.Self.MaxMomentumP2;
    FLDOpponentPolicyState Whole;
    TestTrue(TEXT("A whole body leaves it"), LDOpponentPolicy::Decide(Frame, *Catalog, Whole).Body.POI != Place.Id);
    return true;
}

// A healthy body between a recovery orb and an airdrop keeps the pickup it chose: an orb that drops out of sight under its
// ledge keeps the live walk there instead of turning to the drop, and a drop point whose walk already ended short of the
// pickup radius is not ordered again (both looped a body request at every decision in a full-room match).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentPickupCommitTest, "Lockdown.Rules.DemoOpponentPolicy.PickupCommit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentPickupCommitTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    Base.POIs.Add(POI(TEXT("airdrop_s"), ELDOpponentPOIKind::Airdrop, 0, -3300));
    Base.Public.AirdropPOI = TEXT("airdrop_s");
    Base.Public.FieldNowMs = C.Get().Parameters.AirdropLandMs[0] - 1000;
    Base.Self.MomentumP2 = Base.Self.MaxMomentumP2 / 4;
    FLDWorldView View;
    FLDObservedRecoveryOrb Orb;
    Orb.Serial = 22;
    Orb.PositionCm = FVector(800, 0, 0);
    View.RecoveryOrbs = {Orb};
    auto Seen = Base;
    LDOpponentFrame::ReadRecoveryOrbs(View, TEXT("demo_ground"), Seen.POIs);
    const FName OrbId = Seen.POIs.Last().Id;

    FLDOpponentPolicyState State;
    const auto First = LDOpponentPolicy::Decide(Seen, C, State);
    bool bGood = TestTrue(TEXT("A body short of momentum walks to the orb in sight first"),
        First.Body.Kind == EBody::MoveGround && First.Body.POI == OrbId && First.Reason == ELDOpponentReason::Recover);
    // Under the orb's ledge the orb is out of sight while the walk to it is still live.
    auto Hidden = Base;
    Hidden.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Hidden.Order.Status = ELDOpponentOrderStatus::Active;
    Hidden.Order.POI = OrbId;
    const auto Under = LDOpponentPolicy::Decide(Hidden, C, State);
    bGood &= TestTrue(TEXT("The live walk to an orb out of sight is kept, not turned to the airdrop"),
        Under.Body.Kind == EBody::Keep && Under.Reason == ELDOpponentReason::Recover);
    Seen.Order = Hidden.Order;
    const auto Back = LDOpponentPolicy::Decide(Seen, C, State);
    bGood &= TestTrue(TEXT("and with the orb back in sight the same walk goes on"),
        Back.Body.Kind == EBody::Keep && Back.Body.POI == OrbId);
    // The walk ended: no orb in sight and nothing live, so the body takes the next errand.
    auto Ended = Base;
    Ended.Order = Hidden.Order;
    Ended.Order.Status = ELDOpponentOrderStatus::Completed;
    const auto Next = LDOpponentPolicy::Decide(Ended, C, State);
    bGood &= TestTrue(TEXT("Once that walk ended with the orb gone, the airdrop is next"),
        Next.Reason == ELDOpponentReason::ContestAirdrop && Next.Body.POI == FName(TEXT("airdrop_s")));

    // The orb lies off the navmesh: its walk completed outside the pickup radius, so the server never grants it.
    // The body gives that orb up instead of halting beside it forever.
    const double OrbRadius = C.Get().Parameters.CampClearOrbRadiusCm.Numerator
        / double(C.Get().Parameters.CampClearOrbRadiusCm.Denominator);
    FLDOpponentPolicyState Stuck;
    LDOpponentPolicy::Decide(Seen, C, Stuck);
    auto Beside = Seen;
    Beside.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Beside.Order.Status = ELDOpponentOrderStatus::Completed;
    Beside.Order.POI = OrbId;
    Beside.Self.FootCm = Orb.PositionCm - FVector(OrbRadius * 1.5, 0, 0);
    const auto GiveUp = LDOpponentPolicy::Decide(Beside, C, Stuck);
    bGood &= TestTrue(TEXT("An orb whose walk ended outside its pickup radius is given up for the next errand"),
        GiveUp.Reason == ELDOpponentReason::ContestAirdrop && GiveUp.Body.POI == FName(TEXT("airdrop_s")));
    // At resting momentum and full health a kept orb is no longer wanted (resting momentum is below the bar's maximum).
    FLDOpponentPolicyState Rested;
    LDOpponentPolicy::Decide(Seen, C, Rested);
    auto Rest = Seen;
    Rest.Order = Hidden.Order;
    Rest.Self.MomentumP2 = FMath::Min(C.Get().Parameters.Momentum.StartP2, Rest.Self.MaxMomentumP2);
    bGood &= TestTrue(TEXT("A body back at resting momentum lets the kept orb in sight go"),
        LDOpponentPolicy::Decide(Rest, C, Rested).Reason == ELDOpponentReason::ContestAirdrop);

    // The drop point lies off the navmesh: its walk completed where the body stands, just outside the pickup radius.
    const double Radius = C.Get().Parameters.AirdropPickupRadiusCm.Numerator / double(C.Get().Parameters.AirdropPickupRadiusCm.Denominator);
    auto Short = Base;
    Short.Self.MomentumP2 = Short.Self.MaxMomentumP2;
    Short.Self.FootCm = FVector(Radius * 1.1, -3300, 0);
    Short.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Short.Order.Status = ELDOpponentOrderStatus::Completed;
    Short.Order.POI = TEXT("airdrop_s");
    FLDOpponentPolicyState Waiting;
    const auto Wait = LDOpponentPolicy::Decide(Short, C, Waiting);
    bGood &= TestTrue(TEXT("A drop walk that ended short is not ordered again"),
        Wait.Reason == ELDOpponentReason::ContestAirdrop && Wait.Body.Kind == EBody::None);
    Short.Self.FootCm = FVector(Radius * 3., -3300, 0);
    bGood &= TestTrue(TEXT("A body pushed well away walks back"),
        LDOpponentPolicy::Decide(Short, C, Waiting).Body.Kind == EBody::MoveGround);
    return bGood;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBreakoutGoalTest, "Lockdown.Rules.DemoOpponentPolicy.BreakoutGoal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBreakoutGoalTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    FLDDemoAIParameters Always = C.Get().Parameters.AI;
    Always.BreakoutChanceBp = 10000;

    // A full room of eight seats takes different goals while there are goals for them, and another match deals them out
    // differently when there is more than one.
    const int32 GoalCount = Algo::CountIf(LDBreakoutPresets::All(), [](const FLDBreakoutPreset& Preset) { return Preset.bAIGoal; });
    TArray<FGuid> Roster;
    for (uint32 Seat = 0; Seat < 8; ++Seat) { Roster.Add(FGuid(0xA1, Seat, 0, 1)); }
    TSet<FName> Goals;
    for (const FGuid& Seat : Roster)
    {
        const FName Goal = LDOpponentPolicy::DrawBreakoutGoal(Seat, 3, Roster, Always);
        const FLDBreakoutPreset* Preset = LDBreakoutPresets::Find(Goal);
        TestTrue(TEXT("Every AI draws an AI goal at the full chance"), !Goal.IsNone() && Preset && Preset->bAIGoal);
        Goals.Add(Goal);
    }
    TestEqual(TEXT("The room's seats take different goals while there are goals for them"), Goals.Num(), FMath::Min(GoalCount, Roster.Num()));
    TestTrue(TEXT("The draw is fixed for a match"),
        LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, Always) == LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, Always));
    bool bRotates = false;
    for (uint32 Generation = 4; Generation < 12 && !bRotates; ++Generation)
    { bRotates = LDOpponentPolicy::DrawBreakoutGoal(Roster[0], Generation, Roster, Always) != LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, Always); }
    TestTrue(TEXT("Another match can give a seat another goal when there are several"), bRotates == (GoalCount > 1));
    TestTrue(TEXT("A zero chance draws no goal"), LDOpponentPolicy::DrawBreakoutGoal(Roster[0], 3, Roster, FLDDemoAIParameters()).IsNone());

    // The goal is decided at the first card offer: one offered goal card is drawn and picked, the goal a preset holding it.
    const auto InGoal = [](const FString& Card)
    {
        return LDBreakoutPresets::All().ContainsByPredicate([&Card](const FLDBreakoutPreset& Preset)
            { return Preset.bAIGoal && LDBreakoutPresets::HasCard(Preset, FName(*Card)); });
    };
    const auto Holds = [](FName Goal, const FString& Card)
    {
        const FLDBreakoutPreset* Preset = LDBreakoutPresets::Find(Goal);
        return Preset && Preset->bAIGoal && LDBreakoutPresets::HasCard(*Preset, FName(*Card));
    };
    TArray<FString> GoalCards, PlainCards;
    for (const FLDDemoCardDefinition& Row : C.Get().Cards) { (InGoal(Row.Id) ? GoalCards : PlainCards).Add(Row.Id); }
    if (TestTrue(TEXT("The catalog has goal cards and other cards"), GoalCards.Num() >= 2 && PlainCards.Num() >= 3))
    {
        FLDOpponentCardOffer Offer;
        Offer.OfferId = FGuid(0xB0, 0, 0, 1);
        Offer.OfferRevision = 1;
        Offer.Options = {PlainCards[0], GoalCards[0], PlainCards[1]};
        FLDOpponentSelf Offered;
        Offered.ContenderId = Roster[0];
        Offered.CardOffer = Offer;
        FString Card;
        FName OfferGoal;
        TestTrue(TEXT("An offer holding one goal card takes it and a goal holding it"),
            LDOpponentPolicy::DrawOfferBreakoutGoal(Offered, 3, Always, Card, OfferGoal) && Card == GoalCards[0] && Holds(OfferGoal, Card));
        TestFalse(TEXT("A zero chance takes no goal from the offer"),
            LDOpponentPolicy::DrawOfferBreakoutGoal(Offered, 3, FLDDemoAIParameters(), Card, OfferGoal));
        Offered.CardOffer->Options = {PlainCards[0], PlainCards[1], PlainCards[2]};
        TestFalse(TEXT("An offer without goal cards leaves the goal to the preset draw"),
            LDOpponentPolicy::DrawOfferBreakoutGoal(Offered, 3, Always, Card, OfferGoal) || !OfferGoal.IsNone());

        // Several goal cards: the draw is fixed for a contender and match, and differs between contenders.
        Offered.CardOffer->Options = {GoalCards[0], PlainCards[0], GoalCards[1]};
        TSet<FString> Drawn;
        bool bFixed = true, bHeld = true;
        for (uint32 Seat = 0; Seat < 32; ++Seat)
        {
            Offered.ContenderId = FGuid(0xA2, Seat, 0, 1);
            FString First, Again;
            FName FirstGoal, AgainGoal;
            const bool bFirst = LDOpponentPolicy::DrawOfferBreakoutGoal(Offered, 3, Always, First, FirstGoal);
            const bool bAgain = LDOpponentPolicy::DrawOfferBreakoutGoal(Offered, 3, Always, Again, AgainGoal);
            bFixed &= bFirst && bAgain && First == Again && FirstGoal == AgainGoal;
            bHeld &= (First == GoalCards[0] || First == GoalCards[1]) && Holds(FirstGoal, First);
            Drawn.Add(First);
        }
        TestTrue(TEXT("The offer draw is fixed for a contender and match"), bFixed);
        TestTrue(TEXT("The offer draw takes a goal card and a goal holding it"), bHeld);
        TestEqual(TEXT("Contenders draw different goal cards from the same offer"), Drawn.Num(), 2);

        // DecideFollowUpBuild: the first offer's pick is the drawn goal card; an offer without one draws the fallback goal.
        const FLDDemoAIParameters& AI = C.Get().Parameters.AI;
        FLDOpponentDecisionFrame Frame;
        if (BaseFrame(*this, C, Frame))
        {
            for (uint32 Id = 0; Id < 64 && LDOpponentPolicy::DrawBreakoutGoal(Frame.Self.ContenderId, Frame.Generation, {}, AI).IsNone(); ++Id)
            { Frame.Self.ContenderId = FGuid(0xE0, 0, 1, Id); }
            Frame.Public.Roster = {Frame.Self.ContenderId};
            Frame.Self.StatPoints = StatRows(C, {});
            Frame.Self.UnspentPoints = 3;
            FLDOpponentPolicyState Waiting;
            FLDOpponentBuildIntent Intent;
            LDOpponentPolicy::DecideFollowUpBuild(Frame, C, Waiting, Intent);
            TestFalse(TEXT("No goal is decided before the first offer"), Waiting.bBreakoutDrawn);

            Offer.Options = {PlainCards[0], GoalCards[0], PlainCards[1]};
            Frame.Self.CardOffer = Offer;
            FLDOpponentPolicyState State;
            bool bPicked = false;
            for (int32 Step = 0; Step < 8 && !bPicked && LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent); ++Step)
            {
                bPicked = Intent.Kind == ELDOpponentBuildKind::PickCard;
                if (!bPicked) { LDOpponentPolicy::RecordOutcome(State, Intent.Key, ELDOpponentOutcome::Failed, Frame.Self, Frame.Public.NowMs, AI); }
            }
            TestTrue(TEXT("The first offer's pick is its goal card, the goal a preset holding it"),
                bPicked && Intent.Option == GoalCards[0] && Holds(State.BreakoutGoal, GoalCards[0]));

            Frame.Self.CardOffer->Options = {PlainCards[0], PlainCards[1], PlainCards[2]};
            FLDOpponentPolicyState Fallback;
            LDOpponentPolicy::DecideFollowUpBuild(Frame, C, Fallback, Intent);
            TestTrue(TEXT("An offer without goal cards draws the preset goal"), Fallback.bBreakoutDrawn
                && Fallback.BreakoutGoal == LDOpponentPolicy::DrawBreakoutGoal(Frame.Self.ContenderId, Frame.Generation, Frame.Public.Roster, AI));
        }
    }

    // 血牛: physique is its stat.
    const FName BloodBull(TEXT("breakout_blood_bull"));
    FString Error;
    const FString Skin(TEXT("stat_physique")), Strength(TEXT("stat_strength"));
    FLDOpponentSelf Spender;
    Spender.Actives = {DefaultSkill(C, 0)};
    Spender.StatPoints = StatRows(C, {});
    Spender.UnspentPoints = 3;
    TArray<uint8> Counts;
    TestTrue(TEXT("The goal stat is the primary milestone stat"),
        LDOpponentPolicy::AllocatePoints(Spender, C, Counts, Error, BloodBull) && ById(C, Counts).FindRef(Skin) == 3);
    {
        const int32 Tier1 = int32(C.Get().Parameters.Milestone.Tier1Points);
        FLDOpponentSelf Tank = Spender;
        Tank.StatPoints = StatRows(C, {{Skin, Tier1}});
        TestTrue(TEXT("A defensive goal funds the damage stat's first tier right after its own"),
            LDOpponentPolicy::AllocatePoints(Tank, C, Counts, Error, BloodBull) && ById(C, Counts).FindRef(Strength) == 3);
        Tank.StatPoints = StatRows(C, {{Skin, Tier1}, {Strength, 4}});
        TestFalse(TEXT("Points toward the damage stat's first tier are never refunded"),
            LDOpponentPolicy::WantsRespec(Tank, C, Error, BloodBull));
    }
    Spender.StatPoints = StatRows(C, {{Skin, 6}});
    TestFalse(TEXT("Points in the goal stat are never refunded"), LDOpponentPolicy::WantsRespec(Spender, C, Error, BloodBull));

    int32 Cards = 0, CardsTotal = 0;
    const FLDBreakoutPreset* Goal = LDBreakoutPresets::Find(BloodBull);
    FLDOpponentSelf Built;
    if (Goal && !Goal->Cards.IsEmpty())
    {
        FLDOpponentCard Held;
        Held.Serial = 1;
        Held.DefinitionId = Goal->Cards[0].Card;
        Held.TargetKind = ELDCardTargetKind::Body;
        FLDOpponentCard Spare = Held;
        Spare.Serial = 2;
        Spare.TargetKind = ELDCardTargetKind::None;
        Built.Cards = {Held, Spare};
    }
    LDOpponentPolicy::BreakoutProgress(Built, BloodBull, Cards, CardsTotal);
    TestTrue(TEXT("Progress counts the goal's installed cards, not stored copies"), Goal && Cards == 1 && CardsTotal == Goal->Cards.Num());

    // B01 T04-05: every sample spends exactly its level's attribute points, so no evaluation leaves them to the AI.
    for (const FLDBreakoutPreset& Preset : LDBreakoutPresets::All())
    {
        FLDGrowthBuild Sample;
        int64 XP = 0, Unspent = -1;
        FString Why;
        TestTrue(FString::Printf(TEXT("%s spends every attribute point (%s)"), Preset.Id, *Why),
            LDBreakoutPresets::Build(C.Get(), Preset, Sample, XP, Why)
            && LDProgression::UnspentPoints(C.Get(), Sample, XP, Unspent) == ELDGrowthReason::None && Unspent == 0);
    }
    return true;
}

namespace LDOpponentPolicyTests
{
namespace
{
// The first crafted row of Slot (LDProgression::CraftedSlot) whose delivery is one of Modes (Modes order), or null.
const FLDDemoAbilityDefinition* CraftedHost(const FLDDemoContentSnapshot& Catalog, std::initializer_list<ELDDemoTargetMode> Modes, int32 Slot)
{
    for (const ELDDemoTargetMode Mode : Modes)
    {
        const FLDDemoAbilityDefinition* Found = Catalog.Get().Abilities.FindByPredicate([Mode, Slot](const FLDDemoAbilityDefinition& Row)
            { return Row.Target.Mode == Mode && LDProgression::CraftedSlot(Row) == Slot; });
        if (Found) { return Found; }
    }
    return nullptr;
}

// The first build card Host's delivery carries that satisfies Wanted (catalog order), or null.
const FLDDemoCardDefinition* FittingBuildCard(const FLDDemoContentSnapshot& Catalog, const FLDDemoAbilityDefinition& Host,
    TFunctionRef<bool(const FLDDemoCardDefinition&)> Wanted)
{
    return Catalog.Get().Cards.FindByPredicate([&Host, &Wanted](const FLDDemoCardDefinition& Row)
        { return Row.Form == ELDCardForm::Build && LDSkillCraft::Fits(Host.Target.Mode, Row) && Wanted(Row); });
}

// Only payload operations and craft costs: no workshop modifier the composer leaves to the card handlers.
bool PureBuild(const FLDDemoCardDefinition& Card)
{
    return !Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return !LDSkillCraft::IsPayloadOp(Effect.GetOp()) && Effect.GetOp() != ELDDemoEffectOp::CraftCost; });
}

bool HasPayload(const FLDDemoCardDefinition& Card)
{
    return Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return LDSkillCraft::IsPayloadOp(Effect.GetOp()); });
}

FLDOpponentCard InstalledOn(uint16 Serial, const FString& Card, const FString& Host)
{
    FLDOpponentCard Out;
    Out.Serial = Serial;
    Out.DefinitionId = Card;
    Out.TargetKind = ELDCardTargetKind::Skill;
    Out.TargetActive = Host;
    return Out;
}

FLDOpponentCard Stored(uint16 Serial, const FString& Card)
{
    FLDOpponentCard Out;
    Out.Serial = Serial;
    Out.DefinitionId = Card;
    return Out;
}
}
}

// Modular skill crafting: the AI reads a crafted slot by its composed terms (the blank plus its own installed build cards,
// exactly as LDSkillCraft folds them), so installing a card changes what the AI thinks the skill does and costs.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedTermsTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedTerms",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedTermsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    bool bGood = true;
    int32 Checked = 0;
    for (const FLDDemoAbilityDefinition& Host : C.Get().Abilities)
    {
        const FLDDemoCardDefinition* Card = FittingBuildCard(C, Host, [](const FLDDemoCardDefinition& Row)
            { return HasPayload(Row) && PureBuild(Row) && !Row.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
                { return Effect.GetOp() == ELDDemoEffectOp::Pull; }); });
        if (!Card) { continue; }
        ++Checked;
        FLDOpponentSelf Self;
        Self.Level = 1;
        Self.Actives = {Active(*Host.Id, uint8(FMath::Max(LDProgression::CraftedSlot(Host), 0)))};
        FLDOpponentActiveTerms Bare, Built;
        FString Error;
        if (!TestTrue(Host.Id + TEXT(": the bare blank resolves ") + Error, LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Bare, Error)))
        { bGood = false; continue; }
        const FLDDemoAbilityValues* Base = C.FindValues(Host, 1);
        // Phase 2C: a heavy move (any 王牌·E release included) winds up at least its carrier's commitment window.
        const auto Committed = [&C, &Host](const FLDDemoAbilityValues& Values, int64 WindupMs)
        {
            FLDCombatActiveTerms Terms;
            Terms.Target = Host.Target;
            Terms.Values = Values;
            Terms.WindupMs = WindupMs;
            Terms.bAceEmpowered = LDProgression::CraftedSlot(Host) == FLDDemoSlotParameters::AceSlot;
            LDCombatSourceRules::ApplyCommitWindow(C.Get().Parameters, Terms);
            return Terms.WindupMs;
        };
        bGood &= TestTrue(Host.Id + TEXT(": a bare crafted slot is its blank"), Bare.bCrafted && Base && Bare.Values.Effects.Num() == Base->Effects.Num()
            && Bare.Values.MomentumCostP2 == Base->MomentumCostP2 && Bare.WindupMs == Committed(*Base, Host.WindupMs)
            && Bare.Target.Mode == Host.Target.Mode);
        Self.Cards = {InstalledOn(1, Card->Id, Host.Id)};
        if (!TestTrue(Host.Id + TEXT(" + ") + Card->Id + TEXT(" resolves ") + Error,
            LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Built, Error)))
        { bGood = false; continue; }
        // The composer itself on the same blank (level 1 grows nothing): the AI's terms are exactly these.
        FLDDemoAbilityValues Expected = Base ? *Base : FLDDemoAbilityValues();
        int64 ExpectedWindup = Host.WindupMs;
        bGood &= TestTrue(Host.Id + TEXT(": the composer folds the card"),
            LDSkillCraft::AddCopy(Host.Target.Mode, Card->Effects, Expected, ExpectedWindup, Error));
        // 白板五维线性共鸣: the blank's own ap_ratio leaves the row for its five-stat term, which the installed card's own stat
        // point feeds (no allocated point and no power here).
        if (const FLDDemoEffectDefinition* BlankRow = Base ? Base->Effects.FindByPredicate([](const FLDDemoEffectDefinition& Row)
            { return Row.GetOp() == ELDDemoEffectOp::Damage; }) : nullptr)
        {
            if (FLDDemoEffectDefinition* Row = Expected.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Each)
                { return Each.GetOp() == ELDDemoEffectOp::Damage; }))
            {
                const int64 RatioBp = FMath::Min(BlankRow->APRatioBp, Row->APRatioBp);
                LDMilestones::FStatPoints Points;
                LDMilestones::AddCard(Points, C.Get(), FName(*Card->Id));
                Row->APRatioBp -= RatioBp;
                Row->BaseP2 += LDCombatSourceRules::BlankScaleTermP2(Points, Self.Attributes, C.Get().Parameters.Slots,
                    LDCombatSourceRules::BrainsAPPerPointP2(C.Get()), RatioBp);
            }
        }
        ExpectedWindup = Committed(Expected, ExpectedWindup);
        bool bSame = Built.Values.MomentumCostP2 == Expected.MomentumCostP2 && Built.Values.CooldownMs == Expected.CooldownMs
            && Built.WindupMs == ExpectedWindup && Built.Values.Effects.Num() == Expected.Effects.Num();
        // Rows pair in order: a card's own damage component is a second Damage row.
        for (int32 Index = 0; bSame && Index < Expected.Effects.Num(); ++Index)
        {
            const FLDDemoEffectDefinition& Want = Expected.Effects[Index];
            const FLDDemoEffectDefinition* Got = &Built.Values.Effects[Index];
            bSame &= Got->GetOp() == Want.GetOp() && Got && Got->BaseP2 == Want.BaseP2 && Got->Count == Want.Count && Got->DurationMs == Want.DurationMs
                && Got->RatioBp == Want.RatioBp && Got->ADRatioBp == Want.ADRatioBp && Got->APRatioBp == Want.APRatioBp;
        }
        bGood &= TestTrue(Host.Id + TEXT(" + ") + Card->Id + TEXT(": the AI's terms are the composed terms"), bSame);
        bool bChanged = Built.Values.Effects.Num() != Bare.Values.Effects.Num() || Built.WindupMs != Bare.WindupMs
            || Built.Values.CooldownMs != Bare.Values.CooldownMs || Built.Values.MomentumCostP2 != Bare.Values.MomentumCostP2;
        for (const FLDDemoEffectDefinition& After : Built.Values.Effects)
        {
            const FLDDemoEffectDefinition* Before = Bare.Values.Effects.FindByPredicate([&After](const FLDDemoEffectDefinition& Row)
                { return Row.GetOp() == After.GetOp(); });
            bChanged |= Before && (Before->BaseP2 != After.BaseP2 || Before->Count != After.Count || Before->DurationMs != After.DurationMs
                || Before->ADRatioBp != After.ADRatioBp || Before->APRatioBp != After.APRatioBp);
        }
        bGood &= TestTrue(Host.Id + TEXT(" + ") + Card->Id + TEXT(": installing the card changes the AI's terms"), bChanged);
        // A card installed on another skill, or only stored, leaves this slot alone.
        Self.Cards = {Stored(1, Card->Id), InstalledOn(2, Card->Id, TEXT("craft_somewhere_else"))};
        FLDOpponentActiveTerms Elsewhere;
        bGood &= TestTrue(Host.Id + TEXT(": a stored or elsewhere card is no part of the slot"),
            LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Elsewhere, Error)
            && Elsewhere.Values.Effects.Num() == Bare.Values.Effects.Num() && Elsewhere.WindupMs == Bare.WindupMs
            && Elsewhere.Values.MomentumCostP2 == Bare.Values.MomentumCostP2);
    }
    bGood &= TestTrue(TEXT("The approved catalog has a crafted blank with a fitting build card"), Checked > 0);
    FLDOpponentSelf MaxLevel;
    MaxLevel.Level = 16;
    MaxLevel.Actives = {Active(TEXT("craft_q_targeted"), 0)};
    MaxLevel.Cards = {InstalledOn(1, TEXT("build_blaze"), TEXT("craft_q_targeted"))};
    FLDOpponentActiveTerms Locked;
    FString LookupError;
    // 白板五维线性共鸣: the blank's 0.75 share leaves the row; blaze's own stat point feeds its five-stat term.
    LDMilestones::FStatPoints BlazePoints;
    LDMilestones::AddCard(BlazePoints, C.Get(), FName(TEXT("build_blaze")));
    const int64 BlazeTermP2 = LDCombatSourceRules::BlankScaleTermP2(BlazePoints, MaxLevel.Attributes, C.Get().Parameters.Slots,
        LDCombatSourceRules::BrainsAPPerPointP2(C.Get()), 7500);
    bGood &= TestTrue(TEXT("The AI evaluates the grown blank plus the separately grown card"),
        LDOpponentPolicy::EffectiveActive(MaxLevel, MaxLevel.Actives[0], C, Locked, LookupError)
        && !Locked.Values.Effects.IsEmpty() && BlazeTermP2 > 0 && Locked.Values.Effects[0].BaseP2 == 30562 + 9750 + BlazeTermP2
        && Locked.Values.Effects[0].APRatioBp == 10500 - 7500);
    return bGood;
}

// The AI takes a build card from an offer and installs it on a crafted slot it fits (duplicates included), never on a fixed
// skill; a cost past a full bar folds into cooldown (product decision 2026-12).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedCardsTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedCards",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedCardsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoAbilityDefinition* Host = CraftedHost(C, {ELDDemoTargetMode::Unit, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::Self}, 1);
    if (!TestNotNull(TEXT("The catalog has a crafted W blank"), Host)) { return false; }
    const FLDDemoCardDefinition* Card = FittingBuildCard(C, *Host, [](const FLDDemoCardDefinition& Row) { return HasPayload(Row); });
    if (!TestNotNull(TEXT("A build card fits the crafted blank"), Card)) { return false; }

    FLDOpponentSelf Self;
    Self.Level = 1;
    Self.CardCapacity = 4;
    Self.Actives = {Active(*Host->Id, 1)};
    FLDOpponentCardOffer Offer;
    Offer.OfferId = FGuid(0xC4, 0, 0, 1);
    Offer.OfferRevision = 1;
    Offer.Options = {Card->Id};
    Self.CardOffer = Offer;
    FString Picked, Error;
    bool bGood = TestTrue(TEXT("A build card that adds to a crafted slot is picked"),
        LDOpponentPolicy::SelectCard(Self, C, NAME_None, Picked, Error) && Picked == Card->Id);
    bGood &= TestFalse(TEXT("An offer with a fitting build card is not skipped"), LDOpponentPolicy::WantsCardSkip(Self, C));
    FLDCardTarget Target;
    bGood &= TestTrue(TEXT("Its place is the crafted slot"), LDOpponentPolicy::CardTarget(Self, C, Card->Id, Target)
        && Target.Kind == ELDCardTargetKind::Skill && Target.Active == FName(*Host->Id));
    FLDCardTarget Host1;
    double Gain = 0;
    bGood &= TestTrue(TEXT("What it adds scores above nothing"), LDOpponentPolicy::BuildCardGain(Self, C, Card->Id, Host1, Gain) && Gain > 0);

    // Stored, it is installed there; a second copy goes on the same slot.
    Self.CardOffer.Reset();
    Self.Cards = {Stored(1, Card->Id)};
    uint16 Serial = 0;
    bGood &= TestTrue(TEXT("A stored build card is installed on the crafted slot"),
        LDOpponentPolicy::SelectCardInstall(Self, C, Serial, Target) && Serial == 1 && Target.Active == FName(*Host->Id));
    Self.Cards = {InstalledOn(1, Card->Id, Host->Id), Stored(2, Card->Id)};
    bGood &= TestTrue(TEXT("A second copy is installed on the slot too"),
        LDOpponentPolicy::SelectCardInstall(Self, C, Serial, Target) && Serial == 2 && Target.Active == FName(*Host->Id));

    // Without a crafted slot the build card has no place: it is never put on the fixed skill.
    FLDOpponentSelf Skillless = Self;
    Skillless.Actives.Reset();
    Skillless.Cards = {Stored(1, Card->Id)};
    bGood &= TestFalse(TEXT("Without a crafted skill a build card has no place"), LDOpponentPolicy::CardTarget(Skillless, C, Card->Id, Target));
    bGood &= TestFalse(TEXT("so it stays stored"), LDOpponentPolicy::SelectCardInstall(Skillless, C, Serial, Target));

    // Product decision 2026-12: a build card with a momentum cost is not held back at a full bar (the cost past it folds into
    // cooldown): one copy past the bar still installs, and the slot the AI reads costs at most a full bar.
    const FLDDemoCardDefinition* Costly = FittingBuildCard(C, *Host, [](const FLDDemoCardDefinition& Row) { return LDSkillCraft::MomentumCostP2(Row) > 0; });
    const FLDDemoAbilityValues* Base = C.FindValues(*Host, 1);
    const int64 MaxP2 = C.Get().Parameters.Momentum.MaxP2;
    if (Costly && Base && Base->MomentumCostP2 <= MaxP2)
    {
        const int64 Each = LDSkillCraft::MomentumCostP2(*Costly);
        const int64 Copies = (MaxP2 - Base->MomentumCostP2) / Each + 1;
        FLDOpponentSelf Full;
        Full.Level = 1;
        Full.CardCapacity = int32(Copies) + 2;
        Full.Actives = {Active(*Host->Id, 1)};
        for (int64 Index = 0; Index < Copies; ++Index) { Full.Cards.Add(InstalledOn(uint16(Index + 1), Costly->Id, Host->Id)); }
        FLDOpponentActiveTerms Past;
        FString PastError;
        bGood &= TestTrue(FString::Printf(TEXT("%lld copies of %s cost past the bar and the slot reads a full bar's cost"), Copies, *Costly->Id),
            LDOpponentPolicy::EffectiveActive(Full, Full.Actives[0], C, Past, PastError) && Past.Values.MomentumCostP2 == MaxP2);
    }
    return bGood;
}

// A crafted skill whose composed cost the bar cannot pay is not cast; at the cost it is.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedAffordTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedAfford",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedAffordTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoAbilityDefinition* Host = CraftedHost(C, {ELDDemoTargetMode::Unit, ELDDemoTargetMode::DirectionProjectile}, 0);
    if (!TestNotNull(TEXT("The catalog has a targeted or directional crafted blank"), Host)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    Base.Self.Level = 1;
    Base.Self.Actives = {Active(*Host->Id, 0)};
    // With a costed build card when the catalog has one, so the cost is the composed one.
    if (const FLDDemoCardDefinition* Costly = FittingBuildCard(C, *Host, [](const FLDDemoCardDefinition& Row) { return LDSkillCraft::MomentumCostP2(Row) > 0; }))
    {
        Base.Self.Cards = {InstalledOn(1, Costly->Id, Host->Id)};
    }
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("The crafted slot resolves ") + Error, LDOpponentPolicy::EffectiveActive(Base.Self, Base.Self.Actives[0], C, Terms, Error)))
    { return false; }
    const double RangeCm = double(Terms.Target.RangeCm.Numerator) / double(FMath::Max<int64>(Terms.Target.RangeCm.Denominator, 1));
    FLDOpponentSource Q;
    Q.Slot = ELDOpponentSourceSlot::Q;
    Q.DefinitionId = Host->Id;
    Q.bReady = true;
    Q.RangeCm = int32(RangeCm);
    Q.MomentumCostP2 = Terms.Values.MomentumCostP2;
    Base.Self.Sources = {Q};
    const auto Engage = [&](int64 MomentumP2)
    {
        auto Frame = Base;
        Frame.Self.MomentumP2 = MomentumP2;
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, RangeCm * .5, 0)};
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
    };
    const auto CastsQ = [](const FLDOpponentBodyIntent& Body) { return Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q; };
    bool bGood = TestTrue(TEXT("The composed cost is above the blank's when a costed card is on"),
        Base.Self.Cards.IsEmpty() || Terms.Values.MomentumCostP2 > Host->Values.MomentumCostP2);
    bGood &= TestTrue(TEXT("At its composed cost the crafted skill is cast"), CastsQ(Engage(Terms.Values.MomentumCostP2)));
    bGood &= TestFalse(TEXT("One momentum short of it, it is not"), CastsQ(Engage(Terms.Values.MomentumCostP2 - 1)));
    return bGood;
}

namespace LDOpponentPolicyTests
{
namespace
{
bool HasOp(const FLDDemoCardDefinition& Card, ELDDemoEffectOp Op, bool bCentre = false)
{
    return Card.Effects.ContainsByPredicate([Op, bCentre](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp() == Op && (!bCentre || Effect.bCenterOnly); });
}

// A ready source of a crafted row in Slot.
FLDOpponentSource ReadySource(ELDOpponentSourceSlot Slot, const FString& Row)
{
    FLDOpponentSource Out;
    Out.Slot = Slot;
    Out.DefinitionId = Row;
    Out.bReady = true;
    return Out;
}

double RangeOf(const FLDOpponentSelf& Self, const FLDOpponentActive& Active, const FLDDemoContentSnapshot& C)
{
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!LDOpponentPolicy::EffectiveActive(Self, Active, C, Terms, Error)) { return 0; }
    return Terms.Target.RangeCm.Denominator > 0 ? double(Terms.Target.RangeCm.Numerator) / double(Terms.Target.RangeCm.Denominator) : 0.;
}
}
}

// Modular skill crafting: the AI fills its unlocked slots with deliveries, picks the delivery its build cards fit, changes a
// held one only for a clear gain and at most once per rest window, and sends SetDelivery like a player.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedDeliveriesTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedDeliveries",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedDeliveriesTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoContentDefinitions& Content = C.Get();
    if (!TestTrue(TEXT("The approved catalog has crafted deliveries for Q, W and E"), LDOpponentPolicy::HasCraftedDeliveries(C))) { return false; }
    const FName DefaultQ = LDProgression::DefaultDelivery(Content, 0);
    const FLDDemoAbilityDefinition* DefaultRow = nullptr;
    FString Error;
    if (!TestTrue(TEXT("Q has a default delivery row"), C.FindAbilityByName(DefaultQ, DefaultRow, Error) && DefaultRow)) { return false; }
    const auto ModeOf = [&C](const FString& Id)
    {
        const FLDDemoAbilityDefinition* Found = nullptr;
        FString Ignored;
        return C.FindAbility(Id, Found, Ignored) && Found ? Found->Target.Mode : ELDDemoTargetMode::DirectionCone;
    };
    // A build card the default Q delivery cannot carry but another Q delivery can.
    const FLDDemoCardDefinition* Picky = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Card)
    {
        if (Card.Form != ELDCardForm::Build || LDSkillCraft::Fits(DefaultRow->Target.Mode, Card)) { return false; }
        for (const ELDDemoTargetMode Mode : {ELDDemoTargetMode::Unit, ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::DirectionProjectile,
            ELDDemoTargetMode::Self})
        {
            if (!LDProgression::CraftedRow(Content, 0, Mode).IsNone() && LDSkillCraft::Fits(Mode, Card)) { return true; }
        }
        return false;
    });

    FLDOpponentSelf Self;
    Self.Level = 1;
    uint8 Slot = 0xFF;
    FString Row;
    bool bGood = TestTrue(TEXT("An empty unlocked Q takes its default delivery when no card says otherwise"),
        LDOpponentPolicy::SelectDelivery(Self, C, true, true, Slot, Row) && Slot == 0 && FName(*Row) == DefaultQ);
    bGood &= TestFalse(TEXT("Without a fill nothing is placed in an empty slot"), LDOpponentPolicy::SelectDelivery(Self, C, false, true, Slot, Row));
    Self.Actives = {Active(*DefaultQ.ToString(), 0)};
    bGood &= TestFalse(TEXT("A locked W is not filled at level 1"), LDOpponentPolicy::SelectDelivery(Self, C, true, false, Slot, Row));
    {
        // No level opens W: only the rests do, and they fill the slot with its default themselves.
        FLDOpponentSelf Higher = Self;
        bool bFilled = false;
        for (int32 Level = 2; Level <= 16 && !bFilled; ++Level)
        {
            Higher.Level = uint8(Level);
            bFilled = LDOpponentPolicy::SelectDelivery(Higher, C, true, false, Slot, Row);
        }
        bGood &= TestFalse(TEXT("No level opens W"), bFilled);
    }
    if (!Picky)
    {
        AddWarning(TEXT("No build card fits only some Q deliveries; the delivery-choice cases are skipped."));
        return bGood;
    }
    // Stored picky cards: an empty Q takes a delivery that carries them.
    FLDOpponentSelf Holder;
    Holder.Level = 1;
    Holder.Cards = {Stored(1, Picky->Id), Stored(2, Picky->Id)};
    bGood &= TestTrue(TEXT("An empty Q takes a delivery its stored build cards fit"),
        LDOpponentPolicy::SelectDelivery(Holder, C, true, false, Slot, Row) && Slot == 0 && LDSkillCraft::Fits(ModeOf(Row), *Picky));
    // Held on the default delivery: two stored copies are a clear gain, one is not (no flip on a near tie).
    Holder.Actives = {Active(*DefaultQ.ToString(), 0)};
    FString Better;
    bGood &= TestTrue(TEXT("Two stored copies the held delivery cannot carry change it"),
        LDOpponentPolicy::SelectDelivery(Holder, C, true, true, Slot, Better) && Slot == 0 && FName(*Better) != DefaultQ
        && LDSkillCraft::Fits(ModeOf(Better), *Picky));
    bGood &= TestFalse(TEXT("No change without a swap allowance"), LDOpponentPolicy::SelectDelivery(Holder, C, true, false, Slot, Row));
    // One stored copy no learned skill can take is stuck: it is reason enough. One that another skill hosts is not.
    FLDOpponentSelf One = Holder;
    One.Cards = {Stored(1, Picky->Id)};
    bGood &= TestTrue(TEXT("One stuck copy changes the delivery"), LDOpponentPolicy::SelectDelivery(One, C, true, true, Slot, Row)
        && Slot == 0 && LDSkillCraft::Fits(ModeOf(Row), *Picky));
    const FName OtherHost = LDProgression::CraftedRow(Content, 1, ModeOf(Better));
    if (!OtherHost.IsNone())
    {
        FLDOpponentSelf Hosted = One;
        Hosted.Actives.Add(Active(*OtherHost.ToString(), 1));
        bGood &= TestFalse(TEXT("One copy another skill can take is no clear gain"),
            LDOpponentPolicy::SelectDelivery(Hosted, C, false, true, Slot, Row));
    }
    // A library of ground-only cards (none of the other deliveries carries them) moves a non-ground slot to ground.
    TArray<const FLDDemoCardDefinition*> GroundOnly;
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        if (Card.Form == ELDCardForm::Build && LDSkillCraft::Fits(ELDDemoTargetMode::GroundPoint, Card)
            && !LDSkillCraft::Fits(ELDDemoTargetMode::Unit, Card) && !LDSkillCraft::Fits(ELDDemoTargetMode::DirectionProjectile, Card)
            && !LDSkillCraft::Fits(ELDDemoTargetMode::Self, Card))
        { GroundOnly.Add(&Card); }
    }
    const FName TargetedQ = LDProgression::CraftedRow(Content, 0, ELDDemoTargetMode::Unit);
    const FName DirectionalE = LDProgression::CraftedRow(Content, 2, ELDDemoTargetMode::DirectionProjectile);
    if (GroundOnly.Num() >= 2 && !TargetedQ.IsNone() && !DirectionalE.IsNone())
    {
        FLDOpponentSelf Library;
        Library.Level = 5;
        Library.CardCapacity = 6;
        Library.Actives = {Active(*TargetedQ.ToString(), 0), Active(*DirectionalE.ToString(), 2)};
        Library.Cards = {Stored(1, GroundOnly[0]->Id), Stored(2, GroundOnly[1]->Id)};
        bGood &= TestTrue(TEXT("Ground-only cards in the library move a non-ground slot to ground"),
            LDOpponentPolicy::SelectDelivery(Library, C, false, true, Slot, Row) && (Slot == 0 || Slot == 2)
            && ModeOf(Row) == ELDDemoTargetMode::GroundPoint);
        bGood &= TestTrue(TEXT("A ground-only card without a host is still worth picking: a change would host it"),
            LDOpponentPolicy::SwapHostGain(Library, C, GroundOnly[0]->Id) >= 0.);
        FLDOpponentSelf Moved = Library;
        // The change made and both cards installed on the ground slot.
        Moved.Actives[Slot == 0 ? 0 : 1].DefinitionId = Row;
        Moved.Cards = {InstalledOn(1, GroundOnly[0]->Id, Row), InstalledOn(2, GroundOnly[1]->Id, Row)};
        bGood &= TestFalse(TEXT("and once one slot is ground, nothing changes back"), LDOpponentPolicy::SelectDelivery(Moved, C, false, true, Slot, Row)
            && ModeOf(Row) != ELDDemoTargetMode::GroundPoint);
    }
    else { AddWarning(TEXT("The catalog has fewer than two ground-only build cards; the library case is skipped.")); }
    // Cards already on the held skill that the better delivery cannot carry keep it.
    if (const FLDDemoCardDefinition* Held = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Card)
        { return Card.Form == ELDCardForm::Build && LDSkillCraft::Fits(DefaultRow->Target.Mode, Card) && !LDSkillCraft::Fits(ModeOf(Better), Card); }))
    {
        FLDOpponentSelf Kept = Holder;
        Kept.Cards = {InstalledOn(3, Held->Id, DefaultQ.ToString()), InstalledOn(4, Held->Id, DefaultQ.ToString()), Stored(1, Picky->Id),
            Stored(2, Picky->Id)};
        bGood &= TestFalse(TEXT("Installed cards another delivery cannot carry keep the held one"),
            LDOpponentPolicy::SelectDelivery(Kept, C, true, true, Slot, Row) && FName(*Row) == FName(*Better));
    }

    // The production build step: one change per rest window.
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, C, Frame)) { return false; }
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    Frame.Public.Timeline.RestIndex = 1;
    Frame.Self.Level = 1;
    Frame.Self.Actives = Holder.Actives;
    Frame.Self.Cards = Holder.Cards;
    FLDOpponentPolicyState State;
    FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= TestTrue(TEXT("A rest window changes the delivery once"), Decision.Build.Kind == ELDOpponentBuildKind::SetDelivery
        && Decision.Build.Slot == 0 && FName(*Decision.Build.Option) != DefaultQ && State.DeliverySwapRest == 2);
    Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= TestTrue(TEXT("and not twice in the same rest window"), Decision.Build.Kind != ELDOpponentBuildKind::SetDelivery);

    // The intent becomes the player's command.
    FLDProgressionView Progression;
    Progression.bValid = true;
    FLDOpponentBuildIntent Set;
    Set.Kind = ELDOpponentBuildKind::SetDelivery;
    Set.Slot = 0;
    Set.Option = DefaultQ.ToString();
    FLDBuildCommand Command;
    FName Decoded;
    bGood &= TestTrue(TEXT("SetDelivery carries its slot and crafted row"),
        LDOpponentRequests::BuildCommand(Set, Progression, C, 7, Command, Error) && Command.Kind == ELDBuildCommandKind::SetDelivery
        && Command.Slot == 0 && Command.Option.Decode(Decoded) && Decoded == DefaultQ);
    Set.Slot = 3;
    bGood &= TestFalse(TEXT("A slot outside Q/W/E is refused"), LDOpponentRequests::BuildCommand(Set, Progression, C, 8, Command, Error));
    return bGood;
}

// Modular skill crafting: casts of the new payloads, generic over the composed terms (no ids): an area lands where the
// bodies stand, a bag blocks a line instead of landing on a body, a trap goes on the approach path, a crafted shield is
// spent on defence only, and a centre pull goes before the own area skill.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCraftedCastsTest, "Lockdown.Rules.DemoOpponentPolicy.CraftedCasts",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCraftedCastsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    Base.Self.Level = 1;
    Base.Self.CardCapacity = 6;
    const FLDDemoAbilityDefinition* GroundQ = CraftedHost(C, {ELDDemoTargetMode::GroundPoint}, 0);
    const FLDDemoAbilityDefinition* GroundW = CraftedHost(C, {ELDDemoTargetMode::GroundPoint}, 1);
    const FLDDemoAbilityDefinition* SelfQ = CraftedHost(C, {ELDDemoTargetMode::Self}, 0);
    if (!TestTrue(TEXT("The catalog has ground and self deliveries"), GroundQ && GroundW && SelfQ)) { return false; }
    // One crafted skill on Q with Card installed, engaged against Units[0].
    const auto Cast = [&](const FLDDemoAbilityDefinition& Host, const FLDDemoCardDefinition* Card, TArray<FLDOpponentUnit> Units,
        int64 HpP2 = -1)
    {
        auto Frame = Base;
        Frame.Self.Actives = {Active(*Host.Id, 0)};
        if (Card) { Frame.Self.Cards = {InstalledOn(1, Card->Id, Host.Id)}; }
        Frame.Self.Sources = {ReadySource(ELDOpponentSourceSlot::Q, Host.Id)};
        if (HpP2 >= 0) { Frame.Self.HpP2 = HpP2; }
        Frame.Units = MoveTemp(Units);
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
    };
    const auto FindCard = [&C](const FLDDemoAbilityDefinition& Host, ELDDemoEffectOp Op, bool bCentre)
    {
        return FittingBuildCard(C, Host, [Op, bCentre](const FLDDemoCardDefinition& Row) { return HasOp(Row, Op, bCentre); });
    };
    bool bGood = true;
    FLDOpponentSelf Probe = Base.Self;
    Probe.Actives = {Active(*GroundQ->Id, 0)};
    const double Range = RangeOf(Probe, Probe.Actives[0], C);
    const double Gap = .6 * Range;

    if (const FLDDemoCardDefinition* Zone = FindCard(*GroundQ, ELDDemoEffectOp::Zone, false))
    {
        // Two contenders side by side: the area lands between them, not on the first one's foot.
        const FLDOpponentBodyIntent Body = Cast(*GroundQ, Zone, {Unit(2, ELDOpponentUnitKind::Contender, Gap, 0),
            Unit(3, ELDOpponentUnitKind::Contender, Gap, 60)});
        bGood &= TestTrue(TEXT("An area lands where the bodies stand"), Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q
            && FMath::IsNearlyEqual(Body.Point.Y, 30., 1.) && FMath::IsNearlyEqual(Body.Point.X, Gap, 1.));
    }
    else { AddWarning(TEXT("No zone build card fits a ground delivery.")); }

    if (const FLDDemoCardDefinition* Bag = FindCard(*GroundQ, ELDDemoEffectOp::Bag, false))
    {
        const FLDOpponentBodyIntent Body = Cast(*GroundQ, Bag, {Unit(2, ELDOpponentUnitKind::Contender, .5 * Range, 0)});
        bGood &= TestTrue(TEXT("A bag goes on the target's escape line, beyond it"), Body.Kind == EBody::Activate
            && Body.Point.X > .5 * Range + 1. && FMath::IsNearlyEqual(Body.Point.Y, 0., 1.));
        const FLDOpponentBodyIntent Shelter = Cast(*GroundQ, Bag, {Unit(2, ELDOpponentUnitKind::Contender, .5 * Range, 0)},
            Base.Self.MaxHpP2 / 5);
        bGood &= TestTrue(TEXT("A protecting AI puts the bag between itself and the chaser"), Shelter.Kind == EBody::Activate
            && Shelter.Point.X > 1. && Shelter.Point.X < .5 * Range - 1.);
    }
    else { AddWarning(TEXT("No bag build card fits a ground delivery.")); }

    if (const FLDDemoCardDefinition* Trap = FindCard(*GroundQ, ELDDemoEffectOp::ContactTrap, false))
    {
        const FLDOpponentBodyIntent Body = Cast(*GroundQ, Trap, {Unit(2, ELDOpponentUnitKind::Contender, Gap, 0)});
        bGood &= TestTrue(TEXT("A trap goes on the approach path"), Body.Kind == EBody::Activate
            && FMath::IsNearlyEqual(Body.Point.X, .5 * Gap, 1.));
    }
    else { AddWarning(TEXT("No trap build card fits a ground delivery.")); }

    if (const FLDDemoCardDefinition* Shield = FindCard(*SelfQ, ELDDemoEffectOp::Shield, false))
    {
        // A contender beyond the self area: the shield waits at full health and goes up at low health under threat.
        FLDOpponentSelf Self = Base.Self;
        Self.Actives = {Active(*SelfQ->Id, 0)};
        Self.Cards = {InstalledOn(1, Shield->Id, SelfQ->Id)};
        FLDOpponentActiveTerms Terms;
        FString Error;
        double AreaCm = 0;
        if (LDOpponentPolicy::EffectiveActive(Self, Self.Actives[0], C, Terms, Error))
        {
            for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
            {
                if (Effect.GetOp() == ELDDemoEffectOp::SelfArea && Effect.RadiusCm.Denominator > 0)
                { AreaCm = FMath::Max(AreaCm, double(Effect.RadiusCm.Numerator) / double(Effect.RadiusCm.Denominator)); }
            }
        }
        const TArray<FLDOpponentUnit> Far = {Unit(2, ELDOpponentUnitKind::Contender, AreaCm + 150., 0)};
        const auto CastsQ = [](const FLDOpponentBodyIntent& Body) { return Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::Q; };
        bGood &= TestFalse(TEXT("A crafted shield is not spent at full health"), CastsQ(Cast(*SelfQ, Shield, Far)));
        bGood &= TestTrue(TEXT("A crafted shield goes up at low health under threat"), CastsQ(Cast(*SelfQ, Shield, Far, Base.Self.MaxHpP2 / 5)));
    }
    else { AddWarning(TEXT("No shield build card fits a self delivery.")); }

    const FLDDemoCardDefinition* Pull = FindCard(*GroundW, ELDDemoEffectOp::Pull, true);
    // The area card must not pull itself (a zone card may also carry a centre pull, which would make Q the puller).
    const FLDDemoCardDefinition* Area = FittingBuildCard(C, *GroundQ, [](const FLDDemoCardDefinition& Row)
        { return HasOp(Row, ELDDemoEffectOp::Zone) && !HasOp(Row, ELDDemoEffectOp::Pull); });
    if (Pull && Area)
    {
        // The area on Q (first in the fixed order), the centre pull on W: the pull goes first.
        auto Frame = Base;
        Frame.Self.Actives = {Active(*GroundQ->Id, 0), Active(*GroundW->Id, 1)};
        Frame.Self.Cards = {InstalledOn(1, Area->Id, GroundQ->Id), InstalledOn(2, Pull->Id, GroundW->Id)};
        Frame.Self.Sources = {ReadySource(ELDOpponentSourceSlot::Q, GroundQ->Id), ReadySource(ELDOpponentSourceSlot::W, GroundW->Id)};
        const double Both = .5 * FMath::Min(Range, RangeOf(Frame.Self, Frame.Self.Actives[1], C));
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Both, 0)};
        FLDOpponentPolicyState State;
        const FLDOpponentBodyIntent Body = LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
        bGood &= TestTrue(TEXT("A centre pull goes before the own area skill"), Body.Kind == EBody::Activate && Body.Source == ELDOpponentSourceSlot::W);
    }
    else { AddWarning(TEXT("No centre pull or zone build card fits a ground delivery.")); }
    return bGood;
}

// Passive cards are scored by what they add to the own build (PassiveGain): a skill passive gains with every crafted skill it
// touches, installed passives scale the next one down, a card without a place scores -1, and a pick weighs passives and
// build cards on one scale.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentPassiveScoreTest, "Lockdown.Rules.DemoOpponentPolicy.PassiveScore",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentPassiveScoreTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const uint32 SkillKeys = (1u << uint32(ELDCardVocab::SkillHit)) | (1u << uint32(ELDCardVocab::SkillCast));
    const FLDDemoCardDefinition* SkillPassive = PassiveWith(C, SkillKeys);
    if (!TestNotNull(TEXT("The catalog has a passive of skill hits or casts"), SkillPassive)) { return false; }
    FLDOpponentSelf One;
    One.Level = 10;
    One.CardCapacity = 6;
    One.Actives = {DefaultSkill(C, 0)};
    FLDOpponentSelf Three = One;
    Three.Actives = {DefaultSkill(C, 0), DefaultSkill(C, 1), DefaultSkill(C, 2)};
    const double OnOne = LDOpponentPolicy::PassiveGain(One, C, SkillPassive->Id);
    const double OnThree = LDOpponentPolicy::PassiveGain(Three, C, SkillPassive->Id);
    bool bGood = TestTrue(TEXT("A skill passive is worth more with every crafted skill it touches"), OnOne > 0. && OnThree > OnOne);
    // Two passives already installed scale the next one down by CardCapacity / (CardCapacity + 2).
    FLDOpponentSelf Crowded = Three;
    for (const FLDDemoCardDefinition& Row : C.Get().Cards)
    {
        if (Crowded.Cards.Num() >= 2 || Row.Form == ELDCardForm::Build || Row.Id == SkillPassive->Id) { continue; }
        FLDCardTarget Place;
        if (!LDOpponentPolicy::CardTarget(Crowded, C, Row.Id, Place)) { continue; }
        FLDOpponentCard Copy;
        Copy.Serial = uint16(Crowded.Cards.Num() + 1);
        Copy.DefinitionId = Row.Id;
        Copy.TargetKind = Place.Kind;
        Copy.TargetActive = Place.Active.IsNone() ? FString() : Place.Active.ToString();
        Crowded.Cards.Add(Copy);
    }
    if (TestEqual(TEXT("Two passives with a place"), Crowded.Cards.Num(), 2))
    {
        bGood &= TestTrue(TEXT("Installed passives scale the next one down"), FMath::IsNearlyEqual(
            LDOpponentPolicy::PassiveGain(Crowded, C, SkillPassive->Id), OnThree * 6. / 8., 1.e-6));
        const double Held = LDOpponentPolicy::PassiveGain(Crowded, C, Crowded.Cards[0].DefinitionId);
        bGood &= TestTrue(TEXT("An installed passive leaves itself out of that count"), Held <= 0.
            || LDOpponentPolicy::PassiveGain(Crowded, C, Crowded.Cards[0].DefinitionId, Crowded.Cards[0].Serial) > Held);
    }
    const FLDDemoCardDefinition* Build = C.Get().Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return Row.Form == ELDCardForm::Build; });
    bGood &= TestTrue(TEXT("A build card is no passive"), Build && LDOpponentPolicy::PassiveGain(Three, C, Build->Id) < 0.);
    // One scale: a pick between a passive and a build card takes the one that adds more (jitter below one unit).
    FLDOpponentSelf Picker = Three;
    FLDCardTarget Host;
    double BuildGain = 0;
    const FLDDemoCardDefinition* Hosted = C.Get().Cards.FindByPredicate([&](const FLDDemoCardDefinition& Row)
        { return Row.Form == ELDCardForm::Build && LDOpponentPolicy::BuildCardGain(Picker, C, Row.Id, Host, BuildGain); });
    if (TestNotNull(TEXT("A build card fits a default delivery"), Hosted))
    {
        LDOpponentPolicy::BuildCardGain(Picker, C, Hosted->Id, Host, BuildGain);
        FLDOpponentCardOffer Offer;
        Offer.OfferId = FGuid(0xA5, 0, 0, 1);
        Offer.OfferRevision = 1;
        Offer.Options = {SkillPassive->Id, Hosted->Id};
        Picker.CardOffer = Offer;
        FString Picked, Error;
        if (FMath::Abs(BuildGain - OnThree) >= 1.)
        {
            bGood &= TestTrue(TEXT("The pick takes what adds more"), LDOpponentPolicy::SelectCard(Picker, C, NAME_None, Picked, Error)
                && Picked == (BuildGain > OnThree ? Hosted->Id : SkillPassive->Id));
        }
        bGood &= TestFalse(TEXT("An offer of cards that add something is not skipped"), LDOpponentPolicy::WantsCardSkip(Picker, C));
    }
    return bGood;
}

// A full workshop's swap weighs the stored card against the workshop the install step then sees, so the card it took off
// never wins its place straight back: install and swap settle within a few steps for every build card and passive pair
// (one bot once took a build card off and put it back 667 times because the passive was scored with the card's keys kept).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentSwapSettlesTest, "Lockdown.Rules.DemoOpponentPolicy.SwapSettles",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentSwapSettlesTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoAbilityDefinition* Host = CraftedHost(C, {ELDDemoTargetMode::Unit, ELDDemoTargetMode::DirectionProjectile,
        ELDDemoTargetMode::GroundPoint, ELDDemoTargetMode::Self}, 0);
    if (!TestNotNull(TEXT("The catalog has a crafted Q blank"), Host)) { return false; }
    bool bGood = true;
    int32 Pairs = 0, Swaps = 0;
    for (const FLDDemoCardDefinition& Build : C.Get().Cards)
    {
        if (Build.Form != ELDCardForm::Build || !LDSkillCraft::Fits(Host->Target.Mode, Build)) { continue; }
        FLDOpponentSelf Probe;
        Probe.Level = 10;
        Probe.CardCapacity = 1;
        Probe.Actives = {Active(*Host->Id, 0)};
        Probe.Cards = {Stored(1, Build.Id)};
        FLDCardTarget Place;
        if (!LDOpponentPolicy::CardTarget(Probe, C, Build.Id, Place)) { continue; }
        for (const FLDDemoCardDefinition& Passive : C.Get().Cards)
        {
            if (Passive.Form == ELDCardForm::Build) { continue; }
            FLDOpponentSelf Self = Probe;
            Self.Cards = {InstalledOn(1, Build.Id, Host->Id), Stored(2, Passive.Id)};
            ++Pairs;
            uint16 TakenOff = 0;
            bool bSettled = false;
            for (int32 Step = 0; Step < 6 && !bSettled; ++Step)
            {
                uint16 Serial = 0;
                FLDCardTarget Target;
                if (LDOpponentPolicy::SelectCardInstall(Self, C, Serial, Target))
                {
                    if (Serial == TakenOff)
                    {
                        bGood &= TestTrue(FString::Printf(TEXT("%s is not put back right after a swap took it off for %s"),
                            Serial == 1 ? *Build.Id : *Passive.Id, Serial == 1 ? *Passive.Id : *Build.Id), false);
                        break;
                    }
                    FLDOpponentCard* Owned = Self.Cards.FindByPredicate([Serial](const FLDOpponentCard& Row) { return Row.Serial == Serial; });
                    Owned->TargetKind = Target.Kind;
                    Owned->TargetActive = Target.Active.IsNone() ? FString() : Target.Active.ToString();
                    continue;
                }
                if (LDOpponentPolicy::SelectCardSwap(Self, C, NAME_None, Serial))
                {
                    ++Swaps;
                    TakenOff = Serial;
                    FLDOpponentCard* Owned = Self.Cards.FindByPredicate([Serial](const FLDOpponentCard& Row) { return Row.Serial == Serial; });
                    Owned->TargetKind = ELDCardTargetKind::None;
                    Owned->TargetActive.Reset();
                    continue;
                }
                bSettled = true;
            }
            bGood &= bSettled || TestTrue(FString::Printf(TEXT("%s and %s settle"), *Build.Id, *Passive.Id), false);
        }
    }
    bGood &= TestTrue(FString::Printf(TEXT("The sweep covers build card and passive pairs and real swaps (%d pairs, %d swaps)"), Pairs, Swaps),
        Pairs > 0 && Swaps > 0);
    return bGood;
}

// AI build depth: a slot's 卡面 follows the lean of the cards on it; a slot of mainly support cards turns 非攻击 while another
// slot attacks (and back when that no longer holds); a new build card spreads to another slot past two on one; idle library
// cards go three for a build-card offer or are sold in a rest; each step is the player's command under the same gates.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentBuildDepthTest, "Lockdown.Rules.DemoOpponentPolicy.BuildDepth",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentBuildDepthTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EMode = ELDDemoTargetMode;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoContentDefinitions& Content = C.Get();
    FString Error;
    const auto Card = [&C, &Error](const TCHAR* Id)
    {
        const FLDDemoCardDefinition* Found = nullptr;
        return C.FindCardByName(FName(Id), Found, Error) ? Found : nullptr;
    };
    const auto ModeOf = [&C](const FString& Id)
    {
        const FLDDemoAbilityDefinition* Found = nullptr;
        FString Ignored;
        return C.FindAbility(Id, Found, Ignored) && Found ? Found->Target.Mode : EMode::DirectionCone;
    };
    const FString QUnit = LDProgression::CraftedRow(Content, 0, EMode::Unit).ToString();
    const FString WGround = LDProgression::CraftedRow(Content, 1, EMode::GroundPoint).ToString();
    const FString EFlight = LDProgression::CraftedRow(Content, 2, EMode::DirectionProjectile).ToString();
    const FLDDemoCardDefinition* Fire = Card(TEXT("build_ice"));
    const FLDDemoCardDefinition* Gravity = Card(TEXT("build_gravity"));
    const FLDDemoCardDefinition* Guard = Card(TEXT("build_guard"));
    const FLDDemoCardDefinition* Mend = Card(TEXT("build_mend"));
    const FLDDemoCardDefinition* Blaze = Card(TEXT("build_blaze"));
    const FLDDemoCardDefinition* Spark = Card(TEXT("build_spark"));
    if (!TestTrue(TEXT("The approved catalog holds the deliveries and cards"), !QUnit.IsEmpty() && !WGround.IsEmpty() && !EFlight.IsEmpty()
        && Fire && Gravity && Guard && Mend && Blaze && Spark)) { return false; }

    // The leans and the support cards.
    EMode Lean = EMode::DirectionCone;
    bool bGood = TestTrue(TEXT("A zone card leans to 投掷"), LDOpponentPolicy::CardLean(*Fire, Lean) && Lean == EMode::GroundPoint);
    bGood &= TestTrue(TEXT("A shield card leans to 自身"), LDOpponentPolicy::CardLean(*Guard, Lean) && Lean == EMode::Self);
    bGood &= TestTrue(TEXT("Shield and heal cards are support, a damage card is not"),
        LDOpponentPolicy::IsSupportCard(*Guard) && LDOpponentPolicy::IsSupportCard(*Mend) && !LDOpponentPolicy::IsSupportCard(*Blaze));

    // 卡面 by lean: two zone cards on the 锁定 Q move it to 投掷; one is no clear gain.
    FLDOpponentSelf Self;
    Self.Level = 5;
    Self.CardCapacity = 9;
    Self.Actives = {Active(*QUnit, 0), Active(*WGround, 1), Active(*EFlight, 2)};
    Self.Cards = {InstalledOn(1, Fire->Id, QUnit), InstalledOn(2, Gravity->Id, QUnit)};
    uint8 Slot = 0xFF;
    FString Row;
    bGood &= TestTrue(TEXT("Two zone cards move Q to 投掷"), LDOpponentPolicy::SelectDelivery(Self, C, false, true, Slot, Row)
        && Slot == 0 && ModeOf(Row) == EMode::GroundPoint);
    Self.Cards = {InstalledOn(1, Fire->Id, QUnit)};
    bGood &= TestFalse(TEXT("One zone card is no clear gain"), LDOpponentPolicy::SelectDelivery(Self, C, false, true, Slot, Row));
    Self.Cards = {InstalledOn(1, Guard->Id, EFlight), InstalledOn(2, Mend->Id, EFlight)};
    bGood &= TestTrue(TEXT("A shield and a heal move E to 自身"), LDOpponentPolicy::SelectDelivery(Self, C, false, true, Slot, Row)
        && Slot == 2 && ModeOf(Row) == EMode::Self);

    // 非攻击: the support E turns 非攻击 in a rest while Q attacks, never on the field.
    LDProgression::FBuildContext Rest, Field;
    Rest.Stage = LDProgression::EMatchStage::Rest;
    Rest.LifePhase = ELDLifePhase::Alive;
    Field.Stage = LDProgression::EMatchStage::Live;
    Field.LifePhase = ELDLifePhase::Alive;
    Self.Cards.Add(InstalledOn(3, Blaze->Id, QUnit));
    bool bNonAttack = false;
    bGood &= TestTrue(TEXT("A slot of support cards turns 非攻击 while another attacks"),
        LDOpponentPolicy::SelectNonAttack(Self, C, Rest, Slot, bNonAttack) && Slot == 2 && bNonAttack);
    bGood &= TestFalse(TEXT("A living contender on the field does not switch"), LDOpponentPolicy::SelectNonAttack(Self, C, Field, Slot, bNonAttack));
    FLDOpponentSelf Alone = Self;
    Alone.Actives = {Active(*EFlight, 2)};
    Alone.Cards = {InstalledOn(1, Guard->Id, EFlight), InstalledOn(2, Mend->Id, EFlight)};
    bGood &= TestFalse(TEXT("The only skill keeps attacking"), LDOpponentPolicy::SelectNonAttack(Alone, C, Rest, Slot, bNonAttack));
    FLDOpponentSelf Quiet = Self;
    Quiet.Actives[2].bNonAttack = true;
    bGood &= TestFalse(TEXT("A 非攻击 support slot stays"), LDOpponentPolicy::SelectNonAttack(Quiet, C, Rest, Slot, bNonAttack));
    Quiet.Cards = {InstalledOn(1, Guard->Id, EFlight), InstalledOn(2, Blaze->Id, EFlight), InstalledOn(3, Blaze->Id, EFlight),
        InstalledOn(4, Blaze->Id, QUnit)};
    bGood &= TestTrue(TEXT("A 非攻击 slot whose cards turned to damage attacks again"),
        LDOpponentPolicy::SelectNonAttack(Quiet, C, Rest, Slot, bNonAttack) && Slot == 2 && !bNonAttack);
    // The production step sends it once the delivery change is spent.
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, C, Frame)) { return false; }
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    Frame.Public.Timeline.RestIndex = 1;
    Frame.Self.Level = 5;
    Frame.Self.CardCapacity = 9;
    Frame.Self.UnspentPoints = 0;
    Frame.Self.Actives = Self.Actives;
    Frame.Self.Cards = Self.Cards;
    FLDOpponentPolicyState State;
    State.DeliverySwapRest = 2;
    FLDOpponentBuildIntent Intent;
    bGood &= TestTrue(TEXT("The build step sends SetNonAttack"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent)
        && Intent.Kind == ELDOpponentBuildKind::SetNonAttack && Intent.Slot == 2 && Intent.bNonAttack);

    // Spread: past two cards on Q a new build card goes on another slot.
    FLDOpponentSelf Spread;
    Spread.Level = 5;
    Spread.CardCapacity = 9;
    Spread.Actives = {Active(*QUnit, 0), Active(*WGround, 1), Active(*EFlight, 2)};
    for (uint16 Serial = 1; Serial <= 4; ++Serial) { Spread.Cards.Add(InstalledOn(Serial, Blaze->Id, QUnit)); }
    FLDCardTarget Target;
    bGood &= TestTrue(TEXT("A new build card goes on another slot than the crowded Q"),
        LDOpponentPolicy::CardTarget(Spread, C, Spark->Id, Target) && Target.Kind == ELDCardTargetKind::Skill
        && Target.Active != FName(*QUnit));

    // Idle library cards: three that no skill takes (they need a creation or an element) are traded; two are sold in a rest,
    // kept in the death wait.
    const TCHAR* NeedsBag[] = {TEXT("build_gift"), TEXT("build_long_soak"), TEXT("build_unpack")};
    FLDOpponentSelf Idle;
    Idle.Level = 5;
    Idle.CardCapacity = 9;
    Idle.Actives = {Active(*QUnit, 0)};
    for (uint16 Serial = 1; Serial <= 3; ++Serial)
    {
        const FLDDemoCardDefinition* Stuck = Card(NeedsBag[Serial - 1]);
        if (!TestNotNull(FString::Printf(TEXT("The catalog holds %s"), NeedsBag[Serial - 1]), Stuck)) { return false; }
        Idle.Cards.Add(Stored(Serial, Stuck->Id));
    }
    bGood &= TestTrue(TEXT("Cards no skill or delivery change can take are idle"),
        LDOpponentPolicy::IdleCards(Idle, C) == TArray<uint16>({1, 2, 3}));
    FLDOpponentSelf Usable = Idle;
    Usable.Cards.Add(Stored(4, Blaze->Id));
    bGood &= TestFalse(TEXT("A card with a place is not idle"), LDOpponentPolicy::IdleCards(Usable, C).Contains(4));
    Frame.Self.Actives = Idle.Actives;
    Frame.Self.Cards = Idle.Cards;
    State = FLDOpponentPolicyState();
    bGood &= TestTrue(TEXT("Three idle cards are traded for a build-card offer"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent)
        && Intent.Kind == ELDOpponentBuildKind::TradeCards && Intent.Serials == TArray<uint16>({1, 2, 3}));
    Frame.Self.Cards.SetNum(2);
    State = FLDOpponentPolicyState();
    bGood &= TestTrue(TEXT("Two idle cards are sold in a rest"), LDOpponentPolicy::DecideFollowUpBuild(Frame, C, State, Intent)
        && Intent.Kind == ELDOpponentBuildKind::SellCard && Intent.Serials == TArray<uint16>({1, 2}));
    FLDOpponentDecisionFrame Waiting = Frame;
    Waiting.Public.Phase = ELDMatchPhase::Development;
    Waiting.Public.Timeline.Stage = ELDMatchStage::Field;
    Waiting.Self.Phase = ELDLifePhase::Dead;
    State = FLDOpponentPolicyState();
    const bool bWaitingStep = LDOpponentPolicy::DecideFollowUpBuild(Waiting, C, State, Intent);
    bGood &= TestTrue(TEXT("and kept in the death wait"), !bWaitingStep
        || (Intent.Kind != ELDOpponentBuildKind::SellCard && Intent.Kind != ELDOpponentBuildKind::TradeCards));

    // The intents become the player's commands.
    FLDProgressionView Progression;
    Progression.bValid = true;
    for (const FLDOpponentCard& Owned : Idle.Cards)
    {
        FLDCardInstanceView& View = Progression.Cards.AddDefaulted_GetRef();
        View.Serial = Owned.Serial;
        View.DefinitionId = FName(*Owned.DefinitionId);
    }
    FLDActiveSlotView& Held = Progression.Actives.AddDefaulted_GetRef();
    Held.DefinitionId = FName(*QUnit);
    Held.Slot = 0;
    FLDOpponentBuildIntent Trade;
    Trade.Kind = ELDOpponentBuildKind::TradeCards;
    Trade.Serials = {1, 2, 3};
    FLDBuildCommand Command;
    bGood &= TestTrue(TEXT("TradeCards carries its three library cards"), LDOpponentRequests::BuildCommand(Trade, Progression, C, 9, Command, Error)
        && Command.Kind == ELDBuildCommandKind::TradeCards && Command.Serials == Trade.Serials);
    Trade.Serials = {1, 1, 2};
    bGood &= TestFalse(TEXT("A repeated card is refused"), LDOpponentRequests::BuildCommand(Trade, Progression, C, 10, Command, Error));
    FLDOpponentBuildIntent Sell;
    Sell.Kind = ELDOpponentBuildKind::SellCard;
    Sell.Serials = {2};
    bGood &= TestTrue(TEXT("SellCard carries its library card"), LDOpponentRequests::BuildCommand(Sell, Progression, C, 11, Command, Error)
        && Command.Kind == ELDBuildCommandKind::SellCard && Command.Serials == Sell.Serials);
    FLDOpponentBuildIntent Toggle;
    Toggle.Kind = ELDOpponentBuildKind::SetNonAttack;
    Toggle.Slot = 0;
    Toggle.bNonAttack = true;
    bGood &= TestTrue(TEXT("SetNonAttack carries its slot and toggle"), LDOpponentRequests::BuildCommand(Toggle, Progression, C, 12, Command, Error)
        && Command.Kind == ELDBuildCommandKind::SetNonAttack && Command.Slot == 0 && Command.bNonAttack);
    Toggle.Slot = 1;
    bGood &= TestFalse(TEXT("A slot the view does not hold is refused"), LDOpponentRequests::BuildCommand(Toggle, Progression, C, 13, Command, Error));
    // A combo_cast body card names the learned skill it releases (LDProgression::CardTargetReason), so its pick carries it.
    const FLDDemoCardDefinition* Combo = Content.Cards.FindByPredicate([](const FLDDemoCardDefinition& Row) { return LDSkillCraft::PicksSkill(Row); });
    if (!TestNotNull(TEXT("The catalog holds a body card that releases a skill"), Combo)) { return false; }
    FLDOpponentSelf Caster = Idle;
    FLDCardTarget ComboTarget;
    bGood &= TestTrue(TEXT("Its place is the body, naming the learned skill"), LDOpponentPolicy::CardTarget(Caster, C, Combo->Id, ComboTarget)
        && ComboTarget.Kind == ELDCardTargetKind::Body && ComboTarget.Active == FName(*QUnit));
    Progression.bHasCardOffer = true;
    Progression.CardOffer.OfferId = FGuid(0xC0, 0, 0, 1);
    Progression.CardOffer.OfferRevision = 1;
    Progression.CardOffer.Options = {FName(*Combo->Id)};
    FLDOpponentBuildIntent Pick;
    Pick.Kind = ELDOpponentBuildKind::PickCard;
    Pick.OfferId = Progression.CardOffer.OfferId;
    Pick.OfferRevision = 1;
    Pick.Option = Combo->Id;
    Pick.CardTarget = ComboTarget.Kind;
    Pick.TargetId = ComboTarget.Active.ToString();
    FName SentSkill;
    bGood &= TestTrue(TEXT("The pick of a combo_cast card carries its body place and named skill: ") + Error,
        LDOpponentRequests::BuildCommand(Pick, Progression, C, 14, Command, Error) && Command.Kind == ELDBuildCommandKind::PickCard
        && Command.CardTarget == ELDCardTargetKind::Body && Command.bInstallIfPossible
        && Command.TargetDefinition.Decode(SentSkill) && SentSkill == FName(*QUnit));
    Pick.TargetId.Reset();
    bGood &= TestFalse(TEXT("without the skill it names it is refused"), LDOpponentRequests::BuildCommand(Pick, Progression, C, 15, Command, Error));
    return bGood;
}

namespace LDOpponentScoreMemoTests
{
namespace
{
FString Exact(const FVector& V) { return FString::Printf(TEXT("(%.17g,%.17g,%.17g)"), V.X, V.Y, V.Z); }

FString DescribeKey(const FLDOpponentRetryKey& Key)
{
    return FString::Printf(TEXT("%d/%s/%s/%d"), int32(Key.Category), *Key.POI.ToString(), *Key.Target.ToString(), int32(Key.Slot));
}

FString Describe(const FLDOpponentDecision& D)
{
    FString Out = FString::Printf(TEXT("mode=%d reason=%d body=%d/%s/%s/%u/%d/%d/%s/%s/%s/%s build=%d/%s/%llu/%s/%d/%d/%d/%d/%s/%d/%s"),
        int32(D.Mode), int32(D.Reason), int32(D.Body.Kind), *D.Body.POI.ToString(), *D.Body.Handle.ToString(), D.Body.Epoch,
        int32(D.Body.Source), int32(D.Body.TargetMode), *Exact(D.Body.Direction), *Exact(D.Body.Point), *D.Body.Surface.ToString(),
        *DescribeKey(D.Body.Key), int32(D.Build.Kind), *D.Build.OfferId.ToString(), D.Build.OfferRevision, *D.Build.Option,
        int32(D.Build.Slot), int32(D.Build.bNonAttack), int32(D.Build.CardSerial), int32(D.Build.CardTarget), *D.Build.TargetId,
        int32(D.Build.Element), *DescribeKey(D.Build.Key));
    for (const uint8 Count : D.Build.PointCounts) { Out += FString::Printf(TEXT(" p%d"), int32(Count)); }
    for (const uint16 Serial : D.Build.Serials) { Out += FString::Printf(TEXT(" s%d"), int32(Serial)); }
    return Out;
}

FString Describe(const FLDOpponentPolicyState& S, const FLDOpponentRetryKey& Probe, uint64 Print, int64 NowMs)
{
    FString Out = FString::Printf(TEXT("gen=%u life=%u mode=%d rec=%d retreat=%s boss=%d pickup=%s hold=%lld refused=%d/%s visit=%s/%lld explore=%s ")
        TEXT("target=%s/%u/%lld failures=%d can=%d goal=%s/%d turf=%s swap=%d"), S.Generation, S.Life, int32(S.Mode), int32(S.bRecovering),
        *S.RetreatPOI.ToString(), int32(S.bEscapingBoss), *S.PickupPOI.ToString(), S.EmpowerHoldSinceMs, int32(S.bHasRefusedWalk),
        *DescribeKey(S.LastRefusedWalk), *S.VisitPOI.ToString(), S.VisitEngagedAtMs, *S.ExplorePOI.ToString(), *S.TargetHandle.ToString(),
        S.TargetEpoch, S.TargetEngagedAtMs, S.Failures.Num(), int32(S.Failures.CanAttempt(Probe, Print, NowMs)), *S.BreakoutGoal.ToString(),
        int32(S.bBreakoutDrawn), *Exact(S.TurfWalkCm), int32(S.DeliverySwapRest));
    for (const FLDOpponentVisit& Visit : S.Visits) { Out += FString::Printf(TEXT(" v%s@%lld"), *Visit.POI.ToString(), Visit.VisitedAtMs); }
    return Out;
}
}
}

// PERF-03: one Decide reuses EffectiveActive, BuildCardGain and SwapHostGain results keyed by every build input they read.
// Over varied rest and dead-waiting builds, a run of decisions (each failure taught back) gives the same decisions and the
// same policy state with the reuse on and off, and the reuse is really taken.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentScoreMemoTest, "Lockdown.Rules.DemoOpponentPolicy.ScoreMemoParity",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentScoreMemoTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using namespace LDOpponentScoreMemoTests;
    using EMode = ELDDemoTargetMode;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoContentDefinitions& Content = C.Get();
    const FString Hosts[] = {LDProgression::CraftedRow(Content, 0, EMode::Unit).ToString(),
        LDProgression::CraftedRow(Content, 1, EMode::GroundPoint).ToString(), LDProgression::CraftedRow(Content, 2, EMode::DirectionProjectile).ToString()};
    const EMode HostModes[] = {EMode::Unit, EMode::GroundPoint, EMode::DirectionProjectile};
    TArray<const FLDDemoCardDefinition*> Builds, Passives;
    for (const FLDDemoCardDefinition& Row : Content.Cards) { (Row.Form == ELDCardForm::Build ? Builds : Passives).Add(&Row); }
    if (!TestTrue(TEXT("The catalog holds the crafted rows, build cards and passives"), !Hosts[0].IsEmpty() && !Hosts[1].IsEmpty()
        && !Hosts[2].IsEmpty() && Builds.Num() >= 8 && Passives.Num() >= 4)) { return false; }

    TArray<FLDOpponentDecisionFrame> Frames;
    for (int32 Variant = 0; Variant < 8; ++Variant)
    {
        FLDOpponentDecisionFrame Frame;
        if (!BaseFrame(*this, C, Frame)) { return false; }
        const bool bDead = Variant % 4 == 3;
        if (bDead) { Frame.Self.Phase = ELDLifePhase::Dead; }
        else
        {
            Frame.Public.Phase = ELDMatchPhase::Rest;
            Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
            Frame.Public.Timeline.Step = ELDRestStep::Build;
            Frame.Public.Timeline.RestIndex = 1 + Variant % 2;
        }
        FLDOpponentSelf& Self = Frame.Self;
        Self.StatPoints = StatRows(C, {});
        Self.Level = uint8(5 + Variant);
        Self.Actives = {Active(*Hosts[0], 0), Active(*Hosts[1], 1), Active(*Hosts[2], 2)};
        Self.Actives[Variant % 3].bNonAttack = Variant >= 4;
        Self.CardCapacity = 3 + Variant % 3;
        uint16 Serial = 1;
        int32 Installed = 0;
        for (int32 Index = 0; Index < Builds.Num() && Installed < Self.CardCapacity; ++Index)
        {
            const FLDDemoCardDefinition& Card = *Builds[(Variant * 5 + Index * 3) % Builds.Num()];
            const int32 Host = (Variant + Index) % 3;
            if (!LDSkillCraft::Fits(HostModes[Host], Card)) { continue; }
            Self.Cards.Add(InstalledOn(Serial++, Card.Id, Hosts[Host]));
            ++Installed;
        }
        for (int32 Index = 0; Index < 3; ++Index) { Self.Cards.Add(Stored(Serial++, Builds[(Variant * 7 + Index * 5 + 1) % Builds.Num()]->Id)); }
        for (int32 Index = 0; Index < 2; ++Index) { Self.Cards.Add(Stored(Serial++, Passives[(Variant * 3 + Index) % Passives.Num()]->Id)); }
        FLDOpponentCardOffer Offer;
        Offer.OfferId = FGuid(0x0FF, 0, 0, uint32(Variant + 1));
        Offer.OfferRevision = uint64(Variant + 1);
        Offer.Options = {Builds[(Variant * 11 + 2) % Builds.Num()]->Id, Builds[(Variant * 11 + 7) % Builds.Num()]->Id,
            Passives[(Variant + 2) % Passives.Num()]->Id};
        if (Variant % 2 == 0) { Self.CardOffer = Offer; }
        const FLDDemoShopParameters& Shop = Content.Parameters.Shop;
        Self.Shop.bStocked = !bDead;
        Self.Shop.Revision = 2;
        Self.Shop.SkillPointPrice = Shop.SkillPointPrice;
        Self.Shop.SkillPointsMax = Shop.SkillPointMaxPerMatch;
        Self.Shop.Slots = {{ELDShopItemKind::Card, FName(*Builds[(Variant + 4) % Builds.Num()]->Id), Shop.CardPrice, false},
            {ELDShopItemKind::Card, FName(*Passives[(Variant + 1) % Passives.Num()]->Id), Shop.CardPrice, false}};
        Self.UnspentPoints = Variant % 3 == 0 ? 0 : Shop.CardPrice + Variant;
        Frame.Public.Roster = {Self.ContenderId};
        Frames.Add(MoveTemp(Frame));
    }

    const auto Sequence = [&C](const FLDOpponentDecisionFrame& Start, bool bMemo, int32& OutBuilds)
    {
        TOptional<LDOpponentPolicy::FScopedScoreMemoOff> Off;
        if (!bMemo) { Off.Emplace(); }
        FLDOpponentDecisionFrame Frame = Start;
        FLDOpponentPolicyState State;
        TArray<FString> Out;
        for (int32 Step = 0; Step < 6; ++Step)
        {
            const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Frame, C, State);
            OutBuilds += Decision.Build.Kind != ELDOpponentBuildKind::None ? 1 : 0;
            const uint64 Print = LDOpponentPolicy::Fingerprint(ELDOpponentFailure::Build, Frame.Self);
            Out.Add(Describe(Decision) + TEXT(" | ") + Describe(State, Decision.Build.Key, Print, Frame.Public.NowMs));
            // Teach the build step back as failed, so the next decision weighs the next step of the order.
            if (Decision.Build.Kind != ELDOpponentBuildKind::None)
            {
                LDOpponentPolicy::RecordOutcome(State, Decision.Build.Key, ELDOpponentOutcome::Failed, Frame.Self, Frame.Public.NowMs,
                    C.Get().Parameters.AI);
            }
            Frame.Public.NowMs += C.Get().Parameters.AI.DecisionIntervalMs;
        }
        return Out;
    };
    bool bGood = true;
    int32 MemoBuilds = 0, PlainBuilds = 0;
    const uint64 HitsBefore = LDOpponentPolicy::ScoreMemoHits();
    for (int32 Index = 0; Index < Frames.Num(); ++Index)
    {
        const TArray<FString> Memo = Sequence(Frames[Index], true, MemoBuilds);
        const TArray<FString> Plain = Sequence(Frames[Index], false, PlainBuilds);
        for (int32 Step = 0; Step < Memo.Num(); ++Step)
        {
            if (Memo[Step].Equals(Plain[Step], ESearchCase::CaseSensitive)) { continue; }
            bGood = false;
            AddError(FString::Printf(TEXT("Variant %d decision %d differs\n memo:  %s\n plain: %s"), Index, Step, *Memo[Step], *Plain[Step]));
            break;
        }
    }
    bGood &= TestTrue(FString::Printf(TEXT("The sweep makes build decisions (%d)"), MemoBuilds), MemoBuilds > 0 && MemoBuilds == PlainBuilds);
    bGood &= TestTrue(TEXT("The decisions reuse scored builds"), LDOpponentPolicy::ScoreMemoHits() > HitsBefore);
    return bGood;
}

// The seven adapters' decision clocks: each first scheduled decision falls its roster slot's share of an interval after the
// start, so no authority step carries two scheduled decisions and every scheduled interval is the approved one to within a
// 60 Hz step. The opening's joins add no decision; a later life change shared by all (an urge) adds one each without moving a
// phase; a slow step that passes several due times decides once and the clocks return to their own phases.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentDecisionStaggerTest, "Lockdown.Rules.DemoOpponentPolicy.DecisionStagger",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentDecisionStaggerTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const int64 Interval = Catalog->Get().Parameters.AI.DecisionIntervalMs;
    constexpr int32 Slots = 7;
    constexpr int64 StartMs = 1000;
    constexpr int32 UrgeTick = 250, SlowTick = 500;
    // The slow step lands past every clock's next due time.
    const int64 SlowMs = Interval * 2 + 50;
    const auto TickMs = [&](int32 Tick) { return StartMs + int64(Tick) * 1000 / 60 + (Tick >= SlowTick ? SlowMs : 0); };
    TArray<FLDOpponentDecisionClock> Clocks;
    Clocks.SetNum(Slots);
    for (int32 Slot = 0; Slot < Slots; ++Slot)
    {
        Clocks[Slot].Start(StartMs, Slot, Slots, Interval);
        // The opening's Joined notice reaches every adapter before its first step.
        Clocks[Slot].Urge();
    }
    TArray<int64> LastScheduled;
    LastScheduled.Init(-1, Slots);
    bool bGood = TestTrue(TEXT("Each slot starts its own share of an interval later"),
        Clocks[0].NextAtMs() == StartMs && Clocks[Slots - 1].NextAtMs() == StartMs + Interval * (Slots - 1) / Slots);
    int32 MostOnOneTick = 0, Urged = 0, Scheduled = 0, OnSlowTick = 0;
    int64 ShortestGap = MAX_int64, LongestGap = 0;
    for (int32 Tick = 0; Tick <= 900; ++Tick)
    {
        const int64 Now = TickMs(Tick);
        if (Tick == UrgeTick)
        {
            for (FLDOpponentDecisionClock& Clock : Clocks)
            {
                const int64 Phase = Clock.NextAtMs();
                Clock.Urge();
                bGood &= TestEqual(TEXT("An urge leaves the scheduled time"), Clock.NextAtMs(), Phase);
            }
        }
        int32 OnTick = 0;
        for (int32 Slot = 0; Slot < Slots; ++Slot)
        {
            const bool bDue = Now >= Clocks[Slot].NextAtMs();
            if (!Clocks[Slot].Take(Now)) { continue; }
            if (!bDue) { ++Urged; continue; }
            bGood &= TestTrue(TEXT("A taken clock is next due after now"), Clocks[Slot].NextAtMs() > Now);
            ++OnTick;
            ++Scheduled;
            if (LastScheduled[Slot] >= 0 && Tick != SlowTick)
            {
                ShortestGap = FMath::Min(ShortestGap, Now - LastScheduled[Slot]);
                LongestGap = FMath::Max(LongestGap, Now - LastScheduled[Slot]);
            }
            // The first decision after the slow step comes back to its phase, sooner than an interval.
            LastScheduled[Slot] = Tick == SlowTick ? -1 : Now;
        }
        if (Tick == SlowTick) { OnSlowTick = OnTick; continue; }
        MostOnOneTick = FMath::Max(MostOnOneTick, OnTick);
    }
    bGood &= TestTrue(FString::Printf(TEXT("Every adapter decided on its schedule (%d)"), Scheduled), Scheduled > Slots * 50);
    bGood &= TestEqual(TEXT("The slow step decides once for every clock it passed"), OnSlowTick, Slots);
    bGood &= TestEqual(TEXT("Before and after the slow step no authority step carries two scheduled decisions"), MostOnOneTick, 1);
    bGood &= TestTrue(FString::Printf(TEXT("Every scheduled interval is the approved one to within a step (%lld-%lld ms)"), ShortestGap, LongestGap),
        ShortestGap > Interval - 17 && LongestGap < Interval + 17);
    bGood &= TestEqual(TEXT("Only the later shared life change adds a decision, one to every adapter"), Urged, Slots);
    return bGood;
}

// The movement mechanics a crafted skill carries: a tether keeps a rival beyond attack reach, a dash back answers a rival closing
// in on a protecting body, and a swap leaves the rival in an enemy ground or takes him into the caster's own. Q holds a plain
// damaging skill of the same delivery, so each case shows the mechanic skill chosen over it. A cooling skill whose blink-back
// window is open is pressed again to dash back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentMovementMechanicsTest, "Lockdown.Rules.DemoOpponentPolicy.MovementMechanics",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentMovementMechanicsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    Base.Self.Level = 1;
    Base.Self.CardCapacity = 6;
    const FLDDemoAbilityDefinition* PlainQ = CraftedHost(C, {ELDDemoTargetMode::Unit}, 0);
    const FLDDemoAbilityDefinition* MechanicW = CraftedHost(C, {ELDDemoTargetMode::Unit}, 1);
    if (!TestTrue(TEXT("The catalog has targeted deliveries on Q and W"), PlainQ && MechanicW)) { return false; }
    const auto Pick = [&](const FLDDemoCardDefinition& Card, TArray<FLDOpponentUnit> Units, bool bLow, TArray<FLDOpponentGround> Grounds)
    {
        auto Frame = Base;
        Frame.Self.Actives = {Active(*PlainQ->Id, 0), Active(*MechanicW->Id, 1)};
        Frame.Self.Cards = {InstalledOn(1, Card.Id, MechanicW->Id)};
        Frame.Self.Sources = {ReadySource(ELDOpponentSourceSlot::Q, PlainQ->Id), ReadySource(ELDOpponentSourceSlot::W, MechanicW->Id)};
        if (bLow) { Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5; }
        Frame.Units = MoveTemp(Units);
        Frame.Grounds = MoveTemp(Grounds);
        FLDOpponentPolicyState State;
        const FLDOpponentBodyIntent Body = LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
        return Body.Kind == EBody::Activate ? Body.Source : ELDOpponentSourceSlot::Dash;
    };
    const auto Ground = [](bool bEnemy)
    {
        FLDOpponentGround Out;
        Out.Kind = 1;
        Out.View.Shape = ELDObservedGroundShape::Circle;
        Out.View.CentreCm = FVector::ZeroVector;
        Out.View.RadiusCm = 150.f;
        Out.bEnemy = bEnemy;
        return Out;
    };
    FLDOpponentSelf Probe = Base.Self;
    Probe.Actives = {Active(*MechanicW->Id, 1)};
    const double Range = RangeOf(Probe, Probe.Actives[0], C);
    const double Attack = double(Base.Self.Attributes.AttackRangeCm.Numerator) / double(Base.Self.Attributes.AttackRangeCm.Denominator);
    const double Near = FMath::Min(Attack, Range) * .8;
    bool bGood = true;
    const auto CardWith = [&](ELDDemoEffectOp Op) { return FittingBuildCard(C, *MechanicW, [Op](const FLDDemoCardDefinition& Row) { return HasOp(Row, Op); }); };

    if (const FLDDemoCardDefinition* Leash = CardWith(ELDDemoEffectOp::Tether); Leash && Range > Attack + 20.)
    {
        bGood &= TestTrue(TEXT("A tether goes on a rival beyond attack reach"),
            Pick(*Leash, {Unit(2, ELDOpponentUnitKind::Contender, .5 * (Attack + Range), 0)}, false, {}) == ELDOpponentSourceSlot::W);
        bGood &= TestTrue(TEXT("Within attack reach the plain skill goes first"),
            Pick(*Leash, {Unit(2, ELDOpponentUnitKind::Contender, Near, 0)}, false, {}) == ELDOpponentSourceSlot::Q);
    }
    else { AddWarning(TEXT("No tether card fits a targeted delivery with reach beyond attack range.")); }

    if (const FLDDemoCardDefinition* Recoil = CardWith(ELDDemoEffectOp::DashBack))
    {
        bGood &= TestTrue(TEXT("A protecting body hits and dashes back from a rival closing in"),
            Pick(*Recoil, {Unit(2, ELDOpponentUnitKind::Contender, Near, 0)}, true, {}) == ELDOpponentSourceSlot::W);
        bGood &= TestTrue(TEXT("At full health the dash back waits"),
            Pick(*Recoil, {Unit(2, ELDOpponentUnitKind::Contender, Near, 0)}, false, {}) == ELDOpponentSourceSlot::Q);
    }
    else { AddWarning(TEXT("No dash-back card fits a targeted delivery.")); }

    if (const FLDDemoCardDefinition* Swap = CardWith(ELDDemoEffectOp::Swap))
    {
        const double Out = FMath::Max(Near, 200.);
        if (Out <= Range)
        {
            bGood &= TestTrue(TEXT("A swap leaves the rival in the enemy ground the caster stands in"),
                Pick(*Swap, {Unit(2, ELDOpponentUnitKind::Contender, Out, 0)}, false, {Ground(true)}) == ELDOpponentSourceSlot::W);
            bGood &= TestTrue(TEXT("A swap takes the rival into the caster's own ground"),
                Pick(*Swap, {Unit(2, ELDOpponentUnitKind::Contender, Out, 0)}, false, {Ground(false)}) == ELDOpponentSourceSlot::W);
            bGood &= TestTrue(TEXT("Without a ground to trade the plain skill goes first"),
                Pick(*Swap, {Unit(2, ELDOpponentUnitKind::Contender, Out, 0)}, false, {}) == ELDOpponentSourceSlot::Q);
        }
    }
    else { AddWarning(TEXT("No swap card fits a targeted delivery.")); }

    // blink_back: W cools down with its window open; a protecting body presses it again when a rival closes in.
    const auto Blink = [&](bool bLow)
    {
        auto Frame = Base;
        Frame.Self.Actives = {Active(*PlainQ->Id, 0), Active(*MechanicW->Id, 1)};
        FLDOpponentSource Open = ReadySource(ELDOpponentSourceSlot::W, MechanicW->Id);
        Open.bReady = false;
        Open.bBlinkBack = true;
        FLDOpponentSource Cooling = ReadySource(ELDOpponentSourceSlot::Q, PlainQ->Id);
        Cooling.bReady = false;
        Frame.Self.Sources = {Cooling, Open};
        if (bLow) { Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5; }
        Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Near, 0)};
        FLDOpponentPolicyState State;
        return LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
    };
    const FLDOpponentBodyIntent Back = Blink(true);
    bGood &= TestTrue(TEXT("A protecting body presses the open blink-back window at the rival"), Back.Kind == EBody::Activate
        && Back.Source == ELDOpponentSourceSlot::W && Back.Handle == FGuid(0xD0, 0, 0, 2));
    const FLDOpponentBodyIntent Stay = Blink(false);
    bGood &= TestFalse(TEXT("At full health the window is left open"), Stay.Kind == EBody::Activate && Stay.Source == ELDOpponentSourceSlot::W);

    // A backward escape dash on a self delivery aims at the chaser, so the dash carries the caster away from him.
    if (const FLDDemoAbilityDefinition* SelfW = CraftedHost(C, {ELDDemoTargetMode::Self}, 1))
    {
        const FLDDemoCardDefinition* Vanish = FittingBuildCard(C, *SelfW, [](const FLDDemoCardDefinition& Row)
        {
            if (!HasOp(Row, ELDDemoEffectOp::LockBreak)) { return false; }
            for (const auto& Effect : Row.Effects) { if (Effect.GetOp() == ELDDemoEffectOp::Dash && Effect.bReverse) { return true; } }
            return false;
        });
        if (Vanish)
        {
            auto Frame = Base;
            Frame.Self.Actives = {Active(*PlainQ->Id, 0), Active(*SelfW->Id, 1)};
            Frame.Self.Cards = {InstalledOn(1, Vanish->Id, SelfW->Id)};
            FLDOpponentSource Cooling = ReadySource(ELDOpponentSourceSlot::Q, PlainQ->Id);
            Cooling.bReady = false;
            Frame.Self.Sources = {Cooling, ReadySource(ELDOpponentSourceSlot::W, SelfW->Id)};
            Frame.Self.HpP2 = Frame.Self.MaxHpP2 / 5;
            Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, Near, 0)};
            FLDOpponentPolicyState State;
            const FLDOpponentBodyIntent Flee = LDOpponentPolicy::EngageUnit(Frame, C, State, Frame.Units[0]);
            const FVector Toward = (Frame.Units[0].FootCm - Frame.Self.FootCm).GetSafeNormal2D();
            bGood &= TestTrue(TEXT("A protecting body casts its backward escape dash aimed at the chaser"), Flee.Kind == EBody::Activate
                && Flee.Source == ELDOpponentSourceSlot::W && FVector::DotProduct(Flee.Direction.GetSafeNormal2D(), Toward) > .99);
            FLDCombatActionRequest Request;
            FString Error;
            bGood &= TestTrue(TEXT("The self request carries that heading"), LDOpponentRequests::BuildAction(Flee, 1, 1, 1, 0, Request, Error)
                && FVector::DotProduct(FVector(Request.Target.Direction), Toward) > .99);
        }
        else { AddWarning(TEXT("No backward escape card fits a self delivery.")); }
    }
    else { AddWarning(TEXT("The catalog has no self delivery on W.")); }
    return bGood;
}

// Phase 2B: F1's two flags (the nearer one, a flag a rival already sprays counting a reach farther) and F3's black box (the
// loose box is taken, the own box is carried to the dock).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFieldActsTest, "Lockdown.Rules.DemoOpponentPolicy.FieldActs",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFieldActsTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    WithoutCamps(Base);
    Base.POIs.Add(POI(TEXT("mini_flag_0"), ELDOpponentPOIKind::MiniFlag, 1000, -1500));
    Base.POIs.Add(POI(TEXT("mini_flag_1"), ELDOpponentPOIKind::MiniFlag, -1500, 500));
    Base.Self.FootCm = FVector(500, -500, 0);
    auto Frame = Base;
    Frame.Public.Objectives.SetNum(2);
    for (int32 Slot = 0; Slot < 2; ++Slot)
    {
        FLDObjectiveView& Row = Frame.Public.Objectives[Slot];
        Row.Serial = 1;
        Row.Slot = uint8(Slot);
        Row.Kind = ELDObjectiveKind::MiniFlag;
        Row.Phase = ELDObjectivePhase::Open;
        Row.AnchorId = Slot == 0 ? TEXT("mini_flag_0") : TEXT("mini_flag_1");
        Row.CentreCm = Slot == 0 ? FVector(1000, -1500, 0) : FVector(-1500, 500, 0);
        Row.RadiusCm = 200.f;
    }
    FLDOpponentPolicyState Near;
    bool bGood = Expect(*this, TEXT("Two open flags: the nearer one"), LDOpponentPolicy::Decide(Frame, C, Near), EMode::Objective,
        EBody::MoveGround, TEXT("mini_flag_0"));
    Frame.Public.Objectives[0].Sprayer = FGuid(0xE0, 0, 0, 7);
    FLDOpponentPolicyState Split;
    bGood &= Expect(*this, TEXT("A rival already spraying the nearer flag sends the body to the other"),
        LDOpponentPolicy::Decide(Frame, C, Split), EMode::Objective, EBody::MoveGround, TEXT("mini_flag_1"));

    Frame = Base;
    Frame.Public.FieldNowMs = 520000;
    Frame.Public.Objectives.SetNum(1);
    FLDObjectiveView& Box = Frame.Public.Objectives[0];
    Box.Serial = 3;
    Box.Kind = ELDObjectiveKind::Escort;
    Box.Phase = ELDObjectivePhase::Open;
    Box.AnchorId = TEXT("locker_dock");
    Box.CentreCm = FVector(-3000, -3000, 0);
    Box.RadiusCm = 250.f;
    Box.SprayNeedMs = C.Get().Parameters.TurfDeliverMs;
    Box.OriginCm = Box.BoxCm = FVector(0, 0, 0);
    Box.BoxExpireAtMs = Frame.Public.NowMs + C.Get().Parameters.Objective.EscortMs;
    Box.ClosesAtT = Frame.Public.FieldNowMs + C.Get().Parameters.Objective.EscortMs;
    FLDOpponentPolicyState Taker;
    const FLDOpponentDecision Take = LDOpponentPolicy::Decide(Frame, C, Taker);
    bGood &= TestTrue(FString::Printf(TEXT("A loose black box nearby is taken (reason %u body %u)"), uint8(Take.Reason), uint8(Take.Body.Kind)),
        Take.Reason == ELDOpponentReason::TakeEmblem && Take.Body.Kind == EBody::MoveGround);
    Box.Carrier = Frame.Self.ContenderId;
    Box.BoxCm = Frame.Self.FootCm;
    FLDOpponentPolicyState Carrier;
    const FLDOpponentDecision Carry = LDOpponentPolicy::Decide(Frame, C, Carrier);
    bGood &= TestTrue(FString::Printf(TEXT("The own box is carried to the dock (reason %u body %u)"), uint8(Carry.Reason), uint8(Carry.Body.Kind)),
        Carry.Reason == ELDOpponentReason::CarryEmblem && Carry.Body.Kind == EBody::MoveGround);
    Box.Phase = ELDObjectivePhase::Expired;
    Box.Carrier.Invalidate();
    FLDOpponentPolicyState After;
    const FLDOpponentDecision Void = LDOpponentPolicy::Decide(Frame, C, After);
    bGood &= TestTrue(TEXT("An expired box draws nobody"), Void.Reason != ELDOpponentReason::TakeEmblem && Void.Reason != ELDOpponentReason::CarryEmblem);
    return bGood;
}

// Review1-C 押运优先 (Review1-B telemetry: no F3 box reached its dock in three matches; the carriers stopped to fight a tethered
// partner, kept an old target, retreated on low health, detoured for recovery orbs and dashed out of the dock mid-read): the
// own black box goes to the dock before all of those, and a carrier reading in the dock only dodges where it stays inside.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentEscortCarrierTest, "Lockdown.Rules.DemoOpponentPolicy.EscortCarrier",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentEscortCarrierTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EBody = ELDOpponentBodyKind;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    WithoutCamps(Base);
    Base.Self.FootCm = FVector(500, -500, 0);
    Base.Public.FieldNowMs = 520000;
    FLDObjectiveView& Box = Base.Public.Objectives.AddDefaulted_GetRef();
    Box.Serial = 3;
    Box.Kind = ELDObjectiveKind::Escort;
    Box.Phase = ELDObjectivePhase::Open;
    Box.AnchorId = TEXT("locker_dock");
    Box.CentreCm = FVector(-2500, -2500, 0);
    Box.RadiusCm = 250.f;
    Box.SprayNeedMs = C.Get().Parameters.TurfDeliverMs;
    Box.OriginCm = FVector::ZeroVector;
    Box.Carrier = Base.Self.ContenderId;
    Box.BoxCm = Base.Self.FootCm;
    Box.BoxExpireAtMs = Base.Public.NowMs + C.Get().Parameters.Objective.EscortMs;
    Box.ClosesAtT = Base.Public.FieldNowMs + C.Get().Parameters.Objective.EscortMs;
    const auto Carries = [&C](const FLDOpponentDecisionFrame& Frame, FLDOpponentPolicyState State = FLDOpponentPolicyState())
    {
        const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Frame, C, State);
        return Decision.Reason == ELDOpponentReason::CarryEmblem && Decision.Body.Kind == ELDOpponentBodyKind::MoveGround;
    };
    bool bGood = TestTrue(TEXT("The plain carrier walks the box to the dock"), Carries(Base));
    {
        // The box's life stands still while its carrier reads in the dock (FLDTurfRush): only the walk (and
        // AI.DeadEmblemMarginSec) has to fit in it, not the read.
        const FLDDemoRational& Move = Base.Self.Attributes.MoveSpeedCmPerSec;
        const double WalkMs = (FVector::Dist2D(Base.Self.FootCm, Box.CentreCm) - Box.RadiusCm)
            / (double(Move.Numerator) / double(FMath::Max<int64>(Move.Denominator, 1))) * 1000.;
        const int64 ReachMs = int64(WalkMs) + C.Get().Parameters.AI.DeadEmblemMarginMs;
        auto Tight = Base;
        Tight.Public.Objectives[0].BoxExpireAtMs = Tight.Public.NowMs + ReachMs + 500;
        bGood &= TestTrue(TEXT("A box whose life covers the walk but not the read is still carried"),
            Box.SprayNeedMs > 500 && Carries(Tight));
        Tight.Public.Objectives[0].BoxExpireAtMs = Tight.Public.NowMs + ReachMs - 500;
        bGood &= TestFalse(TEXT("One whose life ends before the dock is given up"), Carries(Tight));
    }

    auto Tied = Base;
    const FLDOpponentUnit Partner = Unit(2, ELDOpponentUnitKind::Contender, 800, -500);
    Tied.Units = {Partner};
    Tied.Public.Daily = ELDDailyModifier::Tether;
    FLDDailyTetherView Rope;
    Rope.A = Partner.ContenderId;
    Rope.B = Tied.Self.ContenderId;
    Rope.EndsAtMs = Tied.Public.NowMs + 8000;
    Rope.LengthCm = 600.f;
    Tied.Public.Tethers = {Rope};
    bGood &= TestTrue(TEXT("Tied to a visible partner, the carrier drags it along to the dock instead of fighting it"), Carries(Tied));

    auto Hurt = Base;
    Hurt.Self.HpP2 = Hurt.Self.MaxHpP2 / 5;
    Hurt.Units = {Unit(2, ELDOpponentUnitKind::Contender, 1600, -500)};
    bGood &= TestTrue(TEXT("Below the retreat line with a rival in sight, the carrier still carries"), Carries(Hurt));

    auto Old = Base;
    Old.Units = {Unit(2, ELDOpponentUnitKind::Contender, 700, -500)};
    Old.Units[0].HpP2 = 1;
    FLDOpponentPolicyState Fighting;
    Fighting.Generation = Old.Generation;
    Fighting.Life = Old.Self.Life;
    Fighting.TargetHandle = Old.Units[0].Handle;
    Fighting.TargetEpoch = Old.Units[0].Epoch;
    Fighting.TargetEngagedAtMs = Old.Public.NowMs - 100;
    bGood &= TestTrue(TEXT("An old fight (even a nearly dead rival in reach) does not hold the carrier"), Carries(Old, Fighting));

    auto Orb = Base;
    Orb.Self.HpP2 = Orb.Self.MaxHpP2 * 6 / 10;
    Orb.POIs.Add(POI(TEXT("orb_clear"), ELDOpponentPOIKind::RecoveryOrb, 700, -300));
    bGood &= TestTrue(TEXT("A recovery orb beside the carrier does not pull it off the walk"), Carries(Orb));

    // In the dock, reading: a telegraph on the foot with the dash ready is taken rather than dashed out of the dock.
    auto Dock = Base;
    Dock.Self.FootCm = Box.CentreCm;
    Dock.Public.Objectives[0].BoxCm = Box.CentreCm;
    Dock.Public.Objectives[0].DeliverDueAtMs = Dock.Public.NowMs + 1500;
    FLDOpponentSource Dash;
    Dash.Slot = ELDOpponentSourceSlot::Dash;
    Dash.DefinitionId = TEXT("innate_dash");
    Dash.bReady = true;
    Dash.RangeCm = 450;
    Dock.Self.Sources = {Dash};
    FLDOpponentWarning Disc;
    // A warning whose stable dodge roll (AI.DodgeChance) passes for this body, so the street check below shows a dodge.
    for (uint32 Salt = 1; Salt < 256; ++Salt)
    {
        Disc.Handle = FGuid(0xF4, 0, 0, Salt);
        if (int64(HashCombine(GetTypeHash(Disc.Handle), GetTypeHash(Dock.Self.ContenderId)) % 10000) < C.Get().Parameters.AI.DodgeChanceBp) { break; }
    }
    Disc.CentreCm = Box.CentreCm + FVector(-50, 0, 0);
    Disc.RadiusCm = 200;
    Disc.RemainingMs = 300;
    Dock.Warnings = {Disc};
    FLDOpponentPolicyState Reading;
    const FLDOpponentDecision Stay = LDOpponentPolicy::Decide(Dock, C, Reading);
    bGood &= TestTrue(FString::Printf(TEXT("A reading carrier does not dash out of its dock (body %u)"), uint8(Stay.Body.Kind)),
        !(Stay.Body.Kind == EBody::Activate && Stay.Body.Source == ELDOpponentSourceSlot::Dash));
    auto Street = Dock;
    Street.Self.FootCm = FVector(500, -500, 0);
    Street.Public.Objectives[0].BoxCm = Street.Self.FootCm;
    Street.Public.Objectives[0].DeliverDueAtMs = 0;
    Street.Warnings[0].CentreCm = Street.Self.FootCm + FVector(-50, 0, 0);
    FLDOpponentPolicyState Walking;
    const FLDOpponentDecision Dodge = LDOpponentPolicy::Decide(Street, C, Walking);
    bGood &= TestTrue(TEXT("On the street the carrier still dodges"), Dodge.Body.Kind == EBody::Activate
        && Dodge.Body.Source == ELDOpponentSourceSlot::Dash);
    return bGood;
}

// Review1-C 断粮死锁 (OPPONENT_AI.md「营地」): the Mid tier waits for no level (its cost estimate decides); with no ordinary camp
// feasible a body far below the median lowers its Low/Mid reserve to AI.BehindCampReserveHPRatio; a camp member under
// AI.CampFinishHPRatio of its health is finished before a rival at the sight's edge sends the body away.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCampFloorTest, "Lockdown.Rules.DemoOpponentPolicy.CampFloor",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentCampFloorTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const auto& C = *Catalog;
    using EMode = ELDOpponentMode;
    using EBody = ELDOpponentBodyKind;
    const FLDDemoAIParameters& AI = C.Get().Parameters.AI;
    bool bGood = TestTrue(TEXT("Approved: a 5% catch-up reserve, the 35% camp finish and a hunt gap of 5 levels"),
        AI.BehindCampReserveHPBp == 500 && AI.CampFinishHPBp == 3500 && AI.LeaderHuntMaxLevelGap == 5);
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame, FLDOpponentPolicyState State = FLDOpponentPolicyState())
    { return LDOpponentPolicy::Decide(Frame, C, State); };

    // A level-1 body strong enough for a Mid camp takes it: no level lock, only the estimate.
    auto Mid = Base;
    WithoutCamps(Mid);
    Mid.POIs.Add(POI(TEXT("m1"), ELDOpponentPOIKind::Camp, 1500, 0, TEXT("monster_rider"), ELDDemoCampTier::Mid));
    if (!ProjectLevel(*this, C, 10, Mid.Self.Attributes)) { return false; }
    Mid.Self.HpP2 = Mid.Self.MaxHpP2 = Mid.Self.Attributes.MaxHPP2;
    bGood &= Expect(*this, TEXT("A level-1 body that can clear the Mid camp goes for it"), Decide(Mid), EMode::Farm, EBody::MoveGround,
        TEXT("m1"));

    // The Low reserve: at 14% of the health left after the worst Low clear, the ordinary 15% reserve refuses every camp.
    auto Low = Base;
    Low.POIs.RemoveAll([](const FLDOpponentPOI& Place) { return Place.Kind == ELDOpponentPOIKind::Camp && Place.Tier != ELDDemoCampTier::Low; });
    FLDCampCostInput Full;
    Full.CurrentHpP2 = Full.MaxHpP2 = Low.Self.MaxHpP2;
    Full.Attributes = Low.Self.Attributes;
    Full.EngagementBudgetMs = AI.EngagementBudgetMs;
    int64 Loss = 0;
    for (const FLDDemoMonsterDefinition& Species : C.Get().Monsters)
    {
        if (Species.Tier != ELDDemoCampTier::Low) { continue; }
        const FLDCampCostEstimate Cost = LDOpponentPolicy::EstimateSpeciesCost(Full, Low.Self, Species, 0, 10000, C);
        Loss = FMath::Max(Loss, Cost.DamageTakenP2);
    }
    Low.Self.HpP2 = Loss + Low.Self.MaxHpP2 * 14 / 100;
    bGood &= TestTrue(TEXT("The fixture body stands above the retreat line"), Loss > 0 && Low.Self.HpP2 < Low.Self.MaxHpP2
        && Low.Self.HpP2 * 10000 >= Low.Self.MaxHpP2 * AI.RetreatHPBp);
    bGood &= TestTrue(TEXT("Level with the field, no camp fits the ordinary reserve"), Decide(Low).Mode != EMode::Farm);
    Low.Self.LevelsBehind = 2;
    bGood &= TestTrue(TEXT("Two levels behind still is not enough"), Decide(Low).Mode != EMode::Farm);
    Low.Self.LevelsBehind = 3;
    bGood &= Expect(*this, TEXT("Three levels behind the median, the body farms a Low camp at the 5% reserve"), Decide(Low), EMode::Farm,
        EBody::MoveGround);

    // A nearly finished camp member is not left for a stronger rival at the sight's edge; one in attack range still is.
    auto Finish = Base;
    Finish.Self.FootCm = FVector(1900, 0, 0);
    FLDOpponentUnit Member = Unit(5, ELDOpponentUnitKind::CampMember, 2000, 0, TEXT("monster_scavenger"));
    Member.MaxHpP2 = 12000;
    Member.HpP2 = 3600;
    FLDOpponentUnit Rival = Unit(6, ELDOpponentUnitKind::Contender, 1900, 400);
    Rival.MaxHpP2 = Finish.Self.MaxHpP2 * 2;
    Rival.HpP2 = Rival.MaxHpP2.GetValue() * 9 / 10;
    Finish.Units = {Member, Rival};
    FLDOpponentPolicyState Visit;
    Visit.Generation = Finish.Generation;
    Visit.Life = Finish.Self.Life;
    Visit.VisitPOI = TEXT("l1");
    Visit.VisitEngagedAtMs = Finish.Public.NowMs - 1000;
    Visit.TargetHandle = Member.Handle;
    Visit.TargetEpoch = Member.Epoch;
    Visit.TargetEngagedAtMs = Finish.Public.NowMs - 1000;
    const FLDOpponentDecision Kept = Decide(Finish, Visit);
    bGood &= TestTrue(FString::Printf(TEXT("At 30%% the member is finished first (mode %u reason %u body %u)"), uint8(Kept.Mode),
        uint8(Kept.Reason), uint8(Kept.Body.Kind)), Kept.Mode == EMode::Farm && Kept.Reason == ELDOpponentReason::FarmCamp);
    auto Healthy = Finish;
    Healthy.Units[0].HpP2 = 9000;
    bGood &= TestTrue(TEXT("At 75% the stronger rival is stepped away from as before"),
        Decide(Healthy, Visit).Reason == ELDOpponentReason::AvoidStronger);
    auto Upon = Finish;
    Upon.Units[1].FootCm = FVector(1900, 150, 0);
    bGood &= TestTrue(TEXT("A stronger rival already in attack range is stepped away from"),
        Decide(Upon, Visit).Reason == ELDOpponentReason::AvoidStronger);
    return bGood;
}


// ---- Phase 2F 终局 AI (OPPONENT_AI.md「终局」): focused decisions over constructed public frames. ----
namespace LDOpponentPolicyTests
{
double Num(const FLDDemoRational& Value) { return Value.Denominator > 0 ? double(Value.Numerator) / double(Value.Denominator) : 0.; }

// The final with two routes from the turf (0, 3000) to the gate (-9000, 0): the main route over the bridge, and the side
// route that leaves it at (-3000, 3000) for the north slope and comes down to the gate. The turf is closed (an emblem is out).
void ChaseFrame(FLDOpponentDecisionFrame& Frame)
{
    FinalFrame(Frame);
    Frame.Public.TurfState = ELDCircleState::Closed;
    Frame.Public.DeliverMs = 2500;
    FLDOpponentRoute& Route = Frame.Public.FinalRoutes.AddDefaulted_GetRef();
    Route.Main = {FVector(0, 3000, 0), FVector(-3000, 3000, 0), FVector(-9000, 0, 0)};
    Route.Side = {FVector(0, 3000, 0), FVector(-3000, 3000, 0), FVector(-3000, 6000, 0), FVector(-9000, 6000, 0), FVector(-9000, 0, 0)};
}

// The wave's emblem carried by Carrier, his public marker at Marker, pulsed just now.
FLDEmblemView& CarriedEmblem(FLDOpponentDecisionFrame& Frame, const FGuid& Carrier, const FVector& Marker)
{
    FLDEmblemView& Row = Frame.Public.Emblems.AddDefaulted_GetRef();
    Row.Serial = 7;
    Row.Carrier = Carrier;
    Row.PositionCm = Marker;
    Row.ExpireAtMs = Frame.Public.NowMs + 60000;
    Row.Ping.PulseAtMs = Frame.Public.NowMs;
    Row.Ping.NextPulseAtMs = Frame.Public.NowMs + 3500;
    return Row;
}

const FLDOpponentFinalNote* FindNote(const FLDOpponentDecision& Decision, ELDOpponentFinalEvent Event)
{
    return Decision.Notes.FindByPredicate([Event](const FLDOpponentFinalNote& Row) { return Row.Event == Event; });
}

bool WalksToPoint(const FLDOpponentDecision& Decision, const FVector& Point, double ToleranceCm = 1.)
{
    return Decision.Body.Kind == ELDOpponentBodyKind::MoveGround && FVector::Dist2D(Decision.Body.Point, Point) <= ToleranceCm;
}
}

// IsHighValueChannel: a rival reading at the gate is the top interrupt target and the stun goes at once (IsSprayer missed it);
// the same carrier walking keeps the stun in hand as the 打断底牌 (LD_AI_RESERVE) unless the own health is below 30% or he is
// nearly dead; the F3 dock reads the same.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalChannelBreakTest, "Lockdown.Rules.DemoOpponentPolicy.FinalChannelBreak",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalChannelBreakTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    {
        // The result watch: a carrier who stays in the gate reads again at once, so the reset shows only as a longer remainder.
        const FGuid Carrier = FGuid::NewGuid();
        const auto Verdict = [&Carrier](int64 DueAtMs, bool bHeld, int64 NowMs, int64& MinLeft, const FGuid* Other = nullptr)
        { return FString(ALDOpponentController::ChannelBreakVerdict(Carrier, Other ? *Other : Carrier, DueAtMs, bHeld, NowMs, MinLeft)); };
        int64 MinLeft = MAX_int64;
        TestTrue(TEXT("A read still running has no result yet"), Verdict(2000, false, 500, MinLeft).IsEmpty() && MinLeft == 1500);
        TestTrue(TEXT("It keeps running as its remainder falls"), Verdict(2000, false, 900, MinLeft).IsEmpty() && MinLeft == 1100);
        TestEqual(TEXT("A read that started over within one step was broken"), Verdict(3400, false, 1000, MinLeft), FString(TEXT("broken")));
        MinLeft = MAX_int64;
        TestEqual(TEXT("A cleared read is broken"), Verdict(0, false, 1000, MinLeft), FString(TEXT("broken")));
        TestEqual(TEXT("A paused read is held"), Verdict(0, true, 1000, MinLeft), FString(TEXT("held")));
        MinLeft = 1100;
        TestTrue(TEXT("A resumed read keeps its remainder and is no break"), Verdict(2200, false, 1100, MinLeft).IsEmpty());
        const FGuid Thief = FGuid::NewGuid();
        TestEqual(TEXT("A new carrier ends the watch"), Verdict(2000, false, 500, MinLeft, &Thief), FString(TEXT("carrier_changed")));
    }
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    const FLDDemoAIParameters& AI = Catalog->Get().Parameters.AI;
    bool bGood = TestTrue(TEXT("The approved 打断底牌 release: below 30% own health"), AI.ReserveReleaseHPBp == 3000);
    ChaseFrame(Base);
    if (!TestTrue(TEXT("A stun build card composes"), CraftedWithOp(*Catalog, ELDDemoEffectOp::Stun, {ELDDemoTargetMode::Unit,
        ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::DirectionLine, ELDDemoTargetMode::DirectionCone,
        ELDDemoTargetMode::GroundPoint}, Base.Self))) { return false; }
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("Its skill compiles"), LDOpponentPolicy::EffectiveActive(Base.Self, Base.Self.Actives[0], *Catalog, Terms, Error))) { return false; }
    const ELDOpponentSourceSlot Slot = Base.Self.Sources[0].Slot;
    const double Attack = Num(Base.Self.Attributes.AttackRangeCm);
    const double Gap = Attack + 30.;
    bGood &= TestTrue(TEXT("The stun reaches past the basic attack"), Num(Terms.Target.RangeCm) > Gap);
    const FGuid Rival(0xE0, 0, 0, 3);
    const auto Casts = [Slot](const FLDOpponentDecision& Decision)
    { return Decision.Body.Kind == ELDOpponentBodyKind::Activate && Decision.Body.Source == Slot; };
    const auto Decide = [&Catalog](const FLDOpponentDecisionFrame& Input) { return LDOpponentPolicyTestDecide(Input, *Catalog); };

    // He reads at the gate (live): the stun is the read's interrupt.
    auto Reading = Base;
    const FVector Gate = Reading.Public.Gates[0].CentreCm;
    Reading.Units = {Unit(3, ELDOpponentUnitKind::Contender, Gate.X, Gate.Y)};
    Reading.Self.FootCm = Gate + FVector(Gap, 0, 0);
    FLDEmblemView& Read = CarriedEmblem(Reading, Rival, Gate);
    Read.DeliverDueAtMs = Reading.Public.NowMs + 1500;
    Read.Ping.bLive = true;
    FLDOpponentDecision Decision = Decide(Reading);
    const FLDOpponentFinalNote* Break = FindNote(Decision, ELDOpponentFinalEvent::ChannelBreak);
    bGood &= TestTrue(FString::Printf(TEXT("A reading carrier is stunned at once (body %u)"), uint8(Decision.Body.Kind)), Casts(Decision)
        && Break && Break->Slot == Slot && Break->Carrier == Rival && Break->Serial == 7 && !Break->bEscort);

    // The same carrier on his way: the stun stays in hand, a basic attack instead.
    auto Walking = Base;
    const FVector Street(-1000, 3000, 0);
    Walking.Units = {Unit(3, ELDOpponentUnitKind::Contender, Street.X, Street.Y)};
    Walking.Self.FootCm = Street + FVector(Gap, 0, 0);
    CarriedEmblem(Walking, Rival, Street);
    Decision = Decide(Walking);
    const FLDOpponentFinalNote* Held = FindNote(Decision, ELDOpponentFinalEvent::ReserveHeld);
    bGood &= TestTrue(FString::Printf(TEXT("A walking carrier does not draw the 打断底牌 (body %u)"), uint8(Decision.Body.Kind)),
        !Casts(Decision) && Decision.Body.Kind == ELDOpponentBodyKind::AttackUnit && Held && Held->Slot == Slot
        && Decision.Reason == ELDOpponentReason::ChaseCarrier);
    auto Low = Walking;
    Low.Self.HpP2 = Low.Self.MaxHpP2 / 5;
    bGood &= TestTrue(TEXT("Below 30% own health the 打断底牌 is free"), Casts(Decide(Low)));
    auto Weak = Walking;
    Weak.Units[0].HpP2 = Weak.Units[0].MaxHpP2.GetValue() / 5;
    bGood &= TestTrue(TEXT("A nearly dead carrier is worth the 打断底牌"), Casts(Decide(Weak)));
    // Without a rival carrier nothing is kept back.
    auto Free = Walking;
    Free.Public.Emblems.Reset();
    Free.Public.TurfState = ELDCircleState::Empty;
    Free.Public.TurfCentreCm = Street;
    Free.Self.FootCm = Street + FVector(Gap, 0, 0);
    bGood &= TestTrue(TEXT("With no prize carried the stun is an ordinary cast"), FindNote(Decide(Free), ELDOpponentFinalEvent::ReserveHeld) == nullptr);

    // F3: a rival reading in the black box's dock.
    auto Dock = Base;
    Dock.Public = FLDOpponentPublicMatch();
    Dock.Public.Phase = ELDMatchPhase::Development;
    Dock.Public.NowMs = Base.Public.NowMs;
    Dock.Public.FieldNowMs = 520000;
    Dock.POIs = {POI(TEXT("capture"), ELDOpponentPOIKind::Capture, 0, 3000)};
    FLDObjectiveView& Box = Dock.Public.Objectives.AddDefaulted_GetRef();
    Box.Serial = 3;
    Box.Kind = ELDObjectiveKind::Escort;
    Box.Phase = ELDObjectivePhase::Open;
    Box.CentreCm = FVector(2000, 0, 0);
    Box.RadiusCm = 250.f;
    Box.SprayNeedMs = 2500;
    Box.Carrier = Rival;
    Box.BoxCm = Box.CentreCm;
    Box.BoxExpireAtMs = Dock.Public.NowMs + 60000;
    Box.DeliverDueAtMs = Dock.Public.NowMs + 1500;
    Box.Ping.bLive = true;
    Dock.Units = {Unit(3, ELDOpponentUnitKind::Contender, Box.CentreCm.X, Box.CentreCm.Y)};
    Dock.Self.FootCm = Box.CentreCm + FVector(Gap, 0, 0);
    Decision = Decide(Dock);
    Break = FindNote(Decision, ELDOpponentFinalEvent::ChannelBreak);
    bGood &= TestTrue(FString::Printf(TEXT("A carrier reading in the F3 dock is stunned too (reason %u body %u)"), uint8(Decision.Reason),
        uint8(Decision.Body.Kind)), Casts(Decision) && Break && Break->bEscort && Break->Serial == 3);
    return bGood;
}

// The read's ETA rule: the own walk into the gate plus AI.ChannelEtaMarginSec against what is left of the read (a held read
// always waits); in time the body rushes in, too late it plays for the next wave at the turf.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalChannelEtaTest, "Lockdown.Rules.DemoOpponentPolicy.FinalChannelEta",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalChannelEtaTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    ChaseFrame(Base);
    const double Speed = Num(Base.Self.Attributes.MoveSpeedCmPerSec);
    const FLDDeliveryGateView Gate = Base.Public.Gates[0];
    FLDEmblemView& Read = CarriedEmblem(Base, FGuid(0xE0, 0, 0, 3), Gate.CentreCm);
    Read.DeliverDueAtMs = Base.Public.NowMs + 2500;
    Read.Ping.bLive = true;
    const auto Decide = [&Catalog](const FLDOpponentDecisionFrame& Input) { return LDOpponentPolicyTestDecide(Input, *Catalog); };
    bool bGood = TestTrue(TEXT("A body walks"), Speed > 0);
    auto Near = Base;
    Near.Self.FootCm = Gate.CentreCm + FVector(Gate.RadiusCm + Speed, 0, 0);
    FLDOpponentDecision Decision = Decide(Near);
    const FLDOpponentFinalNote* Rush = FindNote(Decision, ELDOpponentFinalEvent::ChannelRush);
    bGood &= TestTrue(FString::Printf(TEXT("1 s from the gate with 2.5 s of read left: rush in (reason %u)"), uint8(Decision.Reason)),
        WalksToPoint(Decision, Gate.CentreCm) && Decision.Reason == ELDOpponentReason::ChaseCarrier && Rush
        && FMath::Abs(Rush->EtaMs - 1000) <= 2 && Rush->RemainMs == 2500);
    auto Far = Base;
    Far.Self.FootCm = Gate.CentreCm + FVector(Gate.RadiusCm + 5. * Speed, 0, 0);
    Decision = Decide(Far);
    bGood &= TestTrue(FString::Printf(TEXT("5 s away: the read is given up for the turf (reason %u)"), uint8(Decision.Reason)),
        WalksToPoint(Decision, Base.Public.TurfCentreCm) && Decision.Reason == ELDOpponentReason::ContestCapture
        && FindNote(Decision, ELDOpponentFinalEvent::ChannelLate) && !FindNote(Decision, ELDOpponentFinalEvent::ChannelRush));
    auto Held = Far;
    Held.Public.Emblems[0].DeliverDueAtMs = 0;
    Held.Public.Emblems[0].bDeliverHeld = true;
    Decision = Decide(Held);
    bGood &= TestTrue(TEXT("A held read waits for anyone: rush in"), WalksToPoint(Decision, Gate.CentreCm)
        && FindNote(Decision, ELDOpponentFinalEvent::ChannelRush));
    auto Inside = Base;
    Inside.Self.FootCm = Gate.CentreCm + FVector(Gate.RadiusCm * .5, 0, 0);
    Decision = Decide(Inside);
    bGood &= TestTrue(TEXT("In the gate the body stands: its presence holds the read"), Decision.Body.Kind == ELDOpponentBodyKind::None
        && Decision.Reason == ELDOpponentReason::ChaseCarrier);
    return bGood;
}

// 推人几何预判: the push keeps the 58% passive floor for a hidden build, a static wall stops it (a pin is no break, D0) and
// only an upgraded push turns the wall into a stun; a push build's interrupt at a reading carrier follows that forecast.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalPushForecastTest, "Lockdown.Rules.DemoOpponentPolicy.FinalPushForecast",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalPushForecastTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoGrammarParameters& Grammar = Catalog->Get().Parameters.Grammar;
    bool bGood = TestEqual(TEXT("The approved passive push floor is 58%"), Grammar.PushKeepFloorBp, int64(5800));
    const FVector Centre = FVector::ZeroVector, West(-1, 0, 0);
    LDOpponentPolicy::FLDPushForecast F = LDOpponentPolicy::ForecastPush(Grammar, Centre, West, 400., {}, {}, 0, Centre, 250.);
    bGood &= TestTrue(TEXT("A hidden build keeps at least 58%: 232 cm stays inside a 250 cm gate"),
        FMath::IsNearlyEqual(F.TravelCm, 232., .01) && !F.bLeavesCircle && !F.Breaks());
    F = LDOpponentPolicy::ForecastPush(Grammar, Centre, West, 400., TOptional<int64>(0), {}, 0, Centre, 250.);
    bGood &= TestTrue(TEXT("Without resistance the whole push leaves it"), FMath::IsNearlyEqual(F.TravelCm, 400., .01) && F.Breaks());
    F = LDOpponentPolicy::ForecastPush(Grammar, Centre, West, 400., TOptional<int64>(10000), {}, 0, Centre, 250.);
    bGood &= TestTrue(TEXT("1 / (1 + Σ): a 100% resistance would halve it; the 58% floor holds"), FMath::IsNearlyEqual(F.TravelCm, 232., .01));
    const FVector Edge(-100, 0, 0);
    F = LDOpponentPolicy::ForecastPush(Grammar, Edge, West, 400., {}, {}, 0, Centre, 250.);
    bGood &= TestTrue(TEXT("From near the edge it leaves the gate"), F.bLeavesCircle && F.Breaks());
    F = LDOpponentPolicy::ForecastPush(Grammar, Edge, West, 400., {}, TOptional<double>(40.), 0, Centre, 250.);
    bGood &= TestTrue(TEXT("A wall 40 cm behind pins him inside: no break (D0)"), F.bPinned && F.StunMs == 0 && !F.bLeavesCircle && !F.Breaks()
        && FMath::IsNearlyEqual(F.TravelCm, 40., .01));
    F = LDOpponentPolicy::ForecastPush(Grammar, Edge, West, 400., {}, TOptional<double>(40.), 600, Centre, 250.);
    bGood &= TestTrue(TEXT("An upgraded push turns the wall into a stun that breaks the read"), F.StunMs == 600 && F.Breaks());

    // A push build at a reading carrier: the interrupt (LD_AI_CHANNEL_BREAK) only where the forecast leaves the gate.
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    ChaseFrame(Base);
    if (!CraftedWithOp(*Catalog, ELDDemoEffectOp::Knockback, {ELDDemoTargetMode::DirectionProjectile, ELDDemoTargetMode::DirectionLine,
        ELDDemoTargetMode::DirectionCone, ELDDemoTargetMode::Unit}, Base.Self))
    {
        AddInfo(TEXT("No push build card composes; the policy half is skipped."));
        return bGood;
    }
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("Its skill compiles"), LDOpponentPolicy::EffectiveActive(Base.Self, Base.Self.Actives[0], *Catalog, Terms, Error))) { return false; }
    double PushCm = 0.;
    for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
    {
        if (Effect.GetOp() == ELDDemoEffectOp::Knockback) { PushCm = FMath::Max(PushCm, Num(Effect.DistanceCm)); }
    }
    const FLDDeliveryGateView Gate = Base.Public.Gates[0];
    const double Gap = FMath::Min(Num(Terms.Target.RangeCm) - 20., 150.);
    for (const double Offset : {0., -(double(Gate.RadiusCm) - 20.)})
    {
        auto Frame = Base;
        const FVector Foot = Gate.CentreCm + FVector(Offset, 0, 0);
        Frame.Units = {Unit(3, ELDOpponentUnitKind::Contender, Foot.X, Foot.Y)};
        Frame.Self.FootCm = Foot + FVector(Gap, 0, 0);
        FLDEmblemView& Read = CarriedEmblem(Frame, FGuid(0xE0, 0, 0, 3), Foot);
        Read.DeliverDueAtMs = Frame.Public.NowMs + 1500;
        Read.Ping.bLive = true;
        const bool bBreaks = LDOpponentPolicy::ForecastPush(Grammar, Foot, West, PushCm, {}, {}, 0, Gate.CentreCm, Gate.RadiusCm).Breaks();
        FLDOpponentPolicyState State;
        const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Frame, *Catalog, State);
        bGood &= TestEqual(FString::Printf(TEXT("A push of %.0f cm from %.0f cm off the centre is an interrupt only if it leaves the gate"),
            PushCm, -Offset), FindNote(Decision, ELDOpponentFinalEvent::ChannelBreak) != nullptr, bBreaks);
    }
    return bGood;
}

// The carrier's route: with ≥2 rivals on the main route ahead it turns onto the side route in the window right after a sonar
// pulse (or at once when the fork comes before the next pulse), takes the 加速带 on the way, and stays on the main walk
// otherwise; the 8 s overheat is headed off by walking straight for the gate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalCarrierRouteTest, "Lockdown.Rules.DemoOpponentPolicy.FinalCarrierRoute",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalCarrierRouteTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    const FLDDemoAIParameters& AI = Catalog->Get().Parameters.AI;
    bool bGood = TestTrue(TEXT("The approved block: two rivals on the bridge"), AI.RouteBlockCount == 2 && AI.BridgeBrawlCount == 2);
    ChaseFrame(Base);
    const FVector Gate = Base.Public.Gates[0].CentreCm;
    const int64 Now = Base.Public.NowMs;
    Base.Self.FootCm = FVector(-500, 3000, 0);
    CarriedEmblem(Base, Base.Self.ContenderId, Base.Self.FootCm);
    Base.Units = {Unit(3, ELDOpponentUnitKind::Contender, -5000, 2000), Unit(4, ELDOpponentUnitKind::Contender, -6000, 1500)};
    const auto Pulse = [Now](FLDOpponentDecisionFrame& Frame, int64 AgoMs, int64 NextMs)
    {
        Frame.Public.Emblems[0].Ping.PulseAtMs = Now - AgoMs;
        Frame.Public.Emblems[0].Ping.NextPulseAtMs = Now + NextMs;
    };
    // Just after a pulse: onto the side route.
    auto Window = Base;
    Pulse(Window, 200, 3300);
    FLDOpponentPolicyState Kept;
    FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Window, *Catalog, Kept);
    const FLDOpponentFinalNote* Detour = FindNote(Decision, ELDOpponentFinalEvent::Detour);
    bGood &= TestTrue(FString::Printf(TEXT("Two rivals on the bridge, a pulse just gone: the side route (to %s)"), *Decision.Body.Point.ToString()),
        WalksToPoint(Decision, FVector(-3000, 3000, 0)) && Decision.Reason == ELDOpponentReason::CarryEmblem
        && Detour && Detour->Route == 1 && Detour->Cause == 0 && Detour->Count == 2);
    // The turn holds through the next decisions.
    auto Later = Window;
    Later.Self.FootCm = FVector(-2900, 3000, 0);
    Later.Public.Emblems[0].PositionCm = Later.Self.FootCm;
    Pulse(Later, 2500, 1000);
    Decision = LDOpponentPolicy::Decide(Later, *Catalog, Kept);
    bGood &= TestTrue(TEXT("Once turned the carrier keeps to the side route"), WalksToPoint(Decision, FVector(-3000, 6000, 0)));
    // Mid-pulse with the fork still far: the plain walk to the gate (the turn waits for the next pulse).
    auto Mid = Base;
    Pulse(Mid, 2000, 1500);
    FLDOpponentPolicyState Fresh;
    Decision = LDOpponentPolicy::Decide(Mid, *Catalog, Fresh);
    bGood &= TestTrue(TEXT("Mid-pulse the turn waits: the main walk"), WalksToPoint(Decision, Gate) && !FindNote(Decision, ELDOpponentFinalEvent::Detour));
    // The fork comes before the next pulse: turn now.
    auto AtFork = Mid;
    AtFork.Self.FootCm = FVector(-2800, 3000, 0);
    FLDOpponentPolicyState Fork;
    Decision = LDOpponentPolicy::Decide(AtFork, *Catalog, Fork);
    bGood &= TestTrue(TEXT("At the fork the turn does not wait"), WalksToPoint(Decision, FVector(-3000, 6000, 0)) && FindNote(Decision, ELDOpponentFinalEvent::Detour));
    // The 加速带 on the side route's entry is stepped on first.
    auto Pad = Window;
    Pad.Self.FootCm = FVector(-2900, 3000, 0);
    Pad.Public.BoostPadsCm = {FVector(-3000, 3500, 0)};
    Pad.Public.BoostRadiusCm = 150.;
    FLDOpponentPolicyState Boost;
    Decision = LDOpponentPolicy::Decide(Pad, *Catalog, Boost);
    bGood &= TestTrue(TEXT("The pad on the way is taken"), WalksToPoint(Decision, FVector(-3000, 3500, 0)));
    // Review1-B: no lock at the start: already 6 m past the fork onto the bridge (within AI.RouteSwitchBacktrackCm 8 m) the
    // blocked carrier still turns back to the side route; 10 m past it, on the bridge's point of no return, he walks on.
    const FVector Along = (FVector(-9000, 0, 0) - FVector(-3000, 3000, 0)).GetSafeNormal();
    auto Past = Window;
    Past.Self.FootCm = FVector(-3000, 3000, 0) + Along * 600.;
    Past.Public.Emblems[0].PositionCm = Past.Self.FootCm;
    FLDOpponentPolicyState Turn;
    Decision = LDOpponentPolicy::Decide(Past, *Catalog, Turn);
    bGood &= TestTrue(TEXT("6 m past the fork, blocked: back to the side route"), FindNote(Decision, ELDOpponentFinalEvent::Detour) && Turn.CarryRoute == 1
        && WalksToPoint(Decision, FVector(-3000, 6000, 0)));
    auto Beyond = Window;
    Beyond.Self.FootCm = FVector(-3000, 3000, 0) + Along * 1000.;
    Beyond.Public.Emblems[0].PositionCm = Beyond.Self.FootCm;
    FLDOpponentPolicyState Committed;
    Decision = LDOpponentPolicy::Decide(Beyond, *Catalog, Committed);
    bGood &= TestTrue(TEXT("10 m past the fork: no turning back"), !FindNote(Decision, ELDOpponentFinalEvent::Detour) && Committed.CarryRoute == 0
        && WalksToPoint(Decision, Gate));
    // One rival is no block.
    auto One = Window;
    One.Units.SetNum(1);
    FLDOpponentPolicyState Single;
    Decision = LDOpponentPolicy::Decide(One, *Catalog, Single);
    bGood &= TestTrue(TEXT("One rival on the bridge: the main walk"), WalksToPoint(Decision, Gate));
    // Review1-B 切北坡: up the side route his walk to the gate grows, but every 5 m along it is progress: no stall guard.
    auto Slope = One;
    Slope.Self.FootCm = FVector(-3000, 4000, 0);
    Slope.GatePathCm = 8000.;
    FLDOpponentPolicyState Climb;
    LDOpponentPolicy::Decide(Slope, *Catalog, Climb);
    Climb.CarryRoute = 1;
    Slope.Public.NowMs = Now + AI.CarryStallGuardMs - 1000;
    Slope.Self.FootCm = FVector(-3000, 4600, 0);
    Slope.GatePathCm = 8300.;
    LDOpponentPolicy::Decide(Slope, *Catalog, Climb);
    Slope.Public.NowMs = Now + AI.CarryStallGuardMs + 500;
    Slope.Self.FootCm = FVector(-3000, 4700, 0);
    Slope.GatePathCm = 8400.;
    Decision = LDOpponentPolicy::Decide(Slope, *Catalog, Climb);
    bGood &= TestTrue(TEXT("Progress along the side route keeps the stall guard off"), !FindNote(Decision, ELDOpponentFinalEvent::StallGuard)
        && !Climb.bStallGuard && Climb.CarryRoute == 1 && !WalksToPoint(Decision, Gate));
    Slope.Public.NowMs = Now + 2 * AI.CarryStallGuardMs;
    Decision = LDOpponentPolicy::Decide(Slope, *Catalog, Climb);
    bGood &= TestTrue(TEXT("Standing on the side route still trips it"), FindNote(Decision, ELDOpponentFinalEvent::StallGuard) && WalksToPoint(Decision, Gate));

    // Stall guard: no 500 cm of progress for AI.CarryStallGuardSec while far from the gate: straight for the gate.
    auto Stall = One;
    Stall.GatePathCm = 8000.;
    FLDOpponentPolicyState Watch;
    Watch.CarryRoute = 1;
    LDOpponentPolicy::Decide(Stall, *Catalog, Watch);
    Watch.CarryRoute = 1;
    Stall.Public.NowMs = Now + AI.CarryStallGuardMs - 1000;
    Stall.GatePathCm = 7900.;
    Decision = LDOpponentPolicy::Decide(Stall, *Catalog, Watch);
    bGood &= TestTrue(TEXT("Before the guard the side route holds"), !WalksToPoint(Decision, Gate) && !FindNote(Decision, ELDOpponentFinalEvent::StallGuard));
    Stall.Public.NowMs = Now + AI.CarryStallGuardMs;
    Stall.GatePathCm = 7800.;
    Decision = LDOpponentPolicy::Decide(Stall, *Catalog, Watch);
    const FLDOpponentFinalNote* Guard = FindNote(Decision, ELDOpponentFinalEvent::StallGuard);
    bGood &= TestTrue(TEXT("At the guard the carrier walks straight for the gate"), WalksToPoint(Decision, Gate) && Guard
        && Guard->EtaMs >= AI.CarryStallGuardMs && Guard->Count == 0 && Watch.CarryRoute == 0);
    auto Hot = One;
    Hot.Public.Emblems[0].Ping.bOverheated = true;
    FLDOpponentPolicyState Overheated;
    Decision = LDOpponentPolicy::Decide(Hot, *Catalog, Overheated);
    Guard = FindNote(Decision, ELDOpponentFinalEvent::StallGuard);
    bGood &= TestTrue(TEXT("An overheated carrier walks straight for the gate"), WalksToPoint(Decision, Gate) && Guard && Guard->Count == 1);
    return bGood;
}

// 死章止损: an emblem that cannot be walked to the gate before it expires (its life stands still through the read), or walked
// there and read before the final ends, is given up for the turf, by its carrier and by the bodies chasing it; the F3 box
// likewise stops being an errand.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalDeadEmblemTest, "Lockdown.Rules.DemoOpponentPolicy.FinalDeadEmblem",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalDeadEmblemTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    ChaseFrame(Base);
    const FVector Turf = Base.Public.TurfCentreCm;
    const int64 Now = Base.Public.NowMs;
    const auto Decide = [&Catalog](const FLDOpponentDecisionFrame& Input) { return LDOpponentPolicyTestDecide(Input, *Catalog); };
    Base.Self.FootCm = FVector(-500, 3000, 0);
    auto Carrier = Base;
    CarriedEmblem(Carrier, Carrier.Self.ContenderId, Carrier.Self.FootCm);
    FLDOpponentDecision Decision = Decide(Carrier);
    bool bGood = TestTrue(TEXT("A live emblem is carried"), Decision.Reason == ELDOpponentReason::CarryEmblem
        && !FindNote(Decision, ELDOpponentFinalEvent::DeadEmblem));
    Carrier.Public.Emblems[0].ExpireAtMs = Now + 3000;
    Decision = Decide(Carrier);
    const FLDOpponentFinalNote* Dead = FindNote(Decision, ELDOpponentFinalEvent::DeadEmblem);
    bGood &= TestTrue(FString::Printf(TEXT("3 s left for a 90 m walk and a 2.5 s read: back to the turf (reason %u)"), uint8(Decision.Reason)),
        WalksToPoint(Decision, Turf) && Decision.Reason == ELDOpponentReason::ContestCapture && Dead && Dead->Cause == 0
        && Dead->RemainMs == 3000 && Dead->EtaMs > 3000);
    auto Ending = Carrier;
    Ending.Public.Emblems[0].ExpireAtMs = Now + 60000;
    Ending.Public.ShowdownEndsAtMs = Now + 3000;
    Decision = Decide(Ending);
    bGood &= TestTrue(TEXT("The final's end counts like the emblem's"), Decision.Reason == ELDOpponentReason::ContestCapture
        && FindNote(Decision, ELDOpponentFinalEvent::DeadEmblem));
    auto Chaser = Base;
    CarriedEmblem(Chaser, FGuid(0xE0, 0, 0, 3), FVector(1000, 3000, 0)).ExpireAtMs = Now + 3000;
    Decision = Decide(Chaser);
    Dead = FindNote(Decision, ELDOpponentFinalEvent::DeadEmblem);
    bGood &= TestTrue(TEXT("A rival's dead emblem is not chased: the turf"), Decision.Reason == ELDOpponentReason::ContestCapture && Dead && Dead->Cause == 1);
    // The emblem's life stands still while its carrier reads at the gate (FLDTurfRush): only the walk and
    // AI.DeadEmblemMarginSec must fit in it; the final's end still needs the read too.
    const FLDDeliveryGateView Gate = Base.Public.Gates[0];
    const double Speed = Num(Base.Self.Attributes.MoveSpeedCmPerSec);
    const int64 Margin = Catalog->Get().Parameters.AI.DeadEmblemMarginMs;
    auto Close = Base;
    Close.Self.FootCm = Gate.CentreCm + FVector(Gate.RadiusCm + Speed, 0, 0);
    CarriedEmblem(Close, Close.Self.ContenderId, Close.Self.FootCm).ExpireAtMs = Now + 1000 + Margin + 500;
    Decision = Decide(Close);
    bGood &= TestTrue(FString::Printf(TEXT("1 s from the gate, life for the walk but not the %lld ms read: carried (reason %u)"),
        Close.Public.DeliverMs, uint8(Decision.Reason)), Close.Public.DeliverMs > 500
        && Decision.Reason == ELDOpponentReason::CarryEmblem && !FindNote(Decision, ELDOpponentFinalEvent::DeadEmblem));
    auto CloseEnding = Close;
    CloseEnding.Public.Emblems[0].ExpireAtMs = Now + 60000;
    CloseEnding.Public.ShowdownEndsAtMs = Now + 1000 + Margin + 500;
    Decision = Decide(CloseEnding);
    Dead = FindNote(Decision, ELDOpponentFinalEvent::DeadEmblem);
    bGood &= TestTrue(TEXT("The same walk with the final ending before the read is done: given up"),
        Decision.Reason == ELDOpponentReason::ContestCapture && Dead && Dead->RemainMs == 1000 + Margin + 500
        && FMath::Abs(Dead->EtaMs - (1000 + Margin + CloseEnding.Public.DeliverMs)) <= 2);
    return bGood;
}

// 设伏: a creation build lays its trap on the choke the carrier must still pass and it reaches first (the routes' fork while he
// has not reached it, the gate mouth of his route after), once per choke; anyone heading for the gate past ≥2 bodies brawling
// on the bridge goes by the side route; a carrier farther from the gate than the body is cut off ahead on his route.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalAmbushTest, "Lockdown.Rules.DemoOpponentPolicy.FinalAmbush",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalAmbushTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    ChaseFrame(Base);
    const FVector Gate = Base.Public.Gates[0].CentreCm;
    const FGuid Rival(0xE0, 0, 0, 9);
    const FLDOpponentRoute Route = Base.Public.FinalRoutes[0];
    bool bGood = true;

    // Bridge brawl and the route interception need no creation.
    auto Brawl = Base;
    Brawl.Self.FootCm = FVector(-500, 3000, 0);
    CarriedEmblem(Brawl, Rival, FVector(-8500, 250, 0));
    Brawl.Units = {Unit(3, ELDOpponentUnitKind::Contender, -5000, 2000), Unit(4, ELDOpponentUnitKind::Contender, -6000, 1500)};
    FLDOpponentPolicyState Detour;
    FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Brawl, *Catalog, Detour);
    const FLDOpponentFinalNote* Side = FindNote(Decision, ELDOpponentFinalEvent::Detour);
    bGood &= TestTrue(FString::Printf(TEXT("Two bodies brawling on the bridge: the ambush walk goes by the side route (to %s)"),
        *Decision.Body.Point.ToString()), WalksToPoint(Decision, FVector(-3000, 3000, 0)) && Decision.Reason == ELDOpponentReason::AmbushGate
        && Side && Side->Cause == 1 && Side->Count == 2);
    auto Clear = Brawl;
    Clear.Units.SetNum(1);
    FLDOpponentPolicyState Straight;
    Decision = LDOpponentPolicy::Decide(Clear, *Catalog, Straight);
    bGood &= TestTrue(TEXT("One body on the bridge: straight to the gate"), WalksToPoint(Decision, Gate) && !FindNote(Decision, ELDOpponentFinalEvent::Detour));

    auto Cut = Base;
    Cut.Self.FootCm = FVector(-6000, 1500, 0);
    CarriedEmblem(Cut, Rival, FVector(-500, 3000, 0));
    FLDOpponentPolicyState Intercept;
    Decision = LDOpponentPolicy::Decide(Cut, *Catalog, Intercept);
    const FLDOpponentFinalNote* Ahead = FindNote(Decision, ELDOpponentFinalEvent::RouteIntercept);
    const double Along = LDFieldEscort::ProjectAlongCm(Route.Main, Decision.Body.Point);
    bGood &= TestTrue(FString::Printf(TEXT("A carrier behind the body is cut off ahead on his route (%.0f cm along)"), Along),
        Decision.Body.Kind == ELDOpponentBodyKind::MoveGround && LDFieldEscort::DistanceToPolylineCm(Decision.Body.Point, Route.Main) < 1.
        && Along >= 500. + Num(Catalog->Get().Parameters.AI.InterceptLeadCm) - 1. && Ahead && Ahead->Route == 0
        && Decision.Reason == ELDOpponentReason::ChaseCarrier);

    // A creation build.
    if (!TestTrue(TEXT("A contact trap build card composes"), CraftedWithOp(*Catalog, ELDDemoEffectOp::ContactTrap, {ELDDemoTargetMode::GroundPoint}, Base.Self)))
    {
        return false;
    }
    const ELDOpponentSourceSlot Slot = Base.Self.Sources[0].Slot;
    auto Fork = Base;
    Fork.Self.FootCm = FVector(-3000, 3200, 0);
    CarriedEmblem(Fork, Rival, FVector(-500, 3000, 0));
    FLDOpponentPolicyState Trap;
    Decision = LDOpponentPolicy::Decide(Fork, *Catalog, Trap);
    const FLDOpponentFinalNote* Laid = FindNote(Decision, ELDOpponentFinalEvent::Ambush);
    bGood &= TestTrue(FString::Printf(TEXT("The trap goes on the routes' fork ahead of him (at %s)"), *Decision.Body.Point.ToString()),
        Decision.Body.Kind == ELDOpponentBodyKind::Activate && Decision.Body.Source == Slot && Decision.Body.TargetMode == ELDDemoTargetMode::GroundPoint
        && FMath::Abs(Decision.Body.Point.X + 3000.) < 1. && FMath::Abs(Decision.Body.Point.Y - 3000.) <= 80.
        && Decision.Reason == ELDOpponentReason::AmbushGate && Laid && Laid->Cause == 0 && Laid->Slot == Slot);
    Decision = LDOpponentPolicy::Decide(Fork, *Catalog, Trap);
    bGood &= TestTrue(TEXT("One trap per choke"), Decision.Body.Kind != ELDOpponentBodyKind::Activate && !FindNote(Decision, ELDOpponentFinalEvent::Ambush));
    auto Late = Base;
    Late.Self.FootCm = FVector(-3000, 4500, 0);
    CarriedEmblem(Late, Rival, FVector(-2900, 3000, 0));
    FLDOpponentPolicyState Slow;
    Decision = LDOpponentPolicy::Decide(Late, *Catalog, Slow);
    bGood &= TestTrue(TEXT("A choke he reaches first is no ambush"), !FindNote(Decision, ELDOpponentFinalEvent::Ambush) && Decision.Body.Kind != ELDOpponentBodyKind::Activate);
    auto Mouth = Base;
    const double MouthAlong = LDFieldEscort::Length2DCm(Route.Main) - (Mouth.Public.Gates[0].RadiusCm + Num(Catalog->Get().Parameters.AI.AmbushGateOffsetCm));
    const FVector MouthPoint = LDFieldEscort::PointAlong(Route.Main, MouthAlong);
    Mouth.Self.FootCm = MouthPoint + FVector(0, 100, 0);
    CarriedEmblem(Mouth, Rival, FVector(-4000, 2500, 0));
    FLDOpponentPolicyState Gateway;
    Decision = LDOpponentPolicy::Decide(Mouth, *Catalog, Gateway);
    Laid = FindNote(Decision, ELDOpponentFinalEvent::Ambush);
    bGood &= TestTrue(FString::Printf(TEXT("Past the fork the trap goes on his route's gate mouth (at %s)"), *Decision.Body.Point.ToString()),
        Decision.Body.Kind == ELDOpponentBodyKind::Activate && FVector::Dist2D(Decision.Body.Point, MouthPoint) < 1. && Laid && Laid->Cause == 1);
    return bGood;
}

// 预判复活点拦截: the final respawn ahead of the carrier's estimated place (his marker, its age at the base speed, and
// AI.InterceptLeadCm) along the main route; none ahead, the one nearest the gate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalRespawnInterceptTest, "Lockdown.Rules.DemoOpponentPolicy.FinalRespawnIntercept",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLDDemoOpponentFinalRespawnInterceptTest::RunTest(const FString& Parameters)
{
    const TArray<FVector> Route{FVector(0, 3000, 0), FVector(-3000, 3000, 0), FVector(-9000, 0, 0)};
    TArray<FVector> Respawns;
    for (const double Along : {0., 2400., 4800., 7200., 9600.}) { Respawns.Add(LDFieldEscort::PointAlong(Route, Along)); }
    const FVector Marker = LDFieldEscort::PointAlong(Route, 2000.);
    bool bGood = TestEqual(TEXT("2000 cm along, 1 s old at 500 cm/s, 600 cm lead: the respawn at 4800 cm"),
        LDOpponentPolicy::InterceptRespawn(Respawns, Route, Marker, 1000, 500., 600.), 2);
    bGood &= TestEqual(TEXT("A fresh marker with no lead: the next respawn ahead"),
        LDOpponentPolicy::InterceptRespawn(Respawns, Route, Marker, 0, 500., 0.), 1);
    bGood &= TestEqual(TEXT("Past the last respawn: the one nearest the gate"),
        LDOpponentPolicy::InterceptRespawn(Respawns, Route, LDFieldEscort::PointAlong(Route, 9000.), 1000, 500., 600.), 4);
    bGood &= TestEqual(TEXT("No route, no pick"), LDOpponentPolicy::InterceptRespawn(Respawns, {}, Marker, 0, 500., 0.), int32(INDEX_NONE));
    return bGood;
}

// Playtest 0.17.0 (the human out-farmed every AI several times over): in a quiet window (no objective act open, no rival)
// a body bound for an errand that is no fight clears an active camp on its way first, when that camp's XP per ms of the walk
// it adds plus its clear beats the errand. The same camp the same walk away but off the way (behind the body) does not.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentWaysideCampTest, "Lockdown.Rules.DemoOpponentPolicy.WaysideCamp",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentWaysideCampTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    WithoutCamps(Base);
    Base.Self.FootCm = FVector::ZeroVector;
    Base.Public.FieldNowMs = 0;
    Base.POIs.Add(POI(TEXT("mini_flag_0"), ELDOpponentPOIKind::MiniFlag, 2000, 0));
    Base.Public.Objectives.SetNum(1);
    FLDObjectiveView& Flag = Base.Public.Objectives[0];
    Flag.Serial = 1;
    Flag.Kind = ELDObjectiveKind::MiniFlag;
    Flag.Phase = ELDObjectivePhase::Announced;
    Flag.AnchorId = TEXT("mini_flag_0");
    Flag.CentreCm = FVector(2000, 0, 0);
    Flag.RadiusCm = 200.f;
    // One scavenger camp 1200 cm from the body either way: on the walk to the flag, or behind the body (1200 cm off that
    // walk, outside its 900 cm leash). Farming it from here pays the same either way.
    FLDOpponentDecisionFrame OnWay = Base, Behind = Base;
    OnWay.POIs.Add(POI(TEXT("l1"), ELDOpponentPOIKind::Camp, 1200, 0, TEXT("monster_scavenger")));
    Behind.POIs.Add(POI(TEXT("l1"), ELDOpponentPOIKind::Camp, -1200, 0, TEXT("monster_scavenger")));
    // The flag's opening swept from far off toward now: the first one whose errand outpays farming that camp, so the
    // errand beats the farm by at most one step (5 %).
    int64 Threshold = -1;
    bool bFarmedFirst = false;
    for (double Wait = 600000.; Wait >= 1000.; Wait *= .95)
    {
        Behind.Public.Objectives[0].OpensAtT = int64(Wait);
        FLDOpponentPolicyState State;
        const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Behind, C, State);
        if (Wait == 600000.) { bFarmedFirst = Decision.Mode == ELDOpponentMode::Farm && Decision.Body.POI == FName(TEXT("l1")); }
        if (Decision.Reason == ELDOpponentReason::ContestObjective)
        {
            Threshold = int64(Wait);
            break;
        }
    }
    bool bGood = TestTrue(TEXT("A flag opening ten minutes away does not outpay farming the camp"), bFarmedFirst);
    if (!TestTrue(TEXT("A nearer opening outpays farming the camp: the body behind it walks to the flag"), Threshold > 0)) { return false; }
    OnWay.Public.Objectives[0].OpensAtT = Threshold;
    FLDOpponentPolicyState Quiet;
    bGood &= Expect(*this, TEXT("A quiet body bound for the flag clears the camp on its way first"), LDOpponentPolicy::Decide(OnWay, C, Quiet),
        ELDOpponentMode::Farm, ELDOpponentBodyKind::MoveGround, TEXT("l1"));
    bGood &= TestTrue(TEXT("and visits that camp"), Quiet.VisitPOI == FName(TEXT("l1")));
    // An open act is no quiet window: the errand goes first.
    FLDOpponentDecisionFrame Running = OnWay;
    Running.Public.Objectives[0].Phase = ELDObjectivePhase::Open;
    FLDOpponentPolicyState Busy;
    bGood &= TestTrue(TEXT("With the flag open the body goes for it, not the camp on its way"),
        LDOpponentPolicy::Decide(Running, C, Busy).Reason == ELDOpponentReason::ContestObjective);
    return bGood;
}

// Playtest 0.17.0 (every AI kept W ground, E projectile): a rest window changes W or E to the delivery of the build's stat
// focus (strength the targeted strike, physique the burst round the body), so different builds field different W/E kits.
// A build whose focus delivery the default kit already holds keeps it, a tied or empty build has no focus, and the cards on
// a slot still outweigh the focus.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentStatFocusDeliveryTest, "Lockdown.Rules.DemoOpponentPolicy.StatFocusDelivery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentStatFocusDeliveryTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoContentDefinitions& Content = C.Get();
    if (!TestTrue(TEXT("The approved catalog has crafted deliveries"), LDOpponentPolicy::HasCraftedDeliveries(C))) { return false; }
    const auto ModeOf = [&C](const FString& Id)
    {
        const FLDDemoAbilityDefinition* Found = nullptr;
        FString Ignored;
        return C.FindAbility(Id, Found, Ignored) && Found ? Found->Target.Mode : ELDDemoTargetMode::DirectionCone;
    };
    const auto Focused = [&C](const TMap<FString, int32>& Points)
    {
        FLDOpponentSelf Self;
        Self.Level = 10;
        Self.Actives = {DefaultSkill(C, 0), DefaultSkill(C, 1), DefaultSkill(C, 2)};
        Self.StatPoints = StatRows(C, Points);
        return Self;
    };
    // The W and E a build fields after its rest windows: each change SelectDelivery sends, until it sends none.
    const auto Kit = [&](FLDOpponentSelf Self, int32& OutChanges)
    {
        OutChanges = 0;
        uint8 Slot = 0;
        FString Row;
        while (OutChanges < 4 && LDOpponentPolicy::SelectDelivery(Self, C, false, true, Slot, Row))
        {
            ++OutChanges;
            for (FLDOpponentActive& Held : Self.Actives) { if (Held.Slot == Slot) { Held.DefinitionId = Row; } }
        }
        return TPair<ELDDemoTargetMode, ELDDemoTargetMode>(ModeOf(Self.Actives[1].DefinitionId), ModeOf(Self.Actives[2].DefinitionId));
    };
    const ELDDemoTargetMode DefaultW = ModeOf(LDProgression::DefaultDelivery(Content, 1).ToString());
    const ELDDemoTargetMode DefaultE = ModeOf(LDProgression::DefaultDelivery(Content, 2).ToString());
    int32 StrengthChanges = 0, PhysiqueChanges = 0, BrainsChanges = 0, TiedChanges = 0, EmptyChanges = 0;
    const auto Strength = Kit(Focused({{TEXT("stat_strength"), 6}}), StrengthChanges);
    const auto Physique = Kit(Focused({{TEXT("stat_physique"), 6}}), PhysiqueChanges);
    const auto Brains = Kit(Focused({{TEXT("stat_brains"), 6}}), BrainsChanges);
    Kit(Focused({{TEXT("stat_strength"), 3}, {TEXT("stat_brains"), 3}}), TiedChanges);
    Kit(Focused({}), EmptyChanges);
    bool bGood = TestTrue(TEXT("A strength build changes one of W and E to the targeted strike, once"),
        StrengthChanges == 1 && (Strength.Key == ELDDemoTargetMode::Unit) != (Strength.Value == ELDDemoTargetMode::Unit));
    bGood &= TestTrue(TEXT("A physique build changes one of W and E to the burst round the body, once"),
        PhysiqueChanges == 1 && (Physique.Key == ELDDemoTargetMode::Self) != (Physique.Value == ELDDemoTargetMode::Self));
    bGood &= TestTrue(TEXT("A brains build keeps the default kit: it already throws its area"),
        BrainsChanges == 0 && Brains.Key == DefaultW && Brains.Value == DefaultE && DefaultW == ELDDemoTargetMode::GroundPoint);
    const auto Same = [](const TPair<ELDDemoTargetMode, ELDDemoTargetMode>& A, const TPair<ELDDemoTargetMode, ELDDemoTargetMode>& B)
    { return A.Key == B.Key && A.Value == B.Value; };
    bGood &= TestTrue(TEXT("Different builds field different W/E kits"), !Same(Strength, Physique) && !Same(Strength, Brains) && !Same(Physique, Brains));
    bGood &= TestTrue(TEXT("A tied or empty build has no focus and keeps the default kit"), TiedChanges == 0 && EmptyChanges == 0);
    // A build card on W that the focus delivery cannot carry keeps W.
    if (const FLDDemoCardDefinition* Grounded = Content.Cards.FindByPredicate([&](const FLDDemoCardDefinition& Card)
        { return Card.Form == ELDCardForm::Build && LDSkillCraft::Fits(DefaultW, Card) && !LDSkillCraft::Fits(ELDDemoTargetMode::Unit, Card); }))
    {
        FLDOpponentSelf Carded = Focused({{TEXT("stat_strength"), 6}});
        Carded.CardCapacity = 6;
        Carded.Cards = {InstalledOn(1, Grounded->Id, Carded.Actives[1].DefinitionId)};
        uint8 Slot = 0;
        FString Row;
        const bool bChanged = LDOpponentPolicy::SelectDelivery(Carded, C, false, true, Slot, Row);
        bGood &= TestFalse(TEXT("A card on W the targeted strike cannot carry keeps W"), bChanged && Slot == 1);
    }
    else { AddWarning(TEXT("No build card fits W's default but not the targeted strike; the card case is skipped.")); }
    // The production build step sends the change in a rest window, like a player's SetDelivery.
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, C, Frame)) { return false; }
    Frame.Public.Phase = ELDMatchPhase::Rest;
    Frame.Public.Timeline.Stage = ELDMatchStage::Rest;
    Frame.Public.Timeline.Step = ELDRestStep::Build;
    Frame.Public.Timeline.RestIndex = 1;
    Frame.Self.Actives = {DefaultSkill(C, 0), DefaultSkill(C, 1), DefaultSkill(C, 2)};
    Frame.Self.StatPoints = StatRows(C, {{TEXT("stat_strength"), 6}});
    FLDOpponentPolicyState State;
    const FLDOpponentDecision Decision = LDOpponentPolicy::Decide(Frame, C, State);
    bGood &= TestTrue(TEXT("A strength AI's rest sends SetDelivery to the targeted strike on W or E"),
        Decision.Build.Kind == ELDOpponentBuildKind::SetDelivery && (Decision.Build.Slot == 1 || Decision.Build.Slot == 2)
        && ModeOf(Decision.Build.Option) == ELDDemoTargetMode::Unit);
    return bGood;
}

namespace LDOpponentPolicyTests
{
// The own basic swing timing at the frame's attack speed (the same EvaluateBasicTiming the policy reads).
bool BasicTiming(FAutomationTestBase& Test, const FLDDemoContentSnapshot& Catalog, const FLDOpponentDecisionFrame& Frame,
    int64& OutIntervalMs, int64& OutWindupMs)
{
    const FLDDemoContentParameters& P = Catalog.Get().Parameters;
    FLDBasicTimingInput Timing;
    Timing.BaseAttackSpeed = P.AttackSpeed.Base;
    Timing.CurrentAttackSpeed = Frame.Self.Attributes.AttackSpeed;
    Timing.BaseWindupMs = P.BasicAttackWindupMs;
    const auto Basic = LDTactical::EvaluateBasicTiming(Timing, Catalog);
    if (!Test.TestTrue(TEXT("The basic swing timing evaluates"), Basic.IsSuccess())) { return false; }
    OutIntervalMs = Basic.Value->IntervalMs;
    OutWindupMs = Basic.Value->WindupMs;
    return true;
}
}

// Review 0.17.0 走位 (the playtest's AIs stood still between their keys): between swings (the own swing landed, the next a
// decision or more away) a melee body circles its rival on a short arc at its reach, off the line the rival faces it on; a
// ranged build backs off diagonally from a rival inside its basic reach. The side is a stable draw (the same frame steps the
// same way), the other side when the first ends in a telegraph; a step under way is kept; inside a swing it strikes.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentCombatFootworkTest, "Lockdown.Rules.DemoOpponentPolicy.CombatFootwork",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentCombatFootworkTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    int64 IntervalMs = 0, WindupMs = 0;
    if (!BasicTiming(*this, C, Base, IntervalMs, WindupMs)) { return false; }
    const double Attack = Num(Base.Self.Attributes.AttackRangeCm);
    const FVector Rival(Attack - 50., 0, 0);
    Base.Units = {Unit(2, ELDOpponentUnitKind::Contender, Rival.X, Rival.Y)};
    // The swing just landed: the next one is IntervalMs - WindupMs away.
    Base.Self.BasicReadyAtMs = Base.Public.NowMs + IntervalMs - WindupMs;
    bool bGood = TestTrue(TEXT("The gap between swings outlasts a decision"), IntervalMs - WindupMs >= C.Get().Parameters.AI.DecisionIntervalMs);
    const auto Decide = [&C](const FLDOpponentDecisionFrame& Frame) { return LDOpponentPolicyTestDecide(Frame, C); };

    // Melee: a lateral arc at the reach, out of the straight line, never further than the arc allows.
    const FLDOpponentDecision Arc = Decide(Base);
    const FVector Back(-1, 0, 0);
    const FVector ArcWay = (Arc.Body.Point - Rival).GetSafeNormal2D();
    const double ArcDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ArcWay, Back), -1., 1.)));
    bGood &= TestTrue(FString::Printf(TEXT("Melee between swings: a side step round the rival (body %u, %.1f deg at %.0f cm)"),
        uint8(Arc.Body.Kind), ArcDeg, FVector::Dist2D(Arc.Body.Point, Rival)), Arc.Body.Kind == EBody::MoveGround
        && Arc.Mode == ELDOpponentMode::Engage && FMath::Abs(Arc.Body.Point.Y) > 1. && ArcDeg > 1. && ArcDeg <= LDOpponentPolicy::FootworkArcMaxDeg + 1.e-3
        && FVector::Dist2D(Arc.Body.Point, Rival) <= Attack - LDOpponentPolicy::CloseInMarginCm + 1.);
    const FLDOpponentDecision Again = Decide(Base);
    bGood &= TestTrue(TEXT("Deterministic: the same frame steps the same way"), Again.Body.Kind == EBody::MoveGround
        && Again.Body.Point.Equals(Arc.Body.Point, 1.e-6));
    // A telegraph on that side: the other side.
    auto Warned = Base;
    FLDOpponentWarning Disc;
    Disc.Handle = FGuid(0xF5, 0, 0, 1);
    Disc.CentreCm = Arc.Body.Point;
    Disc.RadiusCm = 40;
    Disc.RemainingMs = 2000;
    Warned.Warnings = {Disc};
    const FLDOpponentDecision Other = Decide(Warned);
    bGood &= TestTrue(TEXT("A telegraph on the first side: the step goes to the other side"), Other.Body.Kind == EBody::MoveGround
        && Other.Body.Point.Y * Arc.Body.Point.Y < 0. && !LDOpponentPolicy::WarningCovers(Disc, Other.Body.Point));
    // A step under way is kept.
    FLDOpponentPolicyState Stepping;
    LDOpponentPolicy::Decide(Base, C, Stepping);
    auto Walking = Base;
    Walking.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Walking.Order.Status = ELDOpponentOrderStatus::Active;
    bGood &= TestTrue(TEXT("The step under way is kept, not re-sent"), LDOpponentPolicy::Decide(Walking, C, Stepping).Body.Kind == EBody::Keep);
    // Inside a swing (its windup not past) or with the next swing due within a decision: the basic attack.
    auto Winding = Base;
    Winding.Self.BasicReadyAtMs = Base.Public.NowMs + IntervalMs - WindupMs / 2;
    bGood &= TestTrue(TEXT("A swing still winding up is not walked out of"), Decide(Winding).Body.Kind == EBody::AttackUnit);
    auto Due = Base;
    Due.Self.BasicReadyAtMs = Base.Public.NowMs + C.Get().Parameters.AI.DecisionIntervalMs - 1;
    bGood &= TestTrue(TEXT("The next swing due within a decision: strike"), Decide(Due).Body.Kind == EBody::AttackUnit);

    // Ranged (a flight build, its skill cooling down): a diagonal step back from the rival inside its basic reach.
    auto Ranged = Base;
    const FName BoltRow = LDProgression::CraftedRow(C.Get(), 2, ELDDemoTargetMode::DirectionProjectile);
    Ranged.Self.Actives = {Active(*BoltRow.ToString(), 2)};
    FLDOpponentSource Bolt;
    Bolt.Slot = ELDOpponentSourceSlot::E;
    Bolt.DefinitionId = BoltRow.ToString();
    Bolt.bReady = false;
    Ranged.Self.Sources = {Bolt};
    const FLDOpponentDecision Kite = Decide(Ranged);
    const FVector KiteWay = (Kite.Body.Point - Ranged.Self.FootCm).GetSafeNormal2D();
    bGood &= TestTrue(FString::Printf(TEXT("Ranged between swings: a diagonal kite away (body %u to %s)"), uint8(Kite.Body.Kind),
        *Kite.Body.Point.ToString()), Kite.Body.Kind == EBody::MoveGround
        && FVector::Dist2D(Kite.Body.Point, Rival) > FVector::Dist2D(Ranged.Self.FootCm, Rival)
        && FMath::IsNearlyEqual(FVector::DotProduct(KiteWay, Back), FMath::Cos(FMath::DegreesToRadians(LDOpponentPolicy::FootworkKiteTurnDeg)), 1.e-3));
    return bGood;
}

// Review 0.17.0 走出预警: with D cooling down, a telegraph on the own foot the body can walk out of before it lands is walked
// out of by the shortest way (outward from a disc); one landing too soon is not; with D ready the dash still answers it; a
// walk out under way is kept.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentWalkOutWarningTest, "Lockdown.Rules.DemoOpponentPolicy.WalkOutWarning",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentWalkOutWarningTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Frame;
    if (!BaseFrame(*this, *Catalog, Frame)) { return false; }
    FLDOpponentSource Dash;
    Dash.Slot = ELDOpponentSourceSlot::Dash;
    Dash.DefinitionId = TEXT("innate_dash");
    Dash.bReady = false;
    Dash.RangeCm = 450;
    Frame.Self.Sources = {Dash};
    FLDOpponentWarning Disc;
    Disc.Handle = FGuid(0xF6, 0, 0, 1);
    Disc.CentreCm = FVector(-50, 0, 0);
    Disc.RadiusCm = 200;
    Disc.RemainingMs = 1500;
    Frame.Warnings = {Disc};
    const double Clear = Num(Catalog->Get().Parameters.CollisionRadiusCm);
    FLDOpponentPolicyState State;
    const TOptional<FLDOpponentBodyIntent> Out = LDOpponentPolicy::DodgeWarning(Frame, *Catalog, State);
    bool bGood = TestTrue(FString::Printf(TEXT("D cooling down: walk straight out of the disc (to %s)"),
        Out.IsSet() ? *Out->Point.ToString() : TEXT("none")), Out.IsSet() && Out->Kind == EBody::MoveGround && Out->Point.X > 0.
        && FMath::Abs(Out->Point.Y) < 1. && !LDOpponentPolicy::WarningCovers(Disc, Out->Point)
        && FVector::Dist2D(Out->Point, Disc.CentreCm) <= Disc.RadiusCm + LDOpponentPolicy::GroundPathSampleCm + Clear + 1.);
    auto Walking = Frame;
    Walking.Order.Kind = ELDOpponentOrderKind::MoveGround;
    Walking.Order.Status = ELDOpponentOrderStatus::Active;
    const TOptional<FLDOpponentBodyIntent> Kept = LDOpponentPolicy::DodgeWarning(Walking, *Catalog, State);
    bGood &= TestTrue(TEXT("The walk out under way is kept"), Kept.IsSet() && Kept->Kind == EBody::Keep);
    auto Soon = Frame;
    Soon.Warnings[0].RemainingMs = 200;
    FLDOpponentPolicyState Late;
    bGood &= TestFalse(TEXT("Landing before the walk could leave it: no walk"), LDOpponentPolicy::DodgeWarning(Soon, *Catalog, Late).IsSet());
    auto Ready = Frame;
    Ready.Self.Sources[0].bReady = true;
    Ready.Warnings[0].RemainingMs = 300;
    FLDOpponentPolicyState Dashing;
    const TOptional<FLDOpponentBodyIntent> Dodge = LDOpponentPolicy::DodgeWarning(Ready, *Catalog, Dashing);
    bGood &= TestTrue(TEXT("With D ready the dash answers it"), Dodge.IsSet() && Dodge->Kind == EBody::Activate
        && Dodge->Source == ELDOpponentSourceSlot::Dash);
    return bGood;
}

// Review 0.17.0: a ground throw at a walking rival lands where he will be: his foot plus his sighted velocity times the
// throw's windup and landing delay (no sighting: his foot), inside the throw's range.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentGroundLeadTest, "Lockdown.Rules.DemoOpponentPolicy.GroundLead",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentGroundLeadTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, C, Base)) { return false; }
    const FName GroundRow = LDProgression::CraftedRow(C.Get(), 0, ELDDemoTargetMode::GroundPoint);
    if (!TestFalse(TEXT("The Q has a crafted ground throw"), GroundRow.IsNone())) { return false; }
    Base.Self.Actives = {Active(*GroundRow.ToString(), 0)};
    FLDOpponentActiveTerms Terms;
    FString Error;
    if (!TestTrue(TEXT("Its skill compiles"), LDOpponentPolicy::EffectiveActive(Base.Self, Base.Self.Actives[0], C, Terms, Error))) { return false; }
    int64 DelayMs = 0;
    for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
    {
        if (Effect.GetOp() == ELDDemoEffectOp::GroundImpact || Effect.GetOp() == ELDDemoEffectOp::Zone) { DelayMs = FMath::Max(DelayMs, Effect.DelayMs); }
    }
    const double Range = Num(Terms.Target.RangeCm);
    FLDOpponentSource Throw;
    Throw.Slot = ELDOpponentSourceSlot::Q;
    Throw.DefinitionId = GroundRow.ToString();
    Throw.bReady = true;
    Throw.RangeCm = int32(Range);
    Base.Self.Sources = {Throw};
    const double Walk = Num(C.Get().Parameters.MoveSpeedCmPerSec.Base);
    const double X = Num(Base.Self.Attributes.AttackRangeCm) - 10.;
    FLDOpponentPolicyState Seen;
    auto Frame = Base;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, X, 0)};
    LDOpponentPolicy::Decide(Frame, C, Seen);
    Frame.Public.NowMs += 250;
    Frame.Units = {Unit(2, ELDOpponentUnitKind::Contender, X, Walk * .25)};
    const FLDOpponentDecision Led = LDOpponentPolicy::Decide(Frame, C, Seen);
    FLDOpponentPolicyState Fresh;
    const FLDOpponentDecision Plain = LDOpponentPolicy::Decide(Frame, C, Fresh);
    const double LeadMs = FMath::Min(double(Terms.WindupMs + DelayMs), double(LDOpponentPolicy::MaxLeadMs));
    const FVector Expected = Frame.Units[0].FootCm + FVector(0, Walk * LeadMs / 1000., 0);
    bool bGood = TestTrue(TEXT("Both throw at the ground"), Led.Body.Kind == EBody::Activate && Plain.Body.Kind == EBody::Activate
        && Led.Body.TargetMode == ELDDemoTargetMode::GroundPoint && DelayMs > 0);
    bGood &= TestTrue(TEXT("Unsighted, the throw lands on his foot"), FVector::Dist2D(Plain.Body.Point, Frame.Units[0].FootCm) < 1.);
    bGood &= TestTrue(FString::Printf(TEXT("Sighted walking, it lands his windup + delay (%.0f ms) ahead (at %s, expected %s)"), LeadMs,
        *Led.Body.Point.ToString(), *Expected.ToString()), FVector::Dist2D(Led.Body.Point, Expected) < 1.
        && FVector::Dist2D(Led.Body.Point, Frame.Self.FootCm) <= Range + 1.e-3);
    return bGood;
}

// Review 0.17.0 配方意识: a build card that completes a recipe with the cards installed on its host gains the recipe's compiled
// rows as riders and AI.RecipeScore plus AI.RecipeCompleteScore on top, against the same card where the host's installed
// element leaves the recipe incomplete; an element card is placed with the element that completes one.
// 淫人王: 莽子 learns that a rival parries before he dashes, and keeps its lock-on skill until that parry is spent.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDBrawlParryReadTest, "Lockdown.Rules.Brawl.ParryRead",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDBrawlParryReadTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    using EBody = ELDOpponentBodyKind;
    TestTrue(TEXT("Nobody seen parrying first: nothing held"), !LDOpponentPolicy::DuelHoldsLock(0, -1));
    TestTrue(TEXT("Held while his parry may be up, thrown while it is spent"), LDOpponentPolicy::DuelHoldsLock(1, -1)
        && !LDOpponentPolicy::DuelHoldsLock(1, 500) && !LDOpponentPolicy::DuelHoldsLock(1, LDOpponentPolicy::DuelParryBackMs - 1)
        && LDOpponentPolicy::DuelHoldsLock(1, LDOpponentPolicy::DuelParryBackMs));
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    FLDOpponentDecisionFrame Base;
    if (!ReadApprovedFixture(*this, Catalog) || !BaseFrame(*this, *Catalog, Base)) { return false; }
    WithoutCamps(Base);
    FLDOpponentSource Lock;
    Lock.Slot = ELDOpponentSourceSlot::Q;
    Lock.DefinitionId = TEXT("craft_q_targeted");
    Lock.bReady = true;
    Base.Self.Actives[0].DefinitionId = Lock.DefinitionId;
    Base.Self.Sources = {Lock};
    Base.Self.Duel.bOn = true;
    Base.Units = {Unit(3, ELDOpponentUnitKind::Contender, 140, 0)};
    // One duel: the first ball's rival raises his parry (his dash unspent or just spent), the next ball's stands there again.
    const auto Duel = [&](ELDOpponentDuelFamily Family, bool bDashedFirst, bool bControlled, bool bSpent)
    {
        FLDOpponentPolicyState State;
        FLDOpponentDecisionFrame Frame = Base;
        Frame.Self.Duel.Family = Family;
        LDOpponentPolicy::Decide(Frame, *Catalog, State);
        TestEqual(TEXT("Nothing seen, nothing counted"), State.DuelParriesFirst, 0);
        if (bDashedFirst)
        {
            Frame.Public.NowMs += 100;
            Frame.Units[0].FootCm.X = 440;
            LDOpponentPolicy::Decide(Frame, *Catalog, State);
        }
        Frame.Units[0].bDuelStance = true;
        for (int32 Tick = 0; Tick < 3; ++Tick)
        {
            Frame.Public.NowMs += 100;
            LDOpponentPolicy::Decide(Frame, *Catalog, State);
        }
        TestEqual(TEXT("One window counts once, and only with the dash unspent"), State.DuelParriesFirst, bDashedFirst ? 0 : 1);
        // The next ball: a new body of the same rival.
        Frame.Public.NowMs += 3000; // within DuelPressMs: a body that presses holds nothing back
        Frame.Units[0] = Base.Units[0];
        Frame.Units[0].Handle = FGuid(0xD0, 0, 0, 77);
        if (bSpent)
        {
            Frame.Units[0].bDuelStance = true;
            LDOpponentPolicy::Decide(Frame, *Catalog, State);
            Frame.Units[0].bDuelStance = false;
            Frame.Public.NowMs += 1000;
        }
        Frame.Units[0].bDuelControlled = bControlled;
        return LDOpponentPolicy::Decide(Frame, *Catalog, State).Body;
    };
    const auto Held = Duel(ELDOpponentDuelFamily::Fists, false, false, false);
    TestTrue(TEXT("莽子 punches into a parry that may be up"), Held.Kind == EBody::AttackUnit);
    TestTrue(TEXT("and throws the lock-on once it is spent"), Duel(ELDOpponentDuelFamily::Fists, false, false, true).Kind == EBody::Activate);
    TestTrue(TEXT("or while the rival is held"), Duel(ELDOpponentDuelFamily::Fists, false, true, false).Kind == EBody::Activate);
    TestTrue(TEXT("A rival who dashed first taught it nothing"), Duel(ELDOpponentDuelFamily::Fists, true, false, false).Kind == EBody::Activate);
    TestTrue(TEXT("The other families throw as before"), Duel(ELDOpponentDuelFamily::Tempo, false, false, false).Kind == EBody::Activate);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentRecipeCompleteTest, "Lockdown.Rules.DemoOpponentPolicy.RecipeComplete",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentRecipeCompleteTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    const FLDDemoContentSnapshot& C = *Catalog;
    const FLDDemoAIParameters& AI = C.Get().Parameters.AI;
    bool bGood = TestTrue(TEXT("The approved recipe weights: AI.RecipeScore 2, AI.RecipeCompleteScore 5"), AI.RecipeScore == 2 && AI.RecipeCompleteScore == 5);
    const FName GroundRow = LDProgression::CraftedRow(C.Get(), 0, ELDDemoTargetMode::GroundPoint);
    if (!TestFalse(TEXT("The Q has a crafted ground throw"), GroundRow.IsNone())) { return false; }
    const FString Host = GroundRow.ToString();
    FLDOpponentSelf Self;
    Self.Level = 1;
    Self.CardCapacity = 6;
    Self.Actives = {Active(*Host, 0)};
    // 火墙 (build_wall + build_ice of fire) on a ground throw: the ice is installed, the wall offered.
    const auto WallGain = [&](ELDDemoElement IceElement, double& OutScore)
    {
        FLDOpponentSelf With = Self;
        FLDOpponentCard Ice = InstalledOn(1, TEXT("build_ice"), Host);
        Ice.Element = IceElement;
        With.Cards = {Ice};
        FLDCardTarget Place;
        return LDOpponentPolicy::BuildCardGain(With, C, TEXT("build_wall"), Place, OutScore) && Place.Active == GroundRow;
    };
    double Completes = 0., Short = 0.;
    bGood &= TestTrue(TEXT("The wall scores on the ground throw over a fire ice and an electric one"),
        WallGain(ELDDemoElement::Fire, Completes) && WallGain(ELDDemoElement::Electric, Short));
    // The compiled skill (EffectiveActive, the combat compile) folds a completed recipe's rows in: with the fire ice the wall
    // finishes 火墙 and the throw gains its zone and zone_burn; the electric ice's build has neither and differs in nothing else.
    const auto Payload = [&](ELDDemoElement IceElement, TSet<ELDDemoEffectOp>& Out)
    {
        FLDOpponentSelf With = Self;
        FLDOpponentCard Ice = InstalledOn(1, TEXT("build_ice"), Host);
        Ice.Element = IceElement;
        With.Cards = {Ice, InstalledOn(2, TEXT("build_wall"), Host)};
        FLDOpponentActiveTerms Terms;
        FString Error;
        if (!LDOpponentPolicy::EffectiveActive(With, With.Actives[0], C, Terms, Error)) { return false; }
        for (const FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            if (LDSkillCraft::IsPayloadOp(Effect.GetOp())) { Out.Add(Effect.GetOp()); }
        }
        return true;
    };
    TSet<ELDDemoEffectOp> FireOps, ElectricOps;
    bGood &= TestTrue(TEXT("Both builds compile"), Payload(ELDDemoElement::Fire, FireOps) && Payload(ELDDemoElement::Electric, ElectricOps));
    const TSet<ELDDemoEffectOp> Gained = FireOps.Difference(ElectricOps);
    bGood &= TestTrue(TEXT("Only 火墙's rows set the two skills apart: zone and zone_burn"), ElectricOps.Difference(FireOps).IsEmpty()
        && Gained.Num() == 2 && Gained.Contains(ELDDemoEffectOp::Zone) && Gained.Contains(ELDDemoEffectOp::ZoneBurn));
    // BuildCardGain's composition: those rows are riders of the compiled gain (a zone is a whole mechanic, two riders;
    // zone_burn one) at AI.CardVocabScore each, and the completion adds AI.RecipeScore + AI.RecipeCompleteScore where the
    // electric build, one fire ice short of 火墙 (and one water ice short of 护城河), earns half AI.RecipeScore.
    const double Expected = 3. * double(AI.CardVocabScore) + double(AI.RecipeScore) + double(AI.RecipeCompleteScore) - .5 * double(AI.RecipeScore);
    const double Lift = Completes - Short;
    bGood &= TestTrue(FString::Printf(TEXT("Completing the recipe lifts the wall by %.2f (expected %.2f)"), Lift, Expected),
        FMath::IsNearlyEqual(Lift, Expected, 1.e-6));
    // The ice offered with the wall installed goes on with an element that completes a recipe (fire: 火墙, water: 护城河).
    FLDOpponentSelf Walled = Self;
    Walled.Cards = {InstalledOn(1, TEXT("build_wall"), Host)};
    FLDCardTarget IcePlace;
    double IceScore = 0.;
    bGood &= TestTrue(FString::Printf(TEXT("The ice takes a completing element (element %u, score %.2f)"), uint8(IcePlace.Element), IceScore),
        LDOpponentPolicy::BuildCardGain(Walled, C, TEXT("build_ice"), IcePlace, IceScore) && IcePlace.Active == GroundRow
        && (IcePlace.Element == ELDDemoElement::Fire || IcePlace.Element == ELDDemoElement::Water)
        && IceScore >= double(AI.RecipeScore + AI.RecipeCompleteScore) - 2. * double(AI.CardVocabScore));
    return bGood;
}

// Review 0.17.0 终点拦截: a rival carrier running for the gate out of the own reach is not trailed over the bridge by a body
// nearer the gate (or a 加速带) than the bridge: it cuts him off at the gate, or over the pad when that gets there sooner; a
// body on the bridge behind him still chases.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLDDemoOpponentFinalGateCutOffTest, "Lockdown.Rules.DemoOpponentPolicy.FinalGateCutOff",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FLDDemoOpponentFinalGateCutOffTest::RunTest(const FString& Parameters)
{
    using namespace LDOpponentPolicyTests;
    TSharedPtr<const FLDDemoContentSnapshot> Catalog;
    if (!ReadApprovedFixture(*this, Catalog)) { return false; }
    FLDOpponentDecisionFrame Base;
    if (!BaseFrame(*this, *Catalog, Base)) { return false; }
    ChaseFrame(Base);
    const FVector Gate = Base.Public.Gates[0].CentreCm;
    // He runs the bridge (the main route's own stretch), seen 40 m from the body.
    const FVector Bridge(-5000, 2000, 0);
    CarriedEmblem(Base, FGuid(0xE0, 0, 0, 3), Bridge);
    Base.Units = {Unit(3, ELDOpponentUnitKind::Contender, Bridge.X, Bridge.Y)};
    const auto Decide = [&Catalog](const FLDOpponentDecisionFrame& Input) { return LDOpponentPolicyTestDecide(Input, *Catalog); };
    auto Near = Base;
    Near.Self.FootCm = FVector(-9000, 1200, 0);
    FLDOpponentDecision Decision = Decide(Near);
    bool bGood = TestTrue(FString::Printf(TEXT("Nearer the gate than the bridge: cut him off at the gate (body %u to %s, reason %u)"),
        uint8(Decision.Body.Kind), *Decision.Body.Point.ToString(), uint8(Decision.Reason)),
        WalksToPoint(Decision, Gate) && Decision.Reason == ELDOpponentReason::AmbushGate);
    auto Pad = Base;
    Pad.Self.FootCm = FVector(-9000, 2400, 0);
    const FVector PadCm(-9000, 2200, 0);
    Pad.Public.BoostPadsCm = {PadCm};
    Pad.Public.BoostRadiusCm = 150.;
    Decision = Decide(Pad);
    bGood &= TestTrue(FString::Printf(TEXT("A pad on the way to the gate gets there sooner: over the pad (to %s)"), *Decision.Body.Point.ToString()),
        WalksToPoint(Decision, PadCm) && Decision.Reason == ELDOpponentReason::AmbushGate);
    auto Behind = Base;
    Behind.Self.FootCm = FVector(-4000, 2500, 0);
    Decision = Decide(Behind);
    bGood &= TestTrue(FString::Printf(TEXT("On the bridge behind him: the chase (body %u)"), uint8(Decision.Body.Kind)),
        Decision.Body.Kind == ELDOpponentBodyKind::AttackUnit && Decision.Body.Handle == Base.Units[0].Handle
        && Decision.Reason == ELDOpponentReason::ChaseCarrier);
    return bGood;
}

#endif
