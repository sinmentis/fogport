#include "Development/LDProgressionRules.h"
#include "Combat/LDSkillCraft.h"

#include "Combat/LDCombatTypes.h"
#include "Development/LDCampGrowth.h"
#include "Development/LDDemoContentCatalog.h"
#include "Hash/CityHash.h"

namespace
{
bool ProgressionCheckedAdd(int64 A, int64 B, int64& Out)
{
    if ((B > 0 && A > MAX_int64 - B) || (B < 0 && A < MIN_int64 - B))
    {
        return false;
    }
    Out = A + B;
    return true;
}

bool ProgressionCheckedMul(int64 A, int64 B, int64& Out)
{
    if (A < 0 || B < 0 || (B != 0 && A > MAX_int64 / B))
    {
        return false;
    }
    Out = A * B;
    return true;
}

uint64 ProgressionSplitMix64(uint64& State)
{
    uint64 Z = (State += 0x9E3779B97F4A7C15ull);
    Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull;
    Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBull;
    return Z ^ (Z >> 31);
}

bool ProgressionValidTable(const FLDDemoProgressionDefinition& P)
{
    if (P.MaxLevel < 2 || P.MaxLevel > MAX_uint8 || P.XPThresholds.Num() != P.MaxLevel || P.XPThresholds[0] != P.XPStart
        || P.XPStart != 0)
    {
        return false;
    }
    for (int32 Index = 1; Index < P.XPThresholds.Num(); ++Index)
    {
        if (P.XPThresholds[Index] <= P.XPThresholds[Index - 1])
        {
            return false;
        }
    }
    return true;
}

const FLDDemoAbilityDefinition* ProgressionFindAbility(const FLDDemoContentDefinitions& Content, FName Id)
{
    return Content.FindAbility(Id.ToString());
}

const FLDDemoCardDefinition* ProgressionFindCard(const FLDDemoContentDefinitions& Content, FName Id)
{
    return Content.FindCard(Id.ToString());
}

// Modular skill crafting: whether the crafted skill Active of Build holds a legal card set: every card installed on it
// (copies repeated) composes onto its delivery (LDSkillCraft::Composes) and finds the host terms it requires
// (LDSkillCraft::Legal). Product decision 2026-12: no cost ceiling, exclusive key or exclusion refuses a set (a cost past the
// bar folds into cooldown, LDSkillCraft::FoldOverBar). The one gate of every install on a crafted host, every delivery swap
// and ValidateBuild. An unknown skill: true (ValidateBuild refuses it). An unknown card definition: false.
bool ProgressionCraftedLegal(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Active)
{
    const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Active);
    if (!Host) { return true; }
    TArray<const FLDDemoCardDefinition*> Cards;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        if (Card.Target.Kind != ELDCardTargetKind::Skill || Card.Target.Active != Active) { continue; }
        const FLDDemoCardDefinition* Held = ProgressionFindCard(Content, Card.Id);
        if (!Held) { return false; }
        Cards.Add(Held);
    }
    int64 CostP2 = 0;
    int32 Offending = INDEX_NONE;
    const bool bNonAttack = LDProgression::IsNonAttack(Build, Active);
    return LDSkillCraft::Castable(Host->Values, Cards, Content.Parameters.Momentum.MaxP2, CostP2,
            bNonAttack ? Content.Parameters.NonAttack.CostBp : 10000)
        && LDSkillCraft::Composes(Host->Target.Mode, Host->Values, Cards)
        && LDSkillCraft::Legal(Host->Target.Mode, Host->Values, Cards, Offending, bNonAttack);
}

// After a card leaves the crafted skill Active (or its delivery or toggle changes), the cards that no longer have the host
// terms they require go back to the library, the newest first, until the skill is legal again. Their serials join
// OutReclaimed.
void ProgressionReclaimDependents(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build, FName Active,
    TArray<uint16>* OutReclaimed)
{
    const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Active);
    if (!Host) { return; }
    for (;;)
    {
        TArray<int32> Indices;
        TArray<const FLDDemoCardDefinition*> Cards;
        for (int32 Index = 0; Index < Build.Cards.Num(); ++Index)
        {
            const FLDCardInstance& Card = Build.Cards[Index];
            if (Card.Target.Kind != ELDCardTargetKind::Skill || Card.Target.Active != Active) { continue; }
            Indices.Add(Index);
            Cards.Add(ProgressionFindCard(Content, Card.Id));
        }
        int32 Offending = INDEX_NONE;
        if (LDSkillCraft::Legal(Host->Target.Mode, Host->Values, Cards, Offending, LDProgression::IsNonAttack(Build, Active))) { return; }
        FLDCardInstance& Returned = Build.Cards[Indices[Offending]];
        Returned.Target = FLDCardTarget();
        if (OutReclaimed) { OutReclaimed->Add(Returned.Serial); }
    }
}

void ProgressionSortBuild(FLDGrowthBuild& Build)
{
    Build.Actives.Sort([](const FLDLearnedActive& A, const FLDLearnedActive& B) { return A.Slot < B.Slot; });
    Build.Cards.Sort([](const FLDCardInstance& A, const FLDCardInstance& B) { return A.Serial < B.Serial; });
}

// The offer OfferId resolves and its queue entry is consumed; when it was the head, the first banked offer moves up.
void ProgressionResolveCardOffer(FLDProgressionState& Progression, const FGuid& OfferId)
{
    if (Progression.CardOffer.IsSet() && Progression.CardOffer->OfferId == OfferId)
    {
        Progression.CardOffer.Reset();
        Progression.CardQueue.RemoveAt(0);
        if (!Progression.BankedOffers.IsEmpty())
        {
            Progression.CardOffer = MoveTemp(Progression.BankedOffers[0]);
            Progression.BankedOffers.RemoveAt(0);
        }
        return;
    }
    const int32 Banked = Progression.BankedOffers.IndexOfByPredicate([&OfferId](const FLDCardOfferState& Offer) { return Offer.OfferId == OfferId; });
    if (Banked != INDEX_NONE)
    {
        Progression.BankedOffers.RemoveAt(Banked);
        Progression.CardQueue.RemoveAt(Banked + 1);
    }
}

}

const FLDLearnedActive* FLDGrowthBuild::FindActive(FName Id) const
{
    return Actives.FindByPredicate([&](const FLDLearnedActive& Active) { return Active.Id == Id; });
}

int32 FLDGrowthBuild::ActiveInSlot(uint8 Slot) const
{
    return Actives.IndexOfByPredicate([&](const FLDLearnedActive& Active) { return Active.Slot == Slot; });
}

const FLDCardInstance* FLDGrowthBuild::FindCard(uint16 Serial) const
{
    return Cards.FindByPredicate([Serial](const FLDCardInstance& Card) { return Card.Serial == Serial; });
}

FLDCardInstance* FLDGrowthBuild::FindCard(uint16 Serial)
{
    return Cards.FindByPredicate([Serial](const FLDCardInstance& Card) { return Card.Serial == Serial; });
}

bool FLDGrowthBuild::SpentPoints(int64& Out) const
{
    Out = 0;
    for (const int32 Count : StatPoints)
    {
        if (Count < 0 || !ProgressionCheckedAdd(Out, Count, Out))
        {
            Out = 0;
            return false;
        }
    }
    return true;
}

