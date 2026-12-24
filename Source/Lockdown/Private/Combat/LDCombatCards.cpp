#include "Combat/LDCombatDirector.h"
#include "Combat/LDCombatDuel.h"
#include "Character/LDMechanicFeel.h"
#include "Framework/LDGameMode.h"
#include "Combat/LDSkillCraft.h"
#include "Framework/LDPacingTypes.h"
#include "Algo/Compare.h"
#include "Algo/Find.h"
#include "Core/LDLog.h"
#include "Combat/LDCombatControlRules.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatKeywords.h"
#include "Combat/LDCombatSourceRules.h"
#include "Combat/LDEffectOps.h"
#include "Combat/LDControlRules.h"
#include "Combat/LDMilestones.h"
#include "Combat/LDMomentum.h"
#include "Combat/LDReleaseQuantity.h"
#include "Combat/LDTacticalRules.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDSkillGrowth.h"
#include "Framework/LDLifeAuthority.h"

// Build cards on Combat's records (issue #287 spec §6-§7; docs/systems/COMBAT_AND_GROWTH.md, "构筑牌"). A card copy names the
// exit it sits on (the primary basic, a learned skill, the innate D) or the body; FLDPassiveEffectRef::Targets matches that
// exit against a hit, a control or a release. Copies of one card add their numbers into one damage factor (its Key) and each
// copy's trigger fires once.
namespace LDCombatCardsDetail
{
    bool WiderCm(const FLDDemoRational& A, const FLDDemoRational& B)
    { return double(A.Numerator)/double(FMath::Max<int64>(A.Denominator,1))>double(B.Numerator)/double(FMath::Max<int64>(B.Denominator,1)); }
    // floor(Value x Bp / 10000) for nonnegative inputs, without overflow for any P2 or ms value.
    int64 Share(int64 Value, int64 Bp)
    {
        if (Value<=0 || Bp<=0) { return 0; }
        return Value/10000*Bp+Value%10000*Bp/10000;
    }

    double Cm(const FLDDemoRational& Value) { return Value.Denominator>0 ? double(Value.Numerator)/double(Value.Denominator) : 0.; }

    FLDDemoRational Reduce(int64 Numerator, int64 Denominator)
    {
        int64 A=FMath::Abs(Numerator), B=FMath::Abs(Denominator);
        while (B!=0) { const int64 T=A%B; A=B; B=T; }
        return A>1 ? FLDDemoRational{Numerator/A,Denominator/A} : FLDDemoRational{Numerator,Denominator};
    }

    FLDDemoRational ScaleRational(const FLDDemoRational& Value, int64 Bp) { return Reduce(Value.Numerator*Bp,Value.Denominator*10000); }

    // The uncapped attack rate: (base + flats) x (1 + ratios) of the build and the current temporary terms (0 without a row).
    double UncappedAttackSpeed(const FLDAttributeProjection& Projection)
    {
        const FLDAttributeContributions* Row=Projection.Contributions.FindByPredicate([](const FLDAttributeContributions& Item)
        { return Item.Attribute==ELDProjectedAttribute::AttackSpeed; });
        if (!Row) { return 0.; }
        const double Flat=Cm(Row->Base)+Cm(Row->LevelGrowth.Flat)+Cm(Row->PermanentChoices.Flat)+Cm(Row->Cards.Flat)+Cm(Row->Dev.Flat)+Cm(Row->Temporary.Flat);
        const double Ratio=1.+Cm(Row->LevelGrowth.AdditiveRatio)+Cm(Row->PermanentChoices.AdditiveRatio)+Cm(Row->Cards.AdditiveRatio)
            +Cm(Row->Dev.AdditiveRatio)+Cm(Row->Temporary.AdditiveRatio);
        return Flat*Ratio;
    }

    // One skill-class hit of a body's card with the body's current AD/AP as its source values.
    FLDCombatHit MakeHit(const FLDBodyCombatState& Source, const FLDCombatSourceRef& Ref, const FLDCombatBodyRef& Target,
        const FGuid& EffectId)
    { return LDCombatSourceRules::AbilityHitOf(Source,Ref,Target,EffectId.IsValid() ? EffectId : FGuid::NewGuid()); }

    ELDCombatElement CombatElement(ELDDemoElement Element) { return LDCombatElements::FromDemo(Element); }

}

FLDCombatHit LDCombatSourceRules::AbilityHitOf(const FLDBodyCombatState& Source, const FLDCombatSourceRef& Ref,
    const FLDCombatBodyRef& Target, const FGuid& EffectId)
{
    FLDCombatHit Hit;
    Hit.HitId=FGuid::NewGuid();
    Hit.EffectId=EffectId;
    Hit.Target=Target;
    Hit.SourceBody={Source.Victim,Source.Identity};
    Hit.SourceEntity=Source.Victim.EntityId;
    Hit.CreditOwner=Source.Victim.Kind==ELDVictimKind::Contender ? Source.Victim.EntityId : FGuid();
    Hit.Source=Ref;
    Hit.HitClass=ELDCombatHitClass::Ability;
    Hit.SourceADP2=Source.AttributeProjection.Final.ADP2;
    Hit.SourceAPP2=Source.AttributeProjection.Final.APP2;
    return Hit;
}

// ---------------------------------------------------------------- resolution

bool ALDCombatDirector::CollectPassiveEffects(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
    TArray<FLDPassiveEffectRef>& Out, FString& Error) const
{
    return LDCombatSourceRules::CollectCardEffects(Projection,Op,Catalog(),Out,Error);
}

bool LDCombatSourceRules::CardHasteBp(const FLDAttributeProjection& Build, int64 HpP2, int64 MaxHpP2, int32 FocusHits,
    const FLDDemoContentSnapshot* Content, int64& Out, FString& Error)
{
    Out=0;
    Error.Reset();
    if (Build.MissingHPAttackSpeedBp>0 && MaxHpP2>0 && HpP2<MaxHpP2)
    {
        const int64 MissingPercent=(MaxHpP2-FMath::Max<int64>(HpP2,0))*100/MaxHpP2;
        Out+=MissingPercent*Build.MissingHPAttackSpeedBp;
    }
    if (FocusHits>0)
    {
        TArray<FLDPassiveEffectRef> Focus;
        if (!CollectCardEffects(Build,ELDDemoEffectOp::FocusAttackSpeed,Content,Focus,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Focus) { Out+=int64(FMath::Min(FocusHits,Ref.Effect.Count))*Ref.Effect.RatioBp; }
    }
    // The agility second and top tiers add their attack speed on top (an all-in agility build keeps up with a split one).
    if (Content)
    {
        const FLDDemoMilestoneParameters& Milestone=Content->Get().Parameters.Milestone;
        if (Build.Milestones.Has(ELDMilestoneStat::Agility,2)) { Out+=Milestone.AgilityTier2AttackSpeedBp; }
        if (Build.Milestones.Has(ELDMilestoneStat::Agility,3)) { Out+=Milestone.AgilityTier3AttackSpeedBp; }
    }
    return true;
}

int64 LDCombatSourceRules::AttackSpeedBonusBp(const FLDProjectedAttributes& Final, const FLDDemoContentParameters& Parameters)
{
    const FLDDemoRational& Rate=Final.AttackSpeed;
    const FLDDemoRational& Base=Parameters.AttackSpeed.Base;
    if (Rate.Denominator<=0 || Rate.Numerator<=0 || Base.Denominator<=0 || Base.Numerator<=0) { return 0; }
    const double Ratio=(double(Rate.Numerator)*double(Base.Denominator))/(double(Rate.Denominator)*double(Base.Numerator));
    return FMath::Clamp<int64>(int64(FMath::FloorToDouble((Ratio-1.)*10000.+1e-6)),0,int64(MAX_int32));
}

int64 LDCombatSourceRules::CardStatTermP2(const FLDProjectedAttributes& Final, const FLDDemoContentParameters& Parameters,
    ELDMilestoneStat Stat, bool bBasic)
{
    const FLDDemoCardParameters& C=Parameters.Cards;
    const auto Part=[](int64 ValueP2, int64 Bp) { return ValueP2<=0 || Bp<=0 ? int64(0) : ValueP2/10000*Bp+ValueP2%10000*Bp/10000; };
    switch (Stat)
    {
    case ELDMilestoneStat::Strength: return Part(Final.ADP2,bBasic ? C.BasicScaleStrengthADBp : C.SkillScaleStrengthADBp);
    case ELDMilestoneStat::Brains: return Part(Final.APP2,bBasic ? C.BasicScaleBrainsAPBp : C.SkillScaleBrainsAPBp);
    case ELDMilestoneStat::Physique: return Part(Final.MaxHPP2,bBasic ? C.BasicScalePhysiqueMaxHPBp : C.SkillScalePhysiqueMaxHPBp);
    case ELDMilestoneStat::ThickSkin: return Part(Final.ResistP2,bBasic ? C.BasicScaleThickSkinResistBp : C.SkillScaleThickSkinResistBp);
    // Per +100% attack speed above the base rate (the level's growth included).
    case ELDMilestoneStat::Agility: return Part(bBasic ? C.BasicScaleAgilityP2 : C.SkillScaleAgilityP2,AttackSpeedBonusBp(Final,Parameters));
    default: return 0;
    }
}

bool LDCombatSourceRules::CardScaleTermP2(const FLDAttributeProjection& Projection, FName Active, ELDCardTargetKind Target,
    const FLDCompileContent& Content, int64& OutP2, FString& Error, const FLDProjectedAttributes* Final)
{
    OutP2=0;
    TArray<FName, TInlineAllocator<8>> Seen;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind!=Target || (Target==ELDCardTargetKind::Skill && Term.Active!=Active) || Seen.Contains(Term.CardId)) { continue; }
        Seen.Add(Term.CardId);
        const FLDDemoCardDefinition* Card=nullptr;
        FString LookupError;
        if (!Content.FindCardByName(Term.CardId,Card,LookupError) || !Card)
        {
            Error=FString::Printf(TEXT("Installed card %s is not in the approved catalog: %s"),*Term.CardId.ToString(),*LookupError);
            return false;
        }
        ELDMilestoneStat Stat=ELDMilestoneStat::Count;
        if (!LDMilestones::StatOf(Card->GetStat(),Stat)) { continue; }
        const int64 PartP2=CardStatTermP2(Final ? *Final : Projection.Final,Content.Get().Parameters,Stat,Target!=ELDCardTargetKind::Skill);
        OutP2=PartP2>MAX_int64-OutP2 ? MAX_int64 : OutP2+PartP2;
    }
    return true;
}

bool LDCombatSourceRules::CollectCardEffects(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
    const FLDDemoContentSnapshot* Snapshot, TArray<FLDPassiveEffectRef>& Out, FString& Error)
{
    if (!Snapshot) { return CollectCardEffects(Projection,Op,static_cast<const FLDCompileContent*>(nullptr),Out,Error); }
    const FLDCompileContent Content(*Snapshot);
    return CollectCardEffects(Projection,Op,&Content,Out,Error);
}

bool LDCombatSourceRules::CollectCardEffects(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op,
    const FLDCompileContent* Content, TArray<FLDPassiveEffectRef>& Out, FString& Error)
{
    Out.Reset();
    Error.Reset();
    if (Projection.InstalledCards.IsEmpty()) { return true; }
    if (!Content) { Error=TEXT("Card effects require the approved Demo content."); return false; }
    if (!Projection.MayCarryCardOp(uint16(Op))) { return true; }
    const FLDDemoContentParameters& Parameters=Content->Get().Parameters;
    // Phase 2E 同名双卡: the copies of each card seen on each host so far, and the recipe each skill host completes (read only
    // once a host holds a second copy of something).
    struct FCopyKey
    {
        ELDCardTargetKind Kind;
        FName Active;
        FName Card;
        bool operator==(const FCopyKey& Other) const { return Kind==Other.Kind && Active==Other.Active && Card==Other.Card; }
    };
    TArray<TPair<FCopyKey,int32>, TInlineAllocator<16>> CopiesSeen;
    TArray<TPair<FName,TArray<const FLDDemoRecipeDefinition*>>, TInlineAllocator<4>> HostRecipes;
    // Phase 4 P4-A: the body's completed body recipes, read once (their copies count whole like a skill recipe's).
    bool bBodyRecipeRead=false;
    TArray<const FLDDemoRecipeDefinition*> HeldBodyRecipes;
    const auto CopyBpOf=[&](const FLDInstalledCardTerm& Term)
    {
        const FCopyKey Key{Term.TargetKind,Term.TargetKind==ELDCardTargetKind::Skill ? Term.Active : NAME_None,Term.CardId};
        auto* Seen=CopiesSeen.FindByPredicate([&Key](const TPair<FCopyKey,int32>& Row) { return Row.Key==Key; });
        if (!Seen) { Seen=&CopiesSeen.Add_GetRef({Key,0}); }
        const int32 Index=Seen->Value++;
        if (Index==0) { return int64(10000); }
        int32 RecipeCopies=0;
        if (Term.TargetKind==ELDCardTargetKind::Skill)
        {
            auto* Known=HostRecipes.FindByPredicate([&Term](const TPair<FName,TArray<const FLDDemoRecipeDefinition*>>& Row)
                { return Row.Key==Term.Active; });
            if (!Known)
            {
                Known=&HostRecipes.AddDefaulted_GetRef();
                Known->Key=Term.Active;
                const FLDDemoAbilityDefinition* Host=nullptr;
                FString HostError;
                if (Content->FindAbilityByName(Term.Active,Host,HostError) && Host)
                { LDSkillCraft::SkillRecipes(Projection,Term.Active,Content->Get(),Host->Target.Mode,Known->Value); }
            }
            RecipeCopies=LDSkillCraft::RecipesCopiesOf(Known->Value,Term.CardId);
        }
        else if (Term.TargetKind==ELDCardTargetKind::Body)
        {
            if (!bBodyRecipeRead) { LDSkillCraft::BodyRecipes(Projection,Content->Get(),HeldBodyRecipes); bBodyRecipeRead=true; }
            RecipeCopies=LDSkillCraft::RecipesCopiesOf(HeldBodyRecipes,Term.CardId);
        }
        return LDSkillCraft::CopyShareBp(Index,RecipeCopies,Parameters.Cards.DuplicateCopyShareBp);
    };
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        const FLDDemoCardDefinition* Card=nullptr;
        FString LookupError;
        if (!Content->FindCardByName(Term.CardId,Card,LookupError) || !Card)
        {
            Out.Reset();
            Error=FString::Printf(TEXT("Installed card %s is not in the approved catalog: %s"),*Term.CardId.ToString(),*LookupError);
            return false;
        }
        const int64 CopyBp=CopyBpOf(Term);
        // The same growth the projection validated: fixed amounts grow with the holder's level, ratios and times do not.
        const int64 Factor=LDSkillGrowth::FactorBp(Parameters.SkillGrowthPerLevelBp,Term.Level);
        for (const FLDDemoEffectDefinition& Authored : Card->Effects)
        {
            if (Authored.GetOp()!=Op) { continue; }
            // An element build card on the body acts through its body row alone (skill_element: its element on the holder's
            // basics); on a skill that row stays idle and its payload rows compose into the skill (LDSkillCraft::Compose).
            if (Card->Form==ELDCardForm::Build && (Term.TargetKind==ELDCardTargetKind::Body)!=(Op==ELDDemoEffectOp::SkillElement)) { continue; }
            FLDPassiveEffectRef& Ref=Out.AddDefaulted_GetRef();
            Ref.Key=Term.CardId;
            Ref.Serial=Term.Serial;
            Ref.Source.Kind=ELDCombatSourceKind::Card;
            Ref.Source.DefinitionId=Term.CardId;
            Ref.TargetKind=Term.TargetKind;
            Ref.Active=Term.Active;
            Ref.Element=Term.Element;
            Ref.Level=Term.Level;
            if (Factor<=0 || !LDSkillGrowth::GrowEffect(Authored,Factor,Ref.Effect))
            {
                Out.Reset();
                Error=FString::Printf(TEXT("Installed card %s does not grow for level %u."),*Term.CardId.ToString(),uint32(Term.Level));
                return false;
            }
            LDEffectOps::ScaleCopy(Ref.Effect,CopyBp);
        }
    }
    // Every completed recipe's rows of Op, once per skill, as one more build card on it (LDSkillCraft::SkillRecipes and
    // RecipeRows, the rows Compose folds); Key and DefinitionId name the recipe, Serial 0 (no installed copy). Their payload
    // rows are in the composed values already (LDSkillCraft::Compose), so only their modifier rows come here.
    if (LDSkillCraft::IsPayloadOp(Op)) { return true; }
    const FLDDemoContentDefinitions& Definitions=Content->Get();
    const bool bRecipeOp=Definitions.Recipes.ContainsByPredicate([Op](const FLDDemoRecipeDefinition& Recipe)
    {
        return Recipe.Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Row) { return Row.GetOp()==Op; });
    });
    if (!bRecipeOp) { return true; }
    TArray<FName, TInlineAllocator<4>> Skills;
    for (const FLDInstalledCardTerm& Term : Projection.InstalledCards)
    {
        if (Term.TargetKind==ELDCardTargetKind::Skill && !Term.Active.IsNone()) { Skills.AddUnique(Term.Active); }
    }
    for (const FName Active : Skills)
    {
        const FLDDemoAbilityDefinition* Host=nullptr;
        FString LookupError;
        if (!Content->FindAbilityByName(Active,Host,LookupError) || !Host) { continue; }
        uint8 Level=0;
        TArray<const FLDDemoRecipeDefinition*> Completed;
        LDSkillCraft::SkillRecipes(Projection,Active,Definitions,Host->Target.Mode,Completed,&Level);
        for (const FLDDemoRecipeDefinition* Recipe : Completed)
        {
            TArray<FLDDemoEffectDefinition> Rows;
            if (!LDSkillCraft::RecipeRows(*Recipe,Host->Target.Mode,Parameters.SkillGrowthPerLevelBp,Level,Rows)) { continue; }
            for (const FLDDemoEffectDefinition& Row : Rows)
            {
                if (Row.GetOp()!=Op) { continue; }
                FLDPassiveEffectRef& Ref=Out.AddDefaulted_GetRef();
                Ref.Key=FName(*Recipe->Id);
                Ref.Source.Kind=ELDCombatSourceKind::Card;
                Ref.Source.DefinitionId=Ref.Key;
                Ref.TargetKind=ELDCardTargetKind::Skill;
                Ref.Active=Active;
                Ref.Level=Level;
                Ref.Effect=Row;
            }
        }
    }
    // Phase 4 P4-A: each completed body recipe's rows of Op, once, as one more body card (LDSkillCraft::BodyRecipes); Key and
    // DefinitionId name the recipe, Serial 0.
    uint8 BodyLevel=0;
    TArray<const FLDDemoRecipeDefinition*> BodyCompleted;
    LDSkillCraft::BodyRecipes(Projection,Definitions,BodyCompleted,&BodyLevel);
    for (const FLDDemoRecipeDefinition* Completed : BodyCompleted)
    {
        TArray<FLDDemoEffectDefinition> Rows;
        if (LDSkillCraft::RecipeRows(*Completed,ELDDemoTargetMode::Self,Parameters.SkillGrowthPerLevelBp,BodyLevel,Rows))
        {
            for (const FLDDemoEffectDefinition& Row : Rows)
            {
                if (Row.GetOp()!=Op) { continue; }
                FLDPassiveEffectRef& Ref=Out.AddDefaulted_GetRef();
                Ref.Key=FName(*Completed->Id);
                Ref.Source.Kind=ELDCombatSourceKind::Card;
                Ref.Source.DefinitionId=Ref.Key;
                Ref.TargetKind=ELDCardTargetKind::Body;
                Ref.Level=BodyLevel;
                Ref.Effect=Row;
            }
        }
    }
    return true;
}

bool ALDCombatDirector::CardsOn(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, const FLDCombatSourceRef& Exit,
    TArray<FLDPassiveEffectRef>& Out, FString& Error, bool bExitDashes) const
{
    // A 非攻击 skill deals no direct damage, so the health it paid adds none either (ApplyNonAttack zeroes only payload rows;
    // this modifier, a card's or the 放血 recipe's, is collected apart from them).
    if (Op==ELDDemoEffectOp::HpPaidDamage && Exit.Kind==ELDCombatSourceKind::Learned && Projection.NonAttackActives.Contains(Exit.DefinitionId))
    {
        Out.Reset();
        return true;
    }
    if (!CollectPassiveEffects(Projection,Op,Out,Error)) { return false; }
    Out.RemoveAll([&Exit,bExitDashes](const FLDPassiveEffectRef& Ref) { return !Ref.Targets(Exit,bExitDashes); });
    return true;
}

bool ALDCombatDirector::HostedOn(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, const FLDCombatSourceRef& Exit,
    TArray<FLDPassiveEffectRef>& Out, FString& Error) const
{
    if (!CollectPassiveEffects(Projection,Op,Out,Error)) { return false; }
    Out.RemoveAll([&Exit](const FLDPassiveEffectRef& Ref) { return !Ref.ActsFor(Exit); });
    return true;
}

bool ALDCombatDirector::SumCards(const FLDAttributeProjection& Projection, ELDDemoEffectOp Op, int64 FLDDemoEffectDefinition::* Field,
    int64& Out, FString& Error) const
{
    Out=0;
    TArray<FLDPassiveEffectRef> Held;
    if (!CollectPassiveEffects(Projection,Op,Held,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Held) { Out+=Ref.Effect.*Field; }
    return true;
}

bool ALDCombatDirector::ChainAllows(const FLDCombatHit& Hit, const TCHAR* What) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    const int32 MaxDepth=Content ? Content->Get().Parameters.ChainMaxDepth : 0;
    if (int32(Hit.ChainDepth)+1<=MaxDepth) { return true; }
    UE_LOG(LogLDCombat,Warning,TEXT("LD_CHAIN_GUARD reason=Depth depth=%u what=%s src=%s effect=%s"),uint32(Hit.ChainDepth),What,
        *LDLog::Id(Hit.SourceEntity),*LDLog::Source(Hit.Source));
    return false;
}

// ---------------------------------------------------------------- release terms

bool ALDCombatDirector::CompileActive(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
    FLDCombatActiveTerms& Terms, FString& Error, const FLDProjectedAttributes* ScaleFinal) const
{
    return LDCombatSourceRules::CompileCardActive(Projection,Source,Catalog(),Terms,Error,ScaleFinal);
}

void LDCombatSourceRules::ScaleReleaseArea(FLDCombatActiveTerms& Terms, int64 AreaBp)
{
    ScaleReleaseArea(Terms,AreaBp,AreaBp);
}

void LDCombatSourceRules::ScaleReleaseArea(FLDCombatActiveTerms& Terms, int64 RadiusBp, int64 BandBp)
{
    using namespace LDCombatCardsDetail;
    using EShape=LDQuantity::EAreaShape;
    const int64 AreaBp=RadiusBp;
    Terms.AreaBp=Terms.AreaBp/10000*RadiusBp+Terms.AreaBp%10000*RadiusBp/10000;
    Terms.BandAreaBp=Terms.BandAreaBp/10000*BandBp+Terms.BandAreaBp%10000*BandBp/10000;
    const auto Scale=[RadiusBp,BandBp](FLDDemoRational& Cm, EShape Shape)
    { if (Cm.Numerator>0) { Cm=ScaleRational(Cm,Shape==EShape::Band ? BandBp : RadiusBp); } };
    LDQuantity::ForEachTargetArea(Terms.Target,Scale);
    LDQuantity::ForEachEffect(ELDQty::Area,Terms.Values,[&Scale](FLDDemoEffectDefinition& Effect, FLDDemoRational& Cm)
    { Scale(Cm,LDQuantity::AreaShapeOf(Effect.GetOp())); });
    // A pull toward the centre still reaches the centre from the grown edge: it pulls as much farther, and the push it turns
    // grows by the same length (what the push flings past the pull stays as it was).
    if (Terms.PullTerms.IsSet() && Terms.PullTerms->bCenterOnly && Terms.PullTerms->DistanceCm.Numerator>0 && AreaBp>10000)
    {
        const FLDDemoRational Added=ScaleRational(Terms.PullTerms->DistanceCm,AreaBp-10000);
        Terms.PullTerms->DistanceCm=ScaleRational(Terms.PullTerms->DistanceCm,AreaBp);
        for (FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
        {
            FLDDemoRational& Push=Effect.DistanceCm;
            if (Effect.GetOp()!=ELDDemoEffectOp::Knockback || Push.Denominator<=0 || Added.Denominator<=0) { continue; }
            Push=Reduce(Push.Numerator*Added.Denominator+Added.Numerator*Push.Denominator,Push.Denominator*Added.Denominator);
        }
    }
    // build_wall 筑墙: a grown wall never runs past its cap (SKILL.WallLengthCap of its composed whole length).
    CapWallLength(Terms.Values,Terms.WallLengthCap);
}

void LDCombatSourceRules::PierceFlightShape(const FLDDemoTargetDefinition& Flight, const FLDCombatActiveTerms& Terms,
    double& OutSpeedCmPerSec, double& OutRadiusCm)
{
    using namespace LDCombatCardsDetail;
    OutSpeedCmPerSec=Cm(Flight.ProjectileSpeedCmPerSec)+FMath::Max(Terms.TravelSpeedBonusCmPerSec,0.);
    OutRadiusCm=Cm(Flight.ProjectileRadiusCm)*double(FMath::Max<int64>(Terms.BandAreaBp,1))/10000.;
}

double LDCombatSourceRules::KillGrowScale(int32 GrowPct)
{
    return 1.+double(FMath::Max(GrowPct,0))/100.;
}

double LDCombatSourceRules::GrownZoneCm(const FLDDemoEffectDefinition& Zone, double GrowScale)
{
    return LDCombatCardsDetail::Cm(Zone.RadiusCm)*GrowScale;
}

FLDReleaseGeometry LDCombatSourceRules::ReleaseGeometryOf(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values,
    double SelfScale, double GrowScale)
{
    using namespace LDCombatCardsDetail;
    FLDReleaseGeometry Out;
    Out.SelfScale=SelfScale;
    Out.GrowScale=GrowScale;
    // The first self area and the first impact are the ones the release strikes with (FindEffect); every zone layer is laid.
    const FLDDemoEffectDefinition* Self=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::SelfArea; });
    const FLDDemoEffectDefinition* Impact=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::GroundImpact; });
    if (Self) { Out.SelfAreaCm=Cm(Self->RadiusCm)*SelfScale; }
    if (Impact)
    {
        Out.ImpactCm=Cm(Impact->RadiusCm)*GrowScale;
        Out.ImpactInnerCm=Cm(Impact->DistanceCm)*GrowScale;
    }
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        if (Effect.GetOp()==ELDDemoEffectOp::Zone) { Out.ZoneCm=FMath::Max(Out.ZoneCm,GrownZoneCm(Effect,GrowScale)); }
    }
    if (Target.Mode==ELDDemoTargetMode::DirectionProjectile) { Out.FlightHalfWidthCm=Cm(Target.ProjectileRadiusCm)*GrowScale; }
    return Out;
}

