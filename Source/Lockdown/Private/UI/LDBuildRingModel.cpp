#include "UI/LDBuildRingModel.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDSkillCraft.h"
#include "Development/LDProgressionRules.h"
#include "UI/LDTerms.h"
#include "UI/LDWorkshopModel.h"

namespace
{
// Where a plain click installs a card (LDProgression::DefaultCardTarget): the host index; INDEX_NONE when no place takes it
// now. Click routing only, never drawn.
int32 RingTarget(const FLDDemoContentDefinitions& Content,const FLDGrowthBuild& Build,const FLDProgressionView& Progression,FName Definition,
    bool* SuggestedFits=nullptr)
{
    FLDCardTarget Target;
    if(!LDProgression::DefaultCardTarget(Content,Build,Definition,Target)){return INDEX_NONE;}
    if(SuggestedFits){*SuggestedFits=LDProgression::CheckInstall(Content,Build,Definition,Target).Fit==LDProgression::EInstallFit::Fits;}
    if(Target.Kind==ELDCardTargetKind::Body){return int32(LDHUD::EStorageColumn::Body);}
    if(Target.Kind!=ELDCardTargetKind::Skill){return INDEX_NONE;}
    for(const FLDActiveSlotView& Active:Progression.Actives)
    {
        if(Active.DefinitionId==Target.Active&&Active.Slot<3){return int32(Active.Slot)+1;}
    }
    return INDEX_NONE;
}
// P4-C Build Pin C1: the host the local pin gives Definition (its pinned Q/W/E row or the body) when that place takes it now
// (CheckInstall with the default place's element), else INDEX_NONE. A dash pin keeps the default place.
int32 RingPinned(const FLDDemoContentDefinitions& Content,const FLDGrowthBuild& Build,const FLDProgressionView& Progression,FName Definition,
    const FLDBuildPin* Pin)
{
    const FLDBuildPinCard* Pinned=Pin?Pin->Find(Definition):nullptr;
    if(!Pinned){return INDEX_NONE;}
    FLDCardTarget Target;
    if(Pinned->Slot==LDBuildPin::BodySlot){Target.Kind=ELDCardTargetKind::Body;}
    else if(Pinned->Slot<LDBuildPin::DashSlot)
    {
        const uint8 PinnedSlot=Pinned->Slot;
        const FLDActiveSlotView* Active=Progression.Actives.FindByPredicate([PinnedSlot](const FLDActiveSlotView& Each){return Each.Slot==PinnedSlot;});
        if(!Active||Active->DefinitionId.IsNone()){return INDEX_NONE;}
        Target.Kind=ELDCardTargetKind::Skill;Target.Active=Active->DefinitionId;
    }
    else{return INDEX_NONE;}
    FLDCardTarget Default;
    if(LDProgression::DefaultCardTarget(Content,Build,Definition,Default)){Target.Element=Default.Element;}
    return LDProgression::CheckInstall(Content,Build,Definition,Target).Fit==LDProgression::EInstallFit::Fits
        ?LDBuildPin::HostOfSlot(Pinned->Slot):INDEX_NONE;
}
LDBuildRing::FCard RingCard(const FLDDemoContentDefinitions* Content,const LDHUD::FCardStats& Stats,FName Key,const TArray<FName>& Keys,int32 Copies)
{
    LDBuildRing::FCard Card;
    Card.Key=Key;Card.Keys=Keys;Card.Copies=FMath::Max(1,Copies);
    Card.Definition=LDHUD::CardDefinition(Key);
    const LDHUD::FCardFaceView Face=LDHUD::CardFace(Card.Definition,Content,Stats);
    Card.Form=Face.Form;Card.Name=Face.Name;Card.IconId=Face.IconId;Card.Text=Face.SentencePlain;
    const FLDDemoCardDefinition* Definition=LDHUD::CardDefinitionOf(Content,Card.Definition);
    Card.Group=Definition&&Definition->Type==ELDCardType::Element?LDBuildRing::ECardGroup::Element
        :Card.Form==ELDCardForm::Body?LDBuildRing::ECardGroup::Body:LDBuildRing::ECardGroup::Build;
    return Card;
}
}