ELDGrowthReason LDProgression::LevelForXP(const FLDDemoProgressionDefinition& Progression, int64 XP, uint8& OutLevel)
{
    OutLevel = 0;
    if (!ProgressionValidTable(Progression) || XP < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    uint8 Level = 1;
    for (int32 Index = 1; Index < Progression.XPThresholds.Num(); ++Index)
    {
        if (XP < Progression.XPThresholds[Index])
        {
            break;
        }
        Level = uint8(Index + 1);
    }
    OutLevel = Level;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::PlanExperience(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP,
    uint8 CurrentLevel, int64 Grant, FExperienceChange& Out)
{
    Out = FExperienceChange();
    if (Grant < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    uint8 Before = 0;
    if (const ELDGrowthReason Reason = LevelForXP(Progression, CurrentXP, Before); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Before != CurrentLevel)
    {
        return ELDGrowthReason::DataInvalid;
    }
    int64 NewXP = 0;
    if (!ProgressionCheckedAdd(CurrentXP, Grant, NewXP))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    uint8 After = 0;
    if (const ELDGrowthReason Reason = LevelForXP(Progression, NewXP, After); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    Out.NewXP = NewXP;
    Out.LevelBefore = Before;
    Out.LevelAfter = After;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ContenderKillReward(const FLDDemoContentParameters& Parameters, uint8 MaxLevel,
    uint8 VictimLevel, FRewardAmounts& Out)
{
    Out = FRewardAmounts();
    if (VictimLevel < 1 || VictimLevel > MaxLevel)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const int64 Steps = VictimLevel - 1;
    int64 XPStep = 0;
    if (!ProgressionCheckedMul(Parameters.PlayerXPPerLevel, Steps, XPStep)
        || !ProgressionCheckedAdd(Parameters.PlayerXPBase, XPStep, Out.XP))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    return Out.XP >= 0 ? ELDGrowthReason::None : ELDGrowthReason::DataInvalid;
}

ELDGrowthReason LDProgression::LevelGapXP(const FLDDemoContentParameters& Parameters, int64 BaseXP, uint8 KillerLevel,
    uint8 VictimLevel, int64& Out)
{
    Out = 0;
    if (BaseXP < 0 || KillerLevel < 1 || VictimLevel < 1 || Parameters.LevelGapXPStepBp < 0 || Parameters.LevelGapXPStepBp > 10000
        || Parameters.LevelGapXPMinBp < 1 || Parameters.LevelGapXPMinBp > 10000 || Parameters.LevelGapXPMaxBp < 10000)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const int64 Gap = int64(KillerLevel) - int64(VictimLevel);
    const int64 Bp = FMath::Clamp<int64>(10000 - Parameters.LevelGapXPStepBp * Gap, Parameters.LevelGapXPMinBp, Parameters.LevelGapXPMaxBp);
    int64 Scaled = 0;
    if (!ProgressionCheckedMul(BaseXP, Bp, Scaled))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    Out = Scaled / 10000;
    return ELDGrowthReason::None;
}

int32 LDProgression::ShowdownFloorLevel(const FLDDemoProgressionDefinition& Progression, int32 MaxContenderLevel)
{
    return FMath::Clamp(MaxContenderLevel - 2, 1, FMath::Max(Progression.MaxLevel, 1));
}

int64 LDProgression::FloorTopUpXP(const FLDDemoProgressionDefinition& Progression, int32 FloorLevel, uint8 Level, int64 CumulativeXP)
{
    if (int32(Level) >= FloorLevel || !Progression.XPThresholds.IsValidIndex(FloorLevel - 1)) { return 0; }
    return FMath::Max<int64>(Progression.XPThresholds[FloorLevel - 1] - CumulativeXP, 0);
}

int32 LDProgression::LevelsBehindMedian(uint8 Level, TConstArrayView<uint8> Levels)
{
    if (Levels.IsEmpty()) { return 0; }
    TArray<uint8> Sorted(Levels.GetData(), Levels.Num());
    Sorted.Sort();
    const int32 TwiceMedian = int32(Sorted[(Sorted.Num() - 1) / 2]) + int32(Sorted[Sorted.Num() / 2]);
    const int32 TwiceBehind = TwiceMedian - 2 * int32(Level);
    return TwiceBehind > 0 ? TwiceBehind / 2 : 0;
}

int64 LDProgression::CatchupXPBp(const FLDDemoContentParameters& Parameters, int32 LevelsBehind)
{
    const int64 MinGap = Parameters.CatchupXPMinLevelGap;
    if (MinGap <= 0 || LevelsBehind < MinGap || Parameters.CatchupXPRatioPerLevelBp <= 0) { return 0; }
    return FMath::Min<int64>(Parameters.CatchupXPRatioMaxBp, (int64(LevelsBehind) - MinGap + 1) * Parameters.CatchupXPRatioPerLevelBp);
}

ELDGrowthReason LDProgression::MonsterKillReward(const FLDDemoContentSnapshot& Catalog, FName MonsterId, uint8 Stage,
    FRewardAmounts& Out)
{
    Out = FRewardAmounts();
    const FLDDemoMonsterDefinition* Monster = Catalog.Get().Monsters.FindByPredicate(
        [&](const FLDDemoMonsterDefinition& Row) { return FName(*Row.Id) == MonsterId; });
    int64 XP = 0;
    if (!Monster || Monster->RewardXP < 0 || (Monster->Tier == ELDDemoCampTier::Boss && Stage != 0)
        || !LDCampGrowth::RewardXP(Catalog.Get().Parameters, *Monster, Stage, XP))
    {
        return ELDGrowthReason::DataInvalid;
    }
    Out.XP = XP;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::EarnedPoints(const FLDDemoContentDefinitions& Content, uint8 Level, int64 XP, int64& Out)
{
    Out = 0;
    const FLDDemoContentParameters& P = Content.Parameters;
    const FLDDemoProgressionDefinition& Progression = Content.Progression;
    uint8 XPLevel = 0;
    if (const ELDGrowthReason Reason = LevelForXP(Progression, XP, XPLevel); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (XPLevel != Level || P.OpeningPoints < 0 || P.PointsPerLevel < 0 || P.MaxLevelPoints < 0 || P.MaxLevelPointsXP <= 0
        || P.MaxLevelPointsXPStep < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    int64 Earned = 0, Grants = 0, Extra = 0;
    if (!ProgressionCheckedMul(P.PointsPerLevel, int64(Level) - 1, Earned) || !ProgressionCheckedAdd(Earned, P.OpeningPoints, Earned))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    if (int32(Level) == Progression.MaxLevel)
    {
        // Phase 2D ladder: each overflow step past the top threshold grants MaxLevelPoints and costs MaxLevelPointsXPStep
        // more than the one before; XP keeps accumulating.
        Grants = OverflowGrants(P.MaxLevelPointsXP, P.MaxLevelPointsXPStep, XP - Progression.XPThresholds[Progression.MaxLevel - 1]);
        if (!ProgressionCheckedMul(P.MaxLevelPoints, Grants, Extra) || !ProgressionCheckedAdd(Earned, Extra, Earned))
        {
            return ELDGrowthReason::ArithmeticOverflow;
        }
    }
    Out = Earned;
    return ELDGrowthReason::None;
}

int64 LDProgression::CapEventPoints(int64 Before, int64 Raw, int64 Cap, int64 OverBp)
{
    if (Raw <= 0) { return 0; }
    Before = FMath::Max<int64>(0, Before);
    const auto Kept = [Cap, OverBp](int64 Total)
    {
        const int64 Over = FMath::Max<int64>(0, Total - FMath::Max<int64>(0, Cap));
        return Total - Over + Over / 10000 * OverBp + Over % 10000 * OverBp / 10000;
    };
    return FMath::Max<int64>(0, Kept(Before + Raw) - Kept(Before));
}

int64 LDProgression::OverflowStepStartXP(int64 FirstXP, int64 StepXP, int64 Grant)
{
    // Grant k (0-based) starts after k steps: k x First + k (k - 1) / 2 x Step, saturating at MAX_int64.
    if (Grant <= 0 || FirstXP <= 0 || StepXP < 0) { return 0; }
    const double Exact = double(Grant) * double(FirstXP) + double(Grant) * double(Grant - 1) / 2. * double(StepXP);
    if (Exact >= 9.e18) { return MAX_int64; }
    return Grant * FirstXP + Grant * (Grant - 1) / 2 * StepXP;
}

int64 LDProgression::OverflowGrants(int64 FirstXP, int64 StepXP, int64 OverflowXP)
{
    if (OverflowXP <= 0 || FirstXP <= 0 || StepXP < 0) { return 0; }
    if (StepXP == 0) { return OverflowXP / FirstXP; }
    // The largest k with OverflowStepStartXP(k) <= OverflowXP; the root bounds the search to a handful of steps.
    const double A = double(StepXP) / 2., B = double(FirstXP) - double(StepXP) / 2.;
    int64 Grants = FMath::Max<int64>(0, int64((-B + FMath::Sqrt(B * B + 4. * A * double(OverflowXP))) / (2. * A)) - 1);
    while (OverflowStepStartXP(FirstXP, StepXP, Grants + 1) <= OverflowXP) { ++Grants; }
    while (Grants > 0 && OverflowStepStartXP(FirstXP, StepXP, Grants) > OverflowXP) { --Grants; }
    return Grants;
}

ELDGrowthReason LDProgression::UnspentPoints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int64 XP,
    int64& Out)
{
    Out = 0;
    int64 Earned = 0, Spent = 0;
    if (const ELDGrowthReason Reason = EarnedPoints(Content, Build.Level, XP, Earned); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Build.StatPoints.Num() != Content.Stats.Num() || !Build.SpentPoints(Spent) || Build.AwardedPoints < 0
        || Build.ShopSpentPoints < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    // Spec §3.13: what the shop took stays spent.
    if (!ProgressionCheckedAdd(Spent, Build.ShopSpentPoints, Spent))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    // Awarded points and the card offer skips add to the earned ones.
    if (!ProgressionCheckedAdd(Earned, Build.AwardedPoints, Earned))
    {
        return ELDGrowthReason::ArithmeticOverflow;
    }
    // Points are only ever allocated out of the unspent ones, so a deficit is a broken authority record.
    if (Spent > Earned)
    {
        return ELDGrowthReason::AuthorityFault;
    }
    Out = Earned - Spent;
    return ELDGrowthReason::None;
}

FLDGrowthBuild LDProgression::StartBuild(const FLDDemoContentDefinitions& Content, uint8 InitialSlots)
{
    FLDGrowthBuild Build;
    Build.SlotCount = InitialSlots;
    Build.Level = 1;
    Build.StatPoints.Init(0, Content.Stats.Num());
    Build.Revision = 1;
    OpenSlots(Content, Build);
    return Build;
}

void LDProgression::NormalizeBuild(FLDGrowthBuild& Build)
{
    ProgressionSortBuild(Build);
}

ELDGrowthReason LDProgression::ValidateBuild(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    int64 Spent = 0;
    if (Content.Progression.ActiveSlots != 3 || Build.StatPoints.Num() != Content.Stats.Num() || !Build.SpentPoints(Spent)
        || Build.BoughtBuildCards < 0 || Build.BoughtBuildCards > Content.Parameters.Shop.SkillPointMaxPerMatch
        || Build.AwardedPoints < 0 || Build.ShopSpentPoints < 0
        || Build.Actives.Num() > Content.Progression.ActiveSlots)
    {
        return ELDGrowthReason::DataInvalid;
    }
    for (int32 Index = 0; Index < Build.Actives.Num(); ++Index)
    {
        const FLDLearnedActive& Active = Build.Actives[Index];
        const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id);
        if (Active.Slot >= UnlockedSlots(Content, Build) || !Ability || CraftedSlot(*Ability) != int32(Active.Slot)
            || (Index > 0 && Build.Actives[Index - 1].Slot >= Active.Slot)
            || Build.Actives.ContainsByPredicate([&Active](const FLDLearnedActive& Other) { return &Other != &Active && Other.Id == Active.Id; }))
        {
            return ELDGrowthReason::DataInvalid;
        }
    }
    // Spec §6.1: distinct serials below NextCardSerial in ascending order, known definitions, legal installs within capacity.
    for (int32 Index = 0; Index < Build.Cards.Num(); ++Index)
    {
        const FLDCardInstance& Card = Build.Cards[Index];
        if (Card.Serial == 0 || Card.Serial >= Build.NextCardSerial || (Index > 0 && Build.Cards[Index - 1].Serial >= Card.Serial)
            || !ProgressionFindCard(Content, Card.Id)
            || (Card.IsInstalled() && CardTargetReason(Content, Build, Card.Id, Card.Target) != ELDGrowthReason::None)
            || (!Card.IsInstalled() && !Card.Target.IsEmpty()))
        {
            return ELDGrowthReason::DataInvalid;
        }
    }
    if (InstalledCards(Content, Build) > CardCapacity(Content.Parameters, Build.Level))
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (Content.Build.HasInstallLimits())
    {
        int32 Cards[FLDBrawlBuild::BodySlot + 1] = {}, Amps[FLDBrawlBuild::BodySlot + 1] = {};
        for (const FLDCardInstance& Card : Build.Cards)
        {
            const FLDDemoAbilityDefinition* Host = Card.Target.Kind == ELDCardTargetKind::Skill ? ProgressionFindAbility(Content, Card.Target.Active) : nullptr;
            const int32 Slot = Card.Target.Kind == ELDCardTargetKind::Body ? FLDBrawlBuild::BodySlot : Host ? CraftedSlot(*Host) : INDEX_NONE;
            if (Slot < 0 || Slot > FLDBrawlBuild::BodySlot) { continue; }
            const int32 Cap = Content.Build.SlotCaps[Slot];
            Amps[Slot] += Slot != FLDBrawlBuild::BodySlot && Content.Build.AmpCards.Contains(Card.Id) ? 1 : 0;
            if ((++Cards[Slot] > Cap && Cap > 0) || (Content.Build.AmpsPerSkill > 0 && Amps[Slot] > Content.Build.AmpsPerSkill))
            {
                return ELDGrowthReason::DataInvalid;
            }
        }
    }
    // Every crafted skill stays legal.
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        if (!ProgressionCraftedLegal(Content, Build, Active.Id)) { return ELDGrowthReason::DataInvalid; }
    }
    return ELDGrowthReason::None;
}

bool LDProgression::IsRestWindow(const FBuildContext& Context)
{
    return Context.Stage == EMatchStage::Rest;
}

LDProgression::EMatchStage LDProgression::StageForPublic(ELDMatchPhase Phase, const FLDTimelineView& Timeline)
{
    switch (Phase)
    {
    case ELDMatchPhase::Rest: return LDMatchTimeline::IsRestBuildOpen(Timeline) ? EMatchStage::Rest : EMatchStage::RestLocked;
    case ELDMatchPhase::Development:
    case ELDMatchPhase::CaptureOpen: return Timeline.Stage == ELDMatchStage::FinalField ? EMatchStage::FinalField : EMatchStage::Live;
    default: return EMatchStage::Closed;
    }
}

LDProgression::EMatchStage LDProgression::StageForBrawl(uint8 BoardStage)
{
    return BoardStage == 1 ? EMatchStage::BrawlPick : EMatchStage::BrawlFight;
}

ELDGrowthReason LDProgression::LearnGate(const FBuildContext& Context)
{
    if (!LDGrowthWire::IsBuildLifePhase(Context.LifePhase))
    {
        return ELDGrowthReason::LifePhaseChanged;
    }
    if (Context.Stage == EMatchStage::Closed) { return ELDGrowthReason::PhaseClosed; }
    if (Context.Stage == EMatchStage::BrawlFight) { return ELDGrowthReason::BrawlFight; }
    // Only the three timed fields restrict a living contender's planning commands.
    return Context.Stage == EMatchStage::Live && Context.LifePhase == ELDLifePhase::Alive ? ELDGrowthReason::FieldBuild
        : ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::CommandGate(ELDBuildCommandKind Kind, const FBuildContext& Context)
{
    if (!LDGrowthWire::IsBuildLifePhase(Context.LifePhase))
    {
        return ELDGrowthReason::LifePhaseChanged;
    }
    // The fixed actives, their offers, blueprints and ranks are retired: a stale client's command gets that reason.
    if (LDGrowthWire::IsRetiredBuildKind(Kind)) { return ELDGrowthReason::CommandRetired; }
    switch (Kind)
    {
    case ELDBuildCommandKind::AllocatePoints:
    case ELDBuildCommandKind::Respec:
    case ELDBuildCommandKind::PickCard:
    case ELDBuildCommandKind::SkipCards:
    case ELDBuildCommandKind::RerollCards:
    case ELDBuildCommandKind::InstallCard:
    case ELDBuildCommandKind::UninstallCard:
    case ELDBuildCommandKind::ShopBuy:
    case ELDBuildCommandKind::ShopRefresh:
    case ELDBuildCommandKind::SetDelivery:
    case ELDBuildCommandKind::SetNonAttack:
    case ELDBuildCommandKind::SellCard:
    case ELDBuildCommandKind::TradeCards:
    case ELDBuildCommandKind::Undo:
        break;
    default:
        return ELDGrowthReason::InvalidRequest;
    }
    if (Context.Stage == EMatchStage::Closed)
    {
        return ELDGrowthReason::PhaseClosed;
    }
    // The pick window is the only time a brawl's build changes: every ball is fought with what was picked before it.
    if (Context.Stage == EMatchStage::BrawlFight) { return ELDGrowthReason::BrawlFight; }
    const bool bRest = IsRestWindow(Context);
    const bool bDead = Context.LifePhase == ELDLifePhase::Dead;
    switch (Kind)
    {
    // Cards and points change during an active match; resource and windup checks still run at commit.
    case ELDBuildCommandKind::AllocatePoints:
    case ELDBuildCommandKind::PickCard:
    case ELDBuildCommandKind::InstallCard:
    case ELDBuildCommandKind::UninstallCard:
        return ELDGrowthReason::None;
    // Full planning in a rest, a death wait, or the final field.
    case ELDBuildCommandKind::SetDelivery:
    case ELDBuildCommandKind::SetNonAttack:
    case ELDBuildCommandKind::SkipCards:
    case ELDBuildCommandKind::RerollCards:
    case ELDBuildCommandKind::SellCard:
    case ELDBuildCommandKind::TradeCards:
        return LearnGate(Context);
    // Shopping and respec require a living body in the rest planning window, but not in the final.
    case ELDBuildCommandKind::ShopBuy:
    case ELDBuildCommandKind::ShopRefresh:
    case ELDBuildCommandKind::Respec:
        if (Context.Stage == EMatchStage::FinalField) { return ELDGrowthReason::None; }
        return Context.Stage == EMatchStage::RestLocked ? ELDGrowthReason::BuildLocked
            : !bRest ? ELDGrowthReason::NotRestWindow : bDead ? ELDGrowthReason::Dead : ELDGrowthReason::None;
    // An undo keeps the gate of the command it reverts (ApplyUndo).
    case ELDBuildCommandKind::Undo:
        return ELDGrowthReason::None;
    default:
        return ELDGrowthReason::InvalidRequest;
    }
}

namespace
{
void ProgressionTransferOrReclaimAttachments(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build,
    FName OldActive, FName NewActive, TArray<uint16>& OutReclaimed)
{
    OutReclaimed.Reset();
    if (OldActive.IsNone() || NewActive.IsNone())
    {
        return;
    }
    const int32 InitialCount = Build.Cards.Num();
    for (int32 Index = 0; Index < InitialCount; ++Index)
    {
        FLDCardInstance& Card = Build.Cards[Index];
        // A body card naming the slot's skill (combo_cast) follows the slot to its new delivery.
        if (Card.Target.Kind == ELDCardTargetKind::Body && Card.Target.Active == OldActive) { Card.Target.Active = NewActive; }
        if (Card.Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active == OldActive)
        {
            FLDCardTarget Candidate = Card.Target;
            Candidate.Active = NewActive;
            if (LDProgression::CardTargetReason(Content, Build, Card.Id, Candidate) == ELDGrowthReason::None)
            {
                Card.Target = Candidate;
            }
            else
            {
                Card.Target = FLDCardTarget();
                OutReclaimed.Add(Card.Serial);
            }
        }
    }
}
}

namespace
{
// Spec §6.4: an offer skip pays stat points, awarded like the other award points.
ELDGrowthReason ProgressionAwardPoints(FLDGrowthBuild& Build, int64 Points)
{
    if (Points <= 0 || Build.AwardedPoints < 0) { return ELDGrowthReason::DataInvalid; }
    if (Build.AwardedPoints > MAX_int64 - Points) { return ELDGrowthReason::ArithmeticOverflow; }
    Build.AwardedPoints += Points;
    return ELDGrowthReason::None;
}
}

int32 LDProgression::CraftedSlot(const FLDDemoAbilityDefinition& Ability)
{
    switch (Ability.GetNativeId())
    {
    case ELDDemoAbilityId::CraftQGround: case ELDDemoAbilityId::CraftQDirectional:
    case ELDDemoAbilityId::CraftQTargeted: case ELDDemoAbilityId::CraftQSelf: return 0;
    case ELDDemoAbilityId::CraftWGround: case ELDDemoAbilityId::CraftWDirectional:
    case ELDDemoAbilityId::CraftWTargeted: case ELDDemoAbilityId::CraftWSelf: return 1;
    case ELDDemoAbilityId::CraftEGround: case ELDDemoAbilityId::CraftEDirectional:
    case ELDDemoAbilityId::CraftETargeted: case ELDDemoAbilityId::CraftESelf: return 2;
    default: return INDEX_NONE;
    }
}

FName LDProgression::CraftedRow(const FLDDemoContentDefinitions& Content, uint8 Slot, ELDDemoTargetMode Mode)
{
    for (const FLDDemoAbilityDefinition& Ability : Content.Abilities)
    {
        if (CraftedSlot(Ability) == int32(Slot) && Ability.Target.Mode == Mode) { return FName(*Ability.Id); }
    }
    return NAME_None;
}

FName LDProgression::DefaultDelivery(const FLDDemoContentDefinitions& Content, uint8 Slot)
{
    static constexpr ELDDemoTargetMode Defaults[] = {ELDDemoTargetMode::Unit, ELDDemoTargetMode::GroundPoint,
        ELDDemoTargetMode::DirectionProjectile};
    return Slot < UE_ARRAY_COUNT(Defaults) ? CraftedRow(Content, Slot, Defaults[Slot]) : NAME_None;
}

uint8 LDProgression::UnlockedSlots(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    return uint8(FMath::Clamp<int32>(Build.SlotCount, 1, FMath::Min<int32>(Content.Progression.ActiveSlots, 3)));
}

ELDGrowthReason LDProgression::OpenSlots(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build)
{
    for (uint8 Slot = 0; Slot < UnlockedSlots(Content, Build); ++Slot)
    {
        if (Build.ActiveInSlot(Slot) != INDEX_NONE) { continue; }
        const FName Default = DefaultDelivery(Content, Slot);
        if (Default.IsNone()) { return ELDGrowthReason::DataInvalid; }
        Build.Actives.Add({Default, Slot});
    }
    ProgressionSortBuild(Build);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyAllocation(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    int64 XP, const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Total = 0;
    for (const uint8 Count : PointCounts)
    {
        Total += Count;
    }
    if (PointCounts.Num() != Content.Stats.Num() || Total < 1)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::AllocatePoints, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, XP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Total > Unspent)
    {
        return ELDGrowthReason::NotEnoughPoints;
    }
    for (int32 Index = 0; Index < PointCounts.Num(); ++Index)
    {
        if (Out.StatPoints[Index] > MAX_int32 - int32(PointCounts[Index]))
        {
            Out = Current;
            return ELDGrowthReason::ArithmeticOverflow;
        }
        Out.StatPoints[Index] += PointCounts[Index];
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyRespec(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current, int64 XP,
    const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutRefunded)
{
    Out = Current;
    OutRefunded = 0;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, XP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::Respec, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    int64 Allocated = 0;
    if (!Current.SpentPoints(Allocated))
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (Allocated == 0)
    {
        return ELDGrowthReason::NothingToRespec;
    }
    if (PointCounts.IsEmpty())
    {
        for (int32& Count : Out.StatPoints)
        {
            Count = 0;
        }
        OutRefunded = Allocated;
        return ELDGrowthReason::None;
    }
    // Single points back: one count per stat in design order, none above what that stat holds, at least one in all.
    if (PointCounts.Num() != Out.StatPoints.Num())
    {
        return ELDGrowthReason::InvalidRequest;
    }
    int64 Refunded = 0;
    for (int32 Index = 0; Index < PointCounts.Num(); ++Index)
    {
        if (int32(PointCounts[Index]) > Current.StatPoints[Index])
        {
            Out = Current;
            return ELDGrowthReason::NothingToRespec;
        }
        Out.StatPoints[Index] -= PointCounts[Index];
        Refunded += PointCounts[Index];
    }
    if (Refunded == 0)
    {
        Out = Current;
        return ELDGrowthReason::InvalidRequest;
    }
    OutRefunded = Refunded;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplySetDelivery(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint8 Slot, FName Delivery, const FBuildContext& Context, FLDGrowthBuild& Out, FName& OutReplaced,
    TArray<uint16>& OutReclaimed)
{
    Out = Current;
    OutReplaced = NAME_None;
    OutReclaimed.Reset();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    const FLDDemoAbilityDefinition* Row = ProgressionFindAbility(Content, Delivery);
    if (!Row || CraftedSlot(*Row) != int32(Slot))
    {
        return ELDGrowthReason::InvalidOption;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SetDelivery, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    return SwapSlotDelivery(Content, Current, Slot, Delivery, Out, OutReplaced, OutReclaimed);
}

ELDGrowthReason LDProgression::SwapSlotDelivery(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint8 Slot, FName Delivery, FLDGrowthBuild& Out, FName& OutReplaced, TArray<uint16>& OutReclaimed)
{
    Out = Current;
    OutReplaced = NAME_None;
    OutReclaimed.Reset();
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    const FLDDemoAbilityDefinition* Row = ProgressionFindAbility(Content, Delivery);
    if (!Row || CraftedSlot(*Row) != int32(Slot))
    {
        return ELDGrowthReason::InvalidOption;
    }
    const int32 Index = Current.ActiveInSlot(Slot);
    if (Index == INDEX_NONE)
    {
        if (Slot >= UnlockedSlots(Content, Current)) { return ELDGrowthReason::SlotLocked; }
        Out.Actives.Add({Delivery, Slot});
        ProgressionSortBuild(Out);
        return ELDGrowthReason::None;
    }
    if (Current.Actives[Index].Id == Delivery)
    {
        return ELDGrowthReason::InvalidOption;
    }
    // The slot keeps its skill (and, in Combat, its cooldown family track); only the delivery changes. The cards the new
    // delivery can carry move over; the others go back to the library.
    OutReplaced = Current.Actives[Index].Id;
    Out.Actives[Index].Id = Delivery;
    ProgressionTransferOrReclaimAttachments(Content, Out, OutReplaced, Delivery, OutReclaimed);
    // A moved card that misses a term the new delivery's skill lacks (a locked skill's area without a creation under its
    // target) goes back, the newest first.
    ProgressionReclaimDependents(Content, Out, Delivery, &OutReclaimed);
    // Like an install, a move never leaves an illegal skill (ProgressionCraftedLegal; a cost past the bar is legal and folds
    // into cooldown): should one remain, the newest moved build cards go back to the library until it is legal, then the
    // newest other moved cards.
    TArray<int32> Moved;
    for (const bool bBuildPass : {false, true})
    {
        for (int32 CardIndex = 0; CardIndex < Out.Cards.Num(); ++CardIndex)
        {
            const FLDCardInstance& Card = Out.Cards[CardIndex];
            const FLDDemoCardDefinition* Definition = Card.Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active == Delivery
                ? ProgressionFindCard(Content, Card.Id) : nullptr;
            if (Definition && (Definition->Form == ELDCardForm::Build) == bBuildPass) { Moved.Add(CardIndex); }
        }
    }
    for (int32 Last = Moved.Num() - 1; Last >= 0 && !ProgressionCraftedLegal(Content, Out, Delivery); --Last)
    {
        FLDCardInstance& Card = Out.Cards[Moved[Last]];
        Card.Target = FLDCardTarget();
        OutReclaimed.Add(Card.Serial);
    }
    if (!ProgressionCraftedLegal(Content, Out, Delivery)) { return ELDGrowthReason::InvalidOption; }
    OutReclaimed.Sort();
    return ELDGrowthReason::None;
}

bool LDProgression::IsNonAttack(const FLDGrowthBuild& Build, FName Active)
{
    const FLDLearnedActive* Held = Active.IsNone() ? nullptr : Build.FindActive(Active);
    return Held && Held->bNonAttack;
}

ELDGrowthReason LDProgression::ApplySetNonAttack(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint8 Slot, bool bNonAttack, const FBuildContext& Context, FLDGrowthBuild& Out, TArray<uint16>& OutReclaimed)
{
    Out = Current;
    OutReclaimed.Reset();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot >= 3)
    {
        return ELDGrowthReason::InvalidRequest;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SetNonAttack, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const int32 Index = Current.ActiveInSlot(Slot);
    if (Index == INDEX_NONE)
    {
        return Slot >= UnlockedSlots(Content, Current) ? ELDGrowthReason::SlotLocked : ELDGrowthReason::InvalidOption;
    }
    if (Current.Actives[Index].bNonAttack == bNonAttack)
    {
        return ELDGrowthReason::InvalidOption;
    }
    const FName Active = Current.Actives[Index].Id;
    Out.Actives[Index].bNonAttack = bNonAttack;
    // To 非攻击: the cards that require the damage term go back, the newest first (the delivery change's rule).
    if (bNonAttack) { ProgressionReclaimDependents(Content, Out, Active, &OutReclaimed); }
    // Back to 攻击 nothing is reclaimed (a cost past the bar folds into cooldown, LDSkillCraft::FoldOverBar).
    if (!ProgressionCraftedLegal(Content, Out, Active))
    {
        Out = Current;
        OutReclaimed.Reset();
        return ELDGrowthReason::InvalidOption;
    }
    OutReclaimed.Sort();
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::InstallGate(const FBuildContext& Context)
{
    // Installing, moving and uninstalling share the active-match gate.
    return CommandGate(ELDBuildCommandKind::InstallCard, Context);
}

// ---- Cards (spec §6) ----

namespace
{
ELDCardTargetKind ProgressionFormTarget(ELDCardForm Form)
{
    switch (Form)
    {
    case ELDCardForm::Skill: case ELDCardForm::Build: return ELDCardTargetKind::Skill;
    case ELDCardForm::Dash: return ELDCardTargetKind::Dash;
    case ELDCardForm::Body: return ELDCardTargetKind::Body;
    default: return ELDCardTargetKind::None;
    }
}
}

int32 LDProgression::CardCapacity(const FLDDemoContentParameters& Parameters, uint8 Level)
{
    const FLDDemoCardParameters& Cards = Parameters.Cards;
    if (Cards.CapacityBase < 1 || Cards.LevelsPerSlot < 1 || Level < 1)
    {
        return 0;
    }
    return Cards.CapacityBase + (int32(Level) - 1) / Cards.LevelsPerSlot;
}

int32 LDProgression::InstalledCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    int32 Count = 0;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        Count += Card.IsInstalled() ? 1 : 0;
    }
    return Count;
}

uint32 LDProgression::BuildVocab(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build)
{
    uint32 Vocab = 0;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        const FLDDemoCardDefinition* Definition = Card.IsInstalled() ? ProgressionFindCard(Content, Card.Id) : nullptr;
        Vocab |= Definition ? Definition->VocabMask : 0u;
    }
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        if (const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id))
        {
            Vocab |= Ability->VocabMask;
        }
    }
    return Vocab;
}

namespace
{
// The place of Target under FLDBrawlBuild::SlotCaps: its crafted slot, the body, or none (the dash counts only in the workshop).
int32 ProgressionHostSlot(const FLDDemoContentDefinitions& Content, const FLDCardTarget& Target)
{
    if (Target.Kind == ELDCardTargetKind::Body) { return FLDBrawlBuild::BodySlot; }
    const FLDDemoAbilityDefinition* Host = Target.Kind == ELDCardTargetKind::Skill ? ProgressionFindAbility(Content, Target.Active) : nullptr;
    const int32 Slot = Host ? LDProgression::CraftedSlot(*Host) : INDEX_NONE;
    return Slot >= 0 && Slot < FLDBrawlBuild::BodySlot ? Slot : INDEX_NONE;
}

// The cards the place of Target holds, and the amplifiers among them.
void ProgressionHostLoad(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, const FLDCardTarget& Target, int32& OutCards,
    int32& OutAmps)
{
    OutCards = OutAmps = 0;
    for (const FLDCardInstance& Card : Build.Cards)
    {
        // A combo_cast body card names a skill, but it sits on the body.
        if (Card.Target.Kind != Target.Kind || (Target.Kind == ELDCardTargetKind::Skill && Card.Target.Active != Target.Active)) { continue; }
        ++OutCards;
        OutAmps += Content.Build.AmpCards.Contains(Card.Id) ? 1 : 0;
    }
}
}

LDProgression::FInstallCheck LDProgression::CheckInstall(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    FName Id, const FLDCardTarget& Target, uint16 Serial)
{
    FInstallCheck Out;
    const auto Refuse = [&Out](EInstallFit Fit, ELDGrowthReason Reason) { Out.Fit = Fit; Out.Reason = Reason; return Out; };
    FLDGrowthBuild Trial = Build;
    if (FLDCardInstance* Moved = Serial != 0 ? Trial.FindCard(Serial) : nullptr) { Moved->Target = FLDCardTarget(); }
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    const FLDDemoAbilityDefinition* Host = Target.Kind == ELDCardTargetKind::Skill ? ProgressionFindAbility(Content, Target.Active) : nullptr;
    if (const ELDGrowthReason Reason = CardTargetReason(Content, Trial, Id, Target); Reason != ELDGrowthReason::None)
    {
        const bool bDelivery = Definition && Host && Definition->Form == ELDCardForm::Build && !LDSkillCraft::Fits(Host->Target.Mode, *Definition);
        return Refuse(bDelivery ? EInstallFit::Delivery : EInstallFit::Target, Reason);
    }
    if (Host && Definition)
    {
        TArray<const FLDDemoCardDefinition*> Cards;
        TArray<ELDDemoElement> Elements;
        for (const FLDCardInstance& Card : Trial.Cards)
        {
            if (Card.Target.Kind != ELDCardTargetKind::Skill || Card.Target.Active != Target.Active) { continue; }
            const FLDDemoCardDefinition* Held = ProgressionFindCard(Content, Card.Id);
            if (!Held) { return Refuse(EInstallFit::Target, ELDGrowthReason::DataInvalid); }
            Cards.Add(Held);
            Elements.Add(Card.Target.Element);
        }
        Cards.Add(Definition);
        Elements.Add(Target.Element);
        int32 Offending = INDEX_NONE;
        const bool bNonAttack = IsNonAttack(Trial, Target.Active);
        if (!LDSkillCraft::Legal(Host->Target.Mode, Host->Values, Cards, Offending, bNonAttack))
        {
            const FLDDemoCardDefinition* Bad = Cards.IsValidIndex(Offending) ? Cards[Offending] : Definition;
            if (Offending != Cards.Num() - 1 && Cards.IsValidIndex(Offending)) { Out.Broken = FName(*Bad->Id); }
            Out.MissingTerms = LDSkillCraft::Missing(Host->Target.Mode, Host->Values, Cards, *Bad, bNonAttack);
            Out.bNeedsRam = (Out.MissingTerms & (1u << uint8(ELDSkillClause::SelfMove))) != 0 && LDSkillCraft::NeedsRam(*Bad);
            Out.bNoCost = Out.MissingTerms == 0 && LDSkillCraft::PaysWithCost(*Bad) && LDSkillCraft::CostsNothing(Host->Values, Cards);
            return Refuse(EInstallFit::MissingTerms, ELDGrowthReason::InvalidTarget);
        }
        // Product decision 2026-12: no cost ceiling, exclusive key or exclusion refuses a card that fits. The composed cost is
        // only reported (a part past the bar folds into cooldown, LDSkillCraft::FoldOverBar; the component copies of the
        // recipes the set completes pay no craft_cost momentum, LDSkillCraft::CardWaivers); a malformed set is data.
        TArray<bool> Waived;
        LDSkillCraft::CardWaivers(Content.Recipes, Host->Target.Mode, Cards, Elements, Waived);
        if (!LDSkillCraft::Castable(Host->Values, Cards, Content.Parameters.Momentum.MaxP2, Out.CostP2,
                bNonAttack ? Content.Parameters.NonAttack.CostBp : 10000, nullptr, Waived)
            || !LDSkillCraft::Composes(Host->Target.Mode, Host->Values, Cards))
        {
            return Refuse(EInstallFit::Target, ELDGrowthReason::DataInvalid);
        }
    }
    if (const int32 Slot = Content.Build.HasInstallLimits() ? ProgressionHostSlot(Content, Target) : INDEX_NONE; Slot != INDEX_NONE)
    {
        int32 Cards = 0, Amps = 0;
        ProgressionHostLoad(Content, Trial, Target, Cards, Amps);
        if (const int32 Cap = Content.Build.SlotCaps[Slot]; Cap > 0 && Cards >= Cap)
        {
            Out.Held = Cards;
            Out.Limit = Cap;
            return Refuse(EInstallFit::SlotFull, ELDGrowthReason::SlotFull);
        }
        if (const int32 Most = Content.Build.AmpsPerSkill;
            Most > 0 && Target.Kind == ELDCardTargetKind::Skill && Amps >= Most && Content.Build.AmpCards.Contains(Id))
        {
            Out.Held = Amps;
            Out.Limit = Most;
            return Refuse(EInstallFit::AmpFull, ELDGrowthReason::AmpFull);
        }
    }
    if (InstalledCards(Content, Trial) >= CardCapacity(Content.Parameters, Trial.Level))
    {
        return Refuse(EInstallFit::Full, ELDGrowthReason::WorkshopFull);
    }
    return Out;
}

ELDGrowthReason LDProgression::CardTargetReason(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
    const FLDCardTarget& Target)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    if (!Definition)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const bool bSkill = Target.Kind == ELDCardTargetKind::Skill;
    // A body card that releases one skill (combo_cast) names that learned skill.
    const bool bNamesSkill = bSkill || (Target.Kind == ELDCardTargetKind::Body && LDSkillCraft::PicksSkill(*Definition));
    const bool bElement = Definition->ChooseElements.IsEmpty() ? Target.Element == ELDDemoElement::None
        : Definition->ChooseElements.Contains(Target.Element);
    // An element build card may also sit on the body, where its element rides the holder's basics.
    const bool bPlace = Target.Kind == ProgressionFormTarget(Definition->Form)
        || (Target.Kind == ELDCardTargetKind::Body && LDSkillCraft::SitsOnBody(*Definition));
    if (!bPlace || bNamesSkill != !Target.Active.IsNone()
        || (bNamesSkill && !Build.FindActive(Target.Active)) || !bElement)
    {
        return ELDGrowthReason::InvalidTarget;
    }
    // Modular skill crafting: a build card sits on a crafted skill whose delivery can carry its payload.
    if (Definition->Form == ELDCardForm::Build && bSkill)
    {
        const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Target.Active);
        if (!Host) { return ELDGrowthReason::DataInvalid; }
        if (!LDSkillCraft::Fits(Host->Target.Mode, *Definition)) { return ELDGrowthReason::InvalidTarget; }
    }
    // Spec §7.2: K07/K10 fit hosts of some deliveries, K05/K11 a host that controls.
    if (bSkill && (Definition->HostHitTypes != 0 || Definition->bHostControl))
    {
        const FLDDemoAbilityDefinition* Host = ProgressionFindAbility(Content, Target.Active);
        if (!Host) { return ELDGrowthReason::DataInvalid; }
        const ELDDemoHitType HitType = Host->HitType;
        const FLDDemoAbilityValues& Values = Host->Values;
        if (Definition->HostHitTypes != 0 && (Definition->HostHitTypes & (1u << uint8(HitType))) == 0)
        {
            return ELDGrowthReason::InvalidTarget;
        }
        // A control the skill applies itself or carries inside another delivery (a wall stun, a final-wave root ...).
        const bool bControls = Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect) { return Effect.HasControl(); });
        if (Definition->bHostControl && !bControls) { return ELDGrowthReason::InvalidTarget; }
    }
    return ELDGrowthReason::None;
}

bool LDProgression::DefaultCardTarget(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
    FLDCardTarget& Out)
{
    Out = FLDCardTarget();
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    if (!Definition)
    {
        return false;
    }
    Out.Kind = ProgressionFormTarget(Definition->Form);
    Out.Element = Definition->ChooseElements.IsEmpty() ? ELDDemoElement::None : Definition->ChooseElements[0];
    if (Out.Kind == ELDCardTargetKind::Skill)
    {
        // The learned skill the card suits best: shared vocabulary with the skill's delivery counts double, shared vocabulary
        // with the build cards already on it once; on a tie the skill holding fewer build cards (an open W or E is not left
        // empty while Q fills up), then Q/W/E order.
        int32 Best = -1, BestLoad = MAX_int32;
        bool bBestRoom = false;
        for (const FLDLearnedActive& Active : Build.Actives)
        {
            const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id);
            const uint32 ActiveVocab = Ability ? Ability->VocabMask : 0u;
            uint32 HeldVocab = 0u;
            int32 Load = 0;
            for (const FLDCardInstance& Held : Build.Cards)
            {
                if (Held.Target.Kind != ELDCardTargetKind::Skill || Held.Target.Active != Active.Id) { continue; }
                if (const FLDDemoCardDefinition* HeldCard = ProgressionFindCard(Content, Held.Id)) { HeldVocab |= HeldCard->VocabMask; }
                ++Load;
            }
            const int32 Shared = 2 * FMath::CountBits64(uint64(ActiveVocab & Definition->VocabMask))
                + FMath::CountBits64(uint64(HeldVocab & Definition->VocabMask));
            // A build card only considers the crafted skills whose delivery carries it.
            FLDCardTarget Candidate = Out;
            Candidate.Active = Active.Id;
            if (Definition->Form == ELDCardForm::Build && CardTargetReason(Content, Build, Id, Candidate) != ELDGrowthReason::None) { continue; }
            // An element card the body also takes skips a skill it could not really go on (a term it misses there, say), so it
            // falls back to the body below.
            if (LDSkillCraft::SitsOnBody(*Definition))
            {
                const EInstallFit Fit = CheckInstall(Content, Build, Id, Candidate).Fit;
                if (Fit != EInstallFit::Fits && !IsRoomShort(Fit)) { continue; }
            }
            // Under a ruleset's limits a skill with room beats a full one, however well the full one suits.
            const EInstallFit Room = Content.Build.HasInstallLimits() ? CheckInstall(Content, Build, Id, Candidate).Fit : EInstallFit::Fits;
            const bool bRoom = Room != EInstallFit::SlotFull && Room != EInstallFit::AmpFull;
            if (Best >= 0 && bRoom != bBestRoom)
            {
                if (!bRoom) { continue; }
                Best = -1;
            }
            if (Shared > Best || (Shared == Best && Load < BestLoad))
            {
                bBestRoom = bRoom;
                Best = Shared;
                BestLoad = Load;
                Out.Active = Active.Id;
            }
        }
    }
    // A combo_cast body card releases Q unless the player names W or E.
    else if (LDSkillCraft::PicksSkill(*Definition) && !Build.Actives.IsEmpty()) { Out.Active = Build.Actives[0].Id; }
    // An element card no learned skill carries goes on the body.
    if (Out.Kind == ELDCardTargetKind::Skill && Out.Active.IsNone() && LDSkillCraft::SitsOnBody(*Definition))
    {
        Out.Kind = ELDCardTargetKind::Body;
    }
    if (CardTargetReason(Content, Build, Id, Out) != ELDGrowthReason::None)
    {
        Out = FLDCardTarget();
        return false;
    }
    return true;
}

int32 LDProgression::LevelUpCardOffers(const FLDDemoCardParameters& Cards, int32 Before, int32 After)
{
    const int32 Every = FMath::Max(1, Cards.OfferEveryLevels);
    return After > Before ? After / Every - Before / Every : 0;
}

TArray<ELDCardOfferSource> LDProgression::LevelUpOfferSources(const FLDDemoContentParameters& Parameters, int32 Before, int32 After)
{
    TArray<ELDCardOfferSource> Out;
    for (int32 Level = Before + 1; Level <= After; ++Level)
    {
        if (LevelUpCardOffers(Parameters.Cards, Level - 1, Level) > 0) { Out.Add(ELDCardOfferSource::LevelUp); }
    }
    return Out;
}

bool LDProgression::HasValidSkillHost(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Id);
    if (!Definition || (Definition->Form != ELDCardForm::Skill && Definition->Form != ELDCardForm::Build))
    {
        return true;
    }
    const ELDDemoElement Element = Definition->ChooseElements.IsEmpty() ? ELDDemoElement::None : Definition->ChooseElements[0];
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        FLDCardTarget Target;
        Target.Kind = ELDCardTargetKind::Skill;
        Target.Active = Active.Id;
        Target.Element = Element;
        // The install rule (CheckInstall) without the capacity, which a replace frees.
        const EInstallFit Fit = CheckInstall(Content, Build, Id, Target).Fit;
        if (Fit == EInstallFit::Fits || IsRoomShort(Fit))
        {
            return true;
        }
    }
    // An element build card also takes the body (LDSkillCraft::SitsOnBody).
    return LDSkillCraft::SitsOnBody(*Definition) && FitsBody(Content, Build, Id);
}