bool LDCombatSourceRules::StakeAtCasterFoot(ELDDemoTargetMode Mode, const FLDDemoAbilityValues& Values)
{
    const bool bBeside=Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        return Op==ELDDemoEffectOp::Bag || Op==ELDDemoEffectOp::ContactTrap || Op==ELDDemoEffectOp::Zone || Op==ELDDemoEffectOp::Tape;
    });
    return bBeside || (Mode!=ELDDemoTargetMode::GroundPoint && Mode!=ELDDemoTargetMode::Unit);
}

FLDDemoRational LDCombatSourceRules::WallLengthCap(const FLDDemoAbilityValues& Values, int64 CapBp)
{
    using namespace LDCombatCardsDetail;
    FLDDemoRational Longest;
    if (CapBp<=0) { return Longest; }
    for (const FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        const FLDDemoRational& Run=Effect.ExtraDistanceCm;
        const FLDDemoRational& Body=Effect.DistanceCm;
        if (Effect.GetOp()!=ELDDemoEffectOp::Bag || Run.Numerator<=0 || Run.Denominator<=0 || Body.Denominator<=0) { continue; }
        // The whole length: its run and a body thickness at each end.
        const FLDDemoRational Whole=Reduce(Run.Numerator*Body.Denominator+2*Body.Numerator*Run.Denominator,Run.Denominator*Body.Denominator);
        if (Longest.Numerator<=0 || Whole.Numerator*Longest.Denominator>Longest.Numerator*Whole.Denominator) { Longest=Whole; }
    }
    return Longest.Numerator>0 ? ScaleRational(Longest,CapBp) : FLDDemoRational();
}

void LDCombatSourceRules::CapWallLength(FLDDemoAbilityValues& Values, const FLDDemoRational& Cap)
{
    using namespace LDCombatCardsDetail;
    if (Cap.Numerator<=0 || Cap.Denominator<=0) { return; }
    for (FLDDemoEffectDefinition& Effect : Values.Effects)
    {
        FLDDemoRational& Run=Effect.ExtraDistanceCm;
        const FLDDemoRational& Body=Effect.DistanceCm;
        if (Effect.GetOp()!=ELDDemoEffectOp::Bag || Run.Numerator<=0 || Run.Denominator<=0 || Body.Denominator<=0) { continue; }
        const FLDDemoRational Whole=Reduce(Run.Numerator*Body.Denominator+2*Body.Numerator*Run.Denominator,Run.Denominator*Body.Denominator);
        if (Whole.Numerator*Cap.Denominator<=Cap.Numerator*Whole.Denominator) { continue; }
        const FLDDemoRational Held=Reduce(Cap.Numerator*Body.Denominator-2*Body.Numerator*Cap.Denominator,Cap.Denominator*Body.Denominator);
        Run=Held.Numerator>0 ? Held : FLDDemoRational{1,1};
    }
}

ELDCombatElement LDCombatSourceRules::ReleaseElement(const FLDDemoAbilityValues& Values)
{
    static constexpr TPair<ELDDemoEffectOp, ELDCombatElement> Order[] = {{ELDDemoEffectOp::Burn, ELDCombatElement::Fire},
        {ELDDemoEffectOp::Wet, ELDCombatElement::Water}, {ELDDemoEffectOp::Electrify, ELDCombatElement::Shock},
        {ELDDemoEffectOp::Chill, ELDCombatElement::Chill}, {ELDDemoEffectOp::Rot, ELDCombatElement::Rot}};
    for (const TPair<ELDDemoEffectOp, ELDCombatElement>& Row : Order)
    {
        const bool bApplied = Values.Effects.ContainsByPredicate([&Row](const FLDDemoEffectDefinition& Effect)
        {
            return Effect.GetOp() == Row.Key
                || (Effect.GetOp() == ELDDemoEffectOp::GroundMark && LDCombatElements::FromDemo(Effect.Element) == Row.Value);
        });
        if (bApplied) { return Row.Value; }
    }
    return ELDCombatElement::None;
}

void LDCombatSourceRules::ApplyHomeTurf(FLDCombatActiveTerms& Terms)
{
    const FLDDemoEffectDefinition* Turf=Terms.Values.Effects.FindByPredicate(
        [](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==ELDDemoEffectOp::HomeTurf; });
    if (!Turf || Turf->RatioBp<=0) { return; }
    // Knockback and pull distance, control time and creation lives through the passive terms; area through the reshape.
    FLDSkillPassiveTerms Grow;
    Grow.PushBp=Grow.HoldBp=Grow.LifeBp=Turf->RatioBp;
    LDSkillCraft::ApplyPassives(Grow,Terms.Target,Terms.Values,Terms.PullTerms);
    Terms.PushScaleBp=LDCombatCardsDetail::Share(Terms.PushScaleBp,10000+Turf->RatioBp);
    Terms.PushAddCm*=double(10000+Turf->RatioBp)/10000.;
    // Its "range +N%" is area: a circle's radius grows by the square root (PO ruling 2026-12-20), a band's width linearly
    // (LDSkillCraft::RadiusDeltaBp, the passive surface path).
    ScaleReleaseArea(Terms,10000+LDSkillCraft::RadiusDeltaBp(Turf->RatioBp),10000+Turf->RatioBp);
}

namespace LDCombatCardsDetail
{
    bool CompileRelease(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
        const FLDCompileContent* Content, FLDCombatActiveTerms& Terms, FString& Error, const FLDProjectedAttributes* ScaleFinal=nullptr);
}

double LDCombatSourceRules::FlightSpeedCmPerSec(const FLDDemoTargetDefinition& Target, const FLDDemoAbilityValues& Values)
{
    const double Speed=LDCombatCardsDetail::Cm(Target.ProjectileSpeedCmPerSec);
    const auto* Flight=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::Flight; });
    return Flight ? Speed*(double(Flight->MultiplierBp)/10000.) : Speed;
}

bool LDCombatSourceRules::CompileCardActive(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
    const FLDDemoContentSnapshot* Snapshot, FLDCombatActiveTerms& Terms, FString& Error, const FLDProjectedAttributes* ScaleFinal)
{
    if (!Snapshot) { return LDCombatCardsDetail::CompileRelease(Projection,Source,nullptr,Terms,Error,ScaleFinal); }
    const FLDCompileContent Content(*Snapshot);
    return LDCombatCardsDetail::CompileRelease(Projection,Source,&Content,Terms,Error,ScaleFinal);
}

bool LDCombatSourceRules::CompileCardActive(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
    const FLDCompileContent& Content, FLDCombatActiveTerms& Terms, FString& Error)
{
    return LDCombatCardsDetail::CompileRelease(Projection,Source,&Content,Terms,Error);
}

bool LDCombatCardsDetail::CompileRelease(const FLDAttributeProjection& Projection, const FLDCombatSourceRef& Source,
    const FLDCompileContent* Content, FLDCombatActiveTerms& Terms, FString& Error, const FLDProjectedAttributes* ScaleFinal)
{
    using namespace LDCombatSourceRules;
    if (Source.Kind!=ELDCombatSourceKind::Learned && Source.Kind!=ELDCombatSourceKind::Innate) { return true; }
    FLDDemoAbilityValues& Values=Terms.Values;
    // A 非攻击 slot (Compose zeroed its direct damage and scaled its cost): no term below brings damage back, and its
    // delivery's compensation joins the passive terms.
    const bool bNonAttack=Source.Kind==ELDCombatSourceKind::Learned && Projection.NonAttackActives.Contains(Source.DefinitionId);
    // Modular skill crafting: a crafted host first takes the payload and bound costs of its build cards (LDSkillCraft); their
    // workshop modifiers (reshape) then apply below like any other card on this skill.
    const FLDDemoAbilityDefinition* Host=nullptr;
    if (Source.Kind==ELDCombatSourceKind::Learned && Content)
    {
        FString LookupError;
        if (!Content->FindAbilityByName(Source.DefinitionId,Host,LookupError)) { Host=nullptr; }
        if (Host && !LDSkillCraft::Compose(Projection,Source.DefinitionId,*Content,Terms.Target.Mode,Values,Terms.WindupMs,Error))
        { return false; }
    }
    // build_wall 筑墙: the composed wall's whole length is the base its cap holds every area growth below and at release to.
    if (Content) { Terms.WallLengthCap=WallLengthCap(Values,Content->Get().Parameters.Slots.WallLengthCapBp); }
    const int32 Slot=Host ? LDProgression::CraftedSlot(*Host) : INDEX_NONE;
    const auto Has=[&Values](ELDDemoEffectOp Op)
    { return Values.Effects.ContainsByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==Op; }); };
    // 淫人王 step 2 (FLDBrawlCombat::bPush): the E slot pushes on its own (DUEL.AcePush) unless its cards already push or pull;
    // the push this release starts from (before its cards grow it) is the base its card growth is capped against.
    const FLDBrawlCombat* Duel=Content && Content->Get().Combat.AnyOn() ? &Content->Get().Combat : nullptr;
    if (Duel && Duel->bPush && Source.Kind==ELDCombatSourceKind::Learned)
    {
        if (Slot==FLDDemoSlotParameters::AceSlot && Duel->AcePushCm>0 && !Has(ELDDemoEffectOp::Knockback) && !Has(ELDDemoEffectOp::Pull))
        {
            FLDDemoEffectDefinition& Push=Values.Effects.AddDefaulted_GetRef();
            Push.Opcode=uint16(ELDDemoEffectOp::Knockback);
            Push.DistanceCm=FLDDemoRational{int64(Duel->AcePushCm),1};
            Push.DurationMs=LDCombatDuel::PushMs(Duel->AcePushCm);
        }
        if (const FLDDemoEffectDefinition* Push=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& Effect)
            { return Effect.GetOp()==ELDDemoEffectOp::Knockback; }))
        { Terms.DuelPushBaseCm=Cm(Push->DistanceCm); }
        Terms.bAllInKeepsDistance=false;
    }
    // A build card's pull leaves the value set and turns the skill's push toward the caster.
    if (const int32 Index=Values.Effects.IndexOfByPredicate([](const FLDDemoEffectDefinition& Effect)
        { return Effect.GetOp()==ELDDemoEffectOp::Pull; }); Index!=INDEX_NONE)
    {
        FLDPassiveEffectRef Pull;
        Pull.Source.Kind=Source.Kind;
        Pull.Source.DefinitionId=Source.DefinitionId;
        Pull.Effect=Values.Effects[Index];
        Values.Effects.RemoveAt(Index);
        if (Has(ELDDemoEffectOp::Knockback)) { Terms.Pull=Pull; Terms.PullTerms=Pull.Effect; }
    }
    TArray<FLDPassiveEffectRef> Repeats, HPCosts, Splits;
    if (!CollectCardEffects(Projection,ELDDemoEffectOp::AutoRecast,Content,Repeats,Error)
        || !CollectCardEffects(Projection,ELDDemoEffectOp::HpCost,Content,HPCosts,Error)
        || !CollectCardEffects(Projection,ELDDemoEffectOp::DashSplit,Content,Splits,Error))
    { return false; }
    // The body's dash cards act on a learned skill only while its release dashes its caster.
    const bool bSkillDash=Source.Kind==ELDCombatSourceKind::Learned && Has(ELDDemoEffectOp::Dash);
    for (TArray<FLDPassiveEffectRef>* Refs : {&Repeats,&HPCosts,&Splits})
    { Refs->RemoveAll([&Source,bSkillDash](const FLDPassiveEffectRef& Ref) { return !Ref.Targets(Source,bSkillDash); }); }
    // K12: health instead of momentum (copies add their health per momentum).
    for (const FLDPassiveEffectRef& Ref : HPCosts) { Terms.HPCostBpPerMomentum+=Ref.Effect.RatioBp; }
    // K06: one repeat per copy, each at the card's share and after its delay.
    for (const FLDPassiveEffectRef& Ref : Repeats)
    {
        ++Terms.AutoRecasts;
        Terms.AutoRecastDelayMs=FMath::Max(Terms.AutoRecastDelayMs,Ref.Effect.DelayMs);
        Terms.AutoRecastScaleBp=FMath::Max(Terms.AutoRecastScaleBp,Ref.Effect.MultiplierBp);
    }
    // Phase 2E 连珠炮: the host's release fires a barrage. Product decision 2026-12: it shares its skill with a repeat (再来一遍,
    // which replays the whole barrage, ScheduleBarrage) and a fan (天女散花 or a fanning recipe: every shot fans). Copies add no
    // shots; Review1-A: a further copy adds its follow-up share at the copy share (LDEffectOps::ScaleCopy, 40% + 65% x 40%),
    // never past a whole shot.
    if (Source.Kind==ELDCombatSourceKind::Learned)
    {
        TArray<FLDPassiveEffectRef> Barrages;
        if (!CollectCardEffects(Projection,ELDDemoEffectOp::RapidFire,Content,Barrages,Error)) { return false; }
        Barrages.RemoveAll([&Source](const FLDPassiveEffectRef& Ref) { return !Ref.Targets(Source); });
        if (!Barrages.IsEmpty())
        {
            const FLDDemoEffectDefinition& Fire=Barrages[0].Effect;
            const FLDDemoRational& Speed=Projection.Final.AttackSpeed;
            const double Rate=Speed.Denominator>0 ? double(Speed.Numerator)/double(Speed.Denominator) : 0.;
            Terms.BarrageShots=BarrageShots(Fire.Count,Fire.BasicCount,Rate,Cm(Fire.StepRate));
            Terms.BarrageWindowMs=Fire.DurationMs;
            Terms.BarrageScaleBp=0;
            for (const FLDPassiveEffectRef& Ref : Barrages) { Terms.BarrageScaleBp+=FMath::Max<int64>(Ref.Effect.RatioBp,0); }
            Terms.BarrageScaleBp=FMath::Min<int64>(Terms.BarrageScaleBp,10000);
            Terms.BarrageBreakBp=Fire.MultiplierBp;
        }
    }
    // The anti-crash cap (LDSkillCraft::MaxProjectilesPerCast): the cast's releases (its first, its barrage's follow-ups and
    // their repeats) times the flights or landings each fans stay within the cap; repeats go first, then the fan narrows.
    if (Source.Kind==ELDCombatSourceKind::Learned)
    {
        Terms.BarrageShots=FMath::Min(Terms.BarrageShots,LDSkillCraft::MaxProjectilesPerCast);
        const int32 Shots=FMath::Max(Terms.BarrageShots,1);
        Terms.AutoRecasts=LDSkillCraft::CastRepeats(Terms.AutoRecasts,Shots);
        LDSkillCraft::CapFan(Values,LDSkillCraft::CastFlightCap(Terms.AutoRecasts,Shots));
    }
    // D05 两段冲刺: each copy adds a dash charge (the innate D's or a learned skill's dash; ActiveChargesOf) and one dash runs the
    // card's distance (ScaleInnateDash for D; a learned skill's dash takes it here, and the cards below grow it as they grow
    // the skill's dash).
    if ((Source.Kind==ELDCombatSourceKind::Innate || bSkillDash) && !Splits.IsEmpty())
    {
        Terms.DashExtraCharges=Splits.Num();
        Terms.DashChargeDistanceCm=Splits[0].Effect.DistanceCm;
        for (FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            if (bSkillDash && Effect.GetOp()==ELDDemoEffectOp::Dash) { Effect.DistanceCm=Terms.DashChargeDistanceCm; }
        }
    }
    // Issue #292 P5: K07 grows the host's areas, flight radius and line width; K10 its cast range; K11 its control times (still
    // diminished); D07 lengthens the D dash. Copies add their deltas into one multiplier each.
    TArray<FLDPassiveEffectRef> Reshapes, Rams;
    if (!CollectCardEffects(Projection,ELDDemoEffectOp::Reshape,Content,Reshapes,Error)
        || !CollectCardEffects(Projection,ELDDemoEffectOp::DashRam,Content,Rams,Error))
    { return false; }
    Reshapes.RemoveAll([&Source](const FLDPassiveEffectRef& Ref) { return !Ref.Targets(Source); });
    Rams.RemoveAll([&Source,bSkillDash](const FLDPassiveEffectRef& Ref) { return !Ref.Targets(Source,bSkillDash); });
    int64 AreaDeltaBp=0, RangeBp=0, ControlBp=0;
    for (const FLDPassiveEffectRef& Ref : Reshapes)
    {
        AreaDeltaBp+=Ref.Effect.MultiplierBp>0 ? Ref.Effect.MultiplierBp-10000 : 0;
        RangeBp+=Ref.Effect.RatioBp;
        ControlBp+=Ref.Effect.CostRatioBp;
    }
    // stat_scale (build cards on this skill): the caster's projected stat grows one term of the release, read every time the
    // terms compile (so the release snapshot keeps it). Flat terms add Stat x ratio; area and control add their share to K07's
    // and K11's multipliers (at most +100% per copy).
    if (Source.Kind==ELDCombatSourceKind::Learned)
    {
        TArray<FLDPassiveEffectRef> Scales;
        if (!CollectCardEffects(Projection,ELDDemoEffectOp::StatScale,Content,Scales,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Scales)
        {
            if (Ref.TargetKind!=ELDCardTargetKind::Skill || !Ref.Targets(Source)) { continue; }
            const int64 StatP2=LDSkillCraft::ScaleStatP2(Projection.Final,ELDSkillScaleStat(Ref.Effect.ScaleStat));
            int64 AmountP2=LDSkillCraft::ShareP2(StatP2,Ref.Effect.RatioBp);
            const auto AddTo=[&Values,AmountP2](ELDDemoEffectOp Op, bool bCreate)
            {
                FLDDemoEffectDefinition* Row=Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& E) { return E.GetOp()==Op; });
                if (!Row && bCreate)
                {
                    Row=&Values.Effects.AddDefaulted_GetRef();
                    Row->Opcode=static_cast<uint16>(Op);
                }
                if (Row && AmountP2>0 && Row->BaseP2<=MAX_int64-AmountP2) { Row->BaseP2+=AmountP2; }
            };
            switch (ELDSkillScaleTerm(Ref.Effect.ScaleTerm))
            {
            case ELDSkillScaleTerm::Damage: if (!bNonAttack) { AddTo(ELDDemoEffectOp::Damage,false); } break;
            case ELDSkillScaleTerm::Shield: AddTo(ELDDemoEffectOp::Shield,false); break;
            // The knockback's BaseP2 is the damage its pushed body takes when the push is stopped (WatchKnockbackImpact).
            case ELDSkillScaleTerm::ImpactDamage: AddTo(ELDDemoEffectOp::Knockback,false); break;
            // Momentum per native hit, a momentum_gain rider (the release's refund cap applies).
            case ELDSkillScaleTerm::Momentum: AddTo(ELDDemoEffectOp::MomentumGain,true); break;
            case ELDSkillScaleTerm::Area: AreaDeltaBp+=LDSkillCraft::ScaleDeltaBp(StatP2,Ref.Effect.RatioBp); break;
            case ELDSkillScaleTerm::Control: ControlBp+=LDSkillCraft::ScaleDeltaBp(StatP2,Ref.Effect.RatioBp); break;
            // Knockback and pull distance, x(1 + share) per copy (a pull turns the same knockback).
            case ELDSkillScaleTerm::Knockback:
            {
                const int64 PushBp=10000+LDSkillCraft::ScaleDeltaBp(StatP2,Ref.Effect.RatioBp);
                // The kick of the bags this release leaves grows as a push would (rule B).
                Terms.TravelPushDeltaBp+=PushBp-10000;
                Terms.PushScaleBp=Share(Terms.PushScaleBp,PushBp);
                for (FLDDemoEffectDefinition& Effect : Values.Effects)
                {
                    if (Effect.GetOp()==ELDDemoEffectOp::Knockback && Effect.DistanceCm.Numerator>0)
                    { Effect.DistanceCm=ScaleRational(Effect.DistanceCm,PushBp); }
                }
                if (Terms.PullTerms.IsSet() && Terms.PullTerms->DistanceCm.Numerator>0)
                { Terms.PullTerms->DistanceCm=ScaleRational(Terms.PullTerms->DistanceCm,PushBp); }
                break;
            }
            // Flat cm (cm/s) of the stat: the flight's speed before its shape factors, and the push distance of a knocked body; what
            // else the release sends travelling (its caster's dash, leap or recoil, its kicked bags) goes as much faster (rule B).
            case ELDSkillScaleTerm::FlightSpeed:
            {
                FLDDemoRational& Speed=Terms.Target.ProjectileSpeedCmPerSec;
                if (AmountP2>0 && Speed.Denominator>0) { Speed=Reduce(Speed.Numerator*100+AmountP2*Speed.Denominator,Speed.Denominator*100); }
                if (AmountP2>0) { Terms.TravelSpeedBonusCmPerSec+=double(AmountP2)/100.; }
                for (FLDDemoEffectDefinition& Effect : Values.Effects)
                {
                    if (Effect.GetOp()!=ELDDemoEffectOp::DashBack || AmountP2<=0 || Effect.DurationMs<=0
                        || Effect.DistanceCm.Numerator<=0 || Effect.DistanceCm.Denominator<=0) { continue; }
                    const double Distance=double(Effect.DistanceCm.Numerator)/double(Effect.DistanceCm.Denominator);
                    const double Faster=Distance*1000./double(Effect.DurationMs)+double(AmountP2)/100.;
                    Effect.DurationMs=FMath::Max<int64>(1,FMath::RoundToInt64(Distance*1000./Faster));
                }
                break;
            }
            case ELDSkillScaleTerm::KnockbackDistance:
                if (Ref.Effect.DurationMs>0)
                {
                    Terms.bUsesRunUp=true;
                    const double Charge=FMath::Clamp(Terms.RunUp.NetCm/Cm(Ref.Effect.DistanceCm),0.,1.);
                    AmountP2=FMath::FloorToInt64(Terms.RunUp.SpeedCmPerSec*double(Ref.Effect.RatioBp)*Charge/100.);
                }
                if (AmountP2>0) { Terms.PushAddCm+=double(AmountP2)/100.; }
                for (FLDDemoEffectDefinition& Effect : Values.Effects)
                {
                    if (Effect.GetOp()!=ELDDemoEffectOp::Knockback || Effect.DistanceCm.Numerator<=0 || AmountP2<=0) { continue; }
                    Effect.DistanceCm=Reduce(Effect.DistanceCm.Numerator*100+AmountP2*Effect.DistanceCm.Denominator,Effect.DistanceCm.Denominator*100);
                }
                // A pull turns the push, so it pulls that much farther instead of flinging the extra.
                if (Terms.PullTerms.IsSet() && AmountP2>0 && Terms.PullTerms->DistanceCm.Numerator>0)
                {
                    FLDDemoRational& Pull=Terms.PullTerms->DistanceCm;
                    Pull=Reduce(Pull.Numerator*100+AmountP2*Pull.Denominator,Pull.Denominator*100);
                }
                break;
            // The release's native hits crit at this share of the caster's crit chance (bp), with the usual crit multiplier.
            case ELDSkillScaleTerm::Crit: Terms.SkillCritChanceBp+=AmountP2; break;
            default: break;
            }
        }
    }
    // 白板五维线性共鸣: the blank's own ap_ratio share of the damage row reads every stat by its invested points
    // (BlankScaleTermP2), folded into the base like the CARDS term below; the cards' own ratios stay on the row.
    if (Slot!=INDEX_NONE && !bNonAttack && Content)
    {
        const FLDDemoEffectDefinition* BlankRow=Host->Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& E) { return E.GetOp()==ELDDemoEffectOp::Damage; });
        FLDDemoEffectDefinition* Row=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& E) { return E.GetOp()==ELDDemoEffectOp::Damage; });
        const int64 RatioBp=BlankRow && Row ? FMath::Min(FMath::Max<int64>(BlankRow->APRatioBp,0),Row->APRatioBp) : 0;
        if (RatioBp>0)
        {
            const FLDDemoContentDefinitions& Defs=Content->Get();
            const int64 TermP2=BlankScaleTermP2(Projection.StatPoints,ScaleFinal ? *ScaleFinal : Projection.Final,Defs.Parameters.Slots,
                BrainsAPPerPointP2(Defs),RatioBp);
            Row->APRatioBp-=RatioBp;
            if (TermP2>0 && Row->BaseP2<=MAX_int64-TermP2) { Row->BaseP2+=TermP2; }
        }
    }
    // CARDS.SkillScale*: every distinct build card on this skill adds its stat's term to the skill's damage row (part of the
    // base damage, after level growth, so it takes the package's multipliers but not the growth). No damage row, no term.
    if (Source.Kind==ELDCombatSourceKind::Learned && !bNonAttack && Content)
    {
        FLDDemoEffectDefinition* Row=Values.Effects.FindByPredicate([](const FLDDemoEffectDefinition& E) { return E.GetOp()==ELDDemoEffectOp::Damage; });
        int64 TermP2=0;
        if (Row && !CardScaleTermP2(Projection,Source.DefinitionId,ELDCardTargetKind::Skill,*Content,TermP2,Error,ScaleFinal)) { return false; }
        if (Row && TermP2>0 && Row->BaseP2<=MAX_int64-TermP2) { Row->BaseP2+=TermP2; }
    }
    // The generic passives (body cards) read this learned release's composed delivery and effects, never its ability id:
    // delivery_amp on the skills of its delivery. Copies and cards add their deltas into one multiplier per term (every term
    // at most doubles per copy).
    FLDSkillPassiveTerms Passives;
    if (Source.Kind==ELDCombatSourceKind::Learned)
    {
        TArray<FLDPassiveEffectRef> DeliveryAmps;
        if (!CollectCardEffects(Projection,ELDDemoEffectOp::DeliveryAmp,Content,DeliveryAmps,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : DeliveryAmps)
        {
            // A body card shapes every learned skill, a build card only its own host.
            if (Ref.TargetKind==ELDCardTargetKind::Body || (Ref.TargetKind==ELDCardTargetKind::Skill && Ref.Targets(Source)))
            { LDSkillCraft::AddPassive(Terms.Target.Mode,Ref.Effect,Passives); }
        }
        // charge (a build card, its own host only): the charged release reaches, spreads and pushes RatioBp further (its
        // package grows at release, ReleaseAbility).
        TArray<FLDPassiveEffectRef> Charges;
        if (!CollectCardEffects(Projection,ELDDemoEffectOp::Charge,Content,Charges,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Charges)
        {
            if (Ref.TargetKind!=ELDCardTargetKind::Skill || !Ref.Targets(Source)) { continue; }
            Passives.AreaBp+=Ref.Effect.RatioBp;
            Passives.ReachBp+=Ref.Effect.RatioBp;
            Passives.PushBp+=Ref.Effect.RatioBp;
        }
        if (bNonAttack && Content) { LDSkillCraft::AddNonAttack(Content->Get().Parameters.NonAttack,Passives); }
        AreaDeltaBp+=Passives.AreaBp;
    }
    // 战术专精's area grows the covered ground (Review1-A): radii by the root of its factor, band widths by the factor itself;
    // every other area term grows both alike.
    if (AreaDeltaBp>0 || Passives.SurfaceBp>0)
    {
        const int64 DeltaBp=FMath::Max<int64>(AreaDeltaBp,0), SurfaceBp=FMath::Max<int64>(Passives.SurfaceBp,0);
        ScaleReleaseArea(Terms,10000+DeltaBp+LDSkillCraft::RadiusDeltaBp(SurfaceBp),10000+DeltaBp+SurfaceBp);
    }
    if (RangeBp>0)
    {
        LDQuantity::ForEachTarget(ELDQty::Reach,Terms.Target,[RangeBp](FLDDemoRational& Cm) { Cm=ScaleRational(Cm,10000+RangeBp); });
        // A release without a cast range of its own reaches with its caster's moves (LDQuantity::MovesTakeReach).
        if (LDQuantity::MovesTakeReach(Terms.Target.Mode)) { LDSkillCraft::StretchSelfMoves(Values,RangeBp,0); }
    }
    if (ControlBp>0)
    {
        for (FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            if (Effect.IsControl()) { Effect.DurationMs=Share(Effect.DurationMs,10000+ControlBp); }
            // K11 also lengthens a control another delivery carries.
            else if (int64* Composed=Effect.ComposedControlMs()) { *Composed=Share(*Composed,10000+ControlBp); }
        }
    }
    LDSkillCraft::ApplyPassives(Passives,Terms.Target,Values,Terms.PullTerms);
    if (Passives.PushBp>0)
    {
        Terms.PushScaleBp=Share(Terms.PushScaleBp,10000+Passives.PushBp);
        Terms.PushAddCm*=double(10000+Passives.PushBp)/10000.;
    }
    // D07: the dash runs farther (the innate D through DashScaleBp; a learned skill's dash, each segment of a split one too,
    // in its values).
    if (!Rams.IsEmpty())
    {
        int64 RamBp=0;
        for (const FLDPassiveEffectRef& Ref : Rams) { RamBp+=Ref.Effect.RatioBp; }
        if (Source.Kind==ELDCombatSourceKind::Innate) { Terms.DashScaleBp=Share(Terms.DashScaleBp,10000+RamBp); }
        for (FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            if (bSkillDash && Effect.GetOp()==ELDDemoEffectOp::Dash && Effect.DistanceCm.Numerator>0)
            { Effect.DistanceCm=ScaleRational(Effect.DistanceCm,10000+RamBp); }
        }
    }
    // stat_scale flight_speed (rule B): a skill's dash covers its (final) distance that much faster. Folded in here so the build
    // page shows the time a release runs; the release itself only clamps and scales the distance (ice, an enemy ahead).
    if (Source.Kind==ELDCombatSourceKind::Learned && Terms.TravelSpeedBonusCmPerSec>0.)
    {
        for (FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            if (Effect.GetOp()!=ELDDemoEffectOp::Dash || Effect.DurationMs<=0 || Effect.DistanceCm.Numerator<=0
                || Effect.DistanceCm.Denominator<=0) { continue; }
            const double Distance=double(Effect.DistanceCm.Numerator)/double(Effect.DistanceCm.Denominator);
            const double Speed=Distance*1000./double(Effect.DurationMs);
            Effect.DurationMs=FMath::Max<int64>(1,FMath::RoundToInt64(Distance*1000./(Speed+Terms.TravelSpeedBonusCmPerSec)));
        }
    }
    // 势大力沉: a learned directional flight faster than its slot's blank adds flight damage and first-contact push (战术专精
    // adds no flight speed).
    if (Source.Kind==ELDCombatSourceKind::Learned && Content && Terms.Target.Mode==ELDDemoTargetMode::DirectionProjectile)
    {
        const FLDDemoAbilityDefinition* Blank=nullptr;
        FString LookupError;
        if (Content->FindAbilityByName(Source.DefinitionId,Blank,LookupError) && Blank
            && Blank->Target.Mode==ELDDemoTargetMode::DirectionProjectile)
        {
            const FLDDemoContentParameters& P=Content->Get().Parameters;
            Terms.BlankFlightCmPerSec=Cm(Blank->Target.ProjectileSpeedCmPerSec);
            const LDSkillCraft::FKinetic Kinetic=LDSkillCraft::Kinetic(P.Flight,FlightSpeedCmPerSec(Terms.Target,Values),
                Terms.BlankFlightCmPerSec);
            Terms.KineticDamageBp=Kinetic.DamageBp;
            Terms.KineticPushBp=Kinetic.PushBp;
        }
    }
    // 淫人王 step 2: flight speed, landing delay and the lock-on face (LDCombatDuel::ShapeRelease); after the 势大力沉 terms,
    // which compare the flight with its blank and scale with both.
    if (Duel && Source.Kind==ELDCombatSourceKind::Learned) { LDCombatDuel::ShapeRelease(*Duel,Terms); }
    // 王牌·E: every release of the E slot carries one native empowerment (SKILL.Ace*): its shapes grow by AceShapeScaleBp
    // and its push pinned on a wall is upgraded to an AceWallStunMs true stun (WallImpactOutcome).
    if (Slot==FLDDemoSlotParameters::AceSlot && Content)
    {
        const FLDDemoSlotParameters& Slots=Content->Get().Parameters.Slots;
        if (Slots.AceShapeScaleBp>10000) { ScaleReleaseArea(Terms,Slots.AceShapeScaleBp); }
        for (FLDDemoEffectDefinition& Effect : Values.Effects)
        {
            if (Effect.GetOp()==ELDDemoEffectOp::Knockback) { Effect.ExtraDurationMs=FMath::Max(Effect.ExtraDurationMs,Slots.AceWallStunMs); }
        }
        Terms.bAceEmpowered=true;
    }
    // Phase 2C 重招: a heavy move of a learned skill winds up at least its carrier's commitment window.
    if (Source.Kind==ELDCombatSourceKind::Learned && Content) { ApplyCommitWindow(Content->Get().Parameters,Terms); }
    if (Values.CooldownMs<0 || Terms.PackageScaleBp<=0 || Terms.DashScaleBp<=0 || Terms.CooldownScaleBp<0)
    {
        Error=FString::Printf(TEXT("The cards on %s compile to a negative cooldown or a non-positive multiplier."),*LDLog::Source(Source));
        return false;
    }
    return true;
}

void LDCombatSourceRules::ScaleReleaseEffects(FLDCombatActiveTerms& Terms, int64 ShareBp, bool bDistances)
{
    using namespace LDCombatCardsDetail;
    if (ShareBp<=0 || ShareBp==10000) { return; }
    const auto Value=[ShareBp](int64& Out) { if (Out>0) { Out=Out/10000*ShareBp+Out%10000*ShareBp/10000; } };
    // A time that was set stays at least a millisecond.
    const auto Time=[&Value](int64& Out) { if (Out>0) { Value(Out); Out=FMath::Max<int64>(Out,1); } };
    const auto Cm=[ShareBp](FLDDemoRational& Out) { if (Out.Numerator>0 && Out.Denominator>0) { Out=ScaleRational(Out,ShareBp); } };
    for (FLDDemoEffectDefinition& Effect : Terms.Values.Effects)
    {
        const ELDDemoEffectOp Op=Effect.GetOp();
        switch (Op)
        {
        case ELDDemoEffectOp::Shield: case ELDDemoEffectOp::Heal: case ELDDemoEffectOp::Bleed:
            for (int64* Amount : {&Effect.BaseP2,&Effect.ADRatioBp,&Effect.APRatioBp,&Effect.MaxHPRatioBp,&Effect.ResistRatioBp})
            { Value(*Amount); }
            break;
        case ELDDemoEffectOp::SelfBuff:
            for (FLDDemoStatBonus& Stat : Effect.Stats) { Value(Stat.Amount); Cm(Stat.Cm); }
            for (FLDDemoStatPackage& Package : Effect.ByStat)
            {
                Value(Package.ReceiveBp);
                for (FLDDemoStatBonus& Stat : Package.Stats) { Value(Stat.Amount); Cm(Stat.Cm); }
            }
            break;
        case ELDDemoEffectOp::Stun: case ELDDemoEffectOp::Slow: case ELDDemoEffectOp::ZoneSlow: Time(Effect.DurationMs); break;
        default: break;
        }
        if (int64* Composed=Effect.ComposedControlMs()) { Time(*Composed); }
        if (bDistances && Op==ELDDemoEffectOp::Knockback) { Cm(Effect.DistanceCm); Time(Effect.DurationMs); }
        if (bDistances && !LDQuantity::EffectFields(Op,ELDQty::Reach).IsEmpty()) { Cm(Effect.DistanceCm); Time(Effect.DurationMs); }
    }
    if (bDistances && Terms.PullTerms.IsSet()) { Cm(Terms.PullTerms->DistanceCm); Time(Terms.PullTerms->DurationMs); }
    if (bDistances) { Terms.PushScaleBp=Share(Terms.PushScaleBp,ShareBp); Terms.PushAddCm*=double(ShareBp)/10000.; }
}

int64 LDCombatSourceRules::GrowByBp(int64 Value, int64 GrowBp)
{
    return Value/10000*GrowBp+Value%10000*GrowBp/10000;
}

LDCombatSourceRules::FLDReleaseGrowth LDCombatSourceRules::ReleaseGrowth(const FLDDemoAbilityValues& Values, const FLDReleaseGrowthInput& Input)
{
    FLDReleaseGrowth Out;
    const auto Find=[&Values](ELDDemoEffectOp Op)->const FLDDemoEffectDefinition*
    {
        return Values.Effects.FindByPredicate([Op](const FLDDemoEffectDefinition& Effect) { return Effect.GetOp()==Op; });
    };
    // all_in pays the whole bar and grows the package by the paid share of the cost (at most its cap, never below x1: beside
    // 血契 the cost is paid in health and the bar it spends may be short of it).
    if (const FLDDemoEffectDefinition* AllIn=Input.bAllIn ? Find(ELDDemoEffectOp::AllIn) : nullptr; AllIn && Values.MomentumCostP2>0)
    {
        Out.AllInBp=FMath::Max<int64>(10000,FMath::Min(AllIn->MultiplierBp, Input.PaidP2<=MAX_int64/10000
            ? Input.PaidP2*10000/Values.MomentumCostP2 : AllIn->MultiplierBp));
    }
    // charge: the charged release grows RatioBp.
    if (const FLDDemoEffectDefinition* Charge=Input.bCharge ? Find(ELDDemoEffectOp::Charge) : nullptr)
    {
        Out.ChargeBp=10000+Charge->RatioBp;
    }
    // low_hp_amp: every whole tenth of missing health adds its ratio.
    if (const FLDDemoEffectDefinition* Low=Find(ELDDemoEffectOp::LowHpAmp); Low && Input.MaxHpP2>0)
    {
        const int64 MissingTenths=FMath::Clamp<int64>((Input.MaxHpP2-Input.HpP2)*10/Input.MaxHpP2, 0, 10);
        Out.LowHpBp+=MissingTenths*Low->RatioBp;
    }
    Out.bTallyDouble=Input.bTallyDue;
    Out.CapBp=Input.CapBp;
    return Out;
}

bool LDCombatSourceRules::HoldsAmp(const FLDBrawlBuild& Rules, const FLDAttributeProjection& Projection, FName Active)
{
    return !Active.IsNone() && Projection.InstalledCards.ContainsByPredicate([&Rules,Active](const FLDInstalledCardTerm& Card)
    { return Card.TargetKind==ELDCardTargetKind::Skill && Card.Active==Active && Rules.AmpCards.Contains(Card.CardId); });
}

int64 LDCombatSourceRules::ReleasePackageBp(int64 CompiledBp, const FLDReleaseGrowth& Growth, bool* bOutClamped)
{
    int64 GrowthBp=10000;
    for (const int64 Step : {Growth.AllInBp, Growth.ChargeBp, Growth.AmpBp()}) { GrowthBp+=FMath::Max<int64>(Step-10000,0); }
    const bool bGrowthCut=GrowthBp>Growth.CapBp;
    const int64 Bp=GrowthBp==10000 ? CompiledBp : GrowByBp(CompiledBp, FMath::Min(GrowthBp,Growth.CapBp));
    const bool bClamped=bGrowthCut || Bp>ReleasePackageCapBp;
    if (bOutClamped) { *bOutClamped=bClamped; }
    return FMath::Min(Bp,ReleasePackageCapBp);
}

bool LDCombatSourceRules::ApplyReleaseGrowth(FLDCombatActiveTerms& Terms, const FLDReleaseGrowth& Growth)
{
    // 淫人王 step 2: 梭哈 grows no distance there (FLDBrawlCombat::bPush).
    ScaleReleaseEffects(Terms, Growth.AllInBp, Terms.bAllInKeepsDistance);
    ScaleReleaseEffects(Terms, Growth.ChargeBp, false);
    if (const int64 AmpBp=Growth.AmpBp(); AmpBp!=10000)
    {
        for (FLDDemoEffectDefinition& Row : Terms.Values.Effects)
        {
            if (Row.GetOp()==ELDDemoEffectOp::Stun) { Row.DurationMs=GrowByBp(Row.DurationMs, AmpBp); }
        }
    }
    bool bClamped=false;
    Terms.PackageScaleBp=ReleasePackageBp(Terms.PackageScaleBp, Growth, &bClamped);
    return bClamped;
}

void LDCombatSourceRules::ScaleInnateDash(FLDInnateDashTerms& Dash, const FLDCombatActiveTerms& Terms)
{
    Dash.DistanceCm.Numerator*=Terms.DashScaleBp;
    Dash.DistanceCm.Denominator*=10000;
    Dash.CooldownMs=Dash.CooldownMs/10000*Terms.CooldownScaleBp+Dash.CooldownMs%10000*Terms.CooldownScaleBp/10000;
    // D05: one dash runs the card's distance, grown by the dash's distance multiplier too.
    if (Terms.DashExtraCharges>0 && Terms.DashChargeDistanceCm.Denominator>0)
    {
        Dash.DistanceCm=Terms.DashChargeDistanceCm;
        Dash.DistanceCm.Numerator*=Terms.DashScaleBp;
        Dash.DistanceCm.Denominator*=10000;
    }
}

bool ALDCombatDirector::ReleaseFactors(const FLDBodyCombatState& Body, const FLDCombatEntityRecord& Record,
    const FLDCombatSourceRef& Source, const FLDCombatTrack* Track, int64 NowMs, TArray<FLDDamageFactor>& Out, FString& Error) const
{
    Out.Reset();
    if (Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    TArray<FLDPassiveEffectRef> Flat, Idle, Growth;
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::SkillDamageFactor,Source,Flat,Error)
        || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::IdleReadyAmp,Source,Idle,Error)
        || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::SkillGrowth,Source,Growth,Error))
    { return false; }
    // K09/K12: a fixed factor of the skill.
    for (const FLDPassiveEffectRef& Ref : Flat) { Out.Add({Ref.Key,Ref.Effect.RatioBp}); }
    // K16: every full interval the skill stood ready and idle (from its real ReadyAt), without a cap.
    for (const FLDPassiveEffectRef& Ref : Idle)
    {
        if (!Track || Track->ReadyAtMs>NowMs || Ref.Effect.IntervalMs<=0) { continue; }
        const int64 From=FMath::Max3<int64>(Track->ReadyAtMs,0,IdleCountFloorMs(Body,NowMs));
        const int64 Steps=(NowMs-From)/Ref.Effect.IntervalMs;
        if (Steps>0) { Out.Add({Ref.Key,Steps*Ref.Effect.RatioBp}); }
    }
    // K17: every contender hit layer of the host this match (Phase 2E: grown faster, lost in part on a death).
    for (const FLDPassiveEffectRef& Ref : Growth)
    {
        const int64* HostLayers=Record.CardGrowth.SkillLayersC.Find(Ref.Serial);
        if (HostLayers && *HostLayers>0) { Out.Add({Ref.Key,*HostLayers*Ref.Effect.RatioBp/100}); }
    }
    // K18: every release of another skill within the card's window adds its share.
    TArray<FLDPassiveEffectRef> Combos;
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::RecentCastAmp,Source,Combos,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Combos)
    {
        int64 Others=0;
        for (const TPair<FName,int64>& Cast : Body.RecentCasts)
        {
            Others+=Cast.Key!=Source.DefinitionId && Cast.Value<=NowMs && NowMs-Cast.Value<=Ref.Effect.IntervalMs ? 1 : 0;
        }
        if (Others>0) { Out.Add({Ref.Key,Others*Ref.Effect.RatioBp}); }
    }
    // card_martial_scholar: basic hit while holding >=40 BonusAD and >=60 AP armed next skill for +skill_bonus.
    if (Body.ScholarSkillUntilMs>NowMs)
    {
        TArray<FLDPassiveEffectRef> Scholars;
        if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::MartialScholar,Scholars,Error)) { return false; }
        int64 ScholarBp=0;
        for (const FLDPassiveEffectRef& Ref : Scholars) { ScholarBp+=Ref.Effect.RatioBp; }
        if (ScholarBp>0) { Out.Add({Scholars[0].Key,ScholarBp}); }
    }
    return true;
}