FString LDBuildRing::GroupTitle(ECardGroup Group)
{
    switch(Group)
    {
    case ECardGroup::Element: return TEXT("元素牌");
    case ECardGroup::Build: return TEXT("构筑牌");
    default: return TEXT("被动牌");
    }
}
FString LDBuildRing::ArtPackage(const FString& Id)
{
    for(const FArt& Entry:Art){if(Id==Entry.Id){return Entry.Package;}}
    return FString();
}
LDBuildRing::FScale LDBuildRing::ScaleFor(float PixelHeight,float TextScale)
{
    FScale Out;
    Out.Layout=FMath::Max(.01f,PixelHeight/1080.f);
    Out.Text=FMath::Max(Out.Layout,2.f/3.f)*FMath::Clamp(TextScale,.5f,2.f);
    return Out;
}
TArray<FIntPoint> LDBuildRing::StatAttributes(const FLDDemoContentDefinitions* Content)
{
    TArray<FIntPoint> Out;
    if(!Content){return Out;}
    const TArray<const FLDDemoStatDefinition*> Stats=Content->StatsInDesignOrder();
    for(int32 Index=0;Index<Stats.Num();++Index)
    {
        for(const FLDDemoStatBonus& Bonus:Stats[Index]->PerPoint)
        {
            const uint8 Attribute=uint8(LDAttributeProjection::BonusAttribute(Bonus.Stat));
            if(Attribute<uint8(ELDProjectedAttribute::Count)&&!Out.ContainsByPredicate([Attribute](const FIntPoint& Row){return Row.Y==Attribute;}))
            {Out.Add(FIntPoint(Index,Attribute));}
        }
    }
    return Out;
}
FString LDBuildRing::FormPlace(ELDCardForm Form)
{
    switch(Form)
    {
    case ELDCardForm::Skill: return TEXT("装在技能上");
    case ELDCardForm::Build: return TEXT("装在白板技能上");
    case ELDCardForm::Dash: return TEXT("装在冲刺上");
    default: return TEXT("装在本体上");
    }
}
FString LDBuildRing::BatchSource(const FLDCardOfferView& Offer)
{
    switch(Offer.Source)
    {
    case ELDCardOfferSource::LevelUp: case ELDCardOfferSource::BuildCard: case ELDCardOfferSource::ElementCard:
        return Offer.Level>0?FString::Printf(TEXT("Lv%d"),int32(Offer.Level)):FString(TEXT("升级"));
    case ELDCardOfferSource::Opening: case ELDCardOfferSource::BrawlFamily: return TEXT("开局");
    case ELDCardOfferSource::Rest: case ELDCardOfferSource::RestMechanism: return TEXT("休息");
    case ELDCardOfferSource::PvPKill: case ELDCardOfferSource::Bounty: case ELDCardOfferSource::LeaderBounty: return TEXT("击杀");
    case ELDCardOfferSource::BossKill: case ELDCardOfferSource::BossBuildCard: return TEXT("Boss");
    case ELDCardOfferSource::Locker: return LDTerms::Locker;
    case ELDCardOfferSource::Peddler: return LDTerms::Peddler;
    case ELDCardOfferSource::Arena: case ELDCardOfferSource::Brawl: case ELDCardOfferSource::BrawlLoser: return TEXT("擂台");
    case ELDCardOfferSource::MiniFlag: return TEXT("小旗");
    default: return TEXT("野外");
    }
}
FString LDBuildRing::BatchKind(ELDCardOfferSource Source)
{
    switch(Source)
    {
    case ELDCardOfferSource::BuildCard: case ELDCardOfferSource::BossBuildCard: case ELDCardOfferSource::ElementCard:
    case ELDCardOfferSource::Rest: case ELDCardOfferSource::RestMechanism: return TEXT("构筑牌");
    case ELDCardOfferSource::BrawlFamily: return TEXT("打法族");
    default: return TEXT("牌");
    }
}