bool LDProgression::FitsBody(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id)
{
    FLDCardTarget Target;
    Target.Kind = ELDCardTargetKind::Body;
    const EInstallFit Fit = CheckInstall(Content, Build, Id, Target).Fit;
    return Fit == EInstallFit::Fits || IsRoomShort(Fit);
}

bool LDProgression::IsMechanismBuild(const FLDDemoCardDefinition& Card)
{
    // Phase 4 P4-A: the caster's own moves and the tactical guards and rebounds count too, so every stat holds some of the
    // rest mechanism offer's first slot.
    constexpr uint32 Mechanics = (1u << uint8(ELDSkillClause::Displace)) | (1u << uint8(ELDSkillClause::Creation))
        | (1u << uint8(ELDSkillClause::Element)) | (1u << uint8(ELDSkillClause::SelfGain)) | (1u << uint8(ELDSkillClause::SelfMove));
    if (Card.Form != ELDCardForm::Build) { return false; }
    return (LDSkillCraft::Clauses(ELDDemoTargetMode::Self, Card.Effects) & Mechanics) != 0
        || Card.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
        {
            const ELDDemoEffectOp Op = Effect.GetOp();
            return Op == ELDDemoEffectOp::GuardRebound || Op == ELDDemoEffectOp::ReflectStance
                || Op == ELDDemoEffectOp::ControlGuard || Op == ELDDemoEffectOp::PushRebound;
        });
}