bool ALDCombatDirector::HitFactors(FLDBodyCombatState* Source, FLDBodyCombatState& Target, const FLDCombatHit& Hit, int64 NowMs,
    TArray<FLDDamageFactor>& Out, TArray<FLDCombatSetupMark>& OutTaken, FString& Error)
{
    Out=Hit.Factors;
    OutTaken.Reset();
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Damage factors require the approved Demo content."); return false; }
    const bool bHostile=Hit.SourceEntity!=Target.Victim.EntityId;
    if (!bHostile) { return true; }
    // A release's locked factors ride on every native hit of it and on its derived settles (read, never re-triggered).
    if (Hit.CastLedger && (IsNativeDirectHit(Hit) || Hit.bDerived)) { Out.Append(Hit.CastLedger->Factors); }
    if (Hit.CastLedger && Hit.CastLedger->RuneSpellAmpBp > 0 && Hit.HitClass == ELDCombatHitClass::Ability
        && !Hit.bRider && !Hit.bStatusSettle && !Hit.bBurnTick)
    {
        Out.Add({FName(TEXT("rune_spell_damage")), Hit.CastLedger->RuneSpellAmpBp});
    }
    if (Target.Victim.Kind==ELDVictimKind::CampMember && Hit.MonsterMultiplierBp>10000)
    {
        Out.Add({FName(TEXT("monster_multiplier")),Hit.MonsterMultiplierBp-10000});
    }
    // Shatter (shock + chill): the next damaging native skill hit on this life within its window takes more, then the
    // shatter is spent. Zero-damage blows (pushes), riders, reflections, settles and ticks neither take nor spend it.
    const bool bDamaging=Hit.BaseP2>0 || Hit.ADRatioBp>0 || Hit.APRatioBp>0 || Hit.MaxHPRatioBp>0;
    if (Target.ShatterUntilMs>NowMs && Target.ShatterBp>0 && IsNativeDirectHit(Hit) && bDamaging && !Hit.bPeriodic)
    {
        Out.Add({FName(TEXT("reaction_shatter")),Target.ShatterBp});
        Target.ShatterBp=0;
        Target.ShatterUntilMs=0;
    }
    if (!Source) { return true; }
    // Ground states: N1 A1's ice vulnerability and Y23's standing growth.
    GroundFactors(*Source,Target,Out);
    // Issue #292 P5 speed factors: A10 on a primary basic below its attack-speed threshold, Y18 on any damage per step of move
    // speed above the base; K10's far hit of its host.
    {
        TArray<FLDPassiveEffectRef> Speeds;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::SpeedFactor,Speeds,Error)) { return false; }
        const auto Value=[](const FLDDemoRational& V) { return V.Denominator>0 ? double(V.Numerator)/double(V.Denominator) : 0.; };
        const FLDProjectedAttributes& Final=Source->AttributeProjection.Final;
        const bool bPrimary=Hit.HitClass==ELDCombatHitClass::BasicPrimary && !Hit.bRider;
        TMap<FName,int64> SpeedBp;
        for (const FLDPassiveEffectRef& Ref : Speeds)
        {
            int64 Steps=0;
            if (Ref.Effect.Trigger==ELDDemoEffectTrigger::AttackSpeedBelow)
            {
                const double Step=Value(Ref.Effect.StepRate), Below=Value(Ref.Effect.ExtraDistanceCm)-Value(Final.AttackSpeed);
                if (!bPrimary || Step<=0 || Below<=0) { continue; }
                Steps=int64(FMath::FloorToDouble(Below/Step+1e-9));
            }
            else if (Ref.Effect.Trigger==ELDDemoEffectTrigger::MoveSpeedAbove)
            {
                const double Base=Value(Content->Get().Parameters.MoveSpeedCmPerSec.Base), Step=double(Ref.Effect.SecondaryRatioBp)/10000.;
                if (Base<=0 || Step<=0 || Hit.bBurnTick || Hit.bPeriodic) { continue; }
                const double Above=Value(Final.MoveSpeedCmPerSec)/Base-1.;
                if (Above<=0) { continue; }
                Steps=int64(FMath::FloorToDouble(Above/Step+1e-9));
            }
            if (Steps>0) { SpeedBp.FindOrAdd(Ref.Key)+=Steps*Ref.Effect.RatioBp; }
        }
        for (const TPair<FName,int64>& Pair : SpeedBp) { Out.Add({Pair.Key,Pair.Value}); }
        if (IsNativeDirectHit(Hit))
        {
            TArray<FLDPassiveEffectRef> Reaches;
            if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::Reshape,Hit.Source,Reaches,Error)) { return false; }
            const ALDCharacter* SourceActor=ActorOf(*Source);
            const ALDCharacter* TargetActor=ActorOf(Target);
            int64 FarBp=0;
            for (const FLDPassiveEffectRef& Ref : Reaches)
            {
                if (Ref.Effect.SecondaryRatioBp<=0 || !SourceActor || !TargetActor) { continue; }
                if (FVector::Dist2D(FootOf(*SourceActor),FootOf(*TargetActor))>=LDCombatCardsDetail::Cm(Ref.Effect.DistanceCm))
                { FarBp+=Ref.Effect.SecondaryRatioBp; }
            }
            if (FarBp>0) { Out.Add({Reaches[0].Key,FarBp}); }
        }
    }
    // 淫人王 build rules: one amplifier a press (FLDBrawlBuild::AmpsPerRelease), its skill's own first, then the body's, then a
    // waiting 先手铺垫 mark. The mark a press may not use stays on its body for the next one. Off, Press never holds any back.
    FLDCombatPress* const Press=Content->Get().Build.AmpsPerRelease>0 && Hit.CastLedger ? Hit.CastLedger->Press.Get() : nullptr;
    // Y22: every full interval its holder dealt no damage charges the next damage, up to the card's max stacks (Count);
    // damage over time neither takes nor resets it.
    if (!Hit.bBurnTick && !Hit.bDotTick && Source->IdleSinceMs>0 && !(Press && Press->bAmpUsed))
    {
        TArray<FLDPassiveEffectRef> Charges;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::IdleCharge,Charges,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Charges)
        {
            const int64 From=FMath::Max<int64>(Source->IdleSinceMs,IdleCountFloorMs(*Source,NowMs));
            const int64 Steps=FMath::Min<int64>(Ref.Effect.IntervalMs>0 ? (NowMs-From)/Ref.Effect.IntervalMs : 0,Ref.Effect.Count);
            if (Steps>0)
            {
                Out.Add({Ref.Key,Steps*Ref.Effect.RatioBp});
                if (Press) { Press->bAmpUsed=true; }
            }
        }
    }
    // K04: a different skill's native hit takes the holder's marks on this life (and consumes them).
    if (IsNativeDirectHit(Hit) && !Source->SetupMarks.IsEmpty() && !(Press && Press->bAmpUsed))
    {
        TArray<FLDPassiveEffectRef> Setups;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::SetupMark,Setups,Error)) { return false; }
        for (const FLDCombatSetupMark& Mark : Source->SetupMarks)
        {
            if (Mark.Target!=Hit.Target || Mark.ExpiresAtMs<=NowMs || Mark.Host==Hit.Source.DefinitionId) { continue; }
            const FLDPassiveEffectRef* Installed=Setups.FindByPredicate([&Mark](const FLDPassiveEffectRef& Ref)
            { return Ref.Serial==Mark.Serial && Ref.Active==Mark.Host; });
            if (!Installed) { continue; }
            Out.Add({Installed->Key,Installed->Effect.RatioBp});
            OutTaken.Add(Mark);
            // Several marks on one body are one amplifier: this hit takes them all.
            if (Press) { Press->bAmpUsed=true; }
        }
    }
    // card_heavy_mallet (Phase 2E): attack speed past its threshold adds to the third primary punch's damage (+convert_ratio per
    // 1% over it, at most max_ratio; the speed stays). Earlier punches, extra strikes and riders take none.
    if (Hit.HitClass==ELDCombatHitClass::BasicPrimary && Hit.ComboStep==3 && !Hit.bRider && !Hit.bExtraStrike && !Hit.bAttackSpeedStrike)
    {
        int64 MalletBp=0, WallStunMs=0;
        FName MalletKey;
        if (!MalletThirdTerms(Source->AttributeProjection,MalletBp,WallStunMs,MalletKey,Error)) { return false; }
        if (MalletBp>0) { Out.Add({MalletKey,MalletBp}); }
    }
    // #345 card_let_bullets_fly: flying skills and basic_projectile gain +ratio per distance traveled up to max_ratio.
    // A knocked body's impact counts its flight the same way (rule 1). 势大力沉 adds its kinetic damage under the same key
    // (one multiplier, at most SKILL.FlightDamageCap).
    if (Hit.FlightDistanceCm>0. && !Hit.bRider)
    {
        int64 FlightBp=0;
        FName FlightKey;
        const FLDReleaseCardSnapshot* ReleaseCards=Hit.CastLedger ? Hit.CastLedger->ReleaseCards.Get() : nullptr;
        if (!FlightAmpBp(*Source,Hit.Source,ReleaseCards,Hit.FlightDistanceCm,FlightBp,FlightKey,Error)) { return false; }
        FlightBp=LDSkillCraft::FlightDamageBp(Content->Get().Parameters.Flight,FlightBp,Hit.KineticDamageBp);
        if (FlightBp>0 && FlightKey.IsNone()) { FlightKey=FName(TEXT("flight_kinetic")); }
        if (FlightBp>0) { Out.Add({FlightKey,FlightBp}); }
    }
    return true;
}