FString LDBuildRing::MomentumBudgetHint(const FView& View, int64 MaxP2)
{
    if(MaxP2<=0){return FString();}
    FString Keys;
    int64 TotalP2=0;
    for(const FHost& Host:View.Hosts)
    {
        if(Host.Column==LDHUD::EStorageColumn::Body||Host.bLocked||Host.bEmpty||Host.Active.IsNone()||Host.CostP2<=0||Host.bHealthCost){continue;}
        TotalP2+=Host.CostP2;
        Keys+=(Keys.IsEmpty()?TEXT(""):TEXT(" "))+Host.Key;
    }
    if(TotalP2<=MaxP2){return FString();}
    const FName Brains(*LDMilestones::StatIdOf(ELDMilestoneStat::Brains));
    const FStat* Stat=View.Stats.FindByPredicate([Brains](const FStat& Each){return Each.Id==Brains;});
    const bool bInstallment=Stat&&Stat->Tier>=2;
    return FString::Printf(TEXT("%s 劲耗合计 %lld ＞ 劲条 %lld · %s"),*Keys,(TotalP2+50)/100,(MaxP2+50)/100,
        bInstallment?TEXT("连放会分期，多出冷却"):TEXT("连放要等回劲"));
}

LDBuildRing::FView LDBuildRing::Build(const FInputs& In)
{
    FView View;
    const FLDProgressionView* Progression=In.Progression;
    const FLDDemoContentDefinitions* Content=In.Content;
    if(!Progression||!Progression->bValid||!In.Storage||!Content){return View;}
    View.bValid=true;
    // PV-04: every figure on the build page reads the permanent stats; temporary terms belong to the fight.
    const LDHUD::FCardStats& Lasting=In.Lasting?*In.Lasting:In.Stats;
    const LDHUD::FStorageView& Storage=*In.Storage;
    const FLDGrowthBuild Build=LDProgression::BuildFromView(*Content,*Progression);
    View.Level=Progression->Level;
    View.Installed=Storage.Installed;
    View.Capacity=Storage.Capacity;
    View.Unspent=In.Unspent;
    for(int32 Tier=1;Tier<=LDMilestones::TopTier;++Tier)
    {
        View.TierPoints[Tier-1]=int32(LDMilestones::Threshold(Content->Parameters.Milestone,Tier));
    }
    const LDMilestones::FStatPoints Own=LDHUD::OwnMilestonePoints(*Progression,*Content);
    View.Fresh=Storage.Fresh;
    View.Rerolls=Progression->CardRerolls;
    View.SkipPoints=Content->Parameters.Cards.SkipPoints;

    // The rows, each with its installed cards in serial order; each crafted skill's build cards are collected once.
    TArray<LDHUD::FInstalledBuild> HostBuilds;
    HostBuilds.SetNum(LDHUD::StorageColumnCount);
    for(int32 Index=0;Index<LDHUD::StorageColumnCount;++Index)
    {
        FHost& Host=View.Hosts.AddDefaulted_GetRef();
        Host.Column=static_cast<LDHUD::EStorageColumn>(Index);
        const LDHUD::FStorageColumnView* Column=Storage.Columns.IsValidIndex(Index)?&Storage.Columns[Index]:nullptr;
        Host.Active=Column?Column->Active:NAME_None;
        if(Index>=1&&Index<=3)
        {
            const uint8 Slot=uint8(Index-1);
            Host.Key=In.Keys.Of(Slot);
            Host.Form=ELDCardForm::Skill;
            // Every open slot holds a delivery (LDProgression::OpenSlots), so an empty one waits for the rest that opens it.
            if(Host.Active.IsNone()){Host.bLocked=true;Host.UnlockRest=Slot;}
            // The slot a rest opens (R1 W, R2 E; R0 Q) is new through that rest.
            Host.bFresh=!Host.Active.IsNone()&&In.RestIndex==int32(Slot);
        }
        else if(Host.Column==LDHUD::EStorageColumn::Dash){Host.Key=In.DashKey.IsEmpty()?FString(TEXT("D")):In.DashKey;Host.Form=ELDCardForm::Dash;}
        const LDWorkshop::FColumnHead Head=LDWorkshop::ColumnHead(Host.Column,Host.Active,FString(),Content);
        Host.Name=Head.Name;Host.IconId=Head.IconId;Host.bEmpty=Head.bEmpty;
        if(const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Host.Active))
        {
            // A crafted skill: its name, its delivery's icon and the numbers it casts with now.
            const LDHUD::FInstalledBuild& Installed=HostBuilds[Index]=LDHUD::InstalledBuild(*Progression,Host.Active,Content);
            const TArray<FName>& Held=Installed.Cards;
            const TArray<ELDDemoElement>& HeldElements=Installed.Elements;
            Host.Name=LDHUD::CraftedName(*Content,*Crafted,Held,HeldElements);
            Host.Mode=Crafted->Target.Mode;
            const LDHUD::FComposedIcon Composed=LDHUD::ComposedIcon(Content,Progression,Host.Active);
            if(!Composed.BaseIconId.IsEmpty()){Host.IconId=Composed.BaseIconId;}
            Host.bNonAttack=LDHUD::IsNonAttack(*Progression,Host.Active);
            const LDHUD::FCraftDescription Craft=LDHUD::CraftDescription(*Content,*Crafted,Lasting,Held,Host.bNonAttack,HeldElements);
            Host.Behavior=LDHUD::CraftBehavior(*Content,*Crafted,Lasting,Held,Host.bNonAttack,HeldElements);
            Host.CostP2=Craft.Numbers.MomentumCostP2;Host.bHealthCost=Craft.Numbers.bHealthCost;Host.CooldownMs=Craft.Numbers.CooldownMs;Host.WindupMs=Craft.Numbers.WindupMs;
            // The component copies of the recipes the cards complete pay no craft_cost momentum (LDSkillCraft::CardWaivers).
            TArray<bool> Waived;
            LDSkillCraft::CardWaivers(Content->Recipes,Host.Mode,Installed.Definitions,HeldElements,Waived);
            int64 CostP2=0;
            Host.bCastable=LDSkillCraft::Castable(Crafted->Values,Installed.Definitions,Content->Parameters.Momentum.MaxP2,CostP2,
                Host.bNonAttack?Content->Parameters.NonAttack.CostBp:10000,nullptr,Waived);
        }
        if(!Column){continue;}
        for(const LDHUD::FEquippedView& Entry:Column->Entries){Host.Cards.Add_GetRef(RingCard(Content,Lasting,Entry.Card,Entry.Keys,Entry.Copies)).Element=Entry.Note;}
        // A skill row lists its element cards first; the page draws a rule before the other build cards.
        Host.Cards.StableSort([](const FCard& A,const FCard& B){return A.Group==ECardGroup::Element&&B.Group!=ECardGroup::Element;});
        // The recipes these faces complete, and which copies they free of their craft cost.
        TArray<LDRecipeView::FFace> Faces;
        for(const FCard& Card:Host.Cards){Faces.Add({Card.Definition,Card.Element});}
        if(Host.Column==LDHUD::EStorageColumn::Body){Host.Recipes=LDRecipeView::OnBody(*Content,*Progression,Faces);}
        else if(LDHUD::CraftedAbility(Content,Host.Active))
        {
            const LDHUD::FInstalledBuild& Installed=HostBuilds[Index];
            Host.Recipes=LDRecipeView::OnSkill(*Content,Host.Mode,Installed.Cards,Installed.Elements,Faces);
            const TArray<int32> Waived=LDRecipeView::Waived(*Content,Host.Mode,Installed.Cards,Installed.Elements,Faces);
            for(int32 Face=0;Face<Waived.Num();++Face){Host.Cards[Face].Waived=Waived[Face];}
        }
    }
    // The recipes a card would complete on the rows that could take it (a full build still says so: a replace makes the room).
    // Own: the row it leaves; Chosen: the element its copy already holds.
    const auto JoinsOf=[&](FName Id,int32 Own,ELDDemoElement Chosen)
    {
        TArray<LDRecipeView::FJoin> Out;
        const FLDDemoCardDefinition* Definition=LDHUD::CardDefinitionOf(Content,Id);
        if(In.bSkipBatchPreview||!Definition){return Out;}
        const auto FacesOf=[&View](int32 Index)
        {
            TArray<LDRecipeView::FFace> Faces;
            for(const FCard& Card:View.Hosts[Index].Cards){Faces.Add({Card.Definition,Card.Element});}
            return Faces;
        };
        if(Definition->Form==ELDCardForm::Body)
        {
            if(Own!=0){Out=LDRecipeView::JoinBody(*Content,*Progression,FacesOf(0),Id);}
            for(LDRecipeView::FJoin& Each:Out){Each.Host=0;}
            return Out;
        }
        if(Definition->Form!=ELDCardForm::Build){return Out;}
        TArray<ELDDemoElement> Choices(Definition->ChooseElements);
        if(Chosen!=ELDDemoElement::None){Choices.Reset();Choices.Add(Chosen);}
        for(int32 Index=1;Index<=3;++Index)
        {
            const FHost& Host=View.Hosts[Index];
            if(Index==Own||Host.bLocked||!LDHUD::CraftedAbility(Content,Host.Active)){continue;}
            TArray<LDRecipeView::FJoin> Found=LDRecipeView::JoinSkill(*Content,Host.Mode,HostBuilds[Index].Cards,HostBuilds[Index].Elements,
                FacesOf(Index),Id,Choices);
            for(LDRecipeView::FJoin& Each:Found)
            {
                FLDCardTarget Target;
                Target.Kind=ELDCardTargetKind::Skill;Target.Active=Host.Active;
                Target.Element=Choices.IsEmpty()||Choices.Contains(Each.Element)?Each.Element:Choices[0];
                const LDProgression::EInstallFit Fit=LDProgression::CheckInstall(*Content,Build,Id,Target).Fit;
                if(Fit!=LDProgression::EInstallFit::Fits&&!LDProgression::IsRoomShort(Fit)){continue;}
                Each.Host=Index;Out.Add(MoveTemp(Each));
            }
        }
        return Out;
    };
    for(int32 Index=0;Index<View.Hosts.Num();++Index)
    {
        for(FCard& Card:View.Hosts[Index].Cards)
        {
            const FLDCardInstanceView* Copy=Progression->Cards.FindByPredicate([&Card](const FLDCardInstanceView& Each)
                {return Each.DefinitionId==Card.Definition&&Each.Target.Element!=ELDDemoElement::None&&LDHUD::ElementName(Each.Target.Element)==Card.Element;});
            Card.Joins=JoinsOf(Card.Definition,Index,Copy?Copy->Target.Element:ELDDemoElement::None);
        }
    }
    // The library: every stored definition once, by group, the storage's order within each.
    for(const LDHUD::FStoredView& Stored:Storage.Stored)
    {
        FCard Card=RingCard(Content,Lasting,Stored.Card,Stored.Keys,Stored.Copies);
        Card.bFresh=Stored.bFresh;
        Card.TargetHost=RingTarget(*Content,Build,*Progression,Card.Definition);
        if(const int32 Pinned=RingPinned(*Content,Build,*Progression,Card.Definition,In.Pin);Pinned!=INDEX_NONE){Card.TargetHost=Pinned;Card.bPinned=true;}
        Card.Joins=JoinsOf(Card.Definition,INDEX_NONE,ELDDemoElement::None);
        View.Hand.Add(MoveTemp(Card));
    }
    View.Hand.StableSort([](const FCard& A,const FCard& B){return A.Group<B.Group;});
    // The five stats in design order.
    const TArray<const FLDDemoStatDefinition*> Stats=Content->StatsInDesignOrder();
    for(int32 Index=0;Index<Stats.Num();++Index)
    {
        const FName Id(*Stats[Index]->Id);
        const int32 Points=In.Points.IsValidIndex(Index)?In.Points[Index]:LDHUD::StatPointsOf(*Progression,Id);
        const LDHUD::FStatRowView Row=LDHUD::StatRow(*Stats[Index],Points,Content);
        FStat& Stat=View.Stats.AddDefaulted_GetRef();
        Stat.Id=Id;Stat.Name=Row.Name;Stat.IconId=Row.IconId;Stat.Points=Points;
        ELDMilestoneStat Milestone=ELDMilestoneStat::Count;
        if(LDMilestones::StatOf(Stats[Index]->GetNativeId(),Milestone))
        {
            Stat.CardPoints=Own.Of(Milestone)-LDHUD::StatPointsOf(*Progression,Id);
            Stat.Tier=LDMilestones::TierFor(Content->Parameters.Milestone,Points+Stat.CardPoints);
        }
    }
    // Each stat's attributes with the own projection's final values (an attribute the projection lacks is left out).
    if(In.Attributes)
    {
        for(const FIntPoint& Pair:StatAttributes(Content))
        {
            const uint8 Attribute=uint8(Pair.Y);
            const FLDCombatAttributeRowView* Row=In.Attributes->FindByPredicate([Attribute](const FLDCombatAttributeRowView& R){return R.Attribute==Attribute;});
            if(!Row){continue;}
            const LDHUD::FAttributeRowView Shown=LDHUD::AttributeRow(*Row,Content);
            FDerived& Derived=View.Derived.AddDefaulted_GetRef();
            Derived.Attribute=Attribute;Derived.Name=Shown.Name;Derived.Source=Pair.X;
            Derived.Value=Shown.Value;
            if(Attribute==uint8(ELDProjectedAttribute::HPRegen)||Attribute==uint8(ELDProjectedAttribute::MomentumRegen)){Derived.Value+=TEXT("/秒");}
            else if(Attribute==uint8(ELDProjectedAttribute::AttackSpeed)){Derived.Value+=TEXT("/分");}
        }
    }
    // How an offered build card meets the skills it could join (its own preview of each).
    const auto BuildRadar=[](const LDHUD::FCraftPreview& Preview,const FString& Foot)
    {
        FRadar Out;
        const LDHUD::FCraftSlotPreview* Away=nullptr;
        FString Places;
        for(const LDHUD::FCraftSlotPreview& Each:Preview.Slots)
        {
            if(Each.Fit!=LDHUD::ECraftFit::Fits){continue;}
            const FString Place=TEXT("[")+Each.Key+TEXT("]");
            if(!Each.RecipeName.IsEmpty())
            {
                const FString Picks=Each.RecipeElement!=ELDDemoElement::None?TEXT("选")+LDHUD::ElementName(Each.RecipeElement):FString();
                const FString Name=TEXT("【")+Each.RecipeName+TEXT("】");
                Out.Kind=ERadar::Completes;
                Out.Lines={TEXT("★ 装")+Place+Picks+TEXT("配成")+Name,TEXT("★ ")+Place+Picks+TEXT("配成")+Name,TEXT("★ ")+Place+Picks+Name};
                return Out;
            }
            if(!Away&&!Each.NextRecipe.IsEmpty()){Away=&Each;}
            Places+=Place;
        }
        if(Away)
        {
            const FString Place=TEXT("[")+Away->Key+TEXT("]");
            Out.Kind=ERadar::OneAway;
            Out.Lines={TEXT("◆ 装")+Place+TEXT("再配「")+Away->NextCard+TEXT("」→【")+Away->NextRecipe+TEXT("】"),
                TEXT("◆ ")+Place+TEXT("差")+Away->NextCard+TEXT(" → ")+Away->NextRecipe,TEXT("◆ 差")+Away->NextCard+TEXT(" → ")+Away->NextRecipe,
                TEXT("◆ 差")+Away->NextCard};
            return Out;
        }
        if(Places.IsEmpty()){return Out;}
        // That it fits shows on the board (the lit slots); only the card's own foot is worth words.
        Out.Kind=ERadar::Fits;
        if(!Foot.IsEmpty()){Out.Lines={Foot};}
        return Out;
    };
    // The same for a body card: the body recipe it completes or leaves a card short of, else its own foot.
    const auto BodyRadar=[Content,Progression](FName Id,const FString& Foot)
    {
        FRadar Out;
        TArray<FName> Held;TArray<ELDDemoElement> Elements;
        for(const FLDCardInstanceView& Each:Progression->Cards)
        {
            if(Each.Target.Kind==ELDCardTargetKind::Body){Held.Add(Each.DefinitionId);Elements.Add(Each.Target.Element);}
        }
        TArray<const FLDDemoRecipeDefinition*> Was,Then;
        LDSkillCraft::MatchBodyRecipes(Content->Recipes,Held,Elements,Was);
        TArray<FName> With=Held;With.Add(Id);
        Elements.Add(ELDDemoElement::None);
        LDSkillCraft::MatchBodyRecipes(Content->Recipes,With,Elements,Then);
        if(const auto* Now=Then.FindByPredicate([&Was](const FLDDemoRecipeDefinition* Each){return !Was.Contains(Each);}))
        {
            const FString Name=TEXT("【")+LDHUD::ContentName(Content,(*Now)->Id)+TEXT("】");
            Out.Kind=ERadar::Completes;
            Out.Lines={TEXT("★ 装本体配成")+Name,TEXT("★ 配成")+Name,TEXT("★ ")+Name};
            return Out;
        }
        for(const FLDDemoRecipeDefinition& Recipe:Content->Recipes)
        {
            if(!Recipe.bBody||!Recipe.Cards.ContainsByPredicate([Id](const FLDDemoRecipeCard& Row){return Row.Card==Id;})
                ||LDSkillCraft::BodyRecipeMissing(Recipe,With,Elements)!=1){continue;}
            const FLDDemoRecipeCard* Short=Recipe.Cards.FindByPredicate([&With](const FLDDemoRecipeCard& Row)
            {
                int32 Count=0;
                for(const FName Each:With){Count+=Each==Row.Card?1:0;}
                return Count<Row.Copies;
            });
            if(!Short){continue;}
            const FString Missing=LDHUD::ContentName(Content,Short->Card.ToString()),Name=LDHUD::ContentName(Content,Recipe.Id);
            Out.Kind=ERadar::OneAway;
            Out.Lines={TEXT("◆ 再配「")+Missing+TEXT("」→【")+Name+TEXT("】"),TEXT("◆ 差")+Missing+TEXT(" → ")+Name,TEXT("◆ 差")+Missing};
            return Out;
        }
        if(!Foot.IsEmpty()){Out.Kind=ERadar::Fits;Out.Lines={Foot};}
        return Out;
    };
    const auto Refuse=[](const FString& Reason){FRadar Out;Out.Kind=ERadar::Refused;Out.Lines={TEXT("× ")+Reason};return Out;};
    // The banked batches: the head, then the banked ones in queue order.
    const auto AddBatch=[&](const FLDCardOfferView& Offer)
    {
        if(Offer.Options.IsEmpty()){return;}
        FBatch& Batch=View.Batches.AddDefaulted_GetRef();
        Batch.Offer=Offer.OfferId;Batch.Source=BatchSource(Offer);Batch.Kind=BatchKind(Offer.Source);
        Batch.bFamily=Offer.Source==ELDCardOfferSource::BrawlFamily;
        for(const FName Id:Offer.Options)
        {
            const LDHUD::FCardFaceView Face=LDHUD::CardFace(Id,Content,Lasting);
            FOption& Option=Batch.Options.AddDefaulted_GetRef();
            Option.Id=Id;Option.Name=Face.Name;Option.IconId=Face.IconId;Option.Text=Face.SentencePlain;Option.Foot=Face.Foot;Option.Form=Face.Form;
            Option.Tags=LDHUD::CardQuickTags(Content,Id);
            Option.Joins=JoinsOf(Id,INDEX_NONE,ELDDemoElement::None);
            Option.TargetHost=RingTarget(*Content,Build,*Progression,Id,&Option.bSuggestedFits);
            if(const int32 Pinned=RingPinned(*Content,Build,*Progression,Id,In.Pin);Pinned!=INDEX_NONE)
            {Option.TargetHost=Pinned;Option.bSuggestedFits=true;Option.bPinned=true;}
            // A full build installs nothing new: a click keeps the card in the bag (ULDChoicesPanel::PickCard), so the option
            // says so instead of naming a place.
            const bool bPlacesFull=View.Installed<View.Capacity&&LDHUD::PlacesFull(Id,*Progression,Content);
            Option.bToBag=View.Installed>=View.Capacity||bPlacesFull;
            if(Face.Form!=ELDCardForm::Build)
            {
                Option.bFits=Option.bSuggestedFits&&!Option.bToBag;
                if(Option.bToBag){Option.Miss=bPlacesFull?FString(LDTerms::SlotFullReason):LDTerms::WorkshopFullHint(View.Capacity);}
                Option.Radar=Option.bToBag?Refuse(Option.Miss):BodyRadar(Id,Face.Foot);
                continue;
            }
            Option.Needs=LDHUD::CardNeeds(Content,Id);
            if(In.bSkipBatchPreview){Option.bFits=Option.bSuggestedFits&&!Option.bToBag;continue;}
            ++View.BatchPreviews;
            const LDHUD::FCraftPreview Preview=LDHUD::CraftPreview(Id,*Progression,Content,Lasting,In.Keys);
            // Whether any row takes it; with none, the first open row's reason.
            if(Preview.Slots.ContainsByPredicate([](const LDHUD::FCraftSlotPreview& Each){return Each.Fit==LDHUD::ECraftFit::Fits;}))
            {
                Option.bFits=true;
                Option.Radar=BuildRadar(Preview,Face.Foot);
                continue;
            }
            const LDHUD::FCraftSlotPreview* Refused=Preview.Slots.FindByPredicate([](const LDHUD::FCraftSlotPreview& Each){return Each.Fit!=LDHUD::ECraftFit::Empty;});
            if(Refused){Option.Miss=Refused->Reason.IsEmpty()?LDHUD::CraftFitText(Refused->Fit):Refused->Reason;Option.Radar=Refuse(Option.Miss);}
        }
    };
    if(Progression->bHasCardOffer){AddBatch(Progression->CardOffer);}
    for(const FLDCardOfferView& Offer:Progression->BankedOffers){AddBatch(Offer);}
    // The shelf and the separately limited build-card offer.
    View.bShop=Progression->Shop.bStocked;
    View.bShopOpen=View.bShop&&In.bCanShop;
    if(View.bShop)
    {
        const FLDShopView& Shop=Progression->Shop;
        View.RefreshPrice=Shop.RefreshPrice;
        for(int32 Slot=0;Slot<Shop.Slots.Num();++Slot)
        {
            const FLDShopSlotView& Row=Shop.Slots[Slot];
            if(Row.Kind==ELDShopItemKind::None){continue;}
            FShopItem& Item=View.Shop.AddDefaulted_GetRef();
            Item.Slot=Slot;Item.Kind=Row.Kind;Item.Id=Row.DefinitionId;Item.Price=Row.Price;Item.bSold=Row.bSold;
            const LDHUD::FCardFaceView Face=LDHUD::CardFace(Row.DefinitionId,Content,Lasting);
            Item.Name=Face.bKnown?Face.Name:LDHUD::ContentName(Content,Row.DefinitionId.ToString());
            Item.IconId=Face.bKnown?Face.IconId:LDHUD::ContentIconId(Content,Row.DefinitionId.ToString());
            Item.Note=Face.SentencePlain;
            Item.bAffordable=Item.bSold||In.Unspent>=Item.Price;
            if(!Face.bKnown){continue;}
            Item.Tags=LDHUD::CardQuickTags(Content,Row.DefinitionId);
            if(!Item.bSold){Item.Joins=JoinsOf(Row.DefinitionId,INDEX_NONE,ELDDemoElement::None);}
            // The shelf shows only on the open page; a sold or full place has nothing to advise.
            if(In.bSkipBatchPreview||Item.bSold||View.Installed>=View.Capacity){continue;}
            if(Face.Form!=ELDCardForm::Build){Item.Radar=BodyRadar(Row.DefinitionId,Face.Foot);continue;}
            Item.Radar=BuildRadar(LDHUD::CraftPreview(Row.DefinitionId,*Progression,Content,Lasting,In.Keys),Face.Foot);
        }
        FShopItem& Point=View.Shop.AddDefaulted_GetRef();
        Point.Slot=FLDBuildCommand::ShopSkillPointSlot;Point.Name=TEXT("构筑牌三选一");Point.Price=Shop.SkillPointPrice;
        Point.bSold=Shop.SkillPointsBought>=Shop.SkillPointsMax;
        Point.Note=FString::Printf(TEXT("限购 %d"),FMath::Max(0,Shop.SkillPointsMax-Shop.SkillPointsBought));
        Point.bFinal=true;
        Point.bAffordable=Point.bSold||In.Unspent>=Point.Price;
    }
    {
        TArray<TArray<FName>> FormedOn;
        for(const FHost& Host:View.Hosts)
        {
            TArray<FName>& Ids=FormedOn.AddDefaulted_GetRef();
            for(const LDRecipeView::FFormed& Formed:Host.Recipes){Ids.Add(Formed.Id);}
        }
        TSet<FName> OnSale;
        for(const FShopItem& Item:View.Shop){if(!Item.bSold&&!Item.Id.IsNone()){OnSale.Add(Item.Id);}}
        View.Recipes=LDRecipeView::Book(*Content,*Progression,FormedOn,OnSale);
    }
    return View;
}