int32 LDProgression::CardOfferSize(const FLDDemoContentParameters& Parameters, ELDCardOfferSource Source)
{
    switch (Source)
    {
    case ELDCardOfferSource::Bounty:
    case ELDCardOfferSource::LeaderBounty: return int32(Parameters.BountyCardOffer);
    case ELDCardOfferSource::BossBuildCard: return 5;
    // BRAWL.LoserOfferSize (checked equal to this when the brawl rules load).
    case ELDCardOfferSource::BrawlLoser: return Parameters.Cards.OfferSize + 1;
    default: return Parameters.Cards.OfferSize;
    }
}

int64 LDProgression::CardDrawWeight(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDDemoCardDefinition& Card, uint32 Vocab, int64 VocabWeightBp)
{
    if (!HasValidSkillHost(Content, Build, FName(*Card.Id)))
    {
        return 0;
    }
    const int64 EffectiveBp = VocabWeightBp >= 10000 ? VocabWeightBp : FMath::Max<int64>(1, VocabWeightBp) * 10000;
    const int32 Shared = FMath::CountBits(Card.VocabMask & Vocab);
    const int64 FactorBp = EffectiveBp <= 10000 ? 10000 : Shared >= 2 ? (EffectiveBp * 3) / 2 : Shared == 1 ? EffectiveBp : 10000;
    return FactorBp;
}