bool ALDCombatDirector::FlightAmpBp(const FLDBodyCombatState& Holder, const FLDCombatSourceRef& Source,
    const FLDReleaseCardSnapshot* ReleaseCards, double FlownCm, int64& OutBp, FName& OutKey, FString& Error) const
{
    OutBp=0;
    OutKey=NAME_None;
    if (FlownCm<=0.) { return true; }
    TArray<FLDPassiveEffectRef> Flights;
    if (ReleaseCards) { Flights=ReleaseCards->Flights; }
    else if (!HostedOn(Holder.AttributeProjection,ELDDemoEffectOp::ProjectileFlightAmp,Source,Flights,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Flights)
    {
        const double StepCm=LDCombatCardsDetail::Cm(Ref.Effect.DistanceCm);
        if (StepCm<=0.) { continue; }
        const int64 Steps=int64(FMath::FloorToDouble(FlownCm/StepCm+1e-9));
        if (Steps>0) { OutBp+=FMath::Min(Steps*Ref.Effect.RatioBp,Ref.Effect.SecondaryRatioBp); }
    }
    if (OutBp>0) { OutKey=Flights[0].Key; }
    return true;
}

bool ALDCombatDirector::QueueFlightCrash(const FLDCombatKnockbackImpact& Impact, const FLDCombatBodyRef& Target, double FlownCm,
    FString& Error)
{
    const FLDBodyCombatState* Holder=FindBody(Impact.Holder);
    if (!Holder || Holder->bPendingDeath || !Impact.Push) { return true; }
    int64 FlightBp=0;
    FName FlightKey;
    const FLDCombatHit& Push=*Impact.Push;
    const FLDReleaseCardSnapshot* ReleaseCards=Push.CastLedger ? Push.CastLedger->ReleaseCards.Get() : nullptr;
    if (!FlightAmpBp(*Holder,Impact.PushSource,ReleaseCards,FlownCm,FlightBp,FlightKey,Error) || FlightBp<=0) { return Error.IsEmpty(); }
    if (Push.BaseP2<=0 && Push.ADRatioBp<=0 && Push.APRatioBp<=0) { return true; }
    // The skill's own damage package at the amp's share (no on-hit, no riders, not a flight itself: it is not amplified again).
    FLDCombatHit Crash;
    Crash.HitId=FGuid::NewGuid();
    Crash.EffectId=Impact.EffectId;
    Crash.Target=Target;
    Crash.SourceBody=Impact.Holder;
    Crash.SourceEntity=Impact.Holder.Victim.EntityId;
    Crash.CreditOwner=Impact.CreditOwner;
    Crash.Source=Impact.PushSource;
    Crash.HitClass=ELDCombatHitClass::Ability;
    Crash.BaseP2=Push.BaseP2;
    Crash.ADRatioBp=Push.ADRatioBp;
    Crash.APRatioBp=Push.APRatioBp;
    Crash.SourceADP2=Push.SourceADP2;
    Crash.SourceAPP2=Push.SourceAPP2;
    Crash.PackageScaleBp=FlightBp;
    Crash.bAddedDamage=true;
    PendingHits.Add(MoveTemp(Crash));
    LedgerCardTriggered(*Holder,FlightKey);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_FLIGHT_CRASH target=%s holder=%s flown=%.0f share_bp=%lld"),*LDLog::Id(Target.Victim.EntityId),
        *LDLog::Id(Impact.Holder.Victim.EntityId),FlownCm,FlightBp);
    return true;
}

void ALDCombatDirector::MarkEngaged(FLDBodyCombatState& Body, int64 NowMs) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    const int64 WindowMs=Content ? Content->Get().Parameters.Momentum.IdleDelayMs : 0;
    if (!Body.MomentumEngagedAtMs.IsSet() || NowMs-Body.MomentumEngagedAtMs.GetValue()>WindowMs || Body.FightStartedAtMs<=0)
    {
        Body.FightStartedAtMs=NowMs;
    }
    Body.LastCombatAtMs=NowMs;
    Body.MomentumEngagedAtMs=NowMs;
}

int64 ALDCombatDirector::IdleCountFloorMs(const FLDBodyCombatState& Body, int64 NowMs) const
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { return NowMs; }
    const auto& P=Content->Get().Parameters;
    const bool bInFight=Body.MomentumEngagedAtMs.IsSet() && Body.FightStartedAtMs>0
        && NowMs-Body.MomentumEngagedAtMs.GetValue()<=P.Momentum.IdleDelayMs;
    // Out of a fight only the carry counts; inside one, the whole fight plus the carry before it.
    return (bInFight ? Body.FightStartedAtMs : NowMs)-P.Cards.IdleCarryMs;
}

// ---------------------------------------------------------------- basics

bool ALDCombatDirector::OnBasicLanded(FLDBodyCombatState& Body, FLDCombatHit& Primary, TArray<FLDCombatHit>& OutExtra, FString& Error)
{
    using namespace LDCombatCardsDetail;
    OutExtra.Reset();
    const ALDGameMode* Mode=Core();
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Mode || !Content) { Error=TEXT("A landed basic requires the current core and the approved Demo content."); return false; }
    const FLDAttributeProjection& Projection=Body.AttributeProjection;
    const FLDCombatSourceRef Basic{ELDCombatSourceKind::Basic,NAME_None};
    const bool bThird=Primary.ComboStep==3;
    // A04: the third step pushes its primary target away from the holder (a knockback of the basic).
    if (bThird)
    {
        TArray<FLDPassiveEffectRef> Pushes;
        if (!CardsOn(Projection,ELDDemoEffectOp::ComboKnockback,Basic,Pushes,Error)) { return false; }
        if (!Pushes.IsEmpty())
        {
            Primary.KnockbackCm=0;
            for (const FLDPassiveEffectRef& Ref : Pushes) { Primary.KnockbackCm+=Cm(Ref.Effect.DistanceCm); }
            Primary.KnockbackMs=Pushes[0].Effect.DurationMs;
            Primary.bKnockbackFromAnchor=false;
            Primary.KnockbackSource=Basic;
            LedgerCardTriggered(Body,Pushes[0].Key);
        }
        // 淫人王 step 2 (DUEL.Push): a contender's third punch on a contender pushes DUEL.ThirdPush of its own, on top of the
        // cards' push; that whole push is the base its later growth (千斤重锤) is capped against.
        const FLDBrawlCombat& Duel=DuelRules();
        if (Duel.bPush && Duel.ThirdPushCm>0 && Body.Victim.Kind==ELDVictimKind::Contender
            && Primary.Target.Victim.Kind==ELDVictimKind::Contender)
        {
            if (Primary.KnockbackCm<=0.) { Primary.KnockbackMs=LDCombatDuel::PushMs(Duel.ThirdPushCm); Primary.bKnockbackFromAnchor=false; }
            Primary.KnockbackCm+=Duel.ThirdPushCm;
            Primary.KnockbackSource=Basic;
            Primary.DuelPushBaseCm=Primary.KnockbackCm;
        }
    }
    // A11: a magic rider of the primary at its AP ratio (copies add), sharing its crit and factors.
    TArray<FLDPassiveEffectRef> Riders;
    if (!CardsOn(Projection,ELDDemoEffectOp::BasicApRider,Basic,Riders,Error)) { return false; }
    int64 RiderAPBp=0;
    for (const FLDPassiveEffectRef& Ref : Riders) { RiderAPBp+=Ref.Effect.APRatioBp; }
    const auto Rider=[&Primary,&Body,RiderAPBp](const FLDCombatHit& Parent)
    {
        FLDCombatHit Hit=LDCombatCardsDetail::MakeHit(Body,{ELDCombatSourceKind::Card,FName(TEXT("card_scholar_punch"))},Parent.Target,Parent.EffectId);
        Hit.APRatioBp=RiderAPBp;
        Hit.bCritical=Parent.bCritical;
        Hit.Factors=Parent.Factors;
        Hit.bRider=true;
        Hit.OnHitScaleBp=Parent.OnHitScaleBp;
        Hit.bLifesteal=Parent.bLifesteal;
        Hit.LifestealRatioBp=Parent.LifestealRatioBp;
        Hit.CreditOwner=Parent.CreditOwner;
        return Hit;
    };
    // A06: the third step becomes N+1 strikes at the card's share each (one per copy more); all are basic hits.
    if (bThird)
    {
        TArray<FLDPassiveEffectRef> Doubles;
        if (!CardsOn(Projection,ELDDemoEffectOp::ComboDouble,Basic,Doubles,Error)) { return false; }
        if (!Doubles.IsEmpty())
        {
            const int64 ShareBp=Doubles[0].Effect.MultiplierBp;
            Primary.DeliveryScaleBp=Share(Primary.DeliveryScaleBp,ShareBp);
            for (int32 Copy=0; Copy<Doubles.Num(); ++Copy)
            {
                FLDCombatHit Strike=Primary;
                Strike.HitId=FGuid::NewGuid();
                Strike.bExtraStrike=true;
                Strike.KnockbackCm=0;
                Strike.KnockbackMs=0;
                OutExtra.Add(MoveTemp(Strike));
            }
            LedgerCardTriggered(Body,Doubles[0].Key);
        }
    }
    // card_heavy_mallet and card_hands_first together: each keeps CARDS.MalletHandsShare of its conversion (10000 otherwise).
    int64 MalletHandsBp=10000;
    if (!MalletHandsShareBp(Projection,MalletHandsBp,Error)) { return false; }
    // A09: attack speed past the card threshold turns into extra-strike chance (every full 100% is a certain strike).
    TArray<FLDPassiveEffectRef> Overcaps;
    if (!CardsOn(Projection,ELDDemoEffectOp::OvercapExtraHit,Basic,Overcaps,Error)) { return false; }
    if (!Overcaps.IsEmpty())
    {
        const FLDAttributeContributions* Row=Projection.Contributions.FindByPredicate([](const FLDAttributeContributions& Item)
        { return Item.Attribute==ELDProjectedAttribute::AttackSpeed; });
        // The uncapped rate: (base + flats) x (1 + ratios) of the build and the current temporary terms.
        double Uncapped=0;
        if (Row)
        {
            const auto R=[](const FLDDemoRational& V) { return V.Denominator>0 ? double(V.Numerator)/double(V.Denominator) : 0.; };
            const double Flat=R(Row->Base)+R(Row->LevelGrowth.Flat)+R(Row->PermanentChoices.Flat)+R(Row->Cards.Flat)+R(Row->Dev.Flat)+R(Row->Temporary.Flat);
            const double Ratio=1.+R(Row->LevelGrowth.AdditiveRatio)+R(Row->PermanentChoices.AdditiveRatio)+R(Row->Cards.AdditiveRatio)
                +R(Row->Dev.AdditiveRatio)+R(Row->Temporary.AdditiveRatio);
            Uncapped=Flat*Ratio;
        }
        int64 ChanceBp=0;
        for (const FLDPassiveEffectRef& Ref : Overcaps)
        {
            // #305: past the card's own threshold (ExtraDistanceCm attacks/s), not the attack-speed maximum.
            const double Step=Cm(Ref.Effect.StepRate), Threshold=Cm(Ref.Effect.ExtraDistanceCm);
            if (Step<=0 || Threshold<=0 || Uncapped<=Threshold) { continue; }
            // Bounded so the chance never leaves int64; anything near the bound is past the pending-hit budget anyway.
            const double Steps=FMath::Min(FMath::FloorToDouble((Uncapped-Threshold)/Step+1e-9),double(TechPendingHitsCap)*10000.);
            ChanceBp+=int64(Steps)*Ref.Effect.RatioBp;
        }
        ChanceBp=Share(ChanceBp,MalletHandsBp);
        int32 Strikes=int32(FMath::Min<int64>(ChanceBp/10000,TechPendingHitsCap));
        if (ChanceBp%10000>0 && CritRandom.RandRange(0,9999)<ChanceBp%10000) { ++Strikes; }
        if (Strikes>TechPendingHitsCap)
        {
            UE_LOG(LogLDCombat,Error,TEXT("LD_CHAIN_GUARD reason=Overflow what=overcap_extra_hit src=%s requested=%lld kept=%d"),
                *LDLog::Id(Body.Victim.EntityId),ChanceBp/10000,TechPendingHitsCap);
            Strikes=TechPendingHitsCap;
        }
        for (int32 Index=0; Index<Strikes; ++Index)
        {
            FLDCombatHit Strike=Primary;
            Strike.HitId=FGuid::NewGuid();
            Strike.bExtraStrike=true;
            Strike.bAttackSpeedStrike=true;
            Strike.KnockbackCm=0;
            Strike.KnockbackMs=0;
            OutExtra.Add(MoveTemp(Strike));
        }
        if (Strikes>0) { LedgerCardTriggered(Body,Overcaps[0].Key); }
    }
    // A07: the third step also sweeps a cone in front of the holder: every other enemy in its reach takes the card's share
    // (copies add their share), each a basic hit outside the combo.
    if (bThird)
    {
        TArray<FLDPassiveEffectRef> Sweeps;
        if (!CardsOn(Projection,ELDDemoEffectOp::ComboSweep,Basic,Sweeps,Error)) { return false; }
        const ALDCharacter* HolderActor=ActorOf(Body);
        ALDCharacter* TargetActor=nullptr;
        FindBody(Primary.Target,&TargetActor);
        if (!Sweeps.IsEmpty() && HolderActor && TargetActor)
        {
            int64 ShareBp=0;
            for (const FLDPassiveEffectRef& Ref : Sweeps) { ShareBp+=Ref.Effect.RatioBp; }
            const FVector Anchor=FootOf(*HolderActor);
            const FVector Facing=(FootOf(*TargetActor)-Anchor).GetSafeNormal2D();
            const double HalfAngle=FMath::DegreesToRadians(Cm(Sweeps[0].Effect.AngleDegrees)*.5);
            const double Reach=Cm(Projection.Final.AttackRangeCm);
            TArray<FLDCombatBodyRef> Around;
            if (!CollectAreaTargets(Anchor,Reach,&Body,Body.Victim.EntityId,Around,Error)) { return false; }
            bool bSwept=false;
            for (const FLDCombatBodyRef& Other : Around)
            {
                ALDCharacter* OtherActor=nullptr;
                if (Other==Primary.Target || !FindBody(Other,&OtherActor) || !OtherActor) { continue; }
                const FVector Toward=(FootOf(*OtherActor)-Anchor).GetSafeNormal2D();
                if (!Facing.IsNearlyZero() && !Toward.IsNearlyZero() && FVector::DotProduct(Facing,Toward)<FMath::Cos(HalfAngle)) { continue; }
                FLDCombatHit Strike=Primary;
                Strike.HitId=FGuid::NewGuid();
                Strike.Target=Other;
                Strike.bExtraStrike=true;
                Strike.KnockbackCm=0;
                Strike.KnockbackMs=0;
                Strike.DeliveryScaleBp=Share(Primary.DeliveryScaleBp,FMath::Min<int64>(ShareBp,10000));
                OutExtra.Add(MoveTemp(Strike));
                bSwept=true;
            }
            if (bSwept) { LedgerCardTriggered(Body,Sweeps[0].Key); }
        }
    }
    if (RiderAPBp>0)
    {
        TArray<FLDCombatHit> Carried;
        Carried.Add(Rider(Primary));
        for (const FLDCombatHit& Strike : OutExtra) { Carried.Add(Rider(Strike)); }
        OutExtra.Append(MoveTemp(Carried));
        LedgerCardTriggered(Body,FName(TEXT("card_scholar_punch")));
    }
    // #345 card_brain_speed: every full haste_step of CooldownHaste adds a flat rider to primary basics.
    {
        TArray<FLDPassiveEffectRef> Brains;
        if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::BrainSpeed,Brains,Error)) { return false; }
        int64 BrainFlatP2=0;
        const int64 HasteWhole=FMath::Max<int64>(Projection.Final.CooldownHasteP2,0)/100;
        for (const FLDPassiveEffectRef& Ref : Brains)
        {
            if (Ref.Effect.Count>0 && HasteWhole>=Ref.Effect.Count)
            {
                BrainFlatP2+=(HasteWhole/int64(Ref.Effect.Count))*Ref.Effect.BaseP2;
            }
        }
        if (BrainFlatP2>0)
        {
            FLDCombatHit BrainHit=MakeHit(Body,Brains[0].Source,Primary.Target,Primary.EffectId);
            BrainHit.BaseP2=BrainFlatP2;
            BrainHit.bCritical=Primary.bCritical;
            BrainHit.Factors=Primary.Factors;
            BrainHit.bRider=true;
            OutExtra.Add(MoveTemp(BrainHit));
            LedgerCardTriggered(Body,Brains[0].Key);
        }
    }
    // card_heavy_mallet (Phase 2E): no certain crit any more. Attack speed past its threshold grows the third punch's push like
    // its damage (LDCombatSourceRules::MalletBonusBp), and a third punch that pins its body on a wall stuns it wall_stun instead
    // (the 2C wall-pin upgrade, a true Stun). The push itself comes from another card (第三拳推人 and the like).
    if (bThird)
    {
        int64 MalletBp=0, WallStunMs=0;
        FName MalletKey;
        if (!MalletThirdTerms(Projection,MalletBp,WallStunMs,MalletKey,Error)) { return false; }
        if (!MalletKey.IsNone())
        {
            if (Primary.KnockbackCm>0. && MalletBp>0) { Primary.KnockbackCm*=1.+double(MalletBp)/10000.; }
            if (WallStunMs>0) { Primary.UpgradeWallPin(WallStunMs); }
            LedgerCardTriggered(Body,MalletKey);
        }
    }
    // #345 card_tonnage_crush: Combo Step 3 adds a 3.5% MaxHP rider (7% vs camp monsters).
    if (bThird)
    {
        TArray<FLDPassiveEffectRef> Tonnage;
        if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::TonnageCrush,Tonnage,Error)) { return false; }
        if (!Tonnage.IsEmpty() && BonusMaxHpP2Of(Body)>0)
        {
            const bool bVsMonster=Primary.Target.Victim.Kind==ELDVictimKind::CampMember;
            int64 RatioBp=0;
            for (const FLDPassiveEffectRef& Ref : Tonnage) { RatioBp+=bVsMonster ? Ref.Effect.SecondaryRatioBp : Ref.Effect.RatioBp; }
            const int64 CrushP2=Share(BonusMaxHpP2Of(Body),RatioBp);
            if (CrushP2>0)
            {
                FLDCombatHit Crush=MakeHit(Body,Tonnage[0].Source,Primary.Target,Primary.EffectId);
                Crush.BaseP2=CrushP2;
                Crush.bRider=true;
                OutExtra.Add(MoveTemp(Crush));
                LedgerCardTriggered(Body,Tonnage[0].Key);
            }
        }
    }
    // CARDS.BasicScale*: every distinct body card adds its stat's term to one extra damage instance per landed basic of a
    // contender: its own hit, cut by resistance, never critical, outside the combo step and not repeated by extra strikes.
    if (Body.Victim.Kind==ELDVictimKind::Contender && !Primary.bExtraStrike)
    {
        int64 TermP2=0;
        if (!LDCombatSourceRules::CardScaleTermP2(Projection,NAME_None,ELDCardTargetKind::Body,FLDCompileContent(*Content),TermP2,Error))
        { return false; }
        if (TermP2>0)
        {
            FLDCombatHit Scaled=MakeHit(Body,Basic,Primary.Target,Primary.EffectId);
            Scaled.BaseP2=TermP2;
            Scaled.bRider=true;
            Scaled.bPrimaryOnly=true;
            OutExtra.Add(MoveTemp(Scaled));
        }
    }
    MarkViewChanged(Body.Victim.EntityId);
    return true;
}

bool ALDCombatDirector::ApplyCardElement(FLDCombatHit& Hit, ELDDemoElement Element, int32 FireStacks, const FLDCombatSourceRef& Card,
    FString& Error) const
{
    switch (Element)
    {
    case ELDDemoElement::Fire:
        if (Hit.CardBurnStacks>0 && Hit.CardBurnSource!=Card)
        {
            // Fire of a second card joins the first's layers (one applier of the hit's fire).
            Hit.CardBurnStacks+=FMath::Max(FireStacks,1);
            return true;
        }
        Hit.CardBurnStacks+=FMath::Max(FireStacks,1);
        Hit.CardBurnSource=Card;
        return true;
    case ELDDemoElement::Water:
    case ELDDemoElement::Electric:
    case ELDDemoElement::Chill:
    case ELDDemoElement::Rot:
    {
        const ELDCombatElement Kind=LDCombatCardsDetail::CombatElement(Element);
        if (!Hit.CardElements.ContainsByPredicate([Kind](const FLDCombatHit::FCardElementEntry& Row) { return Row.Element==Kind; }))
        {
            Hit.CardElements.Add({Kind,Card});
        }
        return true;
    }
    default:
        Error=FString::Printf(TEXT("%s names no element."),*LDLog::Source(Card));
        return false;
    }
}

bool ALDCombatDirector::MakeEmpower(const FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
    const FLDDemoEffectDefinition& Effect, const FGuid& EffectId, int64 NowMs, FLDCombatEmpower& Out, FString& Error) const
{
    using namespace LDCombatCardsDetail;
    Out=FLDCombatEmpower();
    // Every package merges into the one primary hit (spec §10.2).
    if (Effect.DurationMs<=0)
    {
        Error=FString::Printf(TEXT("empower_basic of %s must have a positive window."),*LDLog::Source(Source));
        return false;
    }
    Out.EffectId=EffectId;
    Out.Source=Source;
    Out.Charges=FMath::Max(Effect.Count,1);
    Out.MomentumP2=Effect.LimitP2;
    Out.BreachStacks=Effect.BasicCount;
    Out.LastStunMs=Effect.ExtraDurationMs;
    Out.bAlwaysCrit=Effect.bAlwaysCrit;
    Out.WindupScaleBp=Effect.MultiplierBp>10000 ? Effect.MultiplierBp : 10000;
    const FLDProjectedAttributes& Final=Body.AttributeProjection.Final;
    const int64 AD=Share(Final.ADP2,Effect.ADRatioBp), AP=Share(Final.APP2,Effect.APRatioBp);
    if (Effect.BaseP2<0 || AD>MAX_int64-Effect.BaseP2 || AP>MAX_int64-Effect.BaseP2-AD)
    {
        Error=FString::Printf(TEXT("empower_basic of %s is outside the checked numeric domain."),*LDLog::Source(Source));
        return false;
    }
    Out.AmountP2=Effect.BaseP2+AD+AP;
    return LDMatchLifecycle::AddDurationMs(NowMs,Effect.DurationMs,Out.ExpiresAtMs,Error);
}

bool ALDCombatDirector::ResolveDashCompletions(int64 NowMs, FString& Error)
{
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        if (!Body.VoluntaryDash.IsSet() || NowMs<Body.VoluntaryDash->EndMs) { continue; }
        const FLDCombatVoluntaryDash Dash=Body.VoluntaryDash.GetValue();
        Body.VoluntaryDash.Reset();
        // Spec §6.5: the completion's cards and grounds are steps of the dash's own chain (while it is open).
        TGuardValue<FGuid> ChainScope(CurrentChain,EffectChains.FindRef(Dash.EffectId));
        const ALDCharacter* Actor=Pair.Key.Get();
        // A dash that went nowhere (blocked at once) is no completed dash.
        if (!Actor || Body.bPendingDeath || !LDCombatControl::DashCompleted(Dash,NowMs,FootOf(*Actor))) { continue; }
        // D10: the dash (D or a skill's) leaves a band of its latest skill element's ground along its path; D11: it moves the
        // holder's newest ground state, zone or trap.
        TArray<FLDPassiveEffectRef> Trails, Movers;
        if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::DashIce,Dash.Source,Trails,Error,true)
            || !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::GroundRelocate,Dash.Source,Movers,Error,true)) { return false; }
        // A 后撤 that only comes back (no dash) arms no dash card.
        if (!Dash.bDashTriggers) { Trails.Reset(); Movers.Reset(); }
        const FVector EndFoot=FootOf(*Actor);
        // D11 moves what was placed before this dash, never the band D10 lays along it (both read the same completion).
        if (!Movers.IsEmpty())
        {
            if (!RelocateNewestGround(Body,EndFoot,NowMs,Error)) { return false; }
            LedgerCardTriggered(Body,Movers[0].Key);
        }
        // Y12: every copy keeps a trail one more of its lifetimes, so that many more bands stand at once.
        TArray<FLDPassiveEffectRef> Stalls;
        const ELDCombatElement TrailElement=Body.TrailElement==ELDCombatElement::None ? ELDCombatElement::Chill : Body.TrailElement;
        const ELDGroundStateKind TrailKind=LDCombatElements::GroundForElement(TrailElement);
        if (!Trails.IsEmpty() && !CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::DoubleStall,Stalls,Error)) { return false; }
        // A completed recipe's row (no installed copy) widens and prolongs the card's own bands instead of laying one more.
        for (const FLDPassiveEffectRef& Wider : TArray<FLDPassiveEffectRef>(Trails))
        {
            if (Wider.Serial!=0) { continue; }
            for (FLDPassiveEffectRef& Trail : Trails)
            {
                if (Trail.Serial==0) { continue; }
                if (LDCombatCardsDetail::WiderCm(Wider.Effect.RadiusCm,Trail.Effect.RadiusCm)) { Trail.Effect.RadiusCm=Wider.Effect.RadiusCm; }
                Trail.Effect.DurationMs=FMath::Max(Trail.Effect.DurationMs,Wider.Effect.DurationMs);
            }
        }
        if (Trails.ContainsByPredicate([](const FLDPassiveEffectRef& Row) { return Row.Serial!=0; }))
        { Trails.RemoveAll([](const FLDPassiveEffectRef& Row) { return Row.Serial==0; }); }
        for (const FLDPassiveEffectRef& Trail : Trails)
        {
            const FVector Path=FVector(EndFoot.X-Dash.StartFootCm.X,EndFoot.Y-Dash.StartFootCm.Y,0);
            FLDElementApplier TrailOwner;
            TrailOwner.SourceEntity=Body.Victim.EntityId;
            TrailOwner.SourceBody={Body.Victim,Body.Identity};
            TrailOwner.CreditOwner=Body.Victim.Kind==ELDVictimKind::Contender ? Body.Victim.EntityId : FGuid();
            TrailOwner.Source=Trail.Source;
            TrailOwner.Level=GrowthLevelOf(Body);
            TrailOwner.SourceAPP2=FMath::Max<int64>(Body.AttributeProjection.Final.APP2,0);
            const double Width=double(Trail.Effect.RadiusCm.Numerator)/double(FMath::Max<int64>(Trail.Effect.RadiusCm.Denominator,1));
            if (!SpawnGround(TrailKind,TrailOwner,(Dash.StartFootCm+EndFoot)*.5,NowMs,Error,Width*.5,Trail.Effect.DurationMs*(1+Stalls.Num()),
                FVector2D(Path.X,Path.Y),Path.Size()*.5)) { return false; }
            LedgerCardTriggered(Body,Trail.Key);
        }
        // D03: the hosted D's completion arms one package per copy (a newer one replaces that copy's unused package).
        TArray<FLDPassiveEffectRef> Held;
        if (Dash.bDashTriggers && !CardsOn(Body.AttributeProjection,ELDDemoEffectOp::EmpowerBasic,Dash.Source,Held,Error,true)) { return false; }
        bool bArmed=false;
        for (const FLDPassiveEffectRef& Ref : Held)
        {
            if (Ref.Effect.Trigger!=ELDDemoEffectTrigger::DashComplete) { continue; }
            FLDCombatEmpower Package;
            FLDCombatSourceRef Copy=Ref.Source;
            Copy.DefinitionId=FName(*FString::Printf(TEXT("%s#%u"),*Ref.Key.ToString(),uint32(Ref.Serial)));
            if (!MakeEmpower(Body,Copy,Ref.Effect,FGuid::NewGuid(),NowMs,Package,Error)) { return false; }
            Package.Source=Ref.Source;
            LDCombatControl::ArmEmpower(Body.Empowers,Package);
            bArmed=true;
        }
        if (bArmed)
        {
            ++Body.StateRevision;
            MarkViewChanged(Body.Victim.EntityId);
        }
        // projectile_return on a dash (rule B): the caster travels back along it to where it started, as long as it took.
        const FVector Back(Dash.StartFootCm.X-EndFoot.X,Dash.StartFootCm.Y-EndFoot.Y,0.);
        auto* Mover=Pair.Key.Get() ? Cast<ULDCharacterMovementComponent>(Pair.Key.Get()->GetCharacterMovement()) : nullptr;
        if (Dash.ReturnMs>0 && Back.Size2D()>1. && Mover && !IsActionBlocked(Body,ELDCombatControlAction::Displacement))
        {
            if (!Mover->StartDemoDash(Back.GetSafeNormal2D(),Back.Size2D(),double(Dash.ReturnMs)/1000.,Error)) { return false; }
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Dash.ReturnMs,Body.DashUntilMs,Error)) { return false; }
            ++Body.StateRevision;
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_DASH_RETURN t=%lld body=%s to=%s"),NowMs,*LDLog::Id(Body.Victim.EntityId),
                *Dash.StartFootCm.ToCompactString());
        }
    }
    return true;
}