namespace
{
// The cards a draw takes: passive and build cards, only build cards, or only element build cards (each with a host, as every
// draw requires). The retired skill, dash and medal forms are never drawn.
enum class EProgressionDrawPool : uint8 { Any, Build, ElementBuild, MechanismBuild };

bool ProgressionInPool(const FLDDemoCardDefinition& Card, EProgressionDrawPool Pool)
{
    switch (Pool)
    {
    case EProgressionDrawPool::Any: return Card.Form == ELDCardForm::Body || Card.Form == ELDCardForm::Build;
    case EProgressionDrawPool::Build: return Card.Form == ELDCardForm::Build;
    case EProgressionDrawPool::ElementBuild: return Card.Form == ELDCardForm::Build && Card.Type == ELDCardType::Element;
    case EProgressionDrawPool::MechanismBuild: return LDProgression::IsMechanismBuild(Card);
    }
    return false;
}

// One card a draw may offer and its weight in the first slot, the second and every later one.
struct FProgressionOfferCandidate
{
    FName Id;
    int64 Weights[3] = {0, 0, 0};
};

// What one learned skill provides now: the clauses of its blank and installed cards (LDSkillCraft::Provided) and their
// vocabulary.
struct FProgressionHostTerms
{
    FName Active;
    uint16 Provided = 0;
    uint32 Vocab = 0;
};

// The cards of Kind a draw for Build may offer, none of Taken, with their slot weights (spec §4.4). Only a build card a
// learned skill takes (LDProgression::CheckInstall, the capacity aside) is a candidate. The first slot weighs synergy: for a
// build card the most clauses (required or produced) and vocabulary keys it shares with what one learned skill that takes it
// already provides, for a passive the vocabulary keys it shares with the build. The second weighs novelty: for a build card
// the clauses no learned skill provides yet and the vocabulary keys the build lacks that it adds, for a passive those keys.
// Each point adds CARDS.OfferScoreWeight to a base of 10000, so every card may take every slot. Later slots weigh the shared
// vocabulary (CardDrawWeight). The Rerolls-th reroll of one offer keeps only (RerollWeightFade - Rerolls) / RerollWeightFade
// of every bonus over 10000, none from the RerollWeightFade-th on.
ELDGrowthReason ProgressionOfferCandidates(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    EProgressionDrawPool Kind, uint32 Rerolls, const TArray<FName>& Taken, TArray<FProgressionOfferCandidate>& Out)
{
    Out.Reset();
    const FLDDemoCardParameters& Parameters = Content.Parameters.Cards;
    if (Parameters.VocabWeightBp < 10000 || Parameters.OfferScoreWeightBp < 0 || Parameters.RerollWeightFade < 1)
    {
        return ELDGrowthReason::DataInvalid;
    }
    const int64 FadeDen = Parameters.RerollWeightFade;
    const int64 FadeNum = FMath::Max<int64>(0, FadeDen - int64(Rerolls));
    const auto Faded = [FadeNum, FadeDen](int64 BonusBp) { return 10000 + BonusBp * FadeNum / FadeDen; };
    const uint32 Vocab = LDProgression::BuildVocab(Content, Build);
    TArray<FProgressionHostTerms> Hosts;
    uint16 AllProvided = 0;
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        const FLDDemoAbilityDefinition* Ability = ProgressionFindAbility(Content, Active.Id);
        if (!Ability) { continue; }
        FProgressionHostTerms& Host = Hosts.AddDefaulted_GetRef();
        Host.Active = Active.Id;
        Host.Vocab = Ability->VocabMask;
        TArray<const FLDDemoCardDefinition*> Installed;
        for (const FLDCardInstance& Card : Build.Cards)
        {
            if (Card.Target.Kind != ELDCardTargetKind::Skill || Card.Target.Active != Active.Id) { continue; }
            if (const FLDDemoCardDefinition* Held = ProgressionFindCard(Content, Card.Id))
            {
                Installed.Add(Held);
                Host.Vocab |= Held->VocabMask;
            }
        }
        Host.Provided = LDSkillCraft::Provided(Ability->Target.Mode, Ability->Values, Installed, Active.bNonAttack);
        AllProvided |= Host.Provided;
    }
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        if (!ProgressionInPool(Card, Kind)) { continue; }
        const FName Id(*Card.Id);
        if (Taken.Contains(Id) || Content.Build.BannedCards.Contains(Id)) { continue; }
        int64 Synergy = 0, Explore = 0;
        if (Card.Form == ELDCardForm::Build)
        {
            // The card's own clauses (a flight host's Projectile is the host's, not the card's).
            const uint32 Produces = LDSkillCraft::Clauses(ELDDemoTargetMode::Self, Card.Effects);
            bool bHosted = false;
            for (const FProgressionHostTerms& Host : Hosts)
            {
                FLDCardTarget Target;
                Target.Kind = ELDCardTargetKind::Skill;
                Target.Active = Host.Active;
                Target.Element = Card.ChooseElements.IsEmpty() ? ELDDemoElement::None : Card.ChooseElements[0];
                // HasValidSkillHost's rule: a full workshop still takes it by a replace.
                const LDProgression::EInstallFit Fit = LDProgression::CheckInstall(Content, Build, Id, Target).Fit;
                if (Fit != LDProgression::EInstallFit::Fits && !LDProgression::IsRoomShort(Fit)) { continue; }
                bHosted = true;
                Synergy = FMath::Max<int64>(Synergy,
                    FMath::CountBits((uint32(Card.RequiresMask) | Produces) & Host.Provided) + FMath::CountBits(Card.VocabMask & Host.Vocab));
            }
            if (!bHosted && !(LDSkillCraft::SitsOnBody(Card) && LDProgression::FitsBody(Content, Build, Id))) { continue; }
            if (!bHosted) { Synergy = FMath::CountBits(Card.VocabMask & Vocab); }
            Explore = FMath::CountBits(Produces & ~uint32(AllProvided)) + FMath::CountBits(Card.VocabMask & ~Vocab);
        }
        else
        {
            if (!LDProgression::HasValidSkillHost(Content, Build, Id)) { continue; }
            Synergy = FMath::CountBits(Card.VocabMask & Vocab);
            Explore = FMath::CountBits(Card.VocabMask & ~Vocab);
        }
        const int32 Shared = FMath::CountBits(Card.VocabMask & Vocab);
        const int64 FactorBp = Parameters.VocabWeightBp <= 10000 ? 10000
            : Shared >= 2 ? (Parameters.VocabWeightBp * 3) / 2 : Shared == 1 ? Parameters.VocabWeightBp : 10000;
        FProgressionOfferCandidate& Entry = Out.AddDefaulted_GetRef();
        Entry.Id = Id;
        Entry.Weights[0] = Faded(Parameters.OfferScoreWeightBp * Synergy);
        Entry.Weights[1] = Faded(Parameters.OfferScoreWeightBp * Explore);
        Entry.Weights[2] = Faded(FactorBp - 10000);
        if (!Content.Build.Families.IsEmpty() && LDProgression::CompletesRecipe(Content, Build, Id))
        {
            for (int64& Weight : Entry.Weights) { Weight *= 2; }
        }
    }
    return ELDGrowthReason::None;
}

// Offer slots, each a weighted draw without replacement from one seeded stream (ProgressionOfferCandidates). Draws onto Out,
// never a card already in it, slot Out.Num() first, until it holds Size or the pool runs out.
ELDGrowthReason ProgressionDrawCardsWeighted(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Size,
    uint32 Rerolls, uint64& State, TArray<FName>& Out, EProgressionDrawPool Kind, const TArray<FName>* Only = nullptr)
{
    if (Size < 1)
    {
        return ELDGrowthReason::DataInvalid;
    }
    TArray<FProgressionOfferCandidate> Pool;
    if (const ELDGrowthReason Reason = ProgressionOfferCandidates(Content, Build, Kind, Rerolls, Out, Pool); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Only) { Pool.RemoveAll([Only](const FProgressionOfferCandidate& Entry) { return !Only->Contains(Entry.Id); }); }
    while (Out.Num() < Size && !Pool.IsEmpty())
    {
        const int32 Slot = FMath::Min(Out.Num(), 2);
        int64 Total = 0;
        for (const FProgressionOfferCandidate& Entry : Pool) { Total += Entry.Weights[Slot]; }
        int64 Roll = int64(ProgressionSplitMix64(State) % uint64(Total));
        int32 Index = 0;
        for (; Roll >= Pool[Index].Weights[Slot]; ++Index) { Roll -= Pool[Index].Weights[Slot]; }
        Out.Add(Pool[Index].Id);
        Pool.RemoveAt(Index);
    }
    return ELDGrowthReason::None;
}
}