// ---------------------------------------------------------------- triggers

bool ALDCombatDirector::HasteOtherActives(FLDBodyCombatState& Holder, const FLDCombatSourceRef& Host, const FGuid& EffectId,
    int64 NowMs, const FLDReleaseCardSnapshot* ReleaseCards, FString& Error)
{
    if (Holder.bPendingDeath || !EffectId.IsValid()) { return true; }
    TArray<FLDPassiveEffectRef> Hastes;
    if (ReleaseCards) { Hastes=ReleaseCards->Hastes; }
    else if (!CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::HitHasteOther,Host,Hastes,Error)) { return false; }
    FLDCombatEntityRecord* Record=Hastes.IsEmpty() ? nullptr : FindRecord(Holder.Victim.EntityId);
    for (const FLDPassiveEffectRef& Haste : Hastes)
    {
        if (!Record) { break; }
        // Once per release EffectId and copy (K01 at the host's first hit, D02 at the dash's first contact).
        if (Holder.EffectBudgets.ContainsByPredicate([&](const FLDCombatEffectBudget& Row)
            { return Row.EffectId==EffectId && Row.Card==Haste.Key && Row.Serial==Haste.Serial; }))
        { continue; }
        Holder.EffectBudgets.Add({EffectId,Haste.Key,Haste.Serial,NowMs});
        int32 Cut=0;
        for (FLDCombatTrack& Track : Record->Tracks)
        {
            if (Track.Kind!=ELDCombatSourceKind::Learned || Track.ReadyAtMs<=NowMs) { continue; }
            if (Host.Kind==ELDCombatSourceKind::Learned && Track.DefinitionId==Host.DefinitionId) { continue; }
            Track.CutReadyAt(NowMs,Haste.Effect.AmountMs);
            ++Cut;
        }
        if (Cut==0) { continue; }
        MarkViewChanged(Holder.Victim.EntityId);
        LedgerCardTriggered(Holder,Haste.Key);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_HIT_HASTE t=%lld holder=%s host=%s cut=%d amount_ms=%lld"),NowMs,
            *LDLog::Id(Holder.Victim.EntityId),*LDLog::Source(Host),Cut,Haste.Effect.AmountMs);
    }
    Holder.EffectBudgets.RemoveAll([NowMs](const FLDCombatEffectBudget& Row) { return NowMs-Row.AtMs>30000; });
    return true;
}

bool ALDCombatDirector::OnHostDirectHit(FLDBodyCombatState& Holder, const FLDCombatHit& Hit, const FLDCombatSourceRef& Host,
    int64 NowMs, FString& Error)
{
    if (Holder.bPendingDeath) { return true; }
    const bool bFreeAutoRecast=Hit.CastLedger && Hit.CastLedger->bAutoRecast;
    const FLDReleaseCardSnapshot* ReleaseCards=Host==Hit.Source && Hit.CastLedger ? Hit.CastLedger->ReleaseCards.Get() : nullptr;
    // K01: the host's hit cuts the other skills (once per paid release and copy; free auto-recasts do not refund cooldown).
    if (!bFreeAutoRecast && !HasteOtherActives(Holder,Host,Hit.EffectId,NowMs,ReleaseCards,Error)) { return false; }
    // K04: the host's hit sets (or refreshes) its mark on the struck life.
    Holder.SetupMarks.RemoveAll([NowMs](const FLDCombatSetupMark& Mark) { return Mark.ExpiresAtMs<=NowMs; });
    TArray<FLDPassiveEffectRef> Setups, Grants, Growths;
    if (ReleaseCards) { Setups=ReleaseCards->Setups; }
    else if (!CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::SetupMark,Host,Setups,Error)) { return false; }
    if (!CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::SkillHitMomentum,Host,Grants,Error)
        || !CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::SkillGrowth,Host,Growths,Error))
    { return false; }
    for (const FLDPassiveEffectRef& Setup : Setups)
    {
        FLDCombatSetupMark* Mark=Holder.SetupMarks.FindByPredicate([&](const FLDCombatSetupMark& Row)
        { return Row.Target==Hit.Target && Row.Serial==Setup.Serial; });
        if (!Mark) { Mark=&Holder.SetupMarks.AddDefaulted_GetRef(); }
        Mark->Target=Hit.Target;
        Mark->Card=Setup.Key;
        Mark->Serial=Setup.Serial;
        Mark->Host=Setup.Active;
        if (!LDMatchLifecycle::AddDurationMs(NowMs,Setup.Effect.DurationMs,Mark->ExpiresAtMs,Error)) { return false; }
    }
    // K02: every paid hit of the host gives momentum (each copy); free auto-recasts paid nothing and do not refund momentum.
    if (!bFreeAutoRecast)
    {
        for (const FLDPassiveEffectRef& Granted : Grants)
        {
            if (GrantCastRefund(Holder,Hit.CastLedger.Get(),Granted.Effect.LimitP2,ELDMomentumBook::Skill)>0) { LedgerCardTriggered(Holder,Granted.Key); }
        }
    }
    TArray<FLDPassiveEffectRef> ShieldStrikes;
    if (Hit.CastLedger && Hit.CastLedger->ReleaseCards) { ShieldStrikes=Hit.CastLedger->ReleaseCards->Strikes; }
    else if (!CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::ShieldDamage,Host,ShieldStrikes,Error)) { return false; }
    if (!ShieldStrikes.IsEmpty() && Holder.Shield.IsSet() && Holder.Shield->ExpiresAtMs>NowMs && Holder.Resources.ShieldP2>0
        && ChainAllows(Hit,TEXT("shield_damage")))
    {
        int64 ShareBp=0;
        for (const FLDPassiveEffectRef& Ref : ShieldStrikes) { ShareBp+=Ref.Effect.RatioBp; }
        const int64 Extra=LDCombatCardsDetail::Share(Holder.Resources.ShieldP2,ShareBp);
        if (Extra>0)
        {
            FLDCombatHit Strike=LDCombatCardsDetail::MakeHit(Holder,ShieldStrikes[0].Source,Hit.Target,Hit.EffectId);
            Strike.BaseP2=Extra;Strike.bRider=true;
            PendingHits.Add(MoveTemp(Strike));
            LedgerCardTriggered(Holder,ShieldStrikes[0].Key);
        }
    }
    // The host's hit may consume a share of shield; explicit conversion is not an enemy breaking a shield.
    TArray<FLDPassiveEffectRef> Spends;
    if (Hit.CastLedger && Hit.CastLedger->ReleaseCards) { Spends=Hit.CastLedger->ReleaseCards->Spends; }
    else if (!CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::ShieldSpend,Host,Spends,Error)) { return false; }
    if (!Spends.IsEmpty() && Holder.Shield.IsSet() && Holder.Shield->ExpiresAtMs>NowMs && Holder.Resources.ShieldP2>0
        && ChainAllows(Hit,TEXT("shield_spend")))
    {
        int64 ShareBp=0;
        for (const FLDPassiveEffectRef& Ref : Spends) { ShareBp+=Ref.Effect.RatioBp; }
        const int64 Spent=LDCombatCardsDetail::Share(Holder.Resources.ShieldP2,FMath::Min<int64>(ShareBp,10000));
        if (Spent>0)
        {
            Holder.Resources.ShieldP2-=Spent;
            if (Holder.Resources.ShieldP2<=0) { Holder.Shield.Reset(); Holder.Resources.ShieldP2=0; }
            ++Holder.Resources.Revision;
            ++Holder.StateRevision;
            MarkViewChanged(Holder.Victim.EntityId);
            FLDCombatHit Burst=LDCombatCardsDetail::MakeHit(Holder,Spends[0].Source,Hit.Target,Hit.EffectId);
            Burst.BaseP2=Spent;
            Burst.bRider=true;
            PendingHits.Add(MoveTemp(Burst));
            LedgerCardTriggered(Holder,Spends[0].Key);
        }
    }
    // K17: every hit of the host on a contender grows that copy for the match.
    if (!Growths.IsEmpty() && Hit.Target.Victim.Kind==ELDVictimKind::Contender)
    {
        if (FLDCombatEntityRecord* Record=FindRecord(Holder.Victim.EntityId))
        {
            const FLDDemoContentSnapshot* GrowthContent=Catalog();
            const int64 RateBp=GrowthContent ? GrowthContent->Get().Parameters.Cards.GrowthRateBonusBp : 0;
            for (const FLDPassiveEffectRef& Growth : Growths)
            {
                ++Record->CardGrowth.SkillHits.FindOrAdd(Growth.Serial);
                // Phase 2E 连胜赌注: the layers the factor reads, CARDS.GrowthRateBonus faster.
                int64& HostLayers=Record->CardGrowth.SkillLayersC.FindOrAdd(Growth.Serial);
                HostLayers+=LDCombatSourceRules::GrowthStepC(100,RateBp);
                int64& Peak=Record->CardGrowth.SkillPeakC.FindOrAdd(Growth.Serial);
                Peak=FMath::Max(Peak,HostLayers);
            }
            LedgerCardTriggered(Holder,Growths[0].Key);
        }
    }
    return true;
}

bool ALDCombatDirector::OnCardHit(const FLDCombatHit& Hit, FLDBodyCombatState& Target, FLDBodyCombatState* Source,
    const FLDDamageEvaluation& Damage, int64 NowMs, FString& Error)
{
    using namespace LDCombatCardsDetail;
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("Card hits require the approved Demo content."); return false; }
    const FLDDemoContentParameters& Parameters=Content->Get().Parameters;
    const bool bHostile=Hit.SourceEntity!=Target.Victim.EntityId;
    const bool bEffective=Damage.HPLostP2>0 || Damage.ShieldAbsorbedP2>0;
    const FLDCombatBodyRef TargetRef{Target.Victim,Target.Identity};
    // ---- The struck body's cards.
    if (bHostile && !Target.bPendingDeath && Target.Resources.HpP2>0)
    {
        // Y03: below its threshold the stand starts (once per life).
        if (!LastStandActive(Target,NowMs,Error)) { return false; }
        // Y01: a direct hit (its shield-absorbed part included) is reflected as damage to the attacking life.
        const bool bDirect=!Hit.bReflect && !Hit.bBurnTick && !Hit.bPeriodic && !Hit.bStatusSettle && !Hit.bRider;
        int64 ReflectBp=0;
        if (bDirect && Damage.DamageP2>0 && !SumCards(Target.AttributeProjection,ELDDemoEffectOp::Thorns,&FLDDemoEffectDefinition::RatioBp,ReflectBp,Error))
        { return false; }
        ALDCharacter* AttackerActor=nullptr;
        const FLDBodyCombatState* Attacker=FindBody(Hit.SourceBody,&AttackerActor);
        if (ReflectBp>0 && Attacker && !Attacker->bPendingDeath && Attacker!=&Target && ChainAllows(Hit,TEXT("thorns")))
        {
            // #345 iron_hedgehog (扎手): every point of resistance raises the reflected share by resist_ratio, so the reflection
            // grows with how hard the hit was, never with how many hits there were. Copies add their flat thorns share; this
            // resistance part counts once (the largest copy).
            TArray<FLDPassiveEffectRef> Hedgehogs;
            if (!CollectPassiveEffects(Target.AttributeProjection,ELDDemoEffectOp::IronHedgehog,Hedgehogs,Error)) { return false; }
            if (!Hedgehogs.IsEmpty())
            {
                int64 PerPointBp=0;
                for (const FLDPassiveEffectRef& Ref : Hedgehogs) { PerPointBp=FMath::Max(PerPointBp,Ref.Effect.RatioBp); }
                const int64 ResistPoints=FMath::Max<int64>(Target.AttributeProjection.Final.ResistP2,0)/100;
                ReflectBp+=PerPointBp>0 && ResistPoints>MAX_int64/PerPointBp ? MAX_int64-ReflectBp : ResistPoints*PerPointBp;
                LedgerCardTriggered(Target,Hedgehogs[0].Key);
            }
            // CAMP.ThornsShare: a camp member reflects only this share of its whole thorns (the camp's HP pool is far larger).
            if (Target.Victim.Kind==ELDVictimKind::CampMember) { ReflectBp=Share(ReflectBp,Content->Get().Parameters.CampThornsShareBp); }
            FLDCombatHit Reflect=MakeHit(Target,{ELDCombatSourceKind::Card,FName(TEXT("card_spiky_hide"))},Hit.SourceBody,FGuid());
            Reflect.BaseP2=Share(Damage.DamageP2,ReflectBp);
            Reflect.bReflect=true;
            // Spec §4.4: a reflection never heals (no lifesteal snapshot).
            if (!SnapshotOnHit(Target,0,Reflect,Error)) { return false; }
            PendingHits.Add(MoveTemp(Reflect));
            LedgerCardTriggered(Target,FName(TEXT("card_spiky_hide")));
        }
        // Y25: an attacker within the aura's radius takes its element (applied by the holder).
        TArray<FLDPassiveEffectRef> Auras;
        if (bDirect && Attacker && AttackerActor && !Attacker->bPendingDeath
            && !CollectPassiveEffects(Target.AttributeProjection,ELDDemoEffectOp::ElementAura,Auras,Error)) { return false; }
        ALDCharacter* TargetActor=nullptr;
        FindBody(TargetRef,&TargetActor);
        for (const FLDPassiveEffectRef& Aura : Auras)
        {
            if (!TargetActor || FVector::Dist2D(FootOf(*TargetActor),FootOf(*AttackerActor))>Cm(Aura.Effect.RadiusCm)) { continue; }
            const ELDCombatElement Kind=CombatElement(Aura.Element);
            FLDBodyCombatState* AttackerState=FindBody(Hit.SourceBody);
            if (Kind==ELDCombatElement::None || !AttackerState) { continue; }
            FLDElementApplier Applier;
            Applier.SourceEntity=Target.Victim.EntityId;
            Applier.SourceBody=TargetRef;
            Applier.CreditOwner=Target.Victim.Kind==ELDVictimKind::Contender ? Target.Victim.EntityId : FGuid();
            Applier.Source=Aura.Source;
            // A camp member has no growth level (GrowthLevelOf reads 1): its card's element settles at the card's own level.
            Applier.Level=Target.Victim.Kind==ELDVictimKind::CampMember ? FMath::Max<int32>(Aura.Level,1) : GrowthLevelOf(Target);
            Applier.SourceAPP2=FMath::Max<int64>(Target.AttributeProjection.Final.APP2,0);
            if (!ApplyElement(*AttackerState,Kind,Applier,Kind==ELDCombatElement::Fire ? 1 : 0,FGuid::NewGuid(),NowMs,Error)) { return false; }
            LedgerCardTriggered(Target,Aura.Key);
        }
    }
    if (!Source || !bHostile || Source->bPendingDeath) { return true; }
    // ---- The source's cards.
    // Y22: positive damage (not over time) ends the charge.
    if (Damage.DamageP2>0 && !Hit.bBurnTick && !Hit.bDotTick) { Source->IdleSinceMs=NowMs; }
    const bool bBasic=Hit.HitClass==ELDCombatHitClass::BasicPrimary && !Hit.bRider;
    const bool bNative=IsNativeDirectHit(Hit);
    // The chase and the hand-off answer a landed hit whatever it dealt (a 非攻击 host deals nothing).
    // chase_steal: a body copy lays a layer with every primary basic on its target; a build copy marks its host's target, and
    // the holder's basics on a marked target lay layers too (one set of layers per holder). Another target starts over; an
    // extra strike on another body (a sweep, a contact) neither lays nor moves the chase.
    if ((bBasic || bNative) && !(Hit.bExtraStrike && !(Source->ChaseTarget==Hit.Target)))
    {
        FChaseTerms Chase;
        if (!ChaseTermsOf(Source->AttributeProjection,Chase,Error)) { return false; }
        if (Chase.MaxStacks>0)
        {
            TArray<FLDPassiveEffectRef> Marks;
            if (bNative && !CardsOn(Source->AttributeProjection,ELDDemoEffectOp::ChaseSteal,Hit.Source,Marks,Error)) { return false; }
            Marks.RemoveAll([](const FLDPassiveEffectRef& Ref) { return Ref.Effect.ExtraDurationMs<=0; });
            if (!Marks.IsEmpty())
            {
                Source->ChaseMarkTarget=Hit.Target;
                if (!LDMatchLifecycle::AddDurationMs(NowMs,Chase.WindowMs,Source->ChaseMarkUntilMs,Error)) { return false; }
                LedgerCardTriggered(*Source,Marks[0].Key);
            }
            const bool bMarked=Source->ChaseMarkTarget==Hit.Target && NowMs<=Source->ChaseMarkUntilMs;
            if ((bBasic && (Chase.bBody || bMarked)) || !Marks.IsEmpty())
            {
                const bool bSame=Source->ChaseTarget==Hit.Target && Source->ChaseStacks>0;
                if (!bSame && Source->ChaseStacks>0 && !EndChase(*Source,NowMs,Error)) { return false; }
                Source->ChaseTarget=Hit.Target;
                Source->ChaseStacks=bSame ? FMath::Min(Source->ChaseStacks+1,Chase.MaxStacks) : 1;
                if (!LDMatchLifecycle::AddDurationMs(NowMs,Chase.GraceMs,Source->ChaseUntilMs,Error)
                    || !RefreshTemporary(*Source,ActorOf(*Source),NowMs,Error)
                    || !RefreshTemporary(Target,ActorOf(Target),NowMs,Error)) { return false; }
            }
        }
    }
    // tally_double (a body card): every primary basic punch that lands on a hostile body counts toward the next doubled skill.
    if (bBasic && !Hit.bExtraStrike && !Hit.bReflect && !Hit.bAddedDamage && !Hit.bPeriodic && !Hit.bStatusSettle)
    {
        TArray<FLDPassiveEffectRef> Tallies;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::TallyDouble,Tallies,Error)) { return false; }
        if (!Tallies.IsEmpty()) { Source->TallyHits=FMath::Min(Source->TallyHits+1,1000); }
    }
    // element_handoff: the host's elements on this hit wait for the holder's next release of another skill.
    if (bNative && Hit.Source.Kind==ELDCombatSourceKind::Learned)
    {
        TArray<FLDPassiveEffectRef> Hands;
        if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::ElementHandoff,Hit.Source,Hands,Error)) { return false; }
        uint8 Elements=Hit.NativeElements;
        int32 Burn=FMath::Max(Hit.BurnStacks,Hit.CardBurnStacks);
        if (Burn>0) { Elements|=LDCombatElements::Bit(ELDCombatElement::Fire); }
        for (const FLDCombatHit::FCardElementEntry& Row : Hit.CardElements) { Elements|=LDCombatElements::Bit(Row.Element); }
        if (!Hands.IsEmpty() && Elements!=0)
        {
            // The same skill's hand-off still open (its ground marks at release, an earlier hit): the elements add up.
            if (Source->HandoffFrom==Hit.Source.DefinitionId && Source->HandoffElements!=0 && NowMs<=Source->HandoffUntilMs)
            {
                Elements|=Source->HandoffElements;
                Burn=FMath::Max(Burn,Source->HandoffBurnStacks);
            }
            int64 WindowMs=0;
            for (const FLDPassiveEffectRef& Ref : Hands) { WindowMs=FMath::Max(WindowMs,Ref.Effect.DurationMs); }
            Source->HandoffElements=Elements;
            Source->HandoffBurnStacks=Burn;
            Source->HandoffFrom=Hit.Source.DefinitionId;
            Source->HandoffCard=Hands[0].Key;
            if (!LDMatchLifecycle::AddDurationMs(NowMs,WindowMs,Source->HandoffUntilMs,Error)) { return false; }
        }
    }
    if (!bEffective) { return true; }
    const FLDCombatSourceRef Basic{ELDCombatSourceKind::Basic,NAME_None};
    // Lifesteal heals: the basic's own (SnapshotOnHit) heals in ApplyHit; Y10 extends the holder's lifesteal to skills and
    // K15 heals a share of the host skill's damage.
    if (bNative && Damage.HPLostP2>0)
    {
        int64 HealBp=0;
        TArray<FLDPassiveEffectRef> Hurts;
        if (Hit.CastLedger && Hit.CastLedger->ReleaseCards) { Hurts=Hit.CastLedger->ReleaseCards->Leeches; }
        else if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::SkillLifesteal,Hit.Source,Hurts,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Hurts) { HealBp+=Ref.Effect.RatioBp; }
        TArray<FLDPassiveEffectRef> Drains;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::LifestealSkills,Drains,Error)) { return false; }
        if (!Drains.IsEmpty())
        {
            int64 Lifesteal=0;
            if (!SumCards(Source->AttributeProjection,ELDDemoEffectOp::Lifesteal,&FLDDemoEffectDefinition::RatioBp,Lifesteal,Error)) { return false; }
            HealBp+=Lifesteal;
        }
        if (HealBp>0)
        {
            FString HealError;
            if (HealBody(*Source,Share(Damage.HPLostP2,HealBp),Hit.Source,nullptr,FGuid(),&HealError) && !Hurts.IsEmpty())
            { LedgerCardTriggered(*Source,Hurts[0].Key); }
            if (!HealError.IsEmpty()) { Error=MoveTemp(HealError); return false; }
        }
    }
    // crit_heal: a critical hit's damage heals its source (copies add their share). A primary event of the hit itself; the
    // heal is no hit, so it never crits or heals again. Riders, ticks and damage over time do not count.
    if (Hit.bCritical && !Hit.bRider && !Hit.bPeriodic && !Hit.bBurnTick && Damage.HPLostP2>0)
    {
        TArray<FLDPassiveEffectRef> CritHeals;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::CritHeal,CritHeals,Error)) { return false; }
        int64 CritBp=0;
        for (const FLDPassiveEffectRef& Ref : CritHeals) { CritBp+=Ref.Effect.RatioBp; }
        if (CritBp>0)
        {
            FString HealError;
            if (HealBody(*Source,Share(Damage.HPLostP2,CritBp),Hit.Source,nullptr,FGuid(),&HealError)) { LedgerCardTriggered(*Source,CritHeals[0].Key); }
            if (!HealError.IsEmpty()) { Error=MoveTemp(HealError); return false; }
        }
    }
    // Skill-hit triggers of a native hit: the host's cards and Y16.
    const auto SkillHit=[&](const FLDCombatSourceRef& Host)
    {
        return OnHostDirectHit(*Source,Hit,Host,NowMs,Error);
    };
    const auto BrainMomentum=[&]() -> bool
    {
        TArray<FLDPassiveEffectRef> Brains;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::HasteMomentum,Brains,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Brains)
        {
            if (Ref.Effect.BaseP2<=0) { continue; }
            const int64 Steps=FMath::Max<int64>(Source->AttributeProjection.Final.CooldownHasteP2,0)/Ref.Effect.BaseP2;
            if (Steps>0 && GrantCastRefund(*Source,Hit.CastLedger.Get(),Steps*Ref.Effect.LimitP2,ELDMomentumBook::Skill)>0)
            { LedgerCardTriggered(*Source,Ref.Key); }
        }
        return true;
    };
    // #345 card_fuel_the_fire (a body card): a primary basic punch settles settle_duration of every damage over time on its
    // target (burn, rot, bleed) without consuming any of it.
    const auto FuelTheFire=[&]() -> bool
    {
        if (ChainAllows(Hit,TEXT("fuel_the_fire")))
        {
            TArray<FLDPassiveEffectRef> Fuels;
            if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::FuelTheFire,Fuels,Error)) { return false; }
            if (!Fuels.IsEmpty())
            {
                FLDKeywordTerms KwTerms;
                FLDElementTerms ElTerms;
                if (!KeywordTerms(KwTerms,Error) || !ElementTerms(ElTerms,Error)) { return false; }
                {
                    int64 SettleMs=0;
                    for (const FLDPassiveEffectRef& Ref : Fuels) { SettleMs+=Ref.Effect.DurationMs; }
                    int64 SettleP2=0;
                    for (int32 Index=0; Index<Target.Burn.Layers.Num(); ++Index)
                    {
                        const FLDCombatBurnLayer& Layer=Target.Burn.Layers[Index];
                        if (Layer.ExpiresAtMs<=NowMs || LDCombatKeywords::BurnLayerTicksLeft(Layer,KwTerms)<=0) { continue; }
                        const int64 PerSecP2=LDCombatKeywords::BurnLayerRateP2(Layer,Index,KwTerms);
                        SettleP2+=PerSecP2*SettleMs/1000;
                    }
                    if (Target.ElementMark.Kind==ELDCombatElement::Rot && Target.ElementMark.ExpiresAtMs>NowMs)
                    {
                        const int64 RotPerSecP2=LDCombatElements::RotPerSecondP2(Target.ElementMark.Applier,ElTerms);
                        SettleP2+=RotPerSecP2*SettleMs/1000;
                    }
                    // A bleed's rate is what it still holds over the ticks it has left, at most what it holds.
                    for (const FLDBodyCombatState::FStaggerBleed& Bleed : Target.StaggerBleeds)
                    {
                        const int64 LeftMs=int64(Bleed.TicksLeft)*FMath::Max<int64>(Bleed.IntervalMs,1);
                        if (Bleed.RemainingP2<=0 || LeftMs<=0) { continue; }
                        SettleP2+=FMath::Min(Bleed.RemainingP2,Bleed.RemainingP2*FMath::Min(SettleMs,LeftMs)/LeftMs);
                    }
                    if (SettleP2>0)
                    {
                        FLDCombatHit Burst=MakeHit(*Source,Fuels[0].Source,Hit.Target,Hit.EffectId);
                        Burst.BaseP2=SettleP2;
                        Burst.bStatusSettle=true;
                        Burst.bRider=true;
                        PendingHits.Add(MoveTemp(Burst));
                        LedgerCardTriggered(*Source,Fuels[0].Key);
                    }
                }
            }
        }
        return true;
    };
    if (bBasic && !FuelTheFire()) { return false; }
    if (bNative)
    {
        if (!SkillHit(Hit.Source) || !BrainMomentum()) { return false; }
        // #345 card_tonnage_crush: own self-area skills also add a 3.5% MaxHP rider (7% vs camp monsters).
        if (ChainAllows(Hit,TEXT("tonnage_crush")) && Catalog())
        {
            const FLDDemoAbilityDefinition* AbilDef=nullptr;
            FString LookupErr;
            if (Catalog()->FindAbilityByName(Hit.Source.DefinitionId,AbilDef,LookupErr) && AbilDef
                && AbilDef->Target.Mode==ELDDemoTargetMode::Self && AbilDef->HitType==ELDDemoHitType::Area)
            {
                TArray<FLDPassiveEffectRef> Tonnage;
                if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::TonnageCrush,Tonnage,Error)) { return false; }
                if (!Tonnage.IsEmpty() && BonusMaxHpP2Of(*Source)>0)
                {
                    const bool bVsMonster=Target.Victim.Kind==ELDVictimKind::CampMember;
                    int64 RatioBp=0;
                    for (const FLDPassiveEffectRef& Ref : Tonnage) { RatioBp+=bVsMonster ? Ref.Effect.SecondaryRatioBp : Ref.Effect.RatioBp; }
                    const int64 CrushP2=Share(BonusMaxHpP2Of(*Source),RatioBp);
                    if (CrushP2>0)
                    {
                        FLDCombatHit Crush=MakeHit(*Source,Tonnage[0].Source,Hit.Target,Hit.EffectId);
                        Crush.BaseP2=CrushP2;
                        Crush.bRider=true;
                        PendingHits.Add(MoveTemp(Crush));
                        LedgerCardTriggered(*Source,Tonnage[0].Key);
                    }
                }
            }
        }
    }
    // #345 card_martial_scholar: with >=ad_threshold BonusAD and >=ap_threshold AP, skill hits arm next basic (steal 8 momentum + 2x breach) and basic hits arm next skill (+22%).
    if (bNative || bBasic)
    {
        TArray<FLDPassiveEffectRef> Scholars;
        if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::MartialScholar,Scholars,Error)) { return false; }
        if (!Scholars.IsEmpty())
        {
            const FLDDemoEffectDefinition& Sch=Scholars[0].Effect;
            const int64 BonusADP2=LDTactical::BonusADOf(Parameters,GrowthLevelOf(*Source),Source->AttributeProjection.Final.ADP2);
            const int64 APP2=Source->AttributeProjection.Final.APP2;
            if (BonusADP2>=Sch.LimitP2 && APP2>=int64(Sch.Count)*100)
            {
                if (bBasic && Source->ScholarBasicUntilMs>NowMs && !Hit.bExtraStrike)
                {
                    Source->ScholarBasicUntilMs=0;
                    int64 StealTotalP2=0;
                    for (const FLDPassiveEffectRef& Ref : Scholars) { StealTotalP2+=Ref.Effect.BaseP2; }
                    if (Target.Victim.Kind==ELDVictimKind::Contender)
                    {
                        const int64 Taken=FMath::Min(FMath::Max<int64>(Target.Resources.MomentumP2,0),StealTotalP2);
                        if (Taken>0) { GrantMomentum(Target,-Taken,ELDMomentumBook::Spent); }
                        GrantMomentum(*Source,StealTotalP2,ELDMomentumBook::Basic);
                    }
                    else
                    {
                        GrantMomentum(*Source,StealTotalP2,ELDMomentumBook::Basic);
                    }
                    LedgerCardTriggered(*Source,Scholars[0].Key);
                }
                if (bNative)
                {
                    if (!LDMatchLifecycle::AddDurationMs(NowMs,Sch.DurationMs,Source->ScholarBasicUntilMs,Error)) { return false; }
                }
                if (bBasic && !Hit.bExtraStrike)
                {
                    if (!LDMatchLifecycle::AddDurationMs(NowMs,Sch.DurationMs,Source->ScholarSkillUntilMs,Error)) { return false; }
                    LedgerCardTriggered(*Source,Scholars[0].Key);
                }
            }
        }
    }
    if (bBasic)
    {
        const bool bThird=Hit.ComboStep==3;
        TArray<FLDPassiveEffectRef> Breaths, Thinks, Solids;
        if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::ComboMomentum,Basic,Breaths,Error)
            || !CardsOn(Source->AttributeProjection,ELDDemoEffectOp::BasicCooldownCut,Basic,Thinks,Error)
            || !CardsOn(Source->AttributeProjection,ELDDemoEffectOp::ComboSkillHit,Basic,Solids,Error))
        { return false; }
        // A01: the third step gives momentum (each copy).
        for (const FLDPassiveEffectRef& Ref : Breaths)
        {
            if (bThird && GrantMomentum(*Source,Ref.Effect.LimitP2,ELDMomentumBook::Basic)>0) { LedgerCardTriggered(*Source,Ref.Key); }
        }
        // A02: one random skill still cooling down is cut (each copy).
        if (!Thinks.IsEmpty())
        {
            if (FLDCombatEntityRecord* Record=FindRecord(Source->Victim.EntityId))
            {
                for (const FLDPassiveEffectRef& Ref : Thinks)
                {
                    TArray<FLDCombatTrack*> Cooling;
                    for (FLDCombatTrack& Track : Record->Tracks)
                    {
                        if (Track.Kind==ELDCombatSourceKind::Learned && Track.ReadyAtMs>NowMs) { Cooling.Add(&Track); }
                    }
                    if (Cooling.IsEmpty()) { continue; }
                    FLDCombatTrack& Picked=*Cooling[CritRandom.RandRange(0,Cooling.Num()-1)];
                    Picked.CutReadyAt(NowMs,Ref.Effect.AmountMs);
                    MarkViewChanged(Source->Victim.EntityId);
                    LedgerCardTriggered(*Source,Ref.Key);
                }
            }
        }
        // A03: the third step is one skill hit of every learned skill for their cards, plus the skill-hit momentum and Y16.
        if (bThird && !Hit.bExtraStrike)
        {
            for (const FLDPassiveEffectRef& Ref : Solids)
            {
                GrantMomentum(*Source,Parameters.Momentum.SkillHitP2,ELDMomentumBook::Skill);
                if (const FLDCombatEntityRecord* Record=FindRecord(Source->Victim.EntityId))
                {
                    for (const FLDLearnedActiveValue& Learned : Record->Build.Actives)
                    {
                        if (!SkillHit({ELDCombatSourceKind::Learned,Learned.AbilityId})) { return false; }
                    }
                }
                if (!BrainMomentum()) { return false; }
                LedgerCardTriggered(*Source,Ref.Key);
            }
        }
        // A13: primary basic hits grant CARDS.HitGrowthContenderProgress on contenders and CARDS.HitGrowthMonsterProgress
        // on monsters toward match growth (an A09 strike is not a new attack of that growth). Rest training (#406) grows nothing.
        if (!Hit.bAttackSpeedStrike && Target.IsolationGroup!=ALDGameMode::RestIsolationGroup()
            && (Hit.Target.Victim.Kind==ELDVictimKind::Contender || Hit.Target.Victim.Kind==ELDVictimKind::CampMember))
        {
            TArray<FLDPassiveEffectRef> Practice;
            if (!CollectPassiveEffects(Source->AttributeProjection,ELDDemoEffectOp::HitGrowth,Practice,Error)) { return false; }
            if (Practice.ContainsByPredicate([](const FLDPassiveEffectRef& Ref) { return Ref.Effect.Trigger==ELDDemoEffectTrigger::BasicHit; }))
            {
                const FLDDemoCardParameters& CardParameters=Parameters.Cards;
                if (FLDCombatEntityRecord* Record=FindRecord(Source->Victim.EntityId))
                {
                    const int64 Progress=(Hit.Target.Victim.Kind==ELDVictimKind::Contender)
                        ? CardParameters.HitGrowthContenderProgress : CardParameters.HitGrowthMonsterProgress;
                    Record->CardGrowth.BasicHits+=int32(Progress);
                    // Phase 2E 连胜赌注: the progress the growth reads grows CARDS.GrowthRateBonus faster.
                    FLDCardGrowth& Grow=Record->CardGrowth;
                    Grow.BasicProgressC+=LDCombatSourceRules::GrowthStepC(Progress*100,CardParameters.GrowthRateBonusBp);
                    Grow.BasicPeakC=FMath::Max(Grow.BasicPeakC,Grow.BasicProgressC);
                    if (!RefreshCardGrowth(Source->Victim.EntityId,NowMs,Error)) { return false; }
                }
            }
        }
        // A12: consecutive hits on the same life stack attack speed up to the card's max stacks (Count); another target or a
        // pause restarts it. An A09 strike
        // neither stacks nor keeps it: it is converted from that attack speed. An extra strike on another body (A07's sweep,
        // D06's contact) is no change of target: it neither moves the focus nor restarts it.
        TArray<FLDPassiveEffectRef> Focus;
        if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::FocusAttackSpeed,Basic,Focus,Error)) { return false; }
        const bool bSameFocus=Source->FocusTarget==Hit.Target && NowMs<=Source->FocusUntilMs;
        if (!Focus.IsEmpty() && !Hit.bAttackSpeedStrike && (bSameFocus || !Hit.bExtraStrike))
        {
            int32 MaxStacks=1;
            for (const FLDPassiveEffectRef& Ref : Focus) { MaxStacks=FMath::Max(MaxStacks,Ref.Effect.Count); }
            Source->FocusTarget=Hit.Target;
            Source->FocusHits=bSameFocus ? FMath::Min(Source->FocusHits+1,MaxStacks) : 1;
            if (!LDMatchLifecycle::AddDurationMs(NowMs,Focus[0].Effect.DurationMs,Source->FocusUntilMs,Error)) { return false; }
            if (!RefreshTemporary(*Source,ActorOf(*Source),NowMs,Error)) { return false; }
        }
    }
    // Y24: every direct hit records a mark toward the tally.
    if (!Hit.bReflect && !Hit.bBurnTick && !Hit.bPeriodic && !Hit.bStatusSettle && !Hit.bRider && !Hit.bFromShieldTrigger
        && !OnTallyHit(*Source,Hit,NowMs,Error)) { return false; }
    // K13: a rider of the host skill's native hit (copies add their AD ratio), sharing its crit and factors.
    if (bNative && ChainAllows(Hit,TEXT("skill_rider")))
    {
        TArray<FLDPassiveEffectRef> Lends;
        if (!CardsOn(Source->AttributeProjection,ELDDemoEffectOp::SkillAdRider,Hit.Source,Lends,Error)) { return false; }
        int64 ADBp=0;
        for (const FLDPassiveEffectRef& Ref : Lends) { ADBp+=Ref.Effect.ADRatioBp; }
        if (ADBp>0)
        {
            FLDCombatHit Rider=MakeHit(*Source,Lends[0].Source,Hit.Target,Hit.EffectId);
            Rider.ADRatioBp=ADBp;
            Rider.bCritical=Hit.bCritical;
            Rider.CritShareBp=Hit.CritShareBp;
            Rider.Factors=Hit.Factors;
            if (Hit.CastLedger) { Rider.Factors.Append(Hit.CastLedger->Factors); }
            Rider.bRider=true;
            PendingHits.Add(MoveTemp(Rider));
            LedgerCardTriggered(*Source,Lends[0].Key);
        }
    }
    return true;
}

bool ALDCombatDirector::OnCardReaction(const FLDCombatReactionFact& Fact, int64 NowMs, FString& Error)
{
    using namespace LDCombatCardsDetail;
    FLDBodyCombatState* Trigger=FindBody(Fact.TriggerBody);
    if (!Trigger || Trigger->bPendingDeath) { return true; }
    // Y04: the trigger gains momentum (each copy).
    TArray<FLDPassiveEffectRef> Refunds, Waves, Reloads;
    if (!HostedOn(Trigger->AttributeProjection,ELDDemoEffectOp::ReactionMomentum,Fact.TriggerSource,Refunds,Error)
        || !HostedOn(Trigger->AttributeProjection,ELDDemoEffectOp::ReactionElement,Fact.TriggerSource,Waves,Error)
        || !CardsOn(Trigger->AttributeProjection,ELDDemoEffectOp::ReactionHaste,Fact.TriggerSource,Reloads,Error))
    { return false; }
    for (const FLDPassiveEffectRef& Ref : Refunds)
    {
        if (GrantCastRefund(*Trigger,Fact.CastLedger.Get(),Ref.Effect.LimitP2,ELDMomentumBook::Reaction)>0) { LedgerCardTriggered(*Trigger,Ref.Key); }
    }
    // K25: the host skill that triggered it cuts its own remaining cooldown (once per paid release and copy).
    if (!(Fact.CastLedger && Fact.CastLedger->bAutoRecast)
        && Fact.TriggerSource.Kind==ELDCombatSourceKind::Learned && Fact.TriggerEffectId.IsValid() && !Reloads.IsEmpty())
    {
        if (FLDCombatEntityRecord* Record=FindRecord(Trigger->Victim.EntityId))
        {
            for (const FLDPassiveEffectRef& Haste : Reloads)
            {
                if (Trigger->EffectBudgets.ContainsByPredicate([&](const FLDCombatEffectBudget& Row)
                    { return Row.EffectId==Fact.TriggerEffectId && Row.Card==Haste.Key && Row.Serial==Haste.Serial; }))
                { continue; }
                Trigger->EffectBudgets.Add({Fact.TriggerEffectId,Haste.Key,Haste.Serial,NowMs});
                FLDCombatTrack* Track=Record->Tracks.FindByPredicate([&Fact](const FLDCombatTrack& Row)
                { return Row.Kind==ELDCombatSourceKind::Learned && Row.DefinitionId==Fact.TriggerSource.DefinitionId; });
                if (!Track || Track->ReadyAtMs<=NowMs) { continue; }
                Track->CutReadyAt(NowMs,Haste.Effect.AmountMs);
                MarkViewChanged(Trigger->Victim.EntityId);
                LedgerCardTriggered(*Trigger,Haste.Key);
            }
        }
    }
    // Y05: the first relay uses the original mark. Extra copies roll after rechecking the one shared exemption.
    FLDBodyCombatState* Primary=FindBody(Fact.Primary);
    if (Waves.IsEmpty() || !Primary || Primary->bPendingDeath) { return true; }
    const FGuid ChainKey=CurrentChain.IsValid() ? CurrentChain
        : Fact.TriggerEffectId.IsValid() ? Fact.TriggerEffectId
        : Fact.HitId.IsValid() ? Fact.HitId : FGuid::NewGuid();
    TGuardValue<FGuid> ChainScope(CurrentChain,ChainKey);
    for (int32 Index=0; Index<Waves.Num(); ++Index)
    {
        const FLDPassiveEffectRef& Wave=Waves[Index];
        const bool bExemptAvailable=ChainKey.IsValid() && !WaveAfterExemptedChains.Contains(ChainKey);
        Primary->WaveAfterExemptChainId=bExemptAvailable ? ChainKey : FGuid();
        TArray<ELDCombatElement> Choices{ELDCombatElement::Fire,ELDCombatElement::Water,ELDCombatElement::Shock,
            ELDCombatElement::Chill,ELDCombatElement::Rot};
        Choices.Remove(Fact.Consumed);
        TArray<ELDCombatElement> Pool=Choices;
        if (!bExemptAvailable)
        {
            const ELDCombatElement Still=ElementOfBody(*Primary,NowMs);
            TArray<ELDCombatElement> Lands=Choices.FilterByPredicate([Still](ELDCombatElement Candidate)
                { return LDCombatElements::ReactionOf(Still,Candidate)==ELDCombatReaction::None; });
            if (!Lands.IsEmpty()) { Pool=MoveTemp(Lands); }
        }
        const ELDCombatElement Kind=Index==0 && Wave.Effect.bRelay
            ? LDCombatElements::WaveRelay(Fact.Consumed,Pool) : Pool[CritRandom.RandRange(0,Pool.Num()-1)];
        if (Kind==ELDCombatElement::None) { Error=TEXT("Reaction relay has no legal successor."); return false; }
        FLDElementApplier Applier;
        Applier.SourceEntity=Trigger->Victim.EntityId;
        Applier.SourceBody=Fact.TriggerBody;
        Applier.CreditOwner=Trigger->Victim.Kind==ELDVictimKind::Contender ? Trigger->Victim.EntityId : FGuid();
        Applier.Source=Wave.Source;
        Applier.Level=GrowthLevelOf(*Trigger);
        Applier.SourceAPP2=FMath::Max<int64>(Trigger->AttributeProjection.Final.APP2,0);
        Applier.CastLedger=Fact.CastLedger;
        if (!ApplyElement(*Primary,Kind,Applier,Kind==ELDCombatElement::Fire ? 1 : 0,FGuid::NewGuid(),NowMs,Error)) { return false; }
        if (Primary->WaveAfterExemptChainId==ChainKey) { Primary->WaveAfterExemptChainId.Invalidate(); }
        LedgerCardTriggered(*Trigger,Wave.Key);
    }
    return true;
}

bool ALDCombatDirector::OnCardTakedown(const FGuid& Entity, bool bKill, const FLDBodyCombatState& Victim, int64 WindowMs, int64 NowMs,
    FString& Error)
{
    FLDCombatEntityRecord* Record=FindRecord(Entity);
    if (!Record) { return true; }
    FLDBodyCombatState* Body=nullptr;
    for (auto& Pair : Bodies)
    {
        if (Pair.Value.Victim.EntityId==Entity && !Pair.Value.bPendingDeath) { Body=&Pair.Value; }
    }
    // Y20 counts every kill and assist of the match, alive or not.
    TArray<FLDPassiveEffectRef> Streaks, Resets;
    if (!CollectPassiveEffects(Record->Projection,ELDDemoEffectOp::KillGrowth,Streaks,Error)
        || !CollectPassiveEffects(Record->Projection,ELDDemoEffectOp::TakedownReset,Resets,Error))
    { return false; }
    if (!Streaks.IsEmpty())
    {
        ++(bKill ? Record->CardGrowth.Kills : Record->CardGrowth.Assists);
        // Phase 2E 连胜赌注: a kill one layer, an assist the card's share, each CARDS.GrowthRateBonus faster.
        const FLDDemoContentSnapshot* GrowthContent=Catalog();
        const int64 RateBp=GrowthContent ? GrowthContent->Get().Parameters.Cards.GrowthRateBonusBp : 0;
        FLDCardGrowth& Grow=Record->CardGrowth;
        Grow.KillLayersC+=LDCombatSourceRules::GrowthStepC(bKill ? 100 : Streaks[0].Effect.RatioBp/100,RateBp);
        Grow.KillPeakC=FMath::Max(Grow.KillPeakC,Grow.KillLayersC);
        if (!RefreshCardGrowth(Entity,NowMs,Error)) { return false; }
    }
    // 越杀越大: a contender kill grows the living killer by DAILY.GrowPerKill (size, area, max HP), to DAILY.GrowMaxStacks.
    const ILDLifeAuthority* DailyMode=Authority();
    const FLDDemoContentSnapshot* DailyContent=Catalog();
    if (bKill && Body && DailyContent && DailyMode && DailyMode->HasDaily(ELDDailyModifier::GrowOnKill)
        && Victim.Victim.Kind==ELDVictimKind::Contender)
    {
        const auto& D=DailyContent->Get().Parameters.Daily;
        if (Body->DailyGrowStacks<D.GrowMaxStacks)
        {
            Body->DailyGrowStacks=LDPacing::GrowStacksAfterKill(Body->DailyGrowStacks,int32(D.GrowMaxStacks));
            const int64 GrowBp=LDPacing::GrowBp(Body->DailyGrowStacks,D.GrowPerKillBp);
            Body->DailyGrowPct=uint8(FMath::Clamp<int64>(GrowBp/100,0,255));
            // The projection grows its max HP by GrowBp once, after level scaling and every other term.
            Record->Build.DailyGrowBp=GrowBp;
            MarkViewChanged(Entity);
            UE_LOG(LogLDCombat,Display,TEXT("LD_DAILY_GROW t=%lld holder=%s stacks=%d grow_bp=%lld"),NowMs,*LDLog::Id(Entity),
                Body->DailyGrowStacks,GrowBp);
            TArray<FLDDemoStatBonus> Same=Record->Build.CardGrowth;
            if (!InstallCardGrowth(Entity,MoveTemp(Same),NowMs,Error)) { return false; }
        }
    }
    // Y02: every skill cooldown refreshed and the bar filled (a living body only); a build card's takedown_reset refreshes
    // only its host (below). An assist refreshes only the skills that took part (each once per AssistRefreshMs) and
    // returns AssistMomentumP2.
    Resets.RemoveAll([](const FLDPassiveEffectRef& Ref) { return Ref.TargetKind!=ELDCardTargetKind::Body; });
    if (!Resets.IsEmpty() && Body && !bKill)
    {
        bool bRefreshed=false;
        for (FLDCombatTrack& Track : Record->Tracks)
        {
            if (Track.Kind!=ELDCombatSourceKind::Learned || Track.ReadyAtMs<=NowMs) { continue; }
            const bool bTookPart=Victim.SkillContributions.ContainsByPredicate([&](const FLDSkillContribution& Row)
            { return Row.Contributor==Entity && Row.Skill==Track.DefinitionId && Row.AtMs<=NowMs && NowMs-Row.AtMs<=WindowMs; });
            const int64* Again=Body->AssistRefreshedAt.Find(Track.DefinitionId);
            if (!bTookPart || (Again && *Again>NowMs)) { continue; }
            Track.RefreshReadyAt(NowMs);
            Body->AssistRefreshedAt.Add(Track.DefinitionId,NowMs+AssistRefreshMs);
            bRefreshed=true;
        }
        GrantMomentum(*Body,AssistMomentumP2,ELDMomentumBook::Other);
        MarkViewChanged(Entity);
        LedgerCardTriggered(*Body,Resets[0].Key);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_ASSIST_RESET t=%lld holder=%s refreshed=%d"),NowMs,*LDLog::Id(Entity),int32(bRefreshed));
    }
    else if (!Resets.IsEmpty() && Body)
    {
        for (FLDCombatTrack& Track : Record->Tracks)
        {
            if (Track.Kind==ELDCombatSourceKind::Learned && Track.ReadyAtMs>NowMs) { Track.RefreshReadyAt(NowMs); }
        }
        const FLDDemoContentSnapshot* Content=Catalog();
        if (Content) { GrantMomentum(*Body,Content->Get().Parameters.Momentum.MaxP2,ELDMomentumBook::Other); }
        MarkViewChanged(Entity);
        LedgerCardTriggered(*Body,Resets[0].Key);
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TAKEDOWN_RESET t=%lld holder=%s kill=%d"),NowMs,*LDLog::Id(Entity),int32(bKill));
    }
    // A build card's takedown_reset: its host is refreshed when its native hit reached the victim within the window.
    if (Body)
    {
        TArray<FLDPassiveEffectRef> Hosts;
        if (!CollectPassiveEffects(Record->Projection,ELDDemoEffectOp::TakedownReset,Hosts,Error)) { return false; }
        for (const FLDPassiveEffectRef& Ref : Hosts)
        {
            if (Ref.TargetKind!=ELDCardTargetKind::Skill) { continue; }
            const bool bHostHit=Victim.SkillContributions.ContainsByPredicate([&](const FLDSkillContribution& Row)
            { return Row.Contributor==Entity && Row.Skill==Ref.Active && Row.AtMs<=NowMs && NowMs-Row.AtMs<=WindowMs; });
            FLDCombatTrack* Track=Record->Tracks.FindByPredicate([&Ref](const FLDCombatTrack& Row)
            { return Row.Kind==ELDCombatSourceKind::Learned && Row.DefinitionId==Ref.Active; });
            if (!bHostHit || !Track || Track->ReadyAtMs<=NowMs) { continue; }
            Track->RefreshReadyAt(NowMs);
            MarkViewChanged(Entity);
            LedgerCardTriggered(*Body,Ref.Key);
            UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_HOST_REFRESH t=%lld holder=%s host=%s kill=%d"),NowMs,*LDLog::Id(Entity),
                *Ref.Active.ToString(),int32(bKill));
        }
    }
    return true;
}

bool ALDCombatDirector::OnHardControl(FLDBodyCombatState& Victim, const FLDControlApplication& App, int64 NowMs, FString& Error)
{
    // K05: a hard control the holder landed on another body, from any of its sources, arms its next skill's knockback and
    // control (copies add their bonus; ReleaseAbility spends it on the release payload).
    if (App.SourceBody.Victim.EntityId!=Victim.Victim.EntityId)
    {
        if (FLDBodyCombatState* Holder=FindBody(App.SourceBody); Holder && !Holder->bPendingDeath)
        {
            TArray<FLDPassiveEffectRef> Amps;
            if (!HostedOn(Holder->AttributeProjection,ELDDemoEffectOp::ControlAmp,App.Source,Amps,Error)) { return false; }
            if (!Amps.IsEmpty())
            {
                int64 Bp=0;
                for (const FLDPassiveEffectRef& Ref : Amps) { Bp+=Ref.Effect.RatioBp; }
                Holder->ControlAmpCard=Amps[0].Key;
                Holder->ControlAmpBp=Bp;
                if (!LDMatchLifecycle::AddDurationMs(NowMs,Amps[0].Effect.DurationMs,Holder->ControlAmpUntilMs,Error)) { return false; }
                LedgerCardTriggered(*Holder,Amps[0].Key);
            }
        }
    }
    // Y21: a hard control from another body that actually landed on a contender grows its resistances for the match; rest
    // training (#406) grows nothing.
    if (Victim.Victim.Kind!=ELDVictimKind::Contender || App.SourceBody.Victim.EntityId==Victim.Victim.EntityId
        || Victim.IsolationGroup==ALDGameMode::RestIsolationGroup()) { return true; }
    FLDCombatEntityRecord* Record=FindRecord(Victim.Victim.EntityId);
    if (!Record) { return true; }
    TArray<FLDPassiveEffectRef> Tough;
    if (!CollectPassiveEffects(Record->Projection,ELDDemoEffectOp::ControlGrowth,Tough,Error)) { return false; }
    if (Tough.IsEmpty()) { return true; }
    ++Record->CardGrowth.ControlsTaken;
    LedgerCardTriggered(Victim,Tough[0].Key);
    return RefreshCardGrowth(Victim.Victim.EntityId,NowMs,Error);
}

bool ALDCombatDirector::CardGrowthTerms(const FLDAttributeProjection& Projection, const FLDCardGrowth& Counters,
    TArray<FLDDemoStatBonus>& Growth, FString& Error) const
{
    Growth.Reset();
    TArray<FLDPassiveEffectRef> Streak, Tough, Counted;
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::KillGrowth,Streak,Error)
        || !CollectPassiveEffects(Projection,ELDDemoEffectOp::ControlGrowth,Tough,Error)
        || !CollectPassiveEffects(Projection,ELDDemoEffectOp::HitGrowth,Counted,Error))
    { return false; }
    TMap<ELDDemoBonusStat,int64> Totals;
    // Y20: every kill layer adds the full stats (an assist the card's share of one layer, CardGrowth.KillLayersC; each copy).
    for (const FLDPassiveEffectRef& Ref : Streak)
    {
        for (const FLDDemoStatBonus& Stat : Ref.Effect.Stats)
        {
            Totals.FindOrAdd(Stat.Stat)+=Stat.Amount*Counters.KillLayersC/100;
        }
    }
    // Y21: every hard control taken adds the resistances (each copy).
    for (const FLDPassiveEffectRef& Ref : Tough)
    {
        for (const FLDDemoStatBonus& Stat : Ref.Effect.Stats) { Totals.FindOrAdd(Stat.Stat)+=Stat.Amount*Counters.ControlsTaken; }
    }
    // A13: every full count of basic-hit progress adds the card's stats (each copy; CardGrowth.BasicProgressC).
    for (const FLDPassiveEffectRef& Ref : Counted)
    {
        const int64 Events=Ref.Effect.Trigger==ELDDemoEffectTrigger::BasicHit ? Counters.BasicProgressC : 0;
        const int64 Steps=Ref.Effect.Count>0 ? Events/(int64(Ref.Effect.Count)*100) : 0;
        for (const FLDDemoStatBonus& Stat : Ref.Effect.Stats) { Totals.FindOrAdd(Stat.Stat)+=Stat.Amount*Steps; }
    }
    for (const TPair<ELDDemoBonusStat,int64>& Pair : Totals)
    {
        if (Pair.Value<=0) { continue; }
        FLDDemoStatBonus& Stat=Growth.AddDefaulted_GetRef();
        Stat.Stat=Pair.Key;
        Stat.Amount=Pair.Value;
    }
    Growth.Sort([](const FLDDemoStatBonus& A, const FLDDemoStatBonus& B) { return uint8(A.Stat)<uint8(B.Stat); });
    return true;
}