ELDGrowthReason LDProgression::CardOfferWeights(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Slot,
    uint32 Rerolls, TMap<FName, int64>& Out)
{
    Out.Reset();
    if (Slot < 0)
    {
        return ELDGrowthReason::DataInvalid;
    }
    TArray<FProgressionOfferCandidate> Pool;
    if (const ELDGrowthReason Reason = ProgressionOfferCandidates(Content, Build, EProgressionDrawPool::Any, Rerolls, {}, Pool);
        Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    for (const FProgressionOfferCandidate& Entry : Pool) { Out.Add(Entry.Id, Entry.Weights[FMath::Min(Slot, 2)]); }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::DrawCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Size,
    uint64 Seed, uint32 Rerolls, TArray<FName>& Out)
{
    Out.Reset();
    uint64 State = Seed;
    return ProgressionDrawCardsWeighted(Content, Build, Size, Rerolls, State, Out, EProgressionDrawPool::Any);
}

ELDGrowthReason LDProgression::DrawCardOfferForSource(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    ELDCardOfferSource Source, uint64 Seed, uint32 Rerolls, TArray<FName>& Out, FName Family)
{
    Out.Reset();
    uint64 State = Seed;
    const int32 Size = CardOfferSize(Content.Parameters, Source);
    if (Source == ELDCardOfferSource::BrawlFamily)
    {
        // Three different families, each shown by its core card.
        TArray<FName> Cores;
        for (const FLDBrawlFamily& Each : Content.Build.Families) { Cores.Add(Each.Core); }
        while (Out.Num() < Size && !Cores.IsEmpty())
        {
            const int32 Index = int32(ProgressionSplitMix64(State) % uint64(Cores.Num()));
            Out.Add(Cores[Index]);
            Cores.RemoveAt(Index);
        }
        return Out.IsEmpty() ? ELDGrowthReason::DataInvalid : ELDGrowthReason::None;
    }
    if (Source == ELDCardOfferSource::Brawl || Source == ELDCardOfferSource::BrawlLoser)
    {
        // The first card comes from the picker's own family at BRAWL.FamilyBias (from the whole pool when none of it fits).
        const FLDBrawlFamily* Own = Content.Build.Family(Family);
        if (Own && int64(ProgressionSplitMix64(State) % 10000) < Content.Build.FamilyBiasBp)
        {
            if (const ELDGrowthReason Reason = ProgressionDrawCardsWeighted(Content, Build, 1, Rerolls, State, Out,
                EProgressionDrawPool::Any, &Own->Cards); Reason != ELDGrowthReason::None)
            {
                return Reason;
            }
        }
        return ProgressionDrawCardsWeighted(Content, Build, Size, Rerolls, State, Out, EProgressionDrawPool::Any);
    }
    if (Source == ELDCardOfferSource::ElementCard || Source == ELDCardOfferSource::RestMechanism)
    {
        // One card of the narrow pool in the synergy slot, the rest any build card.
        const EProgressionDrawPool Narrow = Source == ELDCardOfferSource::ElementCard
            ? EProgressionDrawPool::ElementBuild : EProgressionDrawPool::MechanismBuild;
        if (const ELDGrowthReason Reason = ProgressionDrawCardsWeighted(Content, Build, 1, Rerolls, State, Out, Narrow);
            Reason != ELDGrowthReason::None || !Out.IsEmpty())
        {
            return Reason != ELDGrowthReason::None ? Reason
                : ProgressionDrawCardsWeighted(Content, Build, Size, Rerolls, State, Out, EProgressionDrawPool::Build);
        }
    }
    if (Source == ELDCardOfferSource::BuildCard || Source == ELDCardOfferSource::BossBuildCard
        || Source == ELDCardOfferSource::ElementCard || Source == ELDCardOfferSource::Rest
        || Source == ELDCardOfferSource::RestMechanism)
    {
        // Fewer options when fewer build cards have a host; with none, the ordinary draw, so an offer is never empty.
        if (const ELDGrowthReason Reason = ProgressionDrawCardsWeighted(Content, Build, Size, Rerolls, State, Out,
            EProgressionDrawPool::Build); Reason != ELDGrowthReason::None || !Out.IsEmpty())
        {
            return Reason;
        }
    }
    return ProgressionDrawCardsWeighted(Content, Build, Size, Rerolls, State, Out, EProgressionDrawPool::Any);
}

ELDCardOfferSource LDProgression::OpeningSource(const FLDDemoContentDefinitions& Content)
{
    return Content.Build.Families.IsEmpty() ? ELDCardOfferSource::Opening : ELDCardOfferSource::BrawlFamily;
}

bool LDProgression::CompletesRecipe(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Card)
{
    const FLDDemoCardDefinition* Definition = ProgressionFindCard(Content, Card);
    if (!Definition) { return false; }
    TArray<ELDDemoElement> Choices = Definition->ChooseElements;
    if (Choices.IsEmpty()) { Choices.Add(ELDDemoElement::None); }
    const auto Missing = [](const FLDDemoRecipeDefinition& Recipe, TConstArrayView<FName> Held, TConstArrayView<ELDDemoElement> Elements)
    {
        int32 Out = 0;
        for (const FLDDemoRecipeCard& Need : Recipe.Cards)
        {
            int32 Copies = 0;
            for (int32 Index = 0; Index < Held.Num(); ++Index)
            {
                Copies += Held[Index] == Need.Card && (Need.Element == ELDDemoElement::None || Need.Element == Elements[Index]) ? 1 : 0;
            }
            Out += FMath::Max(0, Need.Copies - Copies);
        }
        return Out;
    };
    // The body's place first (Host null), then each learned skill.
    for (int32 Place = -1; Place < Build.Actives.Num(); ++Place)
    {
        const FName Active = Place < 0 ? NAME_None : Build.Actives[Place].Id;
        const FLDDemoAbilityDefinition* Host = Place < 0 ? nullptr : ProgressionFindAbility(Content, Active);
        if (Place >= 0 && !Host) { continue; }
        TArray<FName> Held;
        TArray<ELDDemoElement> Elements;
        for (const FLDCardInstance& Each : Build.Cards)
        {
            const bool bHere = Host ? Each.Target.Kind == ELDCardTargetKind::Skill && Each.Target.Active == Active
                : Each.Target.Kind == ELDCardTargetKind::Body;
            if (bHere) { Held.Add(Each.Id); Elements.Add(Each.Target.Element); }
        }
        if (Held.IsEmpty()) { continue; }
        for (const FLDDemoRecipeDefinition& Recipe : Content.Recipes)
        {
            if (Recipe.bBody != (Host == nullptr) || (Host && !Recipe.bAnyDelivery && Recipe.Delivery != Host->Target.Mode)
                || !Recipe.Cards.ContainsByPredicate([Card](const FLDDemoRecipeCard& Need) { return Need.Card == Card; })
                || Missing(Recipe, Held, Elements) != 1)
            {
                continue;
            }
            for (const ELDDemoElement Element : Choices)
            {
                FLDCardTarget Target;
                Target.Kind = Host ? ELDCardTargetKind::Skill : ELDCardTargetKind::Body;
                Target.Active = Active;
                Target.Element = Element;
                const EInstallFit Fit = CheckInstall(Content, Build, Card, Target).Fit;
                if (Fit != EInstallFit::Fits && Fit != EInstallFit::Full) { continue; }
                Held.Add(Card);
                Elements.Add(Element);
                const bool bDone = Missing(Recipe, Held, Elements) == 0;
                Held.Pop();
                Elements.Pop();
                if (bDone) { return true; }
            }
        }
    }
    return false;
}

ELDGrowthReason LDProgression::TakeBrawlFamily(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDBrawlFamily& Family, uint16 OfferOrdinal, FLDGrowthBuild& Out, FLDProgressionState& Progression, uint16& OutSerial,
    bool& bOutInstalled)
{
    Out = Current;
    OutSerial = 0;
    bOutInstalled = false;
    for (int32 Slot = 0; Slot < Family.Skills.Num(); ++Slot)
    {
        const int32 Held = Out.ActiveInSlot(uint8(Slot));
        if (Held != INDEX_NONE && Out.Actives[Held].Id == Family.Skills[Slot]) { continue; }
        FLDGrowthBuild Swapped;
        FName Replaced;
        TArray<uint16> Reclaimed;
        if (const ELDGrowthReason Reason = SwapSlotDelivery(Content, Out, uint8(Slot), Family.Skills[Slot], Swapped, Replaced, Reclaimed);
            Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        Out = MoveTemp(Swapped);
    }
    FLDCardTarget Target;
    const bool bPlace = DefaultCardTarget(Content, Out, Family.Core, Target)
        && CheckInstall(Content, Out, Family.Core, Target).Reason == ELDGrowthReason::None;
    if (const ELDGrowthReason Reason = ReceiveCard(Content, Out, Family.Core, OfferOrdinal, OutSerial); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (bPlace)
    {
        Out.FindCard(OutSerial)->Target = Target;
        bOutInstalled = true;
    }
    Progression.Family = Family.Id;
    return ValidateBuild(Content, Out);
}

ELDGrowthReason LDProgression::StartBrawlFamily(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, FName Family, FLDGrowthBuild& Out, FLDProgressionState& OutProgression)
{
    Out = Current;
    OutProgression = Progression;
    const FLDBrawlFamily* Row = Content.Build.Family(Family);
    if (!Row) { return ELDGrowthReason::InvalidOption; }
    if (Progression.CardQueue.IsEmpty() || Progression.CardQueue[0] != ELDCardOfferSource::BrawlFamily) { return ELDGrowthReason::NoCardOffer; }
    const uint16 Ordinal = uint16(Progression.CardOffersEarned - (Progression.CardQueue.Num() - 1));
    uint16 Serial = 0;
    bool bInstalled = false;
    if (const ELDGrowthReason Reason = TakeBrawlFamily(Content, Current, *Row, Ordinal, Out, OutProgression, Serial, bInstalled);
        Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    // The head may not be drawn yet; the queue entry is what counts.
    if (OutProgression.CardOffer.IsSet())
    {
        const FGuid Head = OutProgression.CardOffer->OfferId;
        ProgressionResolveCardOffer(OutProgression, Head);
    }
    else { OutProgression.CardQueue.RemoveAt(0); }
    return ELDGrowthReason::None;
}

uint64 LDProgression::CardOfferSeed(const FGuid& MatchSecret, const FGuid& Contender, uint16 Ordinal, uint32 Reroll)
{
    // A tag no other draw uses keeps the card offers apart from the active offers of the same number.
    uint32 Words[11] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, uint32(Ordinal), Reroll, 0x43415244u};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

ELDGrowthReason LDProgression::QueueCardOffers(FLDProgressionState& Progression, ELDCardOfferSource Source, int32 Count,
    uint16& OutFirst, uint16& OutLast)
{
    OutFirst = 1;
    OutLast = 0;
    if (Count < 0 || Source == ELDCardOfferSource::None)
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (int32(Progression.CardOffersEarned) + Count > int32(MAX_uint16))
    {
        return ELDGrowthReason::CapacityExceeded;
    }
    if (Count == 0)
    {
        return ELDGrowthReason::None;
    }
    OutFirst = Progression.CardOffersEarned + 1;
    Progression.CardOffersEarned += uint16(Count);
    OutLast = Progression.CardOffersEarned;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        Progression.CardQueue.Add(Source);
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::RefreshCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool& bOutDrawn)
{
    bOutDrawn = false;
    if (!Progression.CardOffer.IsSet() && !Progression.BankedOffers.IsEmpty())
    {
        Progression.CardOffer = MoveTemp(Progression.BankedOffers[0]);
        Progression.BankedOffers.RemoveAt(0);
    }
    // Queue entry Index takes its ordinal when it is drawn: the entries not drawn yet are the queue's tail, the newest last.
    const auto Draw = [&](int32 Index, FLDCardOfferState& Offer)
    {
        Offer.Ordinal = uint16(Progression.CardOffersEarned - (Progression.CardQueue.Num() - 1 - Index));
        Offer.Source = Progression.CardQueue[Index];
        Offer.Level = Build.Level;
        if (const ELDGrowthReason Reason = DrawCardOfferForSource(Content, Build, Offer.Source,
            CardOfferSeed(MatchSecret, Contender, Offer.Ordinal, 0), 0, Offer.Options, Progression.Family); Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        Offer.OfferId = FGuid::NewGuid();
        Offer.Revision = ++Progression.LastCardOfferRevision;
        bOutDrawn = true;
        return ELDGrowthReason::None;
    };
    if (!Progression.CardOffer.IsSet() && !Progression.CardQueue.IsEmpty())
    {
        FLDCardOfferState Offer;
        if (const ELDGrowthReason Reason = Draw(0, Offer); Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        Progression.CardOffer = MoveTemp(Offer);
    }
    // The offers behind an open family choice wait for it: they draw from the family taken.
    while (Progression.CardOffer.IsSet() && Progression.CardOffer->Source != ELDCardOfferSource::BrawlFamily
        && Progression.BankedOffers.Num() + 1 < Progression.CardQueue.Num())
    {
        FLDCardOfferState Offer;
        if (const ELDGrowthReason Reason = Draw(Progression.BankedOffers.Num() + 1, Offer); Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        Progression.BankedOffers.Add(MoveTemp(Offer));
    }
    return ELDGrowthReason::None;
}

const FLDCardOfferState* LDProgression::FindCardOffer(const FLDProgressionState& Progression, const FGuid& OfferId)
{
    if (!OfferId.IsValid())
    {
        return nullptr;
    }
    if (Progression.CardOffer.IsSet() && Progression.CardOffer->OfferId == OfferId)
    {
        return &Progression.CardOffer.GetValue();
    }
    return Progression.BankedOffers.FindByPredicate([&OfferId](const FLDCardOfferState& Offer) { return Offer.OfferId == OfferId; });
}

int32 LDProgression::CardRerollsLeft(const FLDProgressionState& Progression)
{
    return FMath::Max(0, Progression.CardRerollsGranted - Progression.CardRerollsUsed);
}

ELDGrowthReason LDProgression::ReceiveCard(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build, FName Id,
    uint16 OfferOrdinal, uint16& OutSerial)
{
    OutSerial = 0;
    if (!ProgressionFindCard(Content, Id))
    {
        return ELDGrowthReason::DataInvalid;
    }
    if (Build.NextCardSerial == MAX_uint16)
    {
        return ELDGrowthReason::CapacityExceeded;
    }
    FLDCardInstance& Card = Build.Cards.AddDefaulted_GetRef();
    Card.Serial = Build.NextCardSerial++;
    Card.Id = Id;
    Card.OfferOrdinal = OfferOrdinal;
    OutSerial = Card.Serial;
    ProgressionSortBuild(Build);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyPickCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, const FGuid& OfferId, FName Option, bool bInstallIfPossible, const FLDCardTarget& Target,
    const FBuildContext& Context, FLDGrowthBuild& Out, FLDProgressionState& OutProgression, FCardPickOutcome& Outcome)
{
    Out = Current;
    OutProgression = Progression;
    Outcome = FCardPickOutcome();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::PickCard, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardOfferState* Offer = FindCardOffer(Progression, OfferId);
    if (!Offer)
    {
        return ELDGrowthReason::NoCardOffer;
    }
    if (!Offer->Options.Contains(Option))
    {
        return ELDGrowthReason::NotInOffer;
    }
    if (Offer->Source == ELDCardOfferSource::BrawlFamily)
    {
        // The core card always goes on its default place among the family's own skills: a Target named one of the old ones.
        const FLDBrawlFamily* Family = Content.Build.FamilyOfCore(Option);
        if (!Family) { return ELDGrowthReason::DataInvalid; }
        if (const ELDGrowthReason Reason = TakeBrawlFamily(Content, Current, *Family, Offer->Ordinal, Out, OutProgression, Outcome.Serial,
            Outcome.bInstalled); Reason != ELDGrowthReason::None)
        {
            Out = Current;
            OutProgression = Progression;
            return Reason;
        }
        ProgressionResolveCardOffer(OutProgression, OfferId);
        return ELDGrowthReason::None;
    }
    if (const ELDGrowthReason Reason = ReceiveCard(Content, Out, Option, Offer->Ordinal, Outcome.Serial); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    ProgressionResolveCardOffer(OutProgression, OfferId);
    if (bInstallIfPossible)
    {
        FLDGrowthBuild Installed;
        Outcome.StoredReason = ApplyInstallCard(Content, Out, Outcome.Serial, Target, Context, Installed);
        if (Outcome.StoredReason == ELDGrowthReason::None)
        {
            Out = MoveTemp(Installed);
            Outcome.bInstalled = true;
        }
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplySkipCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDProgressionState& Progression, const FGuid& OfferId, const FBuildContext& Context, FLDGrowthBuild& OutBuild,
    FLDProgressionState& OutProgression)
{
    OutBuild = Build;
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SkipCards, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardOfferState* Skipped = FindCardOffer(Progression, OfferId);
    if (!Skipped)
    {
        return ELDGrowthReason::NoCardOffer;
    }
    if (Skipped->Source == ELDCardOfferSource::BrawlFamily) { return ELDGrowthReason::InvalidOption; }
    // Spec §6.4: a skipped offer pays CARDS.SkipPoints stat points.
    if (const ELDGrowthReason Reason = ProgressionAwardPoints(OutBuild, Content.Parameters.Cards.SkipPoints); Reason != ELDGrowthReason::None)
    {
        OutBuild = Build;
        return Reason;
    }
    ProgressionResolveCardOffer(OutProgression, OfferId);
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyRerollCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDProgressionState& Progression, const FGuid& OfferId, const FGuid& MatchSecret, const FGuid& Contender,
    const FBuildContext& Context, FLDProgressionState& OutProgression)
{
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::RerollCards, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardOfferState* Offer = FindCardOffer(Progression, OfferId);
    if (!Offer)
    {
        return ELDGrowthReason::NoCardOffer;
    }
    if (CardRerollsLeft(Progression) < 1)
    {
        return ELDGrowthReason::NoReroll;
    }
    FLDCardOfferState Redrawn = *Offer;
    ++Redrawn.Rerolls;
    if (const ELDGrowthReason Reason = DrawCardOfferForSource(Content, Build, Offer->Source,
        CardOfferSeed(MatchSecret, Contender, Offer->Ordinal, Redrawn.Rerolls), Redrawn.Rerolls, Redrawn.Options, Progression.Family);
        Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    Redrawn.OfferId = FGuid::NewGuid();
    Redrawn.Revision = ++OutProgression.LastCardOfferRevision;
    // The redrawn offer keeps its place: the head or its banked slot.
    if (OutProgression.CardOffer.IsSet() && OutProgression.CardOffer->OfferId == OfferId)
    {
        OutProgression.CardOffer = MoveTemp(Redrawn);
    }
    else if (FLDCardOfferState* Banked = OutProgression.BankedOffers.FindByPredicate([&OfferId](const FLDCardOfferState& Each) { return Each.OfferId == OfferId; }))
    {
        *Banked = MoveTemp(Redrawn);
    }
    ++OutProgression.CardRerollsUsed;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyInstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint16 Serial, const FLDCardTarget& Target, const FBuildContext& Context, FLDGrowthBuild& Out, uint16 Replacing,
    TArray<uint16>* OutUninstalled)
{
    Out = Current;
    if (OutUninstalled) { OutUninstalled->Reset(); }
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = InstallGate(Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDCardInstance* Card = Current.FindCard(Serial);
    if (!Card)
    {
        return ELDGrowthReason::NotOwned;
    }
    // An installed card named again moves to Target in this one commit (never with a replacement); its old host keeps only the
    // cards still legal without it.
    const FLDCardTarget From = Card->Target;
    if (Card->IsInstalled())
    {
        if (Replacing != 0 || From == Target) { return ELDGrowthReason::AlreadyInstalled; }
        Out.FindCard(Serial)->Target = FLDCardTarget();
    }
    if (Replacing != 0)
    {
        FLDCardInstance* Replaced = Out.FindCard(Replacing);
        if (!Replaced || Replacing == Serial)
        {
            return ELDGrowthReason::NotOwned;
        }
        if (!Replaced->IsInstalled())
        {
            return ELDGrowthReason::NotInstalled;
        }
        Replaced->Target = FLDCardTarget();
        if (OutUninstalled) { OutUninstalled->Add(Replacing); }
    }
    // The one install rule (CheckInstall): a legal target, a legal and castable crafted skill, then the capacity.
    if (const FInstallCheck Check = CheckInstall(Content, Out, Card->Id, Target, Serial); Check.Reason != ELDGrowthReason::None)
    {
        return Check.Reason;
    }
    Out.FindCard(Serial)->Target = Target;
    if (From.Kind == ELDCardTargetKind::Skill && From.Active != (Target.Kind == ELDCardTargetKind::Skill ? Target.Active : NAME_None))
    {
        ProgressionReclaimDependents(Content, Out, From.Active, OutUninstalled);
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyUninstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    uint16 Serial, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (const ELDGrowthReason Reason = InstallGate(Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    FLDCardInstance* Card = Out.FindCard(Serial);
    if (!Card)
    {
        return ELDGrowthReason::NotOwned;
    }
    if (!Card->IsInstalled())
    {
        return ELDGrowthReason::NotInstalled;
    }
    const FLDCardTarget Left = Card->Target;
    Card->Target = FLDCardTarget();
    // Cards that needed a host term only this card gave go back with it.
    if (Left.Kind == ELDCardTargetKind::Skill) { ProgressionReclaimDependents(Content, Out, Left.Active, nullptr); }
    return ELDGrowthReason::None;
}

namespace
{
    // The cards the outlet gives up: distinct, owned and in the library.
    ELDGrowthReason LibraryCards(const FLDGrowthBuild& Current, const TArray<uint16>& Serials)
    {
        for (int32 Index = 0; Index < Serials.Num(); ++Index)
        {
            if (Serials[Index] == 0 || Serials.Find(Serials[Index]) != Index) { return ELDGrowthReason::InvalidRequest; }
            const FLDCardInstance* Card = Current.FindCard(Serials[Index]);
            if (!Card) { return ELDGrowthReason::NotOwned; }
            if (Card->IsInstalled()) { return ELDGrowthReason::AlreadyInstalled; }
        }
        return ELDGrowthReason::None;
    }
}

ELDGrowthReason LDProgression::ApplySellCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const TArray<uint16>& Serials, const FBuildContext& Context, FLDGrowthBuild& Out)
{
    Out = Current;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None) { return Reason; }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::SellCard, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Serials.IsEmpty()) { return ELDGrowthReason::InvalidRequest; }
    if (const ELDGrowthReason Reason = LibraryCards(Current, Serials); Reason != ELDGrowthReason::None) { return Reason; }
    Out.Cards.RemoveAll([&Serials](const FLDCardInstance& Row) { return Serials.Contains(Row.Serial); });
    if (const ELDGrowthReason Reason = ProgressionAwardPoints(Out, int64(Content.Parameters.Cards.SellPoints) * Serials.Num()); Reason != ELDGrowthReason::None)
    {
        Out = Current;
        return Reason;
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyUndo(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, uint32 Life, const FBuildContext& Context, FLDGrowthBuild& Out,
    FLDProgressionState& OutProgression)
{
    Out = Current;
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None) { return Reason; }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::Undo, Context); Reason != ELDGrowthReason::None) { return Reason; }
    const FLDBuildUndo& Undo = Current.Undo;
    if ((Undo.Kind != ELDBuildCommandKind::ShopBuy && Undo.Kind != ELDBuildCommandKind::SellCard) || Undo.Life != Life
        || Undo.ShopStocks != Progression.Shop.Stocks || Undo.Points <= 0)
    {
        return ELDGrowthReason::NothingToUndo;
    }
    if (const ELDGrowthReason Reason = CommandGate(Undo.Kind, Context); Reason != ELDGrowthReason::None) { return Reason; }
    if (Undo.Kind == ELDBuildCommandKind::ShopBuy)
    {
        const FLDShopState& Shop = Progression.Shop;
        if (!Shop.bStocked || Shop.Revision != Undo.ShopRevision || !Shop.Slots.IsValidIndex(Undo.ShopSlot) || !Shop.Slots[Undo.ShopSlot].bSold)
        {
            return ELDGrowthReason::NothingToUndo;
        }
        const FLDCardInstance* Card = Current.FindCard(Undo.BoughtSerial);
        if (!Card) { return ELDGrowthReason::NotOwned; }
        if (Card->IsInstalled()) { return ELDGrowthReason::AlreadyInstalled; }
        if (Current.ShopSpentPoints < Undo.Points) { return ELDGrowthReason::DataInvalid; }
        Out.Cards.RemoveAll([&Undo](const FLDCardInstance& Row) { return Row.Serial == Undo.BoughtSerial; });
        Out.ShopSpentPoints -= Undo.Points;
        OutProgression.Shop.Slots[Undo.ShopSlot].bSold = false;
        ++OutProgression.Shop.Revision;
    }
    else
    {
        int64 Unspent = 0;
        if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, Progression.CumulativeXP, Unspent); Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        if (Unspent < Undo.Points) { return ELDGrowthReason::NotEnoughPoints; }
        if (Current.AwardedPoints < Undo.Points || Undo.Sold.IsEmpty()) { return ELDGrowthReason::DataInvalid; }
        for (const FLDCardInstance& Card : Undo.Sold)
        {
            if (Card.Serial == 0 || Card.IsInstalled() || Current.FindCard(Card.Serial)) { return ELDGrowthReason::DataInvalid; }
            Out.Cards.Add(Card);
        }
        Out.Cards.Sort([](const FLDCardInstance& A, const FLDCardInstance& B) { return A.Serial < B.Serial; });
        Out.AwardedPoints -= Undo.Points;
    }
    Out.Undo = FLDBuildUndo();
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyTradeCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, const TArray<uint16>& Serials, const FBuildContext& Context, FLDGrowthBuild& Out,
    FLDProgressionState& OutProgression)
{
    Out = Current;
    OutProgression = Progression;
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None) { return Reason; }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::TradeCards, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Serials.Num() != CardTradeCount) { return ELDGrowthReason::InvalidRequest; }
    if (const ELDGrowthReason Reason = LibraryCards(Current, Serials); Reason != ELDGrowthReason::None) { return Reason; }
    uint16 First = 0, Last = 0;
    if (const ELDGrowthReason Reason = QueueCardOffers(OutProgression, ELDCardOfferSource::BuildCard, 1, First, Last);
        Reason != ELDGrowthReason::None)
    {
        OutProgression = Progression;
        return Reason;
    }
    Out.Cards.RemoveAll([&Serials](const FLDCardInstance& Row) { return Serials.Contains(Row.Serial); });
    return ELDGrowthReason::None;
}

// ---------------------------------------------------------------- vouchers, the rest shop and pick tickets (spec §3.13, §11.3)

uint64 LDProgression::ShopSeed(const FGuid& MatchSecret, const FGuid& Contender, uint32 Stock)
{
    // A tag of its own keeps the shelves apart from the card and active offers.
    uint32 Words[10] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, Stock, 0x53484f50u};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

uint64 LDProgression::ElementDropSeed(const FGuid& MatchSecret, const FGuid& Contender, uint64 Key)
{
    // A tag of its own keeps the element drop chances apart from the offers and shelves.
    uint32 Words[11] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, uint32(Key), uint32(Key >> 32), 0x4d45444cu};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

bool LDProgression::ElementDropHits(uint64 Seed, int64 ChanceBp)
{
    if (ChanceBp <= 0) { return false; }
    uint64 State = Seed;
    return int64(ProgressionSplitMix64(State) % 10000) < ChanceBp;
}

TArray<int32> LDProgression::ElementDropLevels(const FLDDemoCardParameters& Cards, int32 Before, int32 After)
{
    TArray<int32> Out;
    const int32 Every = FMath::Max(1, Cards.OfferEveryLevels);
    for (int32 Level = Before + 1; Level <= After; ++Level)
    {
        if (Level % Every != 0) { Out.Add(Level); }
    }
    return Out;
}

ELDGrowthReason LDProgression::DrawShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, uint64 Seed,
    TArray<FLDShopSlot>& Out)
{
    Out.Reset();
    const FLDDemoShopParameters& Shop = Content.Parameters.Shop;
    if (Shop.CardSlots < 0 || Shop.VocabCardSlots < 0 || Shop.VocabCardSlots > Shop.CardSlots
        || Shop.VocabWeightBp < 10000 || Shop.CardSlots > Content.Cards.Num())
    {
        return ELDGrowthReason::DataInvalid;
    }
    uint64 State = Seed;
    // Cards: the first VocabCardSlots weighted by the build's vocabulary, the rest uniform, all distinct.
    const uint32 Vocab = BuildVocab(Content, Build);
    struct FShopCardEntry { FName Id; bool bSharesVocab = false; };
    TArray<FShopCardEntry> Pool;
    for (const FLDDemoCardDefinition& Card : Content.Cards)
    {
        // The shelf sells passive and build cards; a build card stays on it before its host is learned (#330 §5.1).
        if (Card.Form != ELDCardForm::Body && Card.Form != ELDCardForm::Build) { continue; }
        Pool.Add({FName(*Card.Id), (Card.VocabMask & Vocab) != 0});
    }
    for (int32 Index = 0; Index < Shop.CardSlots && !Pool.IsEmpty(); ++Index)
    {
        const bool bWeighted = Index < Shop.VocabCardSlots;
        const auto WeightOf = [&](const FShopCardEntry& Entry)
        {
            return int64(bWeighted && Entry.bSharesVocab ? Shop.VocabWeightBp : 10000);
        };
        int64 Total = 0;
        for (const FShopCardEntry& Entry : Pool) { Total += WeightOf(Entry); }
        int64 Roll = int64(ProgressionSplitMix64(State) % uint64(Total));
        int32 Pick = 0;
        while (Roll >= WeightOf(Pool[Pick])) { Roll -= WeightOf(Pool[Pick]); ++Pick; }
        Out.Add({ELDShopItemKind::Card, Pool[Pick].Id, false});
        Pool.RemoveAt(Pick);
    }
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::StockShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool bRestStart)
{
    FLDShopState& Shop = Progression.Shop;
    if (Shop.Stocks == MAX_uint32 || Shop.Revision == MAX_uint64) { return ELDGrowthReason::CapacityExceeded; }
    TArray<FLDShopSlot> Slots;
    if (const ELDGrowthReason Reason = DrawShop(Content, Build, ShopSeed(MatchSecret, Contender, Shop.Stocks + 1), Slots);
        Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    ++Shop.Stocks;
    ++Shop.Revision;
    Shop.bStocked = true;
    Shop.Slots = MoveTemp(Slots);
    if (bRestStart) { Shop.Refreshes = 0; }
    return ELDGrowthReason::None;
}

int32 LDProgression::ShopRefreshPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop)
{
    const int64 Price = int64(Parameters.Shop.RefreshPrice) + int64(Parameters.Shop.RefreshStep) * FMath::Max(Shop.Refreshes, 0);
    return int32(FMath::Clamp<int64>(Price, 0, MAX_int32));
}

int32 LDProgression::ShopPrice(const FLDDemoContentParameters& Parameters, ELDShopItemKind Kind, const FLDShopState& Shop)
{
    return Kind == ELDShopItemKind::Card ? Parameters.Shop.CardPrice : 0;
}

int32 LDProgression::ShopCardPrice(const FLDDemoContentDefinitions& Content, FName CardId, const FLDShopState& Shop)
{
    return ShopPrice(Content.Parameters, ELDShopItemKind::Card, Shop);
}

int32 LDProgression::ShopSlotPrice(const FLDDemoContentDefinitions& Content, const FLDShopSlot& Slot, const FLDShopState& Shop)
{
    return Slot.Kind == ELDShopItemKind::Card ? ShopCardPrice(Content, Slot.Definition, Shop)
        : ShopPrice(Content.Parameters, Slot.Kind, Shop);
}

int32 LDProgression::ShopBuildCardPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop)
{
    return Parameters.Shop.SkillPointPrice;
}

ELDGrowthReason LDProgression::ApplyShopBuy(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
    const FLDProgressionState& Progression, uint8 Slot, uint64 Revision, const FBuildContext& Context, FLDGrowthBuild& Out,
    FLDProgressionState& OutProgression, FShopOutcome& Outcome)
{
    Out = Current;
    OutProgression = Progression;
    Outcome = FShopOutcome();
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Current); Reason != ELDGrowthReason::None) { return Reason; }
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ShopBuy, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    const FLDShopState& Shop = Progression.Shop;
    if (!Shop.bStocked) { return ELDGrowthReason::NoShop; }
    if (Revision != Shop.Revision) { return ELDGrowthReason::ShopStale; }
    const FLDDemoContentParameters& Parameters = Content.Parameters;
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Current, Progression.CumulativeXP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Slot == FLDBuildCommand::ShopSkillPointSlot)
    {
        if (Current.BoughtBuildCards >= Parameters.Shop.SkillPointMaxPerMatch) { return ELDGrowthReason::BuildCardLimit; }
        const int32 OfferPrice = ShopBuildCardPrice(Parameters, Shop);
        if (OfferPrice <= 0) { return ELDGrowthReason::DataInvalid; }
        if (Unspent < OfferPrice) { return ELDGrowthReason::NotEnoughPoints; }
        uint16 First = 0, Last = 0;
        if (const ELDGrowthReason Reason = QueueCardOffers(OutProgression, ELDCardOfferSource::BuildCard, 1, First, Last);
            Reason != ELDGrowthReason::None)
        {
            OutProgression = Progression;
            return Reason;
        }
        ++Out.BoughtBuildCards;
        Out.ShopSpentPoints += OfferPrice;
        ++OutProgression.Shop.Revision;
        Outcome.PointsPaid = OfferPrice;
        return ELDGrowthReason::None;
    }
    if (Slot >= Shop.Slots.Num()) { return ELDGrowthReason::InvalidRequest; }
    const FLDShopSlot& Item = Shop.Slots[Slot];
    if (Item.bSold || Item.Kind == ELDShopItemKind::None) { return ELDGrowthReason::ShopSoldOut; }
    const int32 Price = ShopSlotPrice(Content, Item, Shop);
    if (Price <= 0) { return ELDGrowthReason::DataInvalid; }
    if (Unspent < Price) { return ELDGrowthReason::NotEnoughPoints; }
    if (const ELDGrowthReason Reason = ReceiveCard(Content, Out, Item.Definition, 0, Outcome.CardSerial); Reason != ELDGrowthReason::None)
    {
        Out = Current;
        return Reason;
    }
    Out.ShopSpentPoints += Price;
    OutProgression.Shop.Slots[Slot].bSold = true;
    ++OutProgression.Shop.Revision;
    Outcome.PointsPaid = Price;
    Outcome.Kind = Item.Kind;
    Outcome.Definition = Item.Definition;
    return ELDGrowthReason::None;
}

ELDGrowthReason LDProgression::ApplyShopRefresh(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    const FLDProgressionState& Progression, uint64 Revision, const FGuid& MatchSecret, const FGuid& Contender,
    const FBuildContext& Context, FLDGrowthBuild& OutBuild, FLDProgressionState& OutProgression, int32& OutPaid)
{
    OutBuild = Build;
    OutProgression = Progression;
    OutPaid = 0;
    if (const ELDGrowthReason Reason = CommandGate(ELDBuildCommandKind::ShopRefresh, Context); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (!Progression.Shop.bStocked) { return ELDGrowthReason::NoShop; }
    if (Revision != Progression.Shop.Revision) { return ELDGrowthReason::ShopStale; }
    const int32 Price = ShopRefreshPrice(Content.Parameters, Progression.Shop);
    if (Price < 0) { return ELDGrowthReason::DataInvalid; }
    int64 Unspent = 0;
    if (const ELDGrowthReason Reason = UnspentPoints(Content, Build, Progression.CumulativeXP, Unspent); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    if (Unspent < Price) { return ELDGrowthReason::NotEnoughPoints; }
    if (const ELDGrowthReason Reason = StockShop(Content, Build, OutProgression, MatchSecret, Contender, false); Reason != ELDGrowthReason::None)
    {
        OutProgression = Progression;
        return Reason;
    }
    OutBuild.ShopSpentPoints += Price;
    ++OutProgression.Shop.Refreshes;
    OutPaid = Price;
    return ELDGrowthReason::None;
}

FLDGrowthBuild LDProgression::BuildFromView(const FLDDemoContentDefinitions& Content, const FLDProgressionView& View)
{
    FLDGrowthBuild Build = StartBuild(Content);
    Build.Level = FMath::Max<uint8>(View.Level, 1);
    Build.Actives.Reset();
    Build.Revision = View.BuildRevision;
    Build.BoughtBuildCards = View.Shop.SkillPointsBought;
    const TArray<const FLDDemoStatDefinition*> StatOrder = Content.StatsInDesignOrder();
    for (int32 Index = 0; Index < StatOrder.Num() && Index < Build.StatPoints.Num(); ++Index)
    {
        const FLDStatPointsView* Row = View.StatPoints.FindByPredicate(
            [&](const FLDStatPointsView& Stat) { return Stat.StatId == FName(*StatOrder[Index]->Id); });
        Build.StatPoints[Index] = Row ? Row->Points : 0;
    }
    // Every open slot holds a delivery, so the owner view's highest slot gives the open count.
    for (const FLDActiveSlotView& Active : View.Actives)
    {
        Build.Actives.Add({Active.DefinitionId, Active.Slot, Active.bNonAttack});
        Build.SlotCount = FMath::Max<uint8>(Build.SlotCount, uint8(FMath::Min<int32>(Active.Slot + 1, 3)));
    }
    for (const FLDCardInstanceView& Row : View.Cards)
    {
        FLDCardInstance& Card = Build.Cards.AddDefaulted_GetRef();
        Card.Serial = Row.Serial;
        Card.Id = Row.DefinitionId;
        Card.OfferOrdinal = Row.OfferOrdinal;
        Card.Target.Kind = Row.Target.Kind;
        Card.Target.Active = Row.Target.Active;
        Card.Target.Element = Row.Target.Element;
        Build.NextCardSerial = FMath::Max<uint16>(Build.NextCardSerial, uint16(FMath::Min<int32>(int32(Row.Serial) + 1, MAX_uint16)));
    }
    ProgressionSortBuild(Build);
    return Build;
}

FLDBuildProjectionInput LDProgression::CombatProjectionInput(const FLDDemoContentDefinitions* Content, const FLDGrowthBuild& Build)
{
    FLDBuildProjectionInput Input;
    Input.Level = Build.Level;
    if (Content && Build.StatPoints.Num() == Content->Stats.Num())
    {
        const TArray<const FLDDemoStatDefinition*> StatOrder = Content->StatsInDesignOrder();
        for (int32 Index = 0; Index < Build.StatPoints.Num(); ++Index)
        {
            if (Build.StatPoints[Index] != 0)
            {
                Input.StatPoints.Emplace(StatOrder[Index]->Id, Build.StatPoints[Index]);
            }
        }
    }
    for (const FLDLearnedActive& Active : Build.Actives)
    {
        FLDLearnedActiveValue& Value = Input.Actives.AddDefaulted_GetRef();
        Value.AbilityId = Active.Id;
        Value.Entry = Active.Slot == 0 ? ELDCombatEntry::Q
            : Active.Slot == 1 ? ELDCombatEntry::W
            : Active.Slot == 2 ? ELDCombatEntry::E
            : ELDCombatEntry::None;
        Value.bNonAttack = Active.bNonAttack;
    }
    for (const FLDCardInstance& Card : Build.Cards)
    {
        if (Card.IsInstalled())
        {
            FLDInstalledCardValue& Value = Input.Cards.AddDefaulted_GetRef();
            Value.CardId = Card.Id;
            Value.Serial = Card.Serial;
            Value.TargetKind = Card.Target.Kind;
            Value.Active = Card.Target.Active;
            Value.Element = Card.Target.Element;
        }
    }
    Input.ResultBuildRevision = Build.Revision;
    return Input;
}

ELDGrowthReason LDProgression::DrawFieldReward(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
    ELDFieldRewardKind Kind, uint64 Seed, FFieldGrant& Out, int32 PointScale)
{
    Out = FFieldGrant();
    if (PointScale < 1) { return ELDGrowthReason::DataInvalid; }
    if (const ELDGrowthReason Reason = ValidateBuild(Content, Build); Reason != ELDGrowthReason::None)
    {
        return Reason;
    }
    // Field offers come only from level-ups and kills: every other field reward pays attribute points (the Boss its stat
    // bonus), and only the bounty kill still queues a card offer.
    const FLDDemoContentParameters& P = Content.Parameters;
    const auto Points = [&Out, PointScale](int64 Count)
    {
        Out.Result = ELDFieldRewardResult::Points;
        Out.Points = Count * PointScale;
        return Count > 0 ? ELDGrowthReason::None : ELDGrowthReason::DataInvalid;
    };
    switch (Kind)
    {
    case ELDFieldRewardKind::BuildDraw: return Points(P.AirdropRewardPoints);
    case ELDFieldRewardKind::HighMarker: return Points(P.CampMarkHighPoints);
    case ELDFieldRewardKind::CardOffer: return Points(P.CampMarkElitePoints);
    case ELDFieldRewardKind::BuildCardOffer: return Points(P.Affix.AuditPoints);
    case ELDFieldRewardKind::MiniFlagOffer: return Points(P.Objective.FlagPoints);
    case ELDFieldRewardKind::ArenaOffer:
        Out.Result = ELDFieldRewardResult::Points;
        Out.Points = P.Objective.ArenaWinnerPoints(PointScale);
        return Out.Points > 0 ? ELDGrowthReason::None : ELDGrowthReason::DataInvalid;
    case ELDFieldRewardKind::LockerOffer: return Points(P.Explore.LockerPoints);
    case ELDFieldRewardKind::PeddlerOffer: return Points(P.Explore.PeddlerPoints);
    case ELDFieldRewardKind::FridgeOffer: return Points(P.Affix.FridgePoints);
    case ELDFieldRewardKind::BonusOffer: return Points(P.Affix.BonusPoints);
    case ELDFieldRewardKind::FinalSpray: return Points(P.TurfSprayPoints);
    // Phase 2D: the Boss's last hit pays REWARD.BossStatPoints attribute points (no longer that many in every stat).
    case ELDFieldRewardKind::BossKill: return Points(P.BossStatPoints);
    case ELDFieldRewardKind::ArenaFloor: return Points(P.Objective.ArenaFloorPoints);
    case ELDFieldRewardKind::Escort: return Points(P.Objective.EscortPoints);
    case ELDFieldRewardKind::PointOrb: return Points(P.Economy.PointOrbPoints);
    case ELDFieldRewardKind::CommissionElite: return Points(P.CommissionElitePoints);
    case ELDFieldRewardKind::CommissionMid: return Points(P.CommissionMidPoints);
    case ELDFieldRewardKind::ColdLocker: return Points(P.Explore.ColdLockerPoints);
    case ELDFieldRewardKind::BountyOffer:
        Out.Result = ELDFieldRewardResult::CardOffer;
        Out.OfferSource = ELDCardOfferSource::Bounty;
        return ELDGrowthReason::None;
    case ELDFieldRewardKind::None:
        break;
    }
    return ELDGrowthReason::DataInvalid;
}

uint64 LDProgression::FieldRewardSeed(const FGuid& MatchSecret, const FGuid& Contender, FName Event, uint64 Serial)
{
    const FString EventText = Event.ToString();
    const uint64 EventHash = CityHash64(reinterpret_cast<const char*>(*EventText), EventText.Len() * sizeof(TCHAR));
    uint32 Words[13] = {MatchSecret.A, MatchSecret.B, MatchSecret.C, MatchSecret.D,
        Contender.A, Contender.B, Contender.C, Contender.D, uint32(EventHash), uint32(EventHash >> 32),
        uint32(Serial), uint32(Serial >> 32), 0x4649454Cu};
    return CityHash64(reinterpret_cast<const char*>(Words), sizeof(Words));
}

ELDGrowthReason LDProgression::ApplyFieldGrant(const FLDDemoContentDefinitions& Content, const FFieldGrant& Grant, FName Event,
    uint64 Serial, int64 XP, FLDGrowthBuild& Build, FLDProgressionState& Progression)
{
    switch (Grant.Result)
    {
    case ELDFieldRewardResult::CardOffer:
    {
        uint16 First = 0, Last = 0;
        if (const ELDGrowthReason Reason = QueueCardOffers(Progression, Grant.OfferSource, 1, First, Last);
            Reason != ELDGrowthReason::None)
        {
            return Reason;
        }
        break;
    }
    case ELDFieldRewardResult::Points:
        if (Grant.Points < 0 || Build.AwardedPoints > MAX_int64 - Grant.Points) { return ELDGrowthReason::ArithmeticOverflow; }
        Build.AwardedPoints += Grant.Points;
        break;
    // The Boss kill: REWARD.BossStatPoints allocated points in every stat.
    case ELDFieldRewardResult::StatBonus:
    {
        const int64 Each = Content.Parameters.BossStatPoints;
        const int32 StatCount = Build.StatPoints.Num();
        if (Each <= 0 || Each > MAX_int32) { return ELDGrowthReason::DataInvalid; }
        if (Build.AwardedPoints > MAX_int64 - int64(StatCount) * Each) { return ELDGrowthReason::ArithmeticOverflow; }
        for (int32 StatIdx = 0; StatIdx < StatCount; ++StatIdx)
        {
            if (Build.StatPoints[StatIdx] > MAX_int32 - int32(Each)) { return ELDGrowthReason::ArithmeticOverflow; }
            Build.StatPoints[StatIdx] += int32(Each);
        }
        Build.AwardedPoints += int64(StatCount) * Each;
        break;
    }
    case ELDFieldRewardResult::None:
        return ELDGrowthReason::DataInvalid;
    }
    FLDFieldRewardView& Record = Progression.FieldRewards.AddDefaulted_GetRef();
    Record.Event = Event;
    Record.Serial = Serial;
    Record.XP = XP;
    Record.Result = Grant.Result;
    Record.Points = Grant.Result == ELDFieldRewardResult::Points ? Grant.Points : 0;
    return ELDGrowthReason::None;
}