bool ALDCombatDirector::RefreshCardGrowth(const FGuid& Entity, int64 NowMs, FString& Error)
{
    FLDCombatEntityRecord* Record=FindRecord(Entity);
    if (!Record) { return true; }
    TArray<FLDDemoStatBonus> Growth;
    if (!CardGrowthTerms(Record->Projection,Record->CardGrowth,Growth,Error)) { return false; }
    const bool bSame=Growth.Num()==Record->Build.CardGrowth.Num() && Algo::Compare(Growth,Record->Build.CardGrowth,
        [](const FLDDemoStatBonus& A, const FLDDemoStatBonus& B) { return A.Stat==B.Stat && A.Amount==B.Amount; });
    if (bSame) { return true; }
    return InstallCardGrowth(Entity,MoveTemp(Growth),NowMs,Error);
}

bool ALDCombatDirector::InstallCardGrowth(const FGuid& Entity, TArray<FLDDemoStatBonus>&& Growth, int64 NowMs, FString& Error)
{
    FLDCombatEntityRecord* Record=FindRecord(Entity);
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Record || !Content) { Error=TEXT("Card growth needs the contender record and the approved Demo content."); return false; }
    FLDBuildProjectionInput Input=Record->Build;
    Input.CardGrowth=MoveTemp(Growth);
    FLDAttributeProjection Projection;
    if (!ProjectBuild(Input,Projection,Error)) { return false; }
    ALDCharacter* Actor=nullptr;
    FLDBodyCombatState* Body=nullptr;
    for (auto& Pair : Bodies)
    {
        if (Pair.Value.Victim.EntityId==Entity && !Pair.Value.bPendingDeath) { Body=&Pair.Value; Actor=Pair.Key.Get(); }
    }
    if (Body)
    {
        // One final-maximum conversion of HP, like a build change.
        FLDResourceMaxChangeInput HpChange;
        HpChange.Pool=ELDResourcePool::HP;
        HpChange.OldCurrentP2=Body->Resources.HpP2;
        HpChange.OldMaxP2=Body->Resources.MaxHpP2;
        HpChange.NewMaxP2=Projection.Final.MaxHPP2;
        const FLDResourceMaxChangeResult Hp=LDAttributeProjection::ResourceMaxChange(HpChange,*Content);
        if (!Hp.IsSuccess()) { Error=FString::Printf(TEXT("Card growth HP change refused: %s"),*Hp.Error.Message); return false; }
        Body->Resources.MaxHpP2=Projection.Final.MaxHPP2;
        Body->Resources.HpP2=Hp.Value->NewCurrentP2;
        ++Body->Resources.Revision;
        if (!InstallBodyProjection(*Body,Actor,Projection,NowMs,Error)) { return false; }
    }
    Record->Build=MoveTemp(Input);
    Record->Projection=MoveTemp(Projection);
    MarkViewChanged(Entity);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_CARD_GROWTH t=%lld holder=%s kills=%d assists=%d controls=%d"),NowMs,*LDLog::Id(Entity),
        Record->CardGrowth.Kills,Record->CardGrowth.Assists,Record->CardGrowth.ControlsTaken);
    return true;
}

bool ALDCombatDirector::LastStandActive(FLDBodyCombatState& Body, int64 NowMs, FString& Error)
{
    if (Body.bLastStandUsed || Body.bPendingDeath || Body.Resources.MaxHpP2<=0) { return true; }
    TArray<FLDPassiveEffectRef> Stands;
    if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::LastStand,Stands,Error)) { return false; }
    if (Stands.IsEmpty()) { return true; }
    const FLDDemoEffectDefinition& Stand=Stands[0].Effect;
    if (Body.Resources.HpP2*10000>=Body.Resources.MaxHpP2*Stand.RatioBp) { return true; }
    // Copies add their stand time.
    int64 DurationMs=0;
    for (const FLDPassiveEffectRef& Ref : Stands) { DurationMs+=Ref.Effect.DurationMs; }
    Body.bLastStandUsed=true;
    if (!LDMatchLifecycle::AddDurationMs(NowMs,DurationMs,Body.LastStandUntilMs,Error)) { return false; }
    LedgerCardTriggered(Body,Stands[0].Key);
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_LAST_STAND t=%lld body=%s until=%lld"),NowMs,*LDLog::Id(Body.Victim.EntityId),Body.LastStandUntilMs);
    return true;
}

bool ALDCombatDirector::OverhealShield(FLDBodyCombatState& Body, int64 OverflowP2, int64 NowMs, FString& Error)
{
    if (OverflowP2<=0 || Body.bPendingDeath) { return true; }
    TArray<FLDPassiveEffectRef> Fed;
    if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::OverhealShield,Fed,Error)) { return false; }
    // Only the healing variant answers overflowing heals.
    Fed.RemoveAll([](const FLDPassiveEffectRef& Ref) { return Ref.Effect.MultiplierBp<=0; });
    if (Fed.IsEmpty()) { return true; }
    // Copies add their cap; the overflow tops the shield up to CapBp of MaxHP at most (refreshing its deadline).
    int64 CapBp=0;
    for (const FLDPassiveEffectRef& Ref : Fed) { CapBp+=Ref.Effect.MultiplierBp; }
    const int64 CapP2=LDCombatCardsDetail::Share(Body.Resources.MaxHpP2,CapBp);
    if (CapP2<=0) { return true; }
    if (Body.Shield.IsSet() && Body.Shield->ExpiresAtMs<=NowMs)
    {
        Body.Shield.Reset();
        Body.Resources.ShieldP2=0;
    }
    const FLDCombatSourceRef& GrantSource=Fed[0].Source;
    const int64 DurationMs=Fed[0].Effect.DurationMs;
    int64 NewExpires=0;
    if (!LDMatchLifecycle::AddDurationMs(NowMs,DurationMs,NewExpires,Error)) { return false; }
    // The shield is one pool: this card tops it up only while the whole shield is under its cap.
    const int64 RawAddP2=FMath::Min(OverflowP2,FMath::Max<int64>(0,CapP2-Body.Resources.ShieldP2));
    if (RawAddP2>0)
    {
        if (!GrantShieldTo(Body,RawAddP2,DurationMs,FGuid::NewGuid(),Body.Victim.EntityId,NowMs,Error,GrantSource)) { return false; }
        LedgerCardTriggered(Body,Fed[0].Key);
        return true;
    }
    if (!Body.ShieldLive(NowMs)) { return true; }
    // A full shield still has its deadline refreshed by the overflow.
    Body.Shield->ExpiresAtMs=FMath::Max(Body.Shield->ExpiresAtMs,NewExpires);
    ++Body.Resources.Revision;
    ++Body.StateRevision;
    MarkViewChanged(Body.Victim.EntityId);
    LedgerCardTriggered(Body,Fed[0].Key);
    return true;
}

bool ALDCombatDirector::MakeBasicStrike(const FLDBodyCombatState& Body, const FLDCombatBodyRef& Target, FLDCombatHit& Out, FString& Error)
{
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content || Body.Victim.Kind!=ELDVictimKind::Contender) { Error=TEXT("A card's basic strike requires a contender and the Demo content."); return false; }
    const auto& Final=Body.AttributeProjection.Final;
    Out=FLDCombatHit();
    Out.HitId=FGuid::NewGuid();
    Out.EffectId=FGuid::NewGuid();
    Out.Target=Target;
    Out.SourceBody={Body.Victim,Body.Identity};
    Out.SourceEntity=Body.Victim.EntityId;
    Out.CreditOwner=Body.Victim.EntityId;
    Out.Source.Kind=ELDCombatSourceKind::Basic;
    Out.HitClass=ELDCombatHitClass::BasicPrimary;
    Out.ADRatioBp=Content->Get().Character.BasicADRatioBp;
    Out.SourceADP2=Final.ADP2;
    Out.SourceAPP2=Final.APP2;
    Out.bExtraStrike=true;
    if (!SnapshotOnHit(Body,10000,Out,Error)) { return false; }
    Out.bCritical=Final.CritChanceBp>0 && CritRandom.RandRange(0,9999)<Final.CritChanceBp;
    return true;
}

// ---------------------------------------------------------------- K06 repeats

bool ALDCombatDirector::ScheduleAutoRecasts(FLDBodyCombatState& Body, const FLDCombatSourceRef& Source,
    const FLDCombatActiveTerms& Terms, const FLDCombatAction& Action, const TSharedPtr<FLDCombatPress>& Press, int64 NowMs, FString& Error)
{
    if (Action.bAutoRecast || Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    if (Terms.BarrageShots>1 && !ScheduleBarrage(Body,Terms,Action,Press,NowMs,Error)) { return false; }
    if (Terms.AutoRecasts<=0) { return true; }
    for (int32 Index=1; Index<=Terms.AutoRecasts; ++Index)
    {
        FLDCombatAutoRecast& Repeat=AutoRecasts.AddDefaulted_GetRef();
        Repeat.Body={Body.Victim,Body.Identity};
        Repeat.Action=Action;
        // A repeat lands from where it is released; the first release's previewed landing and its key stay with it.
        Repeat.Action.Landing.Reset();
        Repeat.Action.bAutoRecast=true;
        // A repeat is derived: never empowered (EMPOWER rule E2).
        Repeat.Action.bEmpowered=false;
        Repeat.Action.EmpowerProcessor=ELDEmpowerProcessor::None;
        Repeat.Action.AutoRecastScaleBp=Terms.AutoRecastScaleBp;
        Repeat.Action.Press=Press;
        Repeat.Card=FName(TEXT("card_encore"));
        Repeat.Action.ChainId=CurrentChain;
        if (!LDMatchLifecycle::AddDurationMs(NowMs,Terms.AutoRecastDelayMs*Index,Repeat.DueMs,Error)) { return false; }
    }
    return true;
}

bool ALDCombatDirector::RunAutoRecasts(int64 NowMs, FString& Error)
{
    for (int32 Index=0; Index<AutoRecasts.Num();)
    {
        if (AutoRecasts[Index].DueMs>NowMs) { ++Index; continue; }
        const FLDCombatAutoRecast Repeat=AutoRecasts[Index];
        AutoRecasts.RemoveAt(Index);
        ALDCharacter* Actor=nullptr;
        FLDBodyCombatState* Body=FindBody(Repeat.Body,&Actor);
        if (!Body || !Actor || Body->bPendingDeath) { continue; }
        ELDCombatReject Reject=ELDCombatReject::None;
        LastReleaseChain=FGuid();
        // 连珠炮 (Review1-A): a follow-up shot reads its caster's latest aim for the barrage as it fires.
        FLDCombatAction Shot=Repeat.Action;
        AimBarrageShot(*Body,*Actor,Shot);
        if (!ReleaseAbility(*Actor,*Body,Shot,Reject,Error)) { return false; }
        UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_AUTO_RECAST t=%lld src=%s active=%s share_bp=%lld result=%u"),NowMs,
            *LDLog::Id(Body->Victim.EntityId),*Repeat.Action.Source.DefinitionId.ToString(),Repeat.Action.AutoRecastScaleBp,uint32(Reject));
        // 连珠炮 (Phase 2E): a shot that cannot fire (a locked target past the break, a lost target) ends its barrage.
        if (Repeat.Action.BarrageShot>0 && Reject!=ELDCombatReject::None)
        {
            const FGuid Barrage=Repeat.Action.BarrageId;
            AutoRecasts.RemoveAll([&Barrage](const FLDCombatAutoRecast& Row) { return Row.Action.BarrageId==Barrage; });
            Index=0;
            continue;
        }
        if (Repeat.Action.BarrageShot>0) { ShowCardFx(*Body,ELDObservedBodyHitFx::CardRapidFire); }
        if (Reject==ELDCombatReject::None)
        {
            const FName Card=Repeat.Card.IsNone() ? FName(TEXT("card_encore")) : Repeat.Card;
            // A punch's free cast (card_fist_skill) shows as a cast of its own (LDCombatCues): no windup, its release pose, look
            // and effects now, for the caster and every observer, as a released action does (ReleaseDue). Phase 2E: an encore's
            // repeat replays no cast pose on its caster (no afterimage of the body); its flights and areas still show, as do a
            // barrage's shots (连珠炮).
            if (Card!=FName(TEXT("card_encore")) && Repeat.Action.BarrageShot==0)
            {
                Body->Cues.bReleasedBasic=false;
                Body->Cues.ReleasedComboStep=0;
                Body->Cues.ReleasedStartedAtMs=NowMs;
                Body->Cues.ReleasedAtMs=NowMs;
                Body->ReleasedSource=Repeat.Action.Source;
                MarkViewChanged(Body->Victim.EntityId);
            }
            // The repeat's card is a step of the chain its release joined (or opened).
            TGuardValue<FGuid> ChainScope(CurrentChain,LastReleaseChain);
            LedgerCardTriggered(*Body,Card,Repeat.Action.Source.DefinitionId);
        }
    }
    return true;
}

// ---------------------------------------------------------------- issue #292 P5 cards

bool ALDCombatDirector::OnShieldBrokenCards(FLDBodyCombatState& Holder, int64 NowMs, FString& Error, int32 EmpowerSerial)
{
    using namespace LDCombatCardsDetail;
    if (Holder.bPendingDeath) { return true; }
    TArray<FLDPassiveEffectRef> Bursts;
    if (!CollectPassiveEffects(Holder.AttributeProjection,ELDDemoEffectOp::ShieldBurstBreak,Bursts,Error)) { return false; }
    const ALDCharacter* Actor=ActorOf(Holder);
    if (Bursts.IsEmpty() || !Actor) { return true; }
    // Y06: copies add their damage terms; the first copy's radius.
    int64 BaseP2=0, APBp=0, MaxHPBp=0;
    for (const FLDPassiveEffectRef& Ref : Bursts)
    {
        BaseP2+=Ref.Effect.BaseP2;
        APBp+=Ref.Effect.APRatioBp;
        MaxHPBp+=Ref.Effect.MaxHPRatioBp;
    }
    TArray<FLDCombatBodyRef> Around;
    if (!CollectAreaTargets(FootOf(*Actor),Cm(Bursts[0].Effect.RadiusCm),&Holder,Holder.Victim.EntityId,Around,Error)) { return false; }
    const FGuid BurstId=FGuid::NewGuid();
    for (const FLDCombatBodyRef& Other : Around)
    {
        FLDCombatHit Blast=MakeHit(Holder,Bursts[0].Source,Other,BurstId);
        Blast.BaseP2=BaseP2;
        Blast.APRatioBp=APBp;
        Blast.MaxHPRatioBp=MaxHPBp;
        Blast.SourceMaxHPP2=BonusMaxHpP2Of(Holder);
        Blast.bFromShieldTrigger=true;
        Blast.EmpowerSerial=EmpowerSerial;
        PendingHits.Add(MoveTemp(Blast));
    }
    if (!Around.IsEmpty()) { LedgerCardTriggered(Holder,Bursts[0].Key); }
    return true;
}

bool ALDCombatDirector::OnDamageDealtCards(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 ActualDamageP2,
    int64 NowMs, FString& Error)
{
    if (ActualDamageP2<=0 || Source.bPendingDeath || !IsNativeDirectHit(Hit) || Hit.bDotTick || Hit.bPeriodic
        ||Hit.SourceEntity==Hit.Target.Victim.EntityId) { return true; }
    TArray<FLDPassiveEffectRef> Guards;
    if (Hit.CastLedger && Hit.CastLedger->ReleaseCards) { Guards=Hit.CastLedger->ReleaseCards->Guards; }
    else if (!HostedOn(Source.AttributeProjection,ELDDemoEffectOp::OverhealShield,Hit.Source,Guards,Error)) { return false; }
    Guards.RemoveAll([](const FLDPassiveEffectRef& Ref) { return Ref.Effect.RatioBp<=0; });
    if (Guards.IsEmpty()) { return true; }
    // Y29: copies add their share; the live shield of this card stays within its balance cap (copies add their cap).
    int64 ShareBp=0, CapBp=0;
    for (const FLDPassiveEffectRef& Ref : Guards) { ShareBp+=Ref.Effect.RatioBp; CapBp+=Ref.Effect.SecondaryRatioBp; }
    int64 Amount=LDCombatCardsDetail::Share(ActualDamageP2,ShareBp);
    // The shield is one pool: this card adds only while the whole live shield is under its cap.
    const int64 HeldP2=Source.ShieldLive(NowMs) ? Source.Resources.ShieldP2 : 0;
    Amount=FMath::Min(Amount,LDCombatCardsDetail::Share(Source.Resources.MaxHpP2,CapBp)-HeldP2);
    if (Amount<=0) { return true; }
    if (!GrantShieldTo(Source,Amount,Guards[0].Effect.DurationMs,FGuid::NewGuid(),Source.Victim.EntityId,NowMs,Error,Guards[0].Source))
    { return false; }
    LedgerCardTriggered(Source,Guards[0].Key);
    return true;
}

bool ALDCombatDirector::OnTallyHit(FLDBodyCombatState& Source, const FLDCombatHit& Hit, int64 NowMs, FString& Error)
{
    // A card's own hits (a cashed tally among them) never mark.
    if (Hit.Source.Kind==ELDCombatSourceKind::Card || Source.bPendingDeath) { return true; }
    TArray<FLDPassiveEffectRef> Tallies;
    if (!CollectPassiveEffects(Source.AttributeProjection,ELDDemoEffectOp::Tally,Tallies,Error)) { return false; }
    if (Tallies.IsEmpty()) { return true; }
    const FLDDemoEffectDefinition& First=Tallies[0].Effect;
    // Y24: a pause longer than the card's window clears the open marks; the mark that fills the count cashes every mark.
    if (Source.TallyMarks>0 && NowMs-Source.TallyAtMs>First.DurationMs) { Source.TallyMarks=0; }
    ++Source.TallyMarks;
    Source.TallyAtMs=NowMs;
    if (Source.TallyMarks<FMath::Max(First.Count,1)) { return true; }
    int64 BaseP2=0, APBp=0;
    for (const FLDPassiveEffectRef& Ref : Tallies)
    {
        BaseP2+=Ref.Effect.BaseP2;
        APBp+=Ref.Effect.APRatioBp;
    }
    const int64 Marks=Source.TallyMarks;
    Source.TallyMarks=0;
    if (!ChainAllows(Hit,TEXT("tally"))) { return true; }
    FLDCombatHit Cash=LDCombatCardsDetail::MakeHit(Source,Tallies[0].Source,Hit.Target,FGuid::NewGuid());
    Cash.BaseP2=BaseP2*Marks;
    Cash.APRatioBp=APBp*Marks;
    PendingHits.Add(MoveTemp(Cash));
    LedgerCardTriggered(Source,Tallies[0].Key);
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_TALLY t=%lld src=%s marks=%lld target=%s"),NowMs,*LDLog::Id(Source.Victim.EntityId),Marks,
        *LDLog::Id(Hit.Target.Victim.EntityId));
    return true;
}

bool ALDCombatDirector::DashRamHit(FLDBodyCombatState& Body, const FLDCombatDashContact& Dash, const FLDCombatBodyRef& Target,
    FString& Error)
{
    using namespace LDCombatCardsDetail;
    if (Dash.Source.Kind!=ELDCombatSourceKind::Innate && Dash.Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    TArray<FLDPassiveEffectRef> Rams;
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::DashRam,Dash.Source,Rams,Error,true)) { return false; }
    if (Rams.IsEmpty()) { return true; }
    // D07: copies add their damage terms; the first copy's push.
    FLDCombatHit Ram=MakeHit(Body,Rams[0].Source,Target,Dash.EffectId);
    for (const FLDPassiveEffectRef& Ref : Rams)
    {
        Ram.BaseP2+=Ref.Effect.BaseP2;
        Ram.ADRatioBp+=Ref.Effect.ADRatioBp;
    }
    Ram.bAddedDamage=true;
    Ram.KnockbackCm=Cm(Rams[0].Effect.DistanceCm);
    Ram.KnockbackMs=Rams[0].Effect.DurationMs;
    Ram.bKnockbackFromAnchor=false;
    Ram.KnockbackSource=Dash.Source;
    PendingHits.Add(MoveTemp(Ram));
    LedgerCardTriggered(Body,Rams[0].Key);
    return true;
}

bool ALDCombatDirector::QueueComboCast(FLDBodyCombatState& Body, const FLDCombatAction& Basic, const FLDCombatHit& Primary, int64 NowMs,
    FString& Error)
{
    if (Primary.ComboStep!=3 || Primary.bExtraStrike || Body.Victim.Kind!=ELDVictimKind::Contender || NowMs<Body.FistSkillReadyAtMs)
    { return true; }
    TArray<FLDPassiveEffectRef> Casts;
    if (!CardsOn(Body.AttributeProjection,ELDDemoEffectOp::ComboCast,{ELDCombatSourceKind::Basic,NAME_None},Casts,Error)) { return false; }
    if (Casts.IsEmpty()) { return true; }
    // The card names the Q/W/E skill it releases (its install target's active).
    const FName Named=Casts[0].Active;
    const FLDCombatEntityRecord* Record=FindRecord(Body.Victim.EntityId);
    const FLDLearnedActiveValue* Learned=Record && !Named.IsNone() ? Record->Build.Actives.FindByPredicate([Named](const FLDLearnedActiveValue& Row)
    { return Row.AbilityId==Named; }) : nullptr;
    const FLDDemoContentSnapshot* Content=Catalog();
    const FLDDemoAbilityDefinition* Ability=nullptr;
    FString LookupError;
    ALDCharacter* HolderActor=ActorOf(Body);
    ALDCharacter* TargetActor=nullptr;
    FindBody(Primary.Target,&TargetActor);
    // Without the named skill or a body to aim at, the third step casts nothing.
    if (!Learned || !Content || !Content->FindAbilityByName(Learned->AbilityId,Ability,LookupError) || !Ability || !HolderActor || !TargetActor)
    { return true; }
    // A unit skill follows the basic's own target only: a flying basic that struck another body casts no unit skill.
    if (Ability->Target.Mode==ELDDemoTargetMode::Unit && Primary.Target!=Basic.TargetBody) { return true; }
    const FLDCombatSourceRef SkillSource{ELDCombatSourceKind::Learned,Learned->AbilityId};
    FLDCombatActiveTerms Terms;
    if (!ActiveOf(*Record,SkillSource,Ability,Terms)) { return true; }
    // A08: the third step's hit releases the named skill toward the struck body for free, at its whole-effect share
    // (CARDS.FistSkillShare; hard control at half): no momentum or health, no cooldown issued and none awaited, at most once
    // per CARDS.FistSkillCooldownSec. Derived like any repeat: never empowered, no refund, no card_encore or card_next_up. The
    // compiled windup beyond its delivery's own windup delays the release after the punch. It joins the punch's chain, so it
    // never triggers this card again.
    const FLDDemoCardParameters& CardTerms=Content->Get().Parameters.Cards;
    FLDCombatAction Cast;
    Cast.Kind=ELDCombatActionKind::Ability;
    Cast.Key=Basic.Key;
    Cast.Token=Basic.Token;
    Cast.Entry=Learned->Entry;
    Cast.Source=SkillSource;
    Cast.Target=Basic.Target;
    Cast.TargetBody=Primary.Target;
    Cast.bAutoRecast=true;
    Cast.bWholeEffectShare=true;
    Cast.AutoRecastScaleBp=CardTerms.FistSkillShareBp;
    const FVector HolderFoot=FootOf(*HolderActor), TargetFoot=FootOf(*TargetActor);
    Cast.Direction=(TargetFoot-HolderFoot).GetSafeNormal2D();
    Cast.TargetPoint=TargetFoot;
    switch (Ability->Target.Mode)
    {
    case ELDDemoTargetMode::Unit: break;
    case ELDDemoTargetMode::Self: Cast.Target.Kind=ELDCombatTargetKind::Self; break;
    case ELDDemoTargetMode::GroundPoint: Cast.Target.Kind=ELDCombatTargetKind::Point; Cast.Target.Point=TargetFoot; break;
    default: Cast.Target.Kind=ELDCombatTargetKind::Direction; Cast.Target.Direction=Cast.Direction; break;
    }
    const int64 DelayMs=FMath::Max<int64>(0,Terms.WindupMs-Ability->WindupMs);
    FLDCombatAutoRecast& Repeat=AutoRecasts.AddDefaulted_GetRef();
    if (!LDMatchLifecycle::AddDurationMs(NowMs,DelayMs,Repeat.DueMs,Error)) { return false; }
    Cast.StartedAtMs=NowMs;
    Cast.ReleaseAtMs=Repeat.DueMs;
    Cast.SourceRevision=Record->SourceRevision;
    Cast.ChainId=CurrentChain;
    Repeat.Body={Body.Victim,Body.Identity};
    Repeat.Action=MoveTemp(Cast);
    Repeat.Card=Casts[0].Key;
    return LDMatchLifecycle::AddDurationMs(NowMs,CardTerms.FistSkillCooldownMs,Body.FistSkillReadyAtMs,Error);
}

// ---------------------------------------------------------------- Knockback watches and timed card work

void ALDCombatDirector::MergePinball(FLDCombatHit& Push, int64 ReboundBp, int32 Rebounds, int64 TransferBp)
{
    // The stronger term of each kind: a card's own rebound or transfer is never weakened, nor taken twice.
    Push.KnockbackReboundBp=FMath::Max(Push.KnockbackReboundBp,ReboundBp);
    Push.KnockbackRebounds=FMath::Max(Push.KnockbackRebounds,Rebounds);
    Push.KnockbackTransferBp=FMath::Max(Push.KnockbackTransferBp,TransferBp);
    Push.bPinball=true;
}

bool ALDCombatDirector::WatchKnockbackImpact(ALDCharacter& Target, FLDBodyCombatState& Body, const FLDCombatHit& Pushed,
    const FVector& Direction, int64 NowMs, FString& Error)
{
    Body.PendingImpact.Reset();
    auto* Movement=Cast<ULDCharacterMovementComponent>(Target.GetCharacterMovement());
    // 弹球机: every push on a field contender bounces off walls and passes on to the body it runs into, sourceless ones
    // (the wind) included; its later legs (HandOn copies) keep what is left and never take the hotspot again.
    const ILDLifeAuthority* Mode=Authority();
    const bool bPinball=!Pushed.bPinball && Mode && Mode->HasDaily(ELDDailyModifier::Pinball)
        && Body.Victim.Kind==ELDVictimKind::Contender && !Mode->IsInRestSpace(Body.Victim.EntityId);
    FLDCombatHit Hit=Pushed;
    if (bPinball)
    {
        const FLDDemoContentSnapshot* Content=Catalog();
        if (!Content) { Error=TEXT("The pinball hotspot requires the approved Demo content."); return false; }
        const FLDDemoDailyParameters& Daily=Content->Get().Parameters.Daily;
        MergePinball(Hit,Daily.PinballBounceRatioBp,Daily.PinballBounceCount,Daily.PinballTransferRatioBp);
    }
    const FLDBodyCombatState* Holder=FindBody(Hit.SourceBody);
    const bool bHolder=Holder && !Holder->bPendingDeath && Hit.KnockbackSource.Kind!=ELDCombatSourceKind::None;
    if (!Movement || (!bHolder && !Hit.bPinball)) { return true; }
    if (bHolder && !TakeBodyRebound(*Holder,Body,Hit,Error)) { return false; }
    // Every push is watched: a branch wall stun, the library push answers and a bouncy wall (including one raised
    // while the body is already flying) all read its first real block; a block with nothing to answer ends the watch and changes nothing.
    FLDCombatKnockbackImpact& Impact=Body.PendingImpact.Emplace();
    Impact.WallStunMs=Hit.KnockbackWallStunMs;
    Impact.ImpactP2=Hit.KnockbackImpactP2;
    Impact.EffectId=Hit.EffectId;
    Impact.Holder=Hit.SourceBody;
    Impact.CreditOwner=Hit.CreditOwner;
    Impact.Direction=Direction;
    Impact.PushSource=Hit.KnockbackSource;
    Impact.HolderADP2=bHolder ? Holder->AttributeProjection.Final.ADP2 : 0;
    Impact.HolderAPP2=bHolder ? Holder->AttributeProjection.Final.APP2 : 0;
    Impact.bLibrary=true;
    Impact.StartMs=NowMs;
    Impact.PushCm=Hit.KnockbackCm;
    Impact.PriorFlownCm=Hit.KnockbackFlownCm;
    Impact.Push=MakeShared<const FLDCombatHit>(Hit);
    if (!LDMatchLifecycle::AddDurationMs(NowMs,Hit.KnockbackMs,Impact.EndMs,Error)) { return false; }
    Movement->WatchKnockbackBlock();
    return true;
}

bool ALDCombatDirector::ChaseTermsOf(const FLDAttributeProjection& Projection, FChaseTerms& Out, FString& Error) const
{
    Out=FChaseTerms();
    TArray<FLDPassiveEffectRef> Chases;
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::ChaseSteal,Chases,Error)) { return false; }
    for (const FLDPassiveEffectRef& Ref : Chases)
    {
        Out.MoveBp+=Ref.Effect.RatioBp;
        Out.ResistBp+=Ref.Effect.ResistRatioBp;
        Out.MaxStacks=FMath::Max(Out.MaxStacks,Ref.Effect.Count);
        Out.RadiusCm=FMath::Max(Out.RadiusCm,LDCombatCardsDetail::Cm(Ref.Effect.RadiusCm));
        Out.GraceMs=FMath::Max(Out.GraceMs,Ref.Effect.DurationMs);
        Out.WindowMs=FMath::Max(Out.WindowMs,Ref.Effect.ExtraDurationMs);
        Out.bBody|=Ref.TargetKind==ELDCardTargetKind::Body;
    }
    return true;
}

bool ALDCombatDirector::MalletHandsShareBp(const FLDAttributeProjection& Projection, int64& OutBp, FString& Error) const
{
    OutBp=10000;
    const FLDDemoContentSnapshot* Content=Catalog();
    TArray<FLDPassiveEffectRef> Mallets, Hands;
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::HeavyMallet,Mallets,Error)
        || !CollectPassiveEffects(Projection,ELDDemoEffectOp::OvercapExtraHit,Hands,Error)) { return false; }
    if (Content && !Mallets.IsEmpty() && !Hands.IsEmpty())
    { OutBp=FMath::Clamp<int64>(Content->Get().Parameters.Cards.MalletHandsShareBp,0,10000); }
    return true;
}

bool ALDCombatDirector::MalletThirdTerms(const FLDAttributeProjection& Projection, int64& OutBonusBp, int64& OutWallStunMs,
    FName& OutKey, FString& Error) const
{
    OutBonusBp=0;
    OutWallStunMs=0;
    OutKey=NAME_None;
    TArray<FLDPassiveEffectRef> Mallets;
    if (!CollectPassiveEffects(Projection,ELDDemoEffectOp::HeavyMallet,Mallets,Error)) { return false; }
    if (Mallets.IsEmpty()) { return true; }
    int64 RatioBp=0, CapBp=0;
    for (const FLDPassiveEffectRef& Ref : Mallets)
    {
        RatioBp+=Ref.Effect.RatioBp;
        CapBp=FMath::Max(CapBp,Ref.Effect.MultiplierBp);
        OutWallStunMs=FMath::Max(OutWallStunMs,Ref.Effect.ExtraDurationMs);
    }
    int64 ShareBp=10000;
    if (!MalletHandsShareBp(Projection,ShareBp,Error)) { return false; }
    OutBonusBp=LDCombatSourceRules::MalletBonusBp(LDCombatCardsDetail::UncappedAttackSpeed(Projection),
        LDCombatCardsDetail::Cm(Mallets[0].Effect.ExtraDistanceCm),RatioBp,CapBp,ShareBp);
    OutKey=Mallets[0].Key;
    return true;
}

int32 ALDCombatDirector::ChaseStacksOn(const FLDBodyCombatState& Holder, const FLDBodyCombatState& Target, int64 NowMs) const
{
    const bool bOn=Holder.ChaseStacks>0 && !Holder.bPendingDeath && NowMs<=Holder.ChaseUntilMs
        && Holder.ChaseTarget==FLDCombatBodyRef{Target.Victim,Target.Identity};
    return bOn ? Holder.ChaseStacks : 0;
}

bool ALDCombatDirector::ChaseSlowOn(const FLDBodyCombatState& Target, int64 NowMs, int64& OutBp, FString& Error) const
{
    OutBp=0;
    for (const TPair<TWeakObjectPtr<ALDCharacter>,FLDBodyCombatState>& Pair : Bodies)
    {
        const FLDBodyCombatState& Holder=Pair.Value;
        const int32 Stacks=&Holder!=&Target ? ChaseStacksOn(Holder,Target,NowMs) : 0;
        if (Stacks<=0) { continue; }
        FChaseTerms Chase;
        if (!ChaseTermsOf(Holder.AttributeProjection,Chase,Error)) { return false; }
        // The projection keeps STAT.MoveSpeed.Min under any slow; a chase slows at most LDCombatSourceRules::ChaseSlowCapBp
        // (2026-12-20 numbers review: the layers once pinned a chased body at the floor).
        OutBp=FMath::Max(OutBp,FMath::Min<int64>(int64(Stacks)*Chase.MoveBp,LDCombatSourceRules::ChaseSlowCapBp));
    }
    return true;
}

bool ALDCombatDirector::ShoveTermsOf(const FLDBodyCombatState& Holder, const FLDCombatSourceRef& Source, FLDCombatShoveTerms& Out,
    FString& Error) const
{
    Out=FLDCombatShoveTerms();
    if (Source.Kind!=ELDCombatSourceKind::Learned) { return true; }
    if (!CardsOn(Holder.AttributeProjection,ELDDemoEffectOp::BulkShove,Source,Out.Shoves,Error)) { return false; }
    Out.bNonAttack=Holder.AttributeProjection.NonAttackActives.Contains(Source.DefinitionId);
    return true;
}

bool ALDCombatDirector::ShoveOnContact(FLDBodyCombatState& Holder, const FLDCombatShoveTerms& Shove, const FLDCombatSourceRef& Source,
    const FGuid& EffectId, const FLDCombatBodyRef& Target, int64 NowMs, FString& Error)
{
    using namespace LDCombatCardsDetail;
    const TArray<FLDPassiveEffectRef>& Shoves=Shove.Shoves;
    if (Shoves.IsEmpty()) { return true; }
    ALDCharacter* TargetActor=nullptr;
    FLDBodyCombatState* Struck=FindBody(Target,&TargetActor);
    ALDCharacter* HolderActor=ActorOf(Holder);
    if (!Struck || !TargetActor || !HolderActor || Struck==&Holder || Struck->bPendingDeath) { return true; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("A shove requires the approved Demo content."); return false; }
    // Further by every hp_step of max HP the holder has over the struck body; copies add.
    const int64 OverP2=FMath::Max<int64>(Holder.Resources.MaxHpP2-Struck->Resources.MaxHpP2,0);
    double ShoveCm=0;
    int64 HpBp=0;
    for (const FLDPassiveEffectRef& Ref : Shoves)
    {
        const int64 Steps=Ref.Effect.LimitP2>0 ? OverP2/Ref.Effect.LimitP2 : 0;
        ShoveCm+=Cm(Ref.Effect.DistanceCm)+double(Steps)*Cm(Ref.Effect.ExtraDistanceCm);
        HpBp+=Ref.Effect.MaxHPRatioBp;
    }
    // The release's push modifiers push it as much farther.
    if (ShoveCm>0) { ShoveCm=ShoveCm*double(FMath::Max<int64>(Shove.PushScaleBp,0))/10000.+FMath::Max(Shove.PushAddCm,0.); }
    const FLDCombatBodyRef HolderRef{Holder.Victim,Holder.Identity};
    if (ShoveCm>0)
    {
        FVector Way=(FootOf(*TargetActor)-FootOf(*HolderActor)).GetSafeNormal2D();
        if (Way.IsNearlyZero()) { Way=HolderActor->GetActorForwardVector().GetSafeNormal2D(); }
        const FLDCombatHit Push=RoutePush(nullptr,EffectId,Target,HolderRef,
            Holder.Victim.Kind==ELDVictimKind::Contender ? Holder.Victim.EntityId : FGuid(),Source,ShoveCm,Content->Get().Parameters.Elements.PushMs);
        if (!ForcedPush(*TargetActor,*Struck,Push,Way,false,NowMs,Error)) { return false; }
    }
    // A 非攻击 skill deals no damage, the shove's share included.
    const int64 BonusP2=BonusMaxHpP2Of(Holder);
    if (!Shove.bNonAttack && BonusP2>0 && HpBp>0)
    {
        FLDCombatHit Hit=MakeHit(Holder,Shoves[0].Source,Target,EffectId);
        Hit.BaseP2=Share(BonusP2,HpBp);
        Hit.bAddedDamage=true;
        PendingHits.Add(MoveTemp(Hit));
    }
    LedgerCardTriggered(Holder,Shoves[0].Key);
    return true;
}

bool ALDCombatDirector::EndChase(FLDBodyCombatState& Holder, int64 NowMs, FString& Error)
{
    const FLDCombatBodyRef Was=Holder.ChaseTarget;
    Holder.ChaseTarget=FLDCombatBodyRef();
    Holder.ChaseStacks=0;
    Holder.ChaseUntilMs=0;
    if (!RefreshTemporary(Holder,ActorOf(Holder),NowMs,Error)) { return false; }
    ALDCharacter* WasActor=nullptr;
    if (FLDBodyCombatState* Chased=FindBody(Was,&WasActor); Chased && !Chased->bPendingDeath)
    {
        if (!RefreshTemporary(*Chased,WasActor,NowMs,Error)) { return false; }
    }
    return true;
}

bool ALDCombatDirector::AdvanceCards(int64 NowMs, FString& Error)
{
    if (!SettleMends(NowMs,Error)) { return false; }
    for (auto& Pair : Bodies)
    {
        FLDBodyCombatState& Body=Pair.Value;
        ALDCharacter* Actor=Pair.Key.Get();
        if (!Actor || Body.bPendingDeath) { continue; }
        const FLDCombatBodyRef SelfRef{Body.Victim,Body.Identity};
        // A12: the focus stacks stay while their target stands within the card's radius; past it, the window ends them.
        if (Body.FocusHits>0 && NowMs<=Body.FocusUntilMs)
        {
            TArray<FLDPassiveEffectRef> Focus;
            if (!CollectPassiveEffects(Body.AttributeProjection,ELDDemoEffectOp::FocusAttackSpeed,Focus,Error)) { return false; }
            double RadiusCm=0;
            int64 GraceMs=0;
            for (const FLDPassiveEffectRef& Ref : Focus) { RadiusCm=FMath::Max(RadiusCm,LDCombatCardsDetail::Cm(Ref.Effect.RadiusCm)); GraceMs=FMath::Max(GraceMs,Ref.Effect.DurationMs); }
            ALDCharacter* FocusActor=nullptr;
            const FLDBodyCombatState* Focused=RadiusCm>0 ? FindBody(Body.FocusTarget,&FocusActor) : nullptr;
            if (Focused && FocusActor && !Focused->bPendingDeath && FVector::Dist2D(FootOf(*Actor),FootOf(*FocusActor))<=RadiusCm
                && !LDMatchLifecycle::AddDurationMs(NowMs,GraceMs,Body.FocusUntilMs,Error)) { return false; }
        }
        if (Body.FocusHits>0 && NowMs>Body.FocusUntilMs)
        {
            {
                Body.FocusHits=0;
                Body.FocusTarget=FLDCombatBodyRef();
                if (!RefreshTemporary(Body,Actor,NowMs,Error)) { return false; }
            }
        }
        // chase_steal: the layers stay while their target stands within the radius; past it the grace ends them, as does the
        // target's death or the holder losing its last copy.
        if (Body.ChaseStacks>0)
        {
            FChaseTerms Chase;
            if (!ChaseTermsOf(Body.AttributeProjection,Chase,Error)) { return false; }
            ALDCharacter* ChasedActor=nullptr;
            const FLDBodyCombatState* Chased=FindBody(Body.ChaseTarget,&ChasedActor);
            if (Chase.MaxStacks<=0 || !Chased || !ChasedActor || Chased->bPendingDeath)
            {
                if (!EndChase(Body,NowMs,Error)) { return false; }
            }
            else if (FVector::Dist2D(FootOf(*Actor),FootOf(*ChasedActor))<=Chase.RadiusCm)
            {
                if (!LDMatchLifecycle::AddDurationMs(NowMs,Chase.GraceMs,Body.ChaseUntilMs,Error)) { return false; }
            }
            else if (NowMs>Body.ChaseUntilMs && !EndChase(Body,NowMs,Error)) { return false; }
        }
        // A watched push (a branch wall stun, the final bowling): its first real block answers once.
        if (Body.PendingImpact.IsSet())
        {
            auto* Movement=Cast<ULDCharacterMovementComponent>(Actor->GetCharacterMovement());
            TOptional<ULDCharacterMovementComponent::FKnockbackBlock> Block;
            if (Movement) { Block=Movement->TakeKnockbackBlock(); }
            const FLDCombatKnockbackImpact Impact=Body.PendingImpact.GetValue();
            const bool bEnded=Block.IsSet() || NowMs>=Impact.EndMs || !Movement;
            if (bEnded)
            {
                if (Body.JuggleLateWindowMs>0 && Body.JuggleHolder.IsValid() && Body.JuggleSerial==Body.KnockbackSerial)
                {
                    if (Block || !Movement || !Movement->CanFinishKnockback())
                    { Body.JuggleHolder.Invalidate(); }
                    else { Body.bJuggleLanded=true; }
                }
                Body.PendingImpact.Reset();
                if (Movement) { Movement->StopKnockbackWatch(); }
            }
            // Rule 1: how far the body has flown in this push (earlier legs included).
            const double LeftShare=FMath::Clamp(double(Impact.EndMs-NowMs)/double(FMath::Max<int64>(Impact.EndMs-Impact.StartMs,1)),0.,1.);
            const double FlownCm=Impact.PriorFlownCm+Impact.PushCm*(1.-LeftShare);
            // P4-D: a breakable prop on the push's path (LDCombatEnvironment.cpp): a fragile one shatters and the push flies on
            // (no wall answers), a sturdy one loses a hit and stays the wall below.
            bool bThroughProp=false;
            if (Block.IsSet() && !Block->bBody && !PushIntoProp(Body,*Actor,Impact,Block->Blocker.Get(),Block->Direction,Block->RemainingCm,
                NowMs,bThroughProp,Error)) { return false; }
            // projectile_return: the push is over (a wall rebound hands its flight on and returns at its own end).
            if (bEnded && Movement && Impact.Push && Impact.Push->bKnockbackReturn && !bThroughProp
                && !(Block.IsSet() && !Block->bBody && Impact.Push->KnockbackRebounds>0)
                && !ReturnPush(Body,*Actor,*Impact.Push,FlownCm,NowMs,Error)) { return false; }
            if (Block.IsSet() && !bThroughProp)
            {
                const ALDCharacter* Blocker=Cast<ALDCharacter>(Block->Blocker.Get());
                // push_crash: a body knocked into its pusher's own bag crashes as into a wall and sets the bag off.
                if (!Block->bBody && Impact.Push && Impact.Push->KnockbackBodyStunMs>0 && Block->Blocker.IsValid())
                {
                    for (FLDCombatBag& Bag : Bags)
                    {
                        if (Bag.Blocker!=Block->Blocker || Bag.HpP2<=0 || Bag.bEscort || Bag.HalfLengthCm>0
                            || Bag.Payload.SourceEntity!=Impact.Holder.Victim.EntityId) { continue; }
                        Bag.HpP2=0;
                        UE_LOG(LogLDCombat,Log,TEXT("LD_BAG_CRASH_SETOFF t=%lld owner=%s body=%s"),NowMs,*LDLog::Id(Bag.Payload.SourceEntity),
                            *LDLog::Id(Body.Victim.EntityId));
                    }
                }
                const FLDCombatBag* WallBag=Block->bBody ? nullptr : Bags.FindByPredicate([&Block](const FLDCombatBag& Bag)
                    { return Bag.HpP2>0 && Bag.Blocker.IsValid() && Bag.Blocker==Block->Blocker; });
                if (Impact.bLibrary && !AnswerPushBlock(Body,*Actor,Impact,Block->bBody,Blocker,NowMs,Error,WallBag,Block->RemainingCm)) { return false; }
                if (Impact.bLibrary && !QueueFlightCrash(Impact,SelfRef,FlownCm,Error)) { return false; }
                // stat_scale impact_damage: a wall or a body that stops the push hurts the pushed body once.
                if (Impact.ImpactP2>0)
                {
                    FLDCombatHit Crash;
                    Crash.HitId=FGuid::NewGuid();
                    Crash.EffectId=Impact.EffectId;
                    Crash.Target=SelfRef;
                    Crash.SourceBody=Impact.Holder;
                    Crash.SourceEntity=Impact.Holder.Victim.EntityId;
                    Crash.CreditOwner=Impact.CreditOwner;
                    Crash.Source=Impact.PushSource;
                    Crash.HitClass=ELDCombatHitClass::Ability;
                    Crash.BaseP2=Impact.ImpactP2;
                    Crash.bAddedDamage=true;
                    // A projectile_flight_amp on the pushing skill counts the body's flight (HitFactors).
                    Crash.FlightDistanceCm=FlownCm;
                    PendingHits.Add(MoveTemp(Crash));
                }
                // Phase 2C 重推钉墙壁咚 (LDCombatSourceRules::WallImpactOutcome): a push a wall stops with enough of it left pins
                // the body (its push window held longer, not a Stun) and hurts it, or with an upgrade stuns it outright.
                bool bPinned=false;
                if (!Block->bBody && !PinOnWall(Body,*Actor,Impact,Block->RemainingCm,Block->Surface,NowMs,Error,&bPinned)) { return false; }
                // Presentation: the slam (or a light bump below the pin) or the body crash at the contact point, with what the
                // push had left; the pusher's player is told it pushed.
                const double LeftCm=FMath::Max(0.,Block->RemainingCm);
                UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_PUSH_BLOCK t=%lld body=%s by=%s kind=%s at=%s left_cm=%.0f pinned=%d"),NowMs,
                    *LDLog::Id(Body.Victim.EntityId),*LDLog::Id(Impact.Holder.Victim.EntityId),Block->bBody ? TEXT("body") : TEXT("wall"),
                    *Block->Contact.ToCompactString(),LeftCm,bPinned ? 1 : 0);
                if (ALDGameMode* FxMode=Core())
                {
                    const uint8 Strength=uint8(FMath::Clamp(FMath::RoundToInt(LeftCm/4.),1,255));
                    const ELDMechanicFx Kind=Block->bBody ? ELDMechanicFx::BodyCrash : bPinned ? ELDMechanicFx::WallSlam : ELDMechanicFx::WallBump;
                    FxMode->ShowBodyMechanicFx(SelfRef,*Actor,Kind,Block->Contact,Block->Direction,Block->bBody ? 0 : uint8(Block->Surface),Strength,
                        Impact.Holder.Victim.EntityId);
                }
            }
        }
    }
    return true;
}

bool ALDCombatDirector::PinOnWall(FLDBodyCombatState& Body, const ALDCharacter& Actor, const FLDCombatKnockbackImpact& Impact,
    double RemainingCm, ELDWallSurface Surface, int64 NowMs, FString& Error, bool* bOutPinned)
{
    if (bOutPinned) { *bOutPinned=false; }
    const FLDDemoContentSnapshot* Content=Catalog();
    if (!Content) { Error=TEXT("A wall pin requires the approved Demo content."); return false; }
    // A body's own move never pins it; a pull only through a wall stun its card promises (漩涡: the pulled body flung on into a
    // wall is stunned), never the plain pin.
    const bool bOwnMove=Impact.Holder.Victim.EntityId.IsValid() && Impact.Holder.Victim.EntityId==Body.Victim.EntityId;
    if (bOwnMove || (Impact.Push && Impact.Push->bKnockbackPull && Impact.WallStunMs<=0)) { return true; }
    const FLDDemoGrammarParameters& Grammar=Content->Get().Parameters.Grammar;
    const LDCombatSourceRules::FLDWallImpactOutcome Outcome=LDCombatSourceRules::WallImpactOutcome(Grammar,RemainingCm,Impact.WallStunMs);
    if (!Outcome.bPinned) { return true; }
    if (bOutPinned) { *bOutPinned=true; }
    const FLDCombatBodyRef SelfRef{Body.Victim,Body.Identity};
    const FLDBodyCombatState* Holder=FindBody(Impact.Holder);
    const bool bHolder=Holder && !Holder->bPendingDeath;
    // The impact: PinImpact plus the pusher's AD share (a sourceless push only pins).
    if (bHolder)
    {
        FLDCombatHit Crash;
        Crash.HitId=FGuid::NewGuid();
        Crash.EffectId=Impact.EffectId;
        Crash.Target=SelfRef;
        Crash.SourceBody=Impact.Holder;
        Crash.SourceEntity=Impact.Holder.Victim.EntityId;
        Crash.CreditOwner=Impact.CreditOwner;
        Crash.Source=Impact.PushSource;
        Crash.HitClass=ELDCombatHitClass::Ability;
        Crash.BaseP2=LDCombatSourceRules::PinImpactP2(Grammar,Impact.HolderADP2);
        Crash.bAddedDamage=true;
        if (Crash.BaseP2>0) { PendingHits.Add(MoveTemp(Crash)); }
    }
    if (Outcome.StunMs>0)
    {
        // The upgrade (拿你当球踢, 王牌·E, the reworked 千斤重锤): a true Stun through the control path.
        FLDCombatHit Stun;
        Stun.HitId=FGuid::NewGuid();
        Stun.EffectId=Impact.EffectId;
        Stun.Target=SelfRef;
        Stun.SourceBody=Impact.Holder;
        Stun.SourceEntity=Impact.Holder.Victim.EntityId;
        Stun.CreditOwner=Impact.CreditOwner;
        Stun.Source=Impact.PushSource;
        Stun.HitClass=ELDCombatHitClass::Ability;
        Stun.StunDurationMs=Outcome.StunMs;
        PendingHits.Add(MoveTemp(Stun));
    }
    else if (Outcome.PinMs>0 && !(Proto.bAgency && NowMs<Body.Agency.GuardUntilMs))
    {
        // The pin holds the push's own window (a knockback row: every voluntary action and move stays blocked) PinMs longer.
        // It never commits a control: no Stun, no diminishing returns or budget, no broken spray or delivery read.
        int64 UntilMs=0;
        if (!LDMatchLifecycle::AddDurationMs(NowMs,Outcome.PinMs,UntilMs,Error)) { return false; }
        if (FLDCombatRoot* Row=Body.Knockbacks.FindByPredicate([&Impact](const FLDCombatRoot& Each) { return Each.EffectId==Impact.EffectId; }))
        { Row->ExpiresAtMs=FMath::Max(Row->ExpiresAtMs,UntilMs); }
        else
        {
            FLDCombatRoot& Added=Body.Knockbacks.AddDefaulted_GetRef();
            Added.EffectId=Impact.EffectId;
            Added.SourceEntity=Impact.Holder.Victim.EntityId;
            Added.ExpiresAtMs=UntilMs;
        }
        Body.PinnedUntilMs=FMath::Max(Body.PinnedUntilMs,UntilMs);
        ++Body.StateRevision;
        MarkViewChanged(Body.Victim.EntityId);
        // The death recap's control log (ST-03) keeps the held time too: a knockback from the pusher for the pin's PinMs. It
        // only records what the victim lived through; the pin stays outside the control chain and budget.
        FLDControlApplication Held;
        Held.Kind=ELDControlKind::Knockback;
        Held.EffectId=Impact.EffectId;
        Held.SourceEntity=Impact.Holder.Victim.EntityId;
        Held.SourceBody=Impact.Holder;
        Held.CreditOwner=Impact.CreditOwner;
        Held.DurationMs=Outcome.PinMs;
        Held.Source=Impact.PushSource;
        RecapControlCommitted(Body,Held,Outcome.PinMs,NowMs);
    }
    // The old body-centre pin effect only under ld.Feel.Legacy; the slam at the contact point is sent by AdvanceCards.
    if (ALDGameMode* GameMode=Core(); GameMode && LDMechanicFeel::Legacy())
    {
        const ELDObservedBodyHitFx Fx=Surface==ELDWallSurface::Rail ? ELDObservedBodyHitFx::WallPinRail
            : Surface==ELDWallSurface::Creation ? ELDObservedBodyHitFx::WallPinCreation : ELDObservedBodyHitFx::WallPinConcrete;
        GameMode->ShowBodyHitFx(SelfRef,Actor,Fx);
    }
    UE_LOG(LogLDCombat,Log,TEXT("LD_COMBAT_WALL_PIN t=%lld target=%s left_cm=%.0f pin_ms=%lld stun_ms=%lld surface=%u"),NowMs,
        *LDLog::Id(Body.Victim.EntityId),RemainingCm,Outcome.PinMs,Outcome.StunMs,uint32(Surface));
    return true;
}

int64 ALDCombatDirector::NextCardsDueMs(int64 NowMs) const
{
    int64 Due=MAX_int64;
    const auto Consider=[&Due,NowMs](int64 At) { if (At>NowMs && At<Due) { Due=At; } };
    for (const auto& Pair : Bodies)
    {
        const FLDBodyCombatState& Body=Pair.Value;
        if (Body.bPendingDeath) { continue; }
        if (Body.PendingImpact.IsSet()) { Consider(Body.PendingImpact->EndMs); }
        if (Body.FocusHits>0) { Consider(Body.FocusUntilMs+1); }
        if (Body.LastStandUntilMs>NowMs) { Consider(Body.LastStandUntilMs); }
        // Phase 2E 回春: the rest of a mend that waits out its window.
        if (Body.MendRestP2>0) { Consider(Body.MendUntilMs); }
    }
    for (const FLDCombatAutoRecast& Repeat : AutoRecasts) { Consider(Repeat.DueMs); }
    return Due;
}
