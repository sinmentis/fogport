#include "UI/LDWorldLabels.h"
#include "Character/LDMechanicFeel.h"
#include "UI/LDAimDecals.h"
#include "UI/LDUIInks.h"
#include "UI/LDWorkshop.h"
#include "UI/LDWorldProject.h"
#include "UI/LDTerms.h"
#include "Core/LDLog.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDNext.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDControlSettings.h"
#include "Character/LDCharacter.h"
#include "Character/LDCastLook.h"
#include "Character/LDHitVfx.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Components/CapsuleComponent.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDCombatSourceRules.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentIds.h"
#include "Development/LDCampGrowth.h"
#include "Region/LDMapRegistry.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameState.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPlayerController.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "Navigation/LDNavigationComponent.h"
#include "Navigation/LDOrderRules.h"
#include "Navigation/LDPointerFeedback.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "UI/LDUIFonts.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDUIIcons.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDFxPaint.h"
#include "UI/LDMotion.h"
#include "UI/LDHUDFx.h"
#include "UI/LDTween.h"
#include "Combat/LDCombatCues.h"
#include "Engine/Texture2D.h"

namespace
{
// The Elite and Ancient species (advisor, auditor..property), and the Upper species.
bool EliteOrAncientCreature(uint8 Id)
{return Id==uint8(ELDDemoMonsterId::MonsterAdvisor)||(Id>=uint8(ELDDemoMonsterId::MonsterAuditor)&&Id<=uint8(ELDDemoMonsterId::MonsterProperty));}
bool UpperCreature(uint8 Id)
{return Id==uint8(ELDDemoMonsterId::MonsterCook)||Id==uint8(ELDDemoMonsterId::MonsterDumper)||Id==uint8(ELDDemoMonsterId::MonsterFumigator);}
// Anchor height above the presented body centre, clear of the head and its status markers. The proxy draws the
// high-tier camp body larger, so its label sits higher; the own body's bars sit at a contender label's height.
double WorldLabelHeadroomCm(const LDWorldLabels::FLabel& Label)
{return Label.bContender?120.:Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean)?175.
    :EliteOrAncientCreature(Label.CreatureId)?160.
    :(Label.CreatureId==uint8(ELDDemoMonsterId::MonsterGuardian)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterAgent)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterGuard)
        ||UpperCreature(Label.CreatureId))?150.:120.;}
constexpr double OwnBarsHeadroomCm=120.;
// #328 §1.1: LoL-style overhead bar dimensions & palette at 1080p reference.
constexpr float WorldLabelCullMargin=180.f;
constexpr float ContenderBarWidth=128.f,ContenderBarHeight=14.f,ContenderMomentumHeight=5.f;
// A cast's read bar under the caster's bars: its height and the gap above it; the cast's name sits under it.
constexpr float CastReadHeight=6.f,CastReadGap=3.f;
constexpr float CampLowHighWidth=74.f,CampLowHighHeight=8.f;
constexpr float CampUpperWidth=89.f,CampUpperHeight=9.f;
constexpr float CampEliteWidth=104.f,CampEliteHeight=10.f;
constexpr float CampBossWidth=156.f,CampBossHeight=14.f;
constexpr float WorldBadgeSide=22.f,WorldBadgeGap=4.f,WorldRowGap=2.f;
constexpr float WorldCCBarHeight=4.f;
constexpr float OwnStatusSide=22.f,OwnStatusGap=3.f;constexpr int32 OwnStatusPerRow=6;

const FSlateBrush* WorldDiscBrush(){static const FSlateRoundedBoxBrush Disc(FLinearColor::White);return &Disc;}

FVector2f WorldBarDimensions(const LDWorldLabels::FLabel& Label)
{
    if(Label.bContender){return FVector2f(ContenderBarWidth,ContenderBarHeight);}
    if(Label.CampTier==int8(ELDDemoCampTier::Boss)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean))
    {return FVector2f(CampBossWidth,CampBossHeight);}
    if(Label.CampTier==int8(ELDDemoCampTier::Elite)||Label.CampTier==int8(ELDDemoCampTier::Ancient)
        ||EliteOrAncientCreature(Label.CreatureId))
    {return FVector2f(CampEliteWidth,CampEliteHeight);}
    if(Label.CampTier==int8(ELDDemoCampTier::Upper)||UpperCreature(Label.CreatureId))
    {return FVector2f(CampUpperWidth,CampUpperHeight);}
    return FVector2f(CampLowHighWidth,CampLowHighHeight);
}

const FLinearColor WorldOuterRim=LDInk::OuterRim.CopyWithNewOpacity(.95f);
const FLinearColor WorldMajorTickInk=LDInk::TickInk;
// The bars take the colour roles of LDHUDStyle: the own bar green (live red when low), a rival's red whether or not it
// is the current target (the target takes a white frame), a camp member's dark red. White is only the brief damage trail
// behind a bar's real health.
const FLinearColor WorldBossFrameInk=LDInk::BossFrame;
// The Boss's name keeps its own red; camp names are white (their badge carries the own verdict).
const FLinearColor WorldBossNameInk(1.f,.30f,.22f);
// 免疫 / 抵抗 beside a bar: a pale blue chip with dark letters.
const FLinearColor WorldBodyTagFill=LDInk::BodyTag;
// 吨位碾压's 重锤 beside a bar the own health share presses (only the holder sees it): a heavy amber chip, dark letters.
const FLinearColor WorldHammerTagFill=LDInk::HammerTag;
const TCHAR* const WorldHammerTagWord=TEXT("重锤");
const FLinearColor WorldHealFlashInk=LDInk::HealFlash;
// C-12: the own body is locked by a unit skill in its windup.
const FLinearColor WorldIncomingLockInk=LDInk::IncomingLock;
const FLinearColor WorldCCBarFill=LDInk::CCBarWhite;
const FLinearColor WorldLevelBadgeFill=LDInk::BadgeGround;

bool WorldIsHardCC(uint8 StatusId,const TCHAR*& OutShortName)
{
    switch(static_cast<ELDDemoStatusId>(StatusId))
    {
    case ELDDemoStatusId::Stun:    OutShortName=TEXT("眩晕"); return true;
    case ELDDemoStatusId::Root:    OutShortName=TEXT("定身"); return true;
    case ELDDemoStatusId::Taunt:   OutShortName=TEXT("嘲讽"); return true;
    case ELDDemoStatusId::Silence: OutShortName=TEXT("沉默"); return true;
    case ELDDemoStatusId::Disarm:  OutShortName=TEXT("缴械"); return true;
    default: OutShortName=nullptr; return false;
    }
}

bool WorldIsElementDisc(uint8 StatusId,const TCHAR*& OutGlyph,FLinearColor& OutColor)
{
    switch(static_cast<ELDDemoStatusId>(StatusId))
    {
    case ELDDemoStatusId::Wet:         OutGlyph=TEXT("湿"); OutColor=LDInk::ToneBlue; return true;
    case ELDDemoStatusId::Electrified: OutGlyph=TEXT("电"); OutColor=LDInk::MarkElectrified; return true;
    case ELDDemoStatusId::Burn:        OutGlyph=TEXT("烫"); OutColor=LDInk::MarkBurn; return true;
    case ELDDemoStatusId::Chilled:     OutGlyph=TEXT("寒"); OutColor=LDInk::MarkChilled; return true;
    case ELDDemoStatusId::Rotten:      OutGlyph=TEXT("馊"); OutColor=LDInk::MarkRotten; return true;
    default: OutGlyph=nullptr; return false;
    }
}
const FLinearColor WorldLabelContenderInk(.96f,.97f,1.f);
const FLinearColor WorldLabelCampInk(1.f,.8f,.42f);
// The interface font at the local text scale, outlined so a label reads over any ground or body.
FSlateFontInfo WorldLabelFont(const FName Typeface,int32 Size,float TextScale,int32 OutlineSize=2)
{
    FFontOutlineSettings Outline;Outline.OutlineSize=OutlineSize;Outline.OutlineColor=LDHUDStyle::Rim;
    return LDUIFonts::Font(Typeface==FName(TEXT("Bold"))?LDUIFonts::ERole::Strong:LDUIFonts::ERole::Body,float(FMath::Max(1,FMath::RoundToInt(Size*TextScale))),Outline);
}
}

LDWorldLabels::FLabel LDWorldLabels::Build(const FLDObservedUnitView& Unit,const FString& RosterName,const FLDDemoContentDefinitions* Content,double SampledAtServerSec)
{
    FLabel Label;
    Label.bContender=Unit.Kind==ELDObservedUnitKind::Contender;
    if(Label.bContender){Label.Name=RosterName;Label.Presentation=Unit.Presentation;Label.Level=Unit.Level;}
    else
    {
        // P6 spec §11.2/§11.3: the dealer goes by its own name; an affixed camp member wears its affix glyph and name.
        Label.Name=Unit.bPeddler?LDHUD::PeddlerName(Content?&Content->Parameters:nullptr):LDHUD::CreatureName(Content,Unit.CreatureId);
        // Phase 2B 弹簧假人: the own rest sandbag goes by its own name and never shows a growth stage.
        if(Unit.bRestDummy){Label.Name=LDTerms::RestDummy;}
        if(!Unit.bPeddler&&Unit.CampAffix!=0)
        {
            const ELDCampAffix Affix=ELDCampAffix(Unit.CampAffix);
            Label.Name=FString::Printf(TEXT("%s%s · %s"),LDTerms::AffixGlyph(Affix),LDTerms::AffixName(Affix),*Label.Name);
        }
        // Camp cards follow the name, an element card with the element it holds.
        TArray<FString> Cards;
        for(const uint16 CardId:Unit.CampCards)
        {
            const FLDDemoCardDefinition* Card=Content?Content->Cards.FindByPredicate([CardId](const FLDDemoCardDefinition& C){return C.NativeId==CardId;}):nullptr;
            FString Name=Card?LDHUD::ContentName(Content,Card->Id):FString::Printf(TEXT("未知牌 #%u"),uint32(CardId));
            if(Card&&!Card->ChooseElements.IsEmpty()&&Unit.CampCardElement!=0){Name+=TEXT("·")+LDHUD::ElementName(ELDDemoElement(Unit.CampCardElement));}
            Cards.Add(MoveTemp(Name));
        }
        if(!Cards.IsEmpty()){Label.Name+=TEXT(" · ")+FString::Join(Cards,TEXT("、"));}
        Label.CreatureId=Unit.CreatureId;
        const FLDDemoMonsterDefinition* Monster=Content&&!Unit.bPeddler&&!Unit.bRestDummy?Content->Monsters.FindByPredicate([&Unit](const FLDDemoMonsterDefinition& M)
            {return M.NativeId==Unit.CreatureId;}):nullptr;
        if(Monster)
        {
            Label.CampTier=int8(Monster->Tier);
            // FL-03: a camp that grew since the opening says by how many stages (the rules page gives each stage's numbers).
            const int32 Stage=LDHUD::CampStageOf(Content,*Monster,ELDCampAffix(Unit.CampAffix),Unit.bPeddler,Unit.Health.MaxP2);
            if(Stage>0){Label.Name+=FString::Printf(TEXT(" · 强化 %d 级"),Stage);}
            Label.CampStage=int8(FMath::Clamp(Stage,-1,int32(MAX_int8)));
        }
    }
    // As on the target card (LDHUD::ResourceP2), health without a known maximum or with a malformed current is unknown:
    // no bar rather than an empty one.
    Label.bHealth=Unit.Health.MaxP2>0&&Unit.Health.CurrentP2>=0;
    if(Label.bHealth)
    {
        Label.HealthFraction=float(FMath::Clamp(double(Unit.Health.CurrentP2)/double(Unit.Health.MaxP2),0.,1.));
        Label.MaxHealth=float(double(Unit.Health.MaxP2)/100.);
        Label.ShieldFraction=float(Unit.ShieldBar)/float(LDObservation::ShieldBarFull);
    }
    Label.Handle=Unit.Handle;
    // The same parts as the target card's status line (LDHUD::ObservedCard), so both read alike.
    for(const FLDObservedStatus& Status:Unit.Statuses)
    {
        if(Status.StatusId==uint8(ELDDemoStatusId::Shield)){Label.bShield=true;}
        FString Part=LDHUD::StatusName(Content,Status.StatusId);
        if(Status.Stacks>1){Part+=FString::Printf(TEXT(" ×%d"),Status.Stacks);}
        if(Status.ExpiresAtServerMs>0){Part+=TEXT(" ")+LDHUD::TenthsUp(int64(FMath::RoundToDouble(double(Status.ExpiresAtServerMs)-SampledAtServerSec*1000.)));}
        Label.Status+=(Label.Status.IsEmpty()?TEXT(""):TEXT(" · "))+Part;
        LDWorldLabels::FLabel::FStatusPart& Shown=Label.StatusParts.Add_GetRef({MoveTemp(Part),Status.StatusId});
        Shown.IconId=LDHUD::StatusIconId(Content,Status.StatusId);
        Shown.Glyph=LDHUD::IconGlyph(LDHUD::StatusName(Content,Status.StatusId));
        Shown.bPositive=LDHUD::StatusIsPositive(Status.StatusId);
        Shown.Tone=StatusTone(Status.StatusId);
        Shown.bElement=ElementDisc(Status.StatusId,Shown.Glyph,Shown.ElementInk);
        Shown.Stacks=Status.Stacks;
        Shown.bKey=Shown.Tone==EStatusTone::Control||Status.StatusId==uint8(ELDDemoStatusId::Braced);
        if(LDHUD::StatusIsHardControl(Status.StatusId)&&Status.ExpiresAtServerMs>0)
        {
            const int64 Left=int64(FMath::RoundToDouble(double(Status.ExpiresAtServerMs)-SampledAtServerSec*1000.));
            Label.ControlRemainingMs=FMath::Max(Label.ControlRemainingMs,Left);
        }
    }
    // A contender's milestone top tiers are public (the counterplay cue); the lower tiers never reach an observer.
    if(Label.bContender)
    {
        for(int32 Index=0;Index<LDMilestones::StatCount;++Index)
        {
            if((Unit.MilestoneTopMask&(1u<<Index))==0){continue;}
            const FString Name=LDHUD::MilestoneName(ELDMilestoneStat(Index),LDMilestones::TopTier);
            LDWorldLabels::FLabel::FStatusPart& Shown=Label.StatusParts.Add_GetRef({Name,0});
            Shown.StatId=FName(*FString(LDMilestones::StatIdOf(ELDMilestoneStat(Index))));
            Shown.Glyph=LDHUD::IconGlyph(Name);
            Shown.bMilestone=true;
            Shown.Tone=EStatusTone::Milestone;
        }
    }
    return Label;
}

LDWorldLabels::EStatusTone LDWorldLabels::StatusTone(uint8 StatusId)
{
    if(LDHUD::StatusIsHardControl(StatusId)){return EStatusTone::Control;}
    return LDHUD::StatusIsPositive(StatusId)?EStatusTone::Helps:EStatusTone::Hurts;
}

FLinearColor LDWorldLabels::ToneEdge(EStatusTone Tone,bool bColorblind)
{
    switch(Tone)
    {
    case EStatusTone::Control: return WorldCCBarFill;
    case EStatusTone::Hurts: return bColorblind?LDInk::HurtsColorblind:LDHUDStyle::StatusNegative;
    case EStatusTone::Helps: return bColorblind?LDInk::HelpsColorblind:LDHUDStyle::StatusPositive;
    case EStatusTone::Milestone: return LDBroadcast::Gold;
    default: return LDBroadcast::Grey;
    }
}

bool LDWorldLabels::ElementDisc(uint8 StatusId,FString& OutGlyph,FLinearColor& OutInk)
{
    const TCHAR* Glyph=nullptr;
    if(!WorldIsElementDisc(StatusId,Glyph,OutInk)){return false;}
    OutGlyph=Glyph;
    return true;
}

TArray<LDWorldLabels::FLabel::FStatusPart> LDWorldLabels::CueParts(uint16 CueFlags)
{
    TArray<FLabel::FStatusPart> Parts;
    // Each by the character that says what it does: 急 (enraged), 免 (immune to control), 稳 (steady against pushes).
    const auto Add=[&Parts](const TCHAR* Name,const TCHAR* Glyph)
    {
        FLabel::FStatusPart& Part=Parts.AddDefaulted_GetRef();
        Part.Text=Name;Part.Glyph=Glyph;Part.bPositive=true;Part.Tone=EStatusTone::Helps;Part.bKey=true;
    };
    if(CueFlags&LDObservation::ProtoAgencyGuard){Add(TEXT("急眼了"),TEXT("急"));}
    if(CueFlags&LDObservation::ControlImmune){Add(TEXT("免控"),TEXT("免"));}
    if(CueFlags&LDObservation::PushSteady){Add(TEXT("站稳"),TEXT("稳"));}
    // 淫人王: open after a whiffed E or parry. It hurts its bearer, so it takes the other tone.
    if(CueFlags&LDObservation::DuelOpen)
    {
        Add(TEXT("收招"),TEXT("空"));
        Parts.Last().bPositive=false;Parts.Last().Tone=EStatusTone::Hurts;
    }
    return Parts;
}

LDWorldLabels::EBarFrame LDWorldLabels::BarFrameOf(uint16 CueFlags,bool bBoss,bool bTargetFrame)
{
    return LDObservation::HoldsControlImmunity(CueFlags)?EBarFrame::Immune:bBoss?EBarFrame::Boss:bTargetFrame?EBarFrame::Target:EBarFrame::None;
}

bool LDWorldLabels::PressesHealth(bool bHolder,int64 OwnHpP2,int64 OwnMaxP2,const FLDObservedUnitView& Unit)
{
    if(!bHolder||(Unit.AuthorizedFieldMask&LDObservation::Health)==0||Unit.Health.MaxP2<=0||OwnMaxP2<=0){return false;}
    return LDCombatSourceRules::HealthShareLeads(OwnHpP2,OwnMaxP2,Unit.Health.CurrentP2,Unit.Health.MaxP2);
}

TArray<int32> LDWorldLabels::ShownStatusOrder(TConstArrayView<FLabel::FStatusPart> Parts,int32 Max,int32& OutHidden)
{
    TArray<int32> Order;
    for(int32 Index=0;Index<Parts.Num();++Index){Order.Add(Index);}
    Order.StableSort([&Parts](int32 A,int32 B){return uint8(Parts[A].Tone)<uint8(Parts[B].Tone);});
    OutHidden=0;
    if(Max>0&&Order.Num()>Max)
    {
        const int32 Kept=FMath::Max(0,Max-1);
        OutHidden=Order.Num()-Kept;
        Order.SetNum(Kept);
    }
    return Order;
}

TArray<int32> LDWorldLabels::CrowdStatusOrder(TConstArrayView<FLabel::FStatusPart> Parts,int32 Max,bool bFolded,int32& OutHidden)
{
    int32 Unused=0;
    const TArray<int32> Ranked=ShownStatusOrder(Parts,0,Unused);
    OutHidden=0;
    int32 Keys=0;
    for(const int32 Index:Ranked){if(Parts[Index].bKey){++Keys;}}
    if(bFolded||(Max>0&&Ranked.Num()>Max))
    {
        // Every key state stays; the rest fill what the budget leaves before the "+N" mark (none on a folded bar).
        int32 Room=bFolded?0:FMath::Max(0,Max-1-Keys);
        TArray<int32> Kept;
        for(const int32 Index:Ranked)
        {
            if(Parts[Index].bKey){Kept.Add(Index);}
            else if(Room>0){Kept.Add(Index);--Room;}
        }
        if(!bFolded){OutHidden=Ranked.Num()-Kept.Num();}
        return Kept;
    }
    return Ranked;
}

TArray<bool> LDWorldLabels::CrowdFold(TConstArrayView<FCrowdMember> Members,float RadiusPx)
{
    TArray<bool> Fold;
    Fold.Init(false,Members.Num());
    for(int32 Index=0;Index<Members.Num();++Index)
    {
        if(Members[Index].bFocus){continue;}
        const float Reach=Members[Index].bWasFolded?RadiusPx*CrowdExitScale:RadiusPx;
        int32 Near=1;
        for(int32 Other=0;Other<Members.Num();++Other)
        {
            if(Other!=Index&&FVector2f::DistSquared(Members[Index].Anchor,Members[Other].Anchor)<=Reach*Reach){++Near;}
        }
        Fold[Index]=Near>=CrowdMinContenders;
    }
    return Fold;
}

namespace
{
    float LabelEaseInOut(float T)
    {
        T=FMath::Clamp(T,0.f,1.f);
        return T<.5f?4.f*T*T*T:1.f-FMath::Pow(-2.f*T+2.f,3.f)*.5f;
    }
}

LDWorldLabels::FLabelEnter LDWorldLabels::LabelEnter(double Age)
{
    FLabelEnter Out;
    if(Age<0.){return Out;}
    // The bar fills from empty a moment after it appears, running a little past the rise.
    Out.Fill=LDTween::Progress(Age-LabelFillDelaySeconds,LabelFillSeconds,LDTween::ECurve::EaseOut);
    if(Age>=LabelEnterSeconds){return Out;}
    // It shows quickly (60% of the rise), while the rise itself passes its place a little and lands.
    Out.Opacity=LDTween::Ease(LDTween::ECurve::EaseOut,float(Age/LabelEnterSeconds)*1.6f);
    Out.DropPx=LabelRisePx*(1.f-LDHudFx::Arrive(Age,LabelEnterSeconds));
    return Out;
}

LDWorldLabels::FLabelLeave LDWorldLabels::LabelLeave(double Age)
{
    FLabelLeave Out;
    if(Age<0.){Out.Opacity=1.f;return Out;}
    if(Age>=LabelLeaveSeconds){Out.SinkPx=LabelSinkPx;Out.Scale=LabelLeaveScale;return Out;}
    const float T=float(Age/LabelLeaveSeconds),Gone=T*T;
    Out.Opacity=1.f-Gone;
    Out.SinkPx=LabelSinkPx*Gone;
    Out.Scale=FMath::Lerp(1.f,LabelLeaveScale,Gone);
    return Out;
}

float LDWorldLabels::FLabelFold::Share(double Now) const
{
    const float To=bFolded?1.f:0.f;
    if(At<=-10.){return To;}
    return FMath::Lerp(From,To,LabelEaseInOut(float((Now-At)/FoldSeconds)));
}

bool LDWorldLabels::FLabelFold::Aim(bool bFold,double Now,double Delay)
{
    if(bFold==bFolded){return false;}
    // A reversal mid-way starts from where the share stands now.
    From=Share(Now);
    bFolded=bFold;
    At=Now+FMath::Max(0.,Delay);
    return true;
}

double LDWorldLabels::FLabelFold::BurstAge(double Now) const
{
    if(!bFolded||At<=-10.){return -1.;}
    const double Age=Now-At-FoldBurstDelaySeconds;
    return Age>=0.&&Age<FoldBurstSeconds?Age:-1.;
}

bool LDWorldLabels::TriangleTouchesBox(const FBox& Box,const FVector& A,const FVector& B,const FVector& C)
{
    if(!Box.IsValid){return false;}
    // Akenine-Moller: the box's three axes, the triangle's normal and the nine edge cross products. Everything is tested
    // about the box centre; a small slack keeps grazing contacts in (a false contact only costs a ray test).
    constexpr double Slack=.01;
    const FVector Centre=Box.GetCenter(),Half=Box.GetExtent()+FVector(Slack);
    const FVector V[3]={A-Centre,B-Centre,C-Centre};
    const auto Apart=[&V,&Half](const FVector& Axis)
    {
        if(Axis.IsNearlyZero(1e-12)){return false;}
        const double P0=FVector::DotProduct(V[0],Axis),P1=FVector::DotProduct(V[1],Axis),P2=FVector::DotProduct(V[2],Axis);
        const double Reach=Half.X*FMath::Abs(Axis.X)+Half.Y*FMath::Abs(Axis.Y)+Half.Z*FMath::Abs(Axis.Z);
        return FMath::Min3(P0,P1,P2)>Reach||FMath::Max3(P0,P1,P2)<-Reach;
    };
    for(int32 Axis=0;Axis<3;++Axis)
    {
        FVector Unit=FVector::ZeroVector;Unit[Axis]=1.;
        if(Apart(Unit)){return false;}
    }
    const FVector Edges[3]={V[1]-V[0],V[2]-V[1],V[0]-V[2]};
    if(Apart(FVector::CrossProduct(Edges[0],Edges[1]))){return false;}
    for(const FVector& Edge:Edges)
    {
        if(Apart(FVector(0.,-Edge.Z,Edge.Y))||Apart(FVector(Edge.Z,0.,-Edge.X))||Apart(FVector(-Edge.Y,Edge.X,0.))){return false;}
    }
    return true;
}

TArray<int32> LDWorldLabels::FoldRanks(TConstArrayView<FVector2f> Anchors,TConstArrayView<FVector2f> Focus)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_FoldRanks);
    TArray<float> Reach;Reach.SetNumZeroed(Anchors.Num());
    FVector2f Middle=FVector2f::ZeroVector;
    for(const FVector2f& Anchor:Anchors){Middle+=Anchor;}
    if(!Anchors.IsEmpty()){Middle/=float(Anchors.Num());}
    for(int32 Index=0;Index<Anchors.Num();++Index)
    {
        float Best=TNumericLimits<float>::Max();
        for(const FVector2f& From:Focus){Best=FMath::Min(Best,FVector2f::DistSquared(Anchors[Index],From));}
        Reach[Index]=Focus.IsEmpty()?FVector2f::DistSquared(Anchors[Index],Middle):Best;
    }
    TArray<int32> Order;
    for(int32 Index=0;Index<Anchors.Num();++Index){Order.Add(Index);}
    // Ties keep their input order.
    Order.StableSort([&Reach](int32 A,int32 B){return Reach[A]<Reach[B];});
    TArray<int32> Ranks;Ranks.SetNumZeroed(Anchors.Num());
    for(int32 Rank=0;Rank<Order.Num();++Rank){Ranks[Order[Rank]]=Rank;}
    return Ranks;
}

FVector2f LDWorldLabels::CrowdNudge(const FSlateRect& Rect,TConstArrayView<FSlateRect> Placed,const FVector2f* Held)
{
    const auto Overlap=[&Rect,&Placed](const FVector2f& By)
    {
        float Area=0.f;
        for(const FSlateRect& Other:Placed)
        {
            const float W=FMath::Min(Rect.Right+By.X,Other.Right)-FMath::Max(Rect.Left+By.X,Other.Left);
            const float H=FMath::Min(Rect.Bottom+By.Y,Other.Bottom)-FMath::Max(Rect.Top+By.Y,Other.Top);
            if(W>0.f&&H>0.f){Area+=W*H;}
        }
        return Area;
    };
    // The overlap left (px²) plus the move: upward is cheaper than downward (a bar pushed down covers the head), sideways
    // a little dearer than up.
    const auto Score=[&Overlap](const FVector2f& By)
    {return Overlap(By)+FMath::Abs(By.Y)*(By.Y>0.f?1.5f:1.f)+FMath::Abs(By.X)*1.25f;};
    FVector2f Best=FVector2f::ZeroVector;
    float BestScore=Score(Best);
    if(BestScore>0.f)
    {
        for(float DY=-NudgeMaxYPx;DY<=NudgeMaxYPx+.01f;DY+=2.f)
        {
            for(float DX=-NudgeMaxXPx;DX<=NudgeMaxXPx+.01f;DX+=4.f)
            {
                const FVector2f By(DX,DY);
                const float Each=Score(By);
                if(Each<BestScore){Best=By;BestScore=Each;}
            }
        }
    }
    if(Held)
    {
        const FVector2f Kept(FMath::Clamp(Held->X,-NudgeMaxXPx,NudgeMaxXPx),FMath::Clamp(Held->Y,-NudgeMaxYPx,NudgeMaxYPx));
        if(Score(Kept)<=BestScore+NudgeHysteresisPx){return Kept;}
    }
    return Best;
}

bool LDWorldLabels::CountsInCrowd(const FLabel& Label,bool bPublicService)
{
    return !bPublicService&&Label.bHealth;
}

LDWorldLabels::FChromeStep LDWorldLabels::ChromeStep(TFunctionRef<bool(const FVector2f&)> MeetsChrome)
{
    FChromeStep Step;
    if(!MeetsChrome(FVector2f::ZeroVector)){return Step;}
    // The same cost as the crowd nudge's move: upward cheaper than downward, sideways a little dearer than up.
    float BestCost=TNumericLimits<float>::Max();
    bool bClear=false;
    for(float DY=-NudgeMaxYPx;DY<=NudgeMaxYPx+.01f;DY+=2.f)
    {
        for(float DX=-NudgeMaxXPx;DX<=NudgeMaxXPx+.01f;DX+=4.f)
        {
            const float Cost=FMath::Abs(DY)*(DY>0.f?1.5f:1.f)+FMath::Abs(DX)*1.25f;
            const FVector2f By(DX,DY);
            if(Cost<BestCost&&!MeetsChrome(By)){Step.Offset=By;BestCost=Cost;bClear=true;}
        }
    }
    if(!bClear){Step.Offset=FVector2f::ZeroVector;Step.bFade=true;}
    return Step;
}

FVector2f LDWorldLabels::RigidOffset(const FVector2f& Chrome,const FVector2f& Crowd)
{
    return FVector2f(FMath::Clamp(Chrome.X+Crowd.X,-NudgeMaxXPx,NudgeMaxXPx),FMath::Clamp(Chrome.Y+Crowd.Y,-NudgeMaxYPx,NudgeMaxYPx));
}

LDWorldLabels::FOwnBars LDWorldLabels::OwnBars(const FLDOwnerState& Own,uint32 PublicGeneration,const FLDCombatOwnerView& Combat)
{
    FOwnBars Bars;
    // The HUD band's gate (ULDHUD::RefreshReadModel): the own combat projection of the current public match and this
    // life, alive with a body. Unknown or malformed health shows no bars rather than empty ones.
    if(PublicGeneration==0||PublicGeneration!=Own.Match||Own.Life==0||Own.LifePhase!=ELDLifePhase::Alive||Combat.Generation!=Own.Match
        ||Combat.Life!=Own.Life||!Combat.bHasBody||Combat.MaxHPP2<=0||Combat.HPP2<0){return Bars;}
    Bars.bVisible=true;
    const double MaxHealth=double(Combat.MaxHPP2);
    double Health=FMath::Clamp(double(Combat.HPP2)/MaxHealth,0.,1.),Shield=FMath::Max(double(Combat.ShieldP2),0.)/MaxHealth;
    if(Health+Shield>1.){const double Total=Health+Shield;Health/=Total;Shield/=Total;}
    Bars.Health=float(Health);Bars.Shield=float(Shield);
    Bars.bMomentum=Combat.MaxMomentumP2>0&&Combat.MomentumP2>=0;
    if(Bars.bMomentum){Bars.Momentum=float(FMath::Clamp(double(Combat.MomentumP2)/double(Combat.MaxMomentumP2),0.,1.));}
    return Bars;
}

TArray<FSlateRect> LDWorldLabels::OwnStatusIconRects(int32 Count,float CentreX,float Bottom,float Side,float Gap,int32 PerRow)
{
    TArray<FSlateRect> Rects;
    if(Count<=0||PerRow<=0||Side<=0.f){return Rects;}
    Rects.Reserve(Count);
    for(int32 Index=0;Index<Count;++Index)
    {
        const int32 Row=Index/PerRow,Col=Index%PerRow;
        const int32 InRow=FMath::Min(PerRow,Count-Row*PerRow);
        const float RowWidth=InRow*Side+(InRow-1)*Gap;
        const float Left=CentreX-RowWidth*.5f+Col*(Side+Gap);
        const float RowBottom=Bottom-Row*(Side+Gap);
        Rects.Add(FSlateRect(Left,RowBottom-Side,Left+Side,RowBottom));
    }
    return Rects;
}

void LDWorldLabels::BuildHealthTicks(int64 MaxHPP2,int64 CurrentHPP2,int64 ShieldP2,float BarWidth,TArray<FBarTick>& OutTicks)
{
    OutTicks.Reset();
    if(MaxHPP2<=0||!(BarWidth>4.f)){return;}
    const int64 SpanP2=FMath::Max(MaxHPP2,FMath::Max<int64>(0,CurrentHPP2)+FMath::Max<int64>(0,ShieldP2));
    const double SpanHP=double(SpanP2)/100.;
    if(SpanHP<=100.){return;}
    // The step widens until ticks stay at least 6 px apart (LDHUDStyle::HealthTicks), so a tanky bar never turns into a
    // barcode; the heavy ticks still count the thousands.
    const LDHUDStyle::FHealthTicks Rule=LDHUDStyle::HealthTicks(SpanHP,BarWidth);
    for(int32 HP=Rule.Step;double(HP)<SpanHP-.5;HP+=Rule.Step)
    {
        const float X=float(double(HP)/SpanHP)*BarWidth;
        if(X<=1.f||X>=BarWidth-1.f){continue;}
        OutTicks.Add({X,(HP%Rule.Heavy)==0});
    }
}

void LDWorldLabels::AdvanceBarTrail(FBarTrailState& State,int64 CurrentHPP2,int64 MaxHPP2,int64 CurrentShieldP2,
    uint8 HitFlags,const FGuid& HitId,double NowSec)
{
    CurrentHPP2=FMath::Max<int64>(0,CurrentHPP2);
    CurrentShieldP2=FMath::Max<int64>(0,CurrentShieldP2);
    if(!State.bPrimed||MaxHPP2<=0||NowSec<State.LastUpdateSec)
    {
        State=FBarTrailState();
        State.bPrimed=MaxHPP2>0;
        State.PreviousHPP2=CurrentHPP2;
        State.TrailHPP2=double(CurrentHPP2);
        State.PreviousShieldP2=CurrentShieldP2;
        State.LastUpdateSec=NowSec;
        State.LastHitId=HitId;
        return;
    }
    const double DeltaSec=FMath::Clamp(NowSec-State.LastUpdateSec,0.,0.25);
    State.LastUpdateSec=NowSec;
    const bool bNewHit=HitId.IsValid()&&HitId!=State.LastHitId;
    if(bNewHit){State.LastHitId=HitId;}

    if(CurrentHPP2<State.PreviousHPP2)
    {
        const int64 DropP2=State.PreviousHPP2-CurrentHPP2;
        State.TrailHPP2=FMath::Max(State.TrailHPP2,double(State.PreviousHPP2));
        State.LastDamagedAtSec=NowSec;
        const bool bHeavy=DropP2*100>=MaxHPP2*18||(HitFlags&LDObservation::Critical)!=0;
        if(bHeavy||DropP2*100>=MaxHPP2*BarShakeMinPercent)
        {
            // A light loss during a heavy shake keeps the heavier reach.
            State.ShakePx=bHeavy?4.f:FMath::Max(3.f,NowSec-State.LastShakeAtSec<BarShakeSeconds?State.ShakePx:0.f);
            State.LastShakeAtSec=NowSec;
        }
    }
    else if(CurrentHPP2>State.PreviousHPP2)
    {
        if(double(CurrentHPP2)>State.TrailHPP2){State.TrailHPP2=double(CurrentHPP2);}
        // A heal on top of a running one goes on from where the fill stands, so steady healing never jumps.
        const double LeadAge=NowSec-State.LastHealedAtSec;
        if(LeadAge<HealLeadSeconds&&State.HealToHPP2==State.PreviousHPP2)
        {
            State.HealFromHPP2+=int64(double(State.HealToHPP2-State.HealFromHPP2)*double(LDTween::Progress(LeadAge,HealLeadSeconds,LDTween::ECurve::EaseOut)));
        }
        else{State.HealFromHPP2=State.PreviousHPP2;}
        State.HealToHPP2=CurrentHPP2;
        State.LastHealedAtSec=NowSec;
    }
    if(bNewHit&&(HitFlags&LDObservation::Critical)!=0)
    {
        State.LastShakeAtSec=NowSec;State.ShakePx=4.f;
    }
    if((CurrentShieldP2-State.PreviousShieldP2)*50>=MaxHPP2){State.LastShieldGainAtSec=NowSec;}
    if(CurrentShieldP2>0&&CurrentShieldP2<State.PreviousShieldP2){State.LastShieldHitAtSec=NowSec;}
    const bool bShieldGone=State.PreviousShieldP2>0&&CurrentShieldP2==0;
    const bool bShieldBroken=(bNewHit&&(HitFlags&LDObservation::ShieldBroken)!=0)
        ||(bShieldGone&&NowSec-FMath::Max(State.LastDamagedAtSec,State.LastShieldHitAtSec)<ShieldBreakWindowSeconds);
    if(bShieldGone&&!bShieldBroken){State.LastShieldEndAtSec=NowSec;State.ShieldEndP2=State.PreviousShieldP2;}
    if(bShieldBroken)
    {
        State.LastShieldBreakAtSec=NowSec;
        const double Span=double(FMath::Max(MaxHPP2,CurrentHPP2+State.PreviousShieldP2));
        State.ShieldBreakFraction=Span>0.?float(FMath::Clamp(double(CurrentHPP2+.5*State.PreviousShieldP2)/Span,0.05,0.98)):.85f;
    }
    const double HeldUntil=State.LastDamagedAtSec+0.12;
    const double DecaySec=FMath::Clamp(FMath::Min(DeltaSec,NowSec-HeldUntil),0.,0.25);
    if(State.TrailHPP2>double(CurrentHPP2)&&DecaySec>0.)
    {
        State.TrailHPP2=FMath::Max(double(CurrentHPP2),State.TrailHPP2-2.4*double(MaxHPP2)*DecaySec);
    }
    else if(State.TrailHPP2<double(CurrentHPP2))
    {
        State.TrailHPP2=double(CurrentHPP2);
    }
    State.PreviousHPP2=CurrentHPP2;
    State.PreviousShieldP2=CurrentShieldP2;
}

bool LDWorldLabels::CastCutOff(bool bWasWindup,double ImpactAtSec,double LastSampledSec,bool bStillCast,double SampledSec)
{
    // 5 ms covers the cue age's whole-millisecond rounding.
    return bWasWindup&&!bStillCast&&SampledSec>LastSampledSec&&SampledSec<ImpactAtSec-.005
        &&SampledSec-LastSampledSec<=double(LDCombatCues::ReleaseHoldMs)/1000.;
}

uint32 LDWorldLabels::MarkKeyOf(uint8 StatusId,const FString& Text)
{
    return StatusId!=0?uint32(StatusId):GetTypeHash(Text)|0x100u;
}

void LDWorldLabels::AdvanceMarks(FMarkTrack& Track,TConstArrayView<FMarkKey> Keys,double NowSec)
{
    for(auto It=Track.Held.CreateIterator();It;++It)
    {
        const uint32 Known=It.Key();
        if(Keys.ContainsByPredicate([Known](const FMarkKey& Each){return Each.Key==Known;})){continue;}
        if(It.Value().Side>0.f){Track.Leaving.Emplace(It.Value(),NowSec);}
        It.RemoveCurrent();
    }
    Track.Leaving.RemoveAll([NowSec](const TPair<FMarkMotion,double>& Gone){return NowSec-Gone.Value>=MarkLeaveSeconds;});
    for(const FMarkKey& Each:Keys)
    {
        FMarkMotion* Motion=Track.Held.Find(Each.Key);
        if(!Motion)
        {
            Motion=&Track.Held.Add(Each.Key);
            if(Each.Part){Motion->Part=*Each.Part;}
            if(Track.bPrimed){Motion->BornAt=NowSec;}
        }
        else if(Each.Stacks>Motion->Stacks){Motion->KnockAt=NowSec;}
        Motion->Stacks=Each.Stacks;
    }
    Track.bPrimed=true;
}

float LDWorldLabels::MarkScale(const FMarkMotion& Motion,double NowSec)
{
    const double Age=NowSec-Motion.BornAt;
    return Age>=MarkPopSeconds?1.f:FMath::Lerp(.3f,1.f,LDTween::Progress(Age,MarkPopSeconds,LDTween::ECurve::Back));
}

float LDWorldLabels::MarkBlink(float Remaining,float LeftSec,double NowSec)
{
    if(Remaining<=0.f||LeftSec<=0.f||double(LeftSec)>MarkBlinkSeconds||LeftSec/Remaining<float(MarkBlinkSeconds)*1.5f){return 1.f;}
    return .65f+.35f*float(FMath::Cos(NowSec*UE_DOUBLE_TWO_PI*2.5));
}

bool LDWorldLabels::ShouldRefreshOcclusion(double LastCheckedSec,double NowSec,double IntervalSec)
{
    if(!FMath::IsFinite(LastCheckedSec)||!FMath::IsFinite(NowSec)){return false;}
    return LastCheckedSec<0.||NowSec<LastCheckedSec||(NowSec-LastCheckedSec)>=FMath::Max(0.01,IntervalSec);
}

float LDWorldLabels::RingFraction(FRingSpan& Span,int64 ExpiresAtMs,int64 NowMs)
{
    const int64 Remaining=FMath::Max<int64>(0,ExpiresAtMs-NowMs);
    if(ExpiresAtMs>Span.ExpiresAtMs){Span.SpanMs=Remaining;}
    Span.ExpiresAtMs=ExpiresAtMs;
    return Span.SpanMs>0?FMath::Clamp(float(double(Remaining)/double(Span.SpanMs)),0.f,1.f):0.f;
}

bool LDWorldLabels::GreetPeddler(bool& bNear,double DistanceCm)
{
    if(bNear){if(DistanceCm>PeddlerLeaveCm){bNear=false;}return false;}
    if(DistanceCm<=PeddlerGreetCm){bNear=true;return true;}
    return false;
}

float LDWorldLabels::PeddlerGreetScale(double Age)
{
    constexpr double PopSeconds=.28;
    if(Age<0.||Age>=PopSeconds){return 1.f;}
    return 1.f+.24f*float(FMath::Sin(UE_DOUBLE_PI*Age/PopSeconds));
}

FVector2f LDWorldLabels::BossPulse(double Seconds)
{
    const double T=FMath::Frac(FMath::Max(0.,Seconds)/BossPulseSeconds);
    return FVector2f(float(T),float(.55*(1.-T)+.18));
}

TArray<float> LDWorldLabels::SpreadEdgeAngles(TConstArrayView<float> Angles,float MinGap)
{
    const auto Wrap=[](double Angle)
    {
        Angle=FMath::Fmod(Angle,UE_DOUBLE_TWO_PI);
        if(Angle<=-UE_DOUBLE_PI){Angle+=UE_DOUBLE_TWO_PI;}else if(Angle>UE_DOUBLE_PI){Angle-=UE_DOUBLE_TWO_PI;}
        return float(Angle);
    };
    const int32 Count=Angles.Num();
    TArray<float> Spread;Spread.Reserve(Count);
    for(const float Angle:Angles){Spread.Add(Wrap(Angle));}
    if(Count<2||!(MinGap>0.f)){return Spread;}
    const double Gap=FMath::Min(double(MinGap),UE_DOUBLE_TWO_PI/double(Count));
    // Round the circle in order, read as one run from the widest empty arc on.
    TArray<int32> Order;Order.Reserve(Count);
    for(int32 Index=0;Index<Count;++Index){Order.Add(Index);}
    Order.Sort([&Spread](int32 A,int32 B){return Spread[A]<Spread[B]||(Spread[A]==Spread[B]&&A<B);});
    int32 Cut=0;double Widest=-1.;
    for(int32 Step=0;Step<Count;++Step)
    {
        const double From=Spread[Order[Step]],To=Step+1<Count?double(Spread[Order[Step+1]]):double(Spread[Order[0]])+UE_DOUBLE_TWO_PI;
        if(To-From>Widest){Widest=To-From;Cut=(Step+1)%Count;}
    }
    TArray<double> Run;Run.SetNumZeroed(Count);
    for(int32 Step=0;Step<Count;++Step)
    {
        double Angle=Spread[Order[(Cut+Step)%Count]];
        if(Step>0){while(Angle<Run[Step-1]){Angle+=UE_DOUBLE_TWO_PI;}}
        Run[Step]=Angle;
    }
    // Clusters of neighbours closer than Gap merge and stand Gap apart round their mean, until no two clusters overlap.
    TArray<int32> Firsts,Members;TArray<double> Sums;
    for(int32 Step=0;Step<Count;++Step){Firsts.Add(Step);Members.Add(1);Sums.Add(Run[Step]);}
    const auto ClusterStart=[&](int32 Cluster){return Sums[Cluster]/Members[Cluster]-(Members[Cluster]-1)*.5*Gap;};
    for(bool bMerged=true;bMerged;)
    {
        bMerged=false;
        for(int32 Cluster=0;Cluster+1<Firsts.Num();++Cluster)
        {
            if(ClusterStart(Cluster)+Members[Cluster]*Gap<=ClusterStart(Cluster+1)+1e-9){continue;}
            Members[Cluster]+=Members[Cluster+1];Sums[Cluster]+=Sums[Cluster+1];
            Firsts.RemoveAt(Cluster+1);Members.RemoveAt(Cluster+1);Sums.RemoveAt(Cluster+1);
            bMerged=true;break;
        }
    }
    for(int32 Cluster=0;Cluster<Firsts.Num();++Cluster)
    {
        for(int32 Member=0;Member<Members[Cluster];++Member){Run[Firsts[Cluster]+Member]=ClusterStart(Cluster)+Member*Gap;}
    }
    // The run's two ends meeting across the cut: then all of them stand Gap apart round the mean of the whole run.
    if(Run[Count-1]-Run[0]>UE_DOUBLE_TWO_PI-Gap+1e-9)
    {
        double Sum=0.;for(const double Each:Sums){Sum+=Each;}
        const double First=Sum/Count-(Count-1)*.5*Gap;
        for(int32 Step=0;Step<Count;++Step){Run[Step]=First+Step*Gap;}
    }
    for(int32 Step=0;Step<Count;++Step){Spread[Order[(Cut+Step)%Count]]=Wrap(Run[Step]);}
    return Spread;
}

bool ULDWorldLabels::DrawnBarEnd(const FGuid& Handle,FVector2f& OutAt) const
{
    if(const FVector2f* Found=BarEnds.Find(Handle)){OutAt=*Found;return true;}
    return false;
}

bool LDWorldLabels::ComputeSilhouetteBounds(const FVector2f& HeadPx,const FVector2f& FootPx,float HalfWidthPx,FSlateRect& OutRect)
{
    if(!FMath::IsFinite(HeadPx.X)||!FMath::IsFinite(HeadPx.Y)||!FMath::IsFinite(FootPx.X)||!FMath::IsFinite(FootPx.Y)
        ||!FMath::IsFinite(HalfWidthPx)){return false;}
    const float Top=FMath::Min(HeadPx.Y,FootPx.Y);
    const float Bottom=FMath::Max(HeadPx.Y,FootPx.Y);
    const float Height=Bottom-Top;
    if(Height<6.f||Height>900.f){return false;}
    const float CentreX=(HeadPx.X+FootPx.X)*.5f;
    const float SafeHalfW=FMath::Clamp(HalfWidthPx,FMath::Max(6.f,Height*.18f),Height*.55f);
    OutRect=FSlateRect(CentreX-SafeHalfW,Top,CentreX+SafeHalfW,Bottom);
    return true;
}

bool LDWorldLabels::IsChestOccludedByStaticWorld(const UWorld& World,const FVector& CameraLocation,
    const FVector& PresentedFeet,const AActor* IgnoredBody)
{
    FCollisionQueryParams Params(SCENE_QUERY_STAT(LDWorldLabelsOcclusion),false);
    Params.AddIgnoredActor(World.GetDefaultBrush());
    if(IsValid(IgnoredBody)){Params.AddIgnoredActor(IgnoredBody);}
    const FVector Chest=PresentedFeet+FVector(0.,0.,90.);
    for(int32 Attempt=0;Attempt<16;++Attempt)
    {
        FHitResult Hit;
        if(!World.LineTraceSingleByChannel(Hit,CameraLocation,Chest,ECC_Visibility,Params)||!Hit.bBlockingHit)
        {
            return false;
        }
        const AActor* HitActor=Hit.GetActor();
        const UPrimitiveComponent* Comp=Hit.GetComponent();
        if(!Comp||Comp->Mobility==EComponentMobility::Movable||Cast<APawn>(HitActor))
        {
            if(Comp){Params.AddIgnoredComponent(Comp);}
            if(HitActor&&Cast<APawn>(HitActor)){Params.AddIgnoredActor(HitActor);}
            else if(!Comp&&HitActor){Params.AddIgnoredActor(HitActor);}
            if(!Comp&&!HitActor){return false;}
            continue;
        }
        return true;
    }
    return false;
}

namespace
{
    struct FGroundOccluder
    {
        const ULDHumanoidVisualComponent* Body;
        FBox Bounds;
    };

    // Keep continuous strokes batched and break them at the viewport edge or the edge of observed sight.
    struct FGroundInk
    {
        const FGeometry& Geometry;
        FSlateWindowElementList& Elements;
        const FLDWorldProjector& Projector;
        const ALDWorldViewRelay* Relay;
        const FLDWorldView* Frame;
        FBox2D CoverageBounds;
        FVector2D Scale;
        int32 Layer;
        FVector Camera = FVector::ZeroVector;
        TConstArrayView<FGroundOccluder> Occluders;
        LDWorldLabels::FRingOcclusionCache* RingCache = nullptr;
        // Phase 2C danger frames: their terms (content PRESENTATION.Threat*) and the local body's feet (bObserver false: none).
        LDCastLook::FDangerTerms Danger;
        FVector ObserverFoot = FVector::ZeroVector;
        bool bObserver = false;
        // The aim decals carry the own ground warnings (LDWorldLabels::CollectOwnGroundMarks): no outline for them here.
        bool bOwnDecals = false;

        void Path(TArrayView<const FVector> Points, const FLinearColor& Color, float Thickness, bool bClipToSight = false) const
        {
            TArray<FVector2f> Run;
            if (Points.Num() > 2) { Run.Reserve(Points.Num()); }
            const FVector2D Min(-6., -6.), Max = Geometry.GetLocalSize() + FVector2D(6., 6.);
            const auto Flush = [&]()
            {
                LDWorldIndicatorStyle::BandedLines(Elements, Layer, Geometry.ToPaintGeometry(), Run, Color, Thickness);
                Run.Reset();
            };
            // A segment's end is the next one's start: each point is projected once.
            FVector Projected = FVector::ZeroVector;
            FVector2D ProjectedAt = FVector2D::ZeroVector;
            bool bHaveProjected = false, bProjected = false;
            const auto Project = [&](const FVector& Point, FVector2D& Out)
            {
                if (bHaveProjected && Point == Projected) { Out = ProjectedAt; return bProjected; }
                bHaveProjected = true;
                bProjected = Projector.Project(Point, Out);
                Projected = Point;
                ProjectedAt = Out;
                return bProjected;
            };
            const auto Segment = [&](const FVector& A, const FVector& B)
            {
                FVector2D P, Q;
                if (bClipToSight && Relay && Frame)
                {
                    const int32 Index = LDObservation::CoverageIndex(CoverageBounds, FVector2D((A + B) * .5));
                    if (!LDObservation::CoverageBit(Frame->Footprint.CurrentBits, Index)) { Flush(); return; }
                }
                if (!Project(A, P) || !Project(B, Q)) { Flush(); return; }
                P *= Scale;
                Q *= Scale;
                if (P.ContainsNaN() || Q.ContainsNaN() || !LDOrderRules::ClipViewportSegment(P, Q, Min, Max)) { Flush(); return; }
                if (Run.IsEmpty() || FVector2D::DistSquared(FVector2D(Run.Last()), P) > 1.)
                {
                    Flush();
                    Run.Add(FVector2f(P));
                }
                Run.Add(FVector2f(Q));
            };
            for (int32 Index = 1; Index < Points.Num(); ++Index)
            {
                const FVector& A = Points[Index - 1];
                const FVector& B = Points[Index];
                const int32 Steps = FMath::Clamp(FMath::CeilToInt32(FVector::Dist(A, B) / 70.), 1, 64);
                for (int32 Step = 0; Step < Steps; ++Step)
                {
                    Segment(FMath::Lerp(A, B, double(Step) / Steps), Step + 1 == Steps ? B : FMath::Lerp(A, B, double(Step + 1) / Steps));
                }
            }
            Flush();
        }

        bool IsGroundPointVisible(const FVector& Point, TConstArrayView<FGroundOccluder> Near) const
        {
            const FVector Ray = Point - Camera;
            for (const FGroundOccluder& Occluder : Near)
            {
                if (!FMath::LineBoxIntersection(Occluder.Bounds, Camera, Point, Ray)) { continue; }
                if (Occluder.Body->BlocksPresentedModel(Camera, Point)) { return false; }
            }
            return true;
        }

        void Arc(const FVector& Centre, double Radius, double Heading, double HalfAngle, const FLinearColor& Color,
            float Thickness, bool bClipToSight = false, bool bUnderBodies = false) const
        {
            if (Radius <= 1. || HalfAngle <= 0.) { return; }
            const int32 Steps = FMath::Clamp(FMath::CeilToInt32(2. * HalfAngle * Radius / (bUnderBodies ? 6. : 18.)), 8, 96);
            TArray<FVector, TInlineAllocator<97>> Points;
            for (int32 Index = 0; Index <= Steps; ++Index)
            {
                const double Angle = Heading + HalfAngle * (2. * Index / Steps - 1.);
                Points.Add(Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * Radius);
            }
            if (!bUnderBodies || Occluders.IsEmpty())
            {
                Path(Points, Color, Thickness, bClipToSight);
                return;
            }

            TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldGroundRingOcclusion);
            // Only bodies whose bounds meet a triangle of the camera and two neighbouring points can hide any of the arc
            // (every ray below, refinements included, lies in one): the others neither cut it nor invalidate its cache.
            TArray<FGroundOccluder, TInlineAllocator<16>> Near;
            for (const FGroundOccluder& Occluder : Occluders)
            {
                for (int32 Index = 1; Index < Points.Num(); ++Index)
                {
                    if (LDWorldLabels::TriangleTouchesBox(Occluder.Bounds, Camera, Points[Index - 1], Points[Index])) { Near.Add(Occluder); break; }
                }
            }
            if (Near.IsEmpty())
            {
                Path(Points, Color, Thickness, bClipToSight);
                return;
            }
            TArray<int64, TInlineAllocator<64>> Key;
            if (RingCache)
            {
                const auto Cell = [&Key](const FVector& At)
                {
                    for (int32 Axis = 0; Axis < 3; ++Axis) { Key.Add(int64(FMath::FloorToDouble(At[Axis] / 2.))); }
                };
                Cell(Camera);
                Cell(Centre);
                Key.Add(FMath::RoundToInt64(Radius * 100.));
                Key.Add(FMath::RoundToInt64(Heading * 1e6));
                Key.Add(FMath::RoundToInt64(HalfAngle * 1e6));
                Key.Add(Steps);
                for (const FGroundOccluder& Occluder : Near)
                {
                    Key.Add(int64(UPTRINT(Occluder.Body)));
                    Cell(Occluder.Bounds.Min);
                    Cell(Occluder.Bounds.Max);
                }
                for (LDWorldLabels::FRingOcclusionCache::FEntry& Entry : RingCache->Entries)
                {
                    if (Entry.Key.Num() != Key.Num() || FMemory::Memcmp(Entry.Key.GetData(), Key.GetData(), Key.Num() * sizeof(int64)) != 0) { continue; }
                    Entry.Frame = GFrameCounter;
                    for (const TArray<FVector>& Run : Entry.Runs) { Path(Run, Color, Thickness, bClipToSight); }
                    return;
                }
            }
            TArray<TArray<FVector>, TInlineAllocator<4>> Runs;
            const auto Emit = [&](TArrayView<const FVector> Run)
            {
                Path(Run, Color, Thickness, bClipToSight);
                if (RingCache) { Runs.AddDefaulted_GetRef().Append(Run.GetData(), Run.Num()); }
            };
            // A ray ends on the ground stroke, so a body further away cannot cut its nearer arc. Refine
            // crossings in world space to avoid a whole segment popping on and off during locomotion.
            TArray<FVector, TInlineAllocator<97>> VisibleRun;
            bool bPreviousVisible = IsGroundPointVisible(Points[0], Near);
            if (bPreviousVisible) { VisibleRun.Add(Points[0]); }
            for (int32 Index = 1; Index < Points.Num(); ++Index)
            {
                const FVector& Point = Points[Index];
                const bool bVisible = IsGroundPointVisible(Point, Near);
                if (bVisible != bPreviousVisible)
                {
                    FVector Visible = bVisible ? Point : Points[Index - 1];
                    FVector Hidden = bVisible ? Points[Index - 1] : Point;
                    for (int32 Refine = 0; Refine < 4; ++Refine)
                    {
                        const FVector Between = (Visible + Hidden) * .5;
                        if (IsGroundPointVisible(Between, Near)) { Visible = Between; }
                        else { Hidden = Between; }
                    }
                    if (bPreviousVisible)
                    {
                        VisibleRun.Add(Visible);
                        Emit(VisibleRun);
                        VisibleRun.Reset();
                    }
                    else { VisibleRun.Add(Visible); }
                }
                if (bVisible) { VisibleRun.Add(Point); }
                bPreviousVisible = bVisible;
            }
            if (VisibleRun.Num() > 1) { Emit(VisibleRun); }
            if (!RingCache) { return; }
            // Entries not drawn last frame are dropped; the rest stay small (the own ring and the pointer's rings).
            RingCache->Entries.RemoveAll([](const LDWorldLabels::FRingOcclusionCache::FEntry& Entry) { return Entry.Frame + 1 < GFrameCounter; });
            if (RingCache->Entries.Num() >= 16) { RingCache->Entries.RemoveAt(0); }
            LDWorldLabels::FRingOcclusionCache::FEntry& Stored = RingCache->Entries.AddDefaulted_GetRef();
            Stored.Key.Append(Key);
            for (TArray<FVector>& Run : Runs) { Stored.Runs.Add(MoveTemp(Run)); }
            Stored.Frame = GFrameCounter;
        }

        void Ring(const ALDPointerFeedback::FRing& Mark) const
        {
            if (Mark.bBrackets)
            {
                for (int32 Edge = 0; Edge < 4; ++Edge)
                {
                    Arc(Mark.Centre, Mark.Radius, (Edge + .5) * UE_DOUBLE_HALF_PI, UE_DOUBLE_PI / 7.,
                        Mark.Color, Mark.Thickness, false, Mark.bUnderBodies);
                }
                return;
            }
            Arc(Mark.Centre, Mark.Radius, 0., UE_DOUBLE_PI, Mark.Color, Mark.Thickness, false, Mark.bUnderBodies);
        }

        void Corridor(const FVector& Start, const FVector& Direction, double Length, double Width,
            const FLinearColor& Color, float Thickness, bool bClipToSight) const
        {
            if (Length <= 1. || Width <= 0.) { return; }
            const FVector End = Start + Direction * Length;
            const FVector Side(-Direction.Y * Width, Direction.X * Width, 0.);
            const FVector Outline[] = {Start - Side, End - Side, End + Side, Start + Side, Start - Side};
            const FVector Spine[] = {Start, End};
            Path(Outline, Color, Thickness, bClipToSight);
            Path(Spine, Color.CopyWithNewOpacity(Color.A * .36f), 1.1f, bClipToSight);
        }
    };

    void PaintWindup(const FGroundInk& Ink, const ULDHumanoidVisualComponent* Body, bool bOwn, bool bLocksObserver)
    {
        ULDHumanoidVisualComponent::FGroundWindup Tell;
        if (!Body || !Body->ReadGroundWindup(Tell)) { return; }
        if (Tell.ComboStep != 0)
        {
            // This is a targeted strike. A short chevron shows the windup's direction without advertising an area hit.
            const FVector Feet = Tell.Feet + FVector(0, 0, 3);
            const float Opacity = .58f + .37f * Tell.Progress;
            const FLinearColor Color = (bOwn ? LDInk::GroundOwn : LDInk::GroundEnemy).CopyWithNewOpacity(Opacity);
            const FVector Side(-Tell.Forward.Y, Tell.Forward.X, 0.);
            const FVector Root = Feet + Tell.Forward * 65.;
            const FVector Arrow[] = {Root - Side * 27., Root + Tell.Forward * 28., Root + Side * 27.};
            Ink.Path(Arrow, Color, Tell.ComboStep == 3 ? 2.7f : 2.05f);
            return;
        }
        // Phase 2C danger frame (LDCastLook::DangerFrameOf): a heavy move (Review1-A: a 王牌·E, a hard control or grab, or a push
        // of at least COMBAT.CommitDisplaceCm) draws thin outlines and a scan line
        // sweeping its inside with the windup (never a solid fill), in crimson or burnt orange only, lifted over the element
        // decals; another body's frame dims only when its danger shape stays clear of the local body (P3-C: the signed clearance
        // from the local body to the release's shape, 0 inside it; a C-12 lock on the local body always counts as inside).
        LDCastLook::FDangerProbe Probe;
        if (Ink.bObserver)
        {
            Probe.CasterCm = FVector::Dist2D(Ink.ObserverFoot, Tell.Feet);
            Probe.ClearanceCm = LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Tell.Cast, Tell.Feet, Tell.Forward, nullptr, bLocksObserver),
                Ink.ObserverFoot, LDCastLook::LocalBodyRadiusCm);
        }
        const LDCastLook::FDangerFrame Danger = LDCastLook::DangerFrameOf(Tell.Cast, bOwn, Probe, Ink.Danger);
        const bool bHeavy = Danger.bFrame;
        const FVector Feet = Tell.Feet + FVector(0, 0, 3. + (bHeavy ? Danger.LiftCm : 0.));
        const float Opacity = (.58f + .37f * Tell.Progress) * (bHeavy ? Danger.Opacity : 1.f);
        const double Scan = FMath::Clamp(double(Tell.Progress), 0., 1.);
        const FVector Side(-Tell.Forward.Y, Tell.Forward.X, 0.);
        // S6: a windup long enough to read gets a bright caliper closing on the outer frame; they meet at the release.
        const LDHudNext::FCaliper Caliper = LDHudNext::CaliperOf(bHeavy, Tell.WindupSeconds, Tell.Progress);
        // The aim decals carry the windup areas and corridors (another body's as a threat); a heavy move's danger frame on
        // another body keeps its outlines, caliper and scan over them.
        const bool bDecals = Ink.bOwnDecals && (bOwn || !bHeavy);
        const auto CaliperInk = [&](const FLinearColor& Color)
        { return FMath::Lerp(Color, FLinearColor::White, .45f + .55f * Caliper.Flash).CopyWithNewOpacity(FMath::Min(1.f, Opacity + .2f)); };
        for (const LDSliceVfx::FCastLayer& Layer : LDSliceVfx::CastLayers(Tell.Cast, LDSliceVfx::ECastPhase::Telegraph, bOwn))
        {
            const FLinearColor Color = (bHeavy ? Danger.Ink : LDSliceVfx::CastInkOf(Layer.Ink, Tell.Cast, LDSliceVfx::FLook())).CopyWithNewOpacity(Opacity);
            if (bDecals && (Layer.bAlong || Layer.Anchor != LDSliceVfx::ECastAnchor::Hand)) { continue; }
            if (Layer.bAlong)
            {
                const double Reach = Tell.Cast.ReachCm;
                Ink.Corridor(Feet, Tell.Forward, Reach, Layer.Width, Caliper.Flash > 0.f ? CaliperInk(Color) : Color, bHeavy ? 1.7f + 1.3f * Caliper.Flash : 2.f, !bOwn);
                if (Caliper.bShown && Reach > 1. && Layer.Width > 1.)
                {
                    // The caliper closes across the band: from the spine out to the band's sides.
                    for (const double Way : {-1., 1.})
                    {
                        const FVector Off = Side * (Way * Layer.Width * Caliper.Share);
                        const FVector Rail[] = {Feet + Off, Feet + Tell.Forward * Reach + Off};
                        Ink.Path(Rail, CaliperInk(Color), 2.3f, !bOwn);
                    }
                }
                if (bHeavy && Reach > 1.)
                {
                    // The scan: faint hatches behind it, the bright line at the windup's progress.
                    for (const double At : {.25, .5, .75})
                    {
                        if (At >= Scan) { break; }
                        const FVector Mid = Feet + Tell.Forward * (Reach * At);
                        const FVector Hatch[] = {Mid - Side * Layer.Width, Mid + Side * Layer.Width};
                        Ink.Path(Hatch, Color.CopyWithNewOpacity(Opacity * .3f), 1.f, !bOwn);
                    }
                    const FVector Mid = Feet + Tell.Forward * (Reach * Scan);
                    const FVector Line[] = {Mid - Side * Layer.Width, Mid + Side * Layer.Width};
                    Ink.Path(Line, Color, 1.4f, !bOwn);
                }
            }
            else if (Layer.Anchor == LDSliceVfx::ECastAnchor::Hand)
            {
                const FVector Front = Feet + Tell.Forward * 75.;
                const FVector Aim[] = {Front - Side * 25., Front + Tell.Forward * 26., Front + Side * 25.};
                Ink.Path(Aim, Color, bHeavy ? 1.7f : 2.f);
            }
            else
            {
                Ink.Arc(Feet, Layer.Width, 0., UE_DOUBLE_PI, Caliper.Flash > 0.f ? CaliperInk(Color) : Color, 1.7f + 1.3f * Caliper.Flash, !bOwn);
                if (Caliper.bShown && Layer.Width > 1.)
                {
                    Ink.Arc(Feet, Layer.Width * Caliper.Share, 0., UE_DOUBLE_PI, CaliperInk(Color), 2.3f, !bOwn);
                }
                if (bHeavy && Layer.Width > 1.)
                {
                    for (const double At : {.25, .5, .75})
                    {
                        if (At >= Scan) { break; }
                        Ink.Arc(Feet, Layer.Width * At, 0., UE_DOUBLE_PI, Color.CopyWithNewOpacity(Opacity * .3f), 1.f, !bOwn);
                    }
                    Ink.Arc(Feet, Layer.Width * Scan, 0., UE_DOUBLE_PI, Color, 1.4f, !bOwn);
                }
            }
        }
        if (Tell.bCommit && !bHeavy)
        {
            Ink.Arc(Feet, 150., 0., UE_DOUBLE_PI, LDInk::GroundArc.CopyWithNewOpacity(Opacity), 2.6f, !bOwn);
        }
    }

    void PaintObservedGround(const FGroundInk& Ink, const FLDObservedProjectileView& Effect, FLinearColor Color, double Remaining)
    {
        using ELook = ELDObservedProjectileLook;
        const FVector Centre = FVector(Effect.PositionCm);
        const double Heading = FMath::DegreesToRadians(double(Effect.Heading) * 360. / 65536.);
        const FVector Forward(FMath::Cos(Heading), FMath::Sin(Heading), 0.);
        const double TimeLeft = FMath::Clamp(Remaining, 0., 1.);
        Color.A = Remaining > 0. ? .92f : .80f;
        if (Remaining > 0.)
        {
            Color = FMath::Lerp(Color, LDInk::GroundFlash, float(.18 + .46 * (1. - TimeLeft)));
        }
        const bool bClipToSight = !Effect.bOwn;
        // The aim decals carry every ground indicator (own, another's landing, a cone warning) while they are live.
        if (Ink.bOwnDecals) { return; }
        const float Thickness = Remaining > 0. ? 2.3f : 1.75f;
        if (Effect.Look == ELook::LineWarning || Effect.Look == ELook::Road || Effect.Look == ELook::CordonTape)
        {
            // A link line (连线) between two creations reads apart from a cordon tape: violet, not the tape's yellow.
            if (Effect.Look == ELook::CordonTape && Effect.Creation == uint8(LDObservation::CreationLinkLine) && !LDMechanicFeel::Legacy())
            { Color = FMath::Lerp(Color, FLinearColor(.62f, .36f, 1.f, Color.A), .7f); }
            const FVector Start = Effect.Look == ELook::LineWarning ? Centre : Centre - Forward * (Effect.LengthCm * .5);
            Ink.Corridor(Start, Forward, Effect.LengthCm, Effect.RadiusCm, Color, Thickness, bClipToSight);
            return;
        }
        if (Effect.Look == ELook::ConeWarning)
        {
            const double HalfAngle = FMath::DegreesToRadians(Effect.AngleDegrees * .5);
            const auto Rim = [&](double Angle) { return Centre + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * Effect.RadiusCm; };
            const FVector Sides[] = {Rim(Heading - HalfAngle), Centre, Rim(Heading + HalfAngle)};
            Ink.Path(Sides, Color, Thickness, bClipToSight);
            Ink.Arc(Centre, Effect.RadiusCm, Heading, HalfAngle, Color, Thickness, bClipToSight);
            return;
        }

        Ink.Arc(Centre, Effect.RadiusCm, 0., UE_DOUBLE_PI, Color, Thickness, bClipToSight);
        Ink.Arc(Centre, Effect.InnerRadiusCm, 0., UE_DOUBLE_PI, Color.CopyWithNewOpacity(.72f), 1.6f, bClipToSight);
        if (Remaining <= 0. || Effect.RadiusCm <= 1.f) { return; }
        // The outer rim is the threat's footprint. The inner pulse and the descending chevron mark touchdown.
        const double CountdownRadius = Effect.RadiusCm * FMath::Lerp(.18, .82, TimeLeft);
        Ink.Arc(Centre, CountdownRadius, 0., UE_DOUBLE_PI, Color.CopyWithNewOpacity(.56f), 1.4f, bClipToSight);
        const FVector ToCamera = (Ink.Camera - Centre).GetSafeNormal2D();
        const FVector Side(-ToCamera.Y, ToCamera.X, 0.);
        const FVector Tip = Centre + FVector(0, 0, 6. + 64. * FMath::Square(TimeLeft));
        const FVector Crown = Tip + FVector(0, 0, 21.);
        const FVector Drop[] = {Crown - Side * 12., Tip, Crown + Side * 12.};
        Ink.Path(Drop, Color, 1.9f, bClipToSight);
    }

    void PaintGroundIndicators(FGroundInk Ink, const ALDPlayerController& PC, const ALDCharacter* OwnBody)
    {
        FRotator ViewRotation;
        PC.GetPlayerViewPoint(Ink.Camera, ViewRotation);
        TArray<FGroundOccluder, TInlineAllocator<16>> Occluders;
        // Chain hops' links (LDMechanicFeel): body to body in the element's ink over everything, a dark edge under it and a
        // light core, running out from the first body in 80 ms and fading over the last 200 ms.
        const double LinkNow = PC.GetWorld() ? PC.GetWorld()->GetTimeSeconds() : 0.;
        for (const FLDMechanicLinkFlash& Link : PC.MechanicLinks)
        {
            const double LinkAge = LinkNow - Link.StartSec;
            if (LinkAge < 0. || LinkAge > LDMechanicFeel::LinkSeconds) { continue; }
            const float Fade = LinkAge < LDMechanicFeel::LinkSeconds - .2 ? 1.f : float((LDMechanicFeel::LinkSeconds - LinkAge) / .2);
            const FVector Run[] = {Link.From, FMath::Lerp(Link.From, Link.To, FMath::Clamp(LinkAge / .08, 0., 1.))};
            Ink.Path(MakeArrayView(Run), FLinearColor(0.f, 0.f, 0.f, .55f * Fade), 10.f);
            Ink.Path(MakeArrayView(Run), Link.Ink.CopyWithNewOpacity(Fade), 6.f);
            Ink.Path(MakeArrayView(Run), FMath::Lerp(Link.Ink, FLinearColor::White, .55f).CopyWithNewOpacity(Fade), 2.f);
        }
        const auto PaintBody = [&](const ULDHumanoidVisualComponent* Body, bool bOwn, bool bLocksObserver)
        {
            FBox Bounds;
            if (Body && Body->ReadGroundIndicatorOccluder(Bounds)) { Occluders.Add({Body, Bounds}); }
            PaintWindup(Ink, Body, bOwn, bLocksObserver);
        };

        if (OwnBody) { PaintBody(OwnBody->Body, true, false); }
        if (Ink.Relay && Ink.Frame)
        {
            for (const FLDObservedUnitView& Unit : Ink.Frame->Units)
            {
                // C-12: this caster's unit skill locks the local body now.
                const bool bLocksObserver = Ink.Frame->IncomingLocks.ContainsByPredicate(
                    [&Unit](const FLDObservedIncomingLock& Lock) { return Lock.SourceHandle == Unit.Handle; });
                PaintBody(Ink.Relay->ReadPresentedBody(Unit.Handle, Unit.ObservationEpoch), false, bLocksObserver);
            }
            for (const FLDObservedProjectileView& Projectile : Ink.Frame->Projectiles)
            {
                // S3: an area a completed recipe laid runs a thin breathing gold rim just outside its edge (every observer).
                if (Projectile.bRecipe && Projectile.RadiusCm > 1.f)
                {
                    const float Breath = .55f + .3f * FMath::Sin(float(FPlatformTime::Seconds()) * 2.f * PI * 1.2f);
                    Ink.Ring({FVector(Projectile.PositionCm) + FVector(0, 0, 3), double(Projectile.RadiusCm) + 6., LDBroadcast::Gold.CopyWithNewOpacity(Breath), 2.2f, true});
                }
                FLDObservedProjectileView Indicator;
                double Remaining;
                FLinearColor Color;
                if (Ink.Relay->ReadGroundIndicator(Projectile.Handle, Indicator, Remaining, Color))
                {
                    PaintObservedGround(Ink, Indicator, Color, Remaining);
                }
            }
        }

        Ink.Occluders = Occluders;
        if (OwnBody && OwnBody->Body && OwnBody->Body->CanShowImpact() && !Ink.bOwnDecals)
        {
            FVector Feet = OwnBody->PresentedLocation() - FVector(0, 0, OwnBody->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            FVector Floor;
            if (LDCreationGround::GroundNear(*OwnBody->GetWorld(), Feet, Floor)) { Feet.Z = Floor.Z; }
            const FLinearColor Roster = ULDHumanoidVisualComponent::ContenderTint(OwnBody->PresentationKey);
            const FLinearColor Tint = FMath::Lerp(Roster, LDInk::RosterWash, .28f).CopyWithNewOpacity(.91f);
            Ink.Ring({Feet + FVector(0, 0, 2), 62., Tint, 2.f, true});
        }
        if (const ALDPointerFeedback* Pointer = PC.Navigation ? PC.Navigation->PointerFeedback() : nullptr)
        {
            TArray<ALDPointerFeedback::FStroke> Strokes;
            TArray<ALDPointerFeedback::FRing> Rings;
            Pointer->ReadMarks(Strokes, Rings);
            for (const ALDPointerFeedback::FStroke& Stroke : Strokes)
            {
                const FVector Points[] = {Stroke.Start, Stroke.End};
                Ink.Path(Points, Stroke.Color, Stroke.Thickness);
            }
            for (const ALDPointerFeedback::FRing& Mark : Rings)
            {
                // The own targeted skill's reticle is the one lock mark on its unit: the older red clasp under it gives way.
                if (Mark.Unit.IsValid() && PC.HUDUI && PC.HUDUI->ShowsOwnLockOn(Mark.Unit)) { continue; }
                Ink.Ring(Mark);
            }
        }
    }
}

bool LDWorldLabels::bDevOwnAsThreat=false;

namespace
{
    // A body's windup areas and corridors as ground marks (the layers PaintWindup outlines): the own in its skill's one colour,
    // another's (or the own in the dev warning preview) as a threat; each carries the windup's run.
    // InSight (another body's windup): the observer's current sight, as the line pass clips (FGroundInk::Path): an area whose
    // centre is out of sight is dropped and a corridor ends where it leaves sight.
    using FInSight=TFunctionRef<bool(const FVector&)>;
    bool ClipCorridorToSight(LDAimDecal::FMark& Mark,FInSight InSight)
    {
        if(!InSight(Mark.At)){return false;}
        // Sampled every 40 cm from the start: the corridor keeps its run up to the last point still in sight.
        const FVector Along=FVector(Mark.Along.X,Mark.Along.Y,0.).GetSafeNormal();
        double Seen=0.;
        for(double At=40.;At<double(Mark.LengthCm);At+=40.)
        {
            if(!InSight(Mark.At+Along*At)){Mark.LengthCm=float(Seen);return Seen>1.;}
            Seen=At;
        }
        if(!InSight(Mark.At+Along*double(Mark.LengthCm))){Mark.LengthCm=float(Seen);}
        return Mark.LengthCm>1.f;
    }
    void CollectWindupMarks(const ULDHumanoidVisualComponent::FGroundWindup& Tell,const FLinearColor& OwnInk,bool bThreat,bool bOwnLayers,TArray<LDAimDecal::FMark>& Out,
        const TFunction<bool(const FVector&)>* InSight=nullptr,int8 Element=-1)
    {
        const FVector Feet=Tell.Feet+FVector(0,0,3);
        const float Progress=FMath::Clamp(Tell.Progress,0.f,1.f);
        const bool bSelfCast=LDCastLook::Delivery(Tell.Cast)==ELDDemoTargetMode::Self;
        bool bFirst=true;
        for(const LDSliceVfx::FCastLayer& Layer:LDSliceVfx::CastLayers(Tell.Cast,LDSliceVfx::ECastPhase::Telegraph,bOwnLayers))
        {
            // The first layer is the delivery's own warning (a flight's band, a self area); the rings after it (an accent, a
            // heavy commit) stand at the caster's feet and only a self cast strikes there.
            const bool bStrikes=bFirst||bSelfCast;
            bFirst=false;
            if((!Layer.bAlong&&Layer.Anchor==LDSliceVfx::ECastAnchor::Hand)||Layer.Width<=1.){continue;}
            LDAimDecal::FMark Mark;
            Mark.RunSeconds=Tell.WindupSeconds;
            Mark.bRelease=bStrikes;
            // The skill's one colour, as its aim showed it (never the faction's or a layer's own ink); a threat takes the danger ink,
            // at full strength from its first frame (a windup of a few frames has no time to fade in).
            Mark.Ink=OwnInk.CopyWithNewOpacity(bThreat?1.f:.75f+.25f*Progress);
            Mark.Pulse=.6f*Progress;
            Mark.Progress=Progress;
            Mark.bThreat=bThreat;
            Mark.Element=bThreat?int8(-1):Element;
            Mark.At=Feet;
            Mark.RadiusCm=float(Layer.Width);
            if(Layer.bAlong)
            {
                if(Tell.Cast.ReachCm<=1.f){continue;}
                Mark.Kind=LDAimDecal::EKind::Corridor;
                Mark.Along=Tell.Forward;
                Mark.LengthCm=Tell.Cast.ReachCm;
                if(InSight&&!ClipCorridorToSight(Mark,*InSight)){continue;}
            }
            else if(InSight&&!(*InSight)(Mark.At)){continue;}
            Out.Add(Mark);
        }
    }
}

void LDWorldLabels::CollectOwnGroundMarks(const ALDPlayerController& PC,const FLDDemoContentDefinitions* Content,TArray<LDAimDecal::FMark>& Out)
{
    const FLDOwnerState& Own=PC.OwnerState;
    if(Own.LifePhase!=ELDLifePhase::Alive){return;}
    // The windup: the same layers PaintWindup outlines, brightening as the release nears.
    const ALDCharacter* OwnBody=Cast<ALDCharacter>(PC.GetPawn());
    FVector OwnFeet=FVector::ZeroVector;
    // The own feet's standing ring (the roster's ink washed), as PaintGroundIndicators drew it.
    if(OwnBody&&OwnBody->Body&&OwnBody->Body->CanShowImpact())
    {
        FVector Feet=OwnBody->PresentedLocation()-FVector(0,0,OwnBody->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        FVector Floor;
        if(LDCreationGround::GroundNear(*OwnBody->GetWorld(),Feet,Floor)){Feet.Z=Floor.Z;}
        OwnFeet=Feet;
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Foot;Mark.At=Feet;Mark.RadiusCm=62.f;Mark.Strength=.5f;
        Mark.Ink=FMath::Lerp(ULDHumanoidVisualComponent::ContenderTint(OwnBody->PresentationKey),LDInk::RosterWash,.28f).CopyWithNewOpacity(.85f);
        Out.Add(Mark);
    }
    ULDHumanoidVisualComponent::FGroundWindup Tell;
    if(OwnBody&&OwnBody->Body&&OwnBody->Body->ReadGroundWindup(Tell)&&Tell.ComboStep==0)
    {
        // The own skill being cast (the authority's ActionEntry) gives its one colour; the public cast's elements otherwise.
        const uint8 CastElement=PC.HUDUI&&PC.CombatView.ActionEntry!=ELDCombatEntry::None?PC.HUDUI->OwnEntryElement(PC.CombatView.ActionEntry)
            :LDObservation::MainElementOf(Tell.Cast.Elements);
        CollectWindupMarks(Tell,LDHudNext::OwnSkillInk(CastElement),bDevOwnAsThreat,!bDevOwnAsThreat,Out,nullptr,int8(CastElement<6?CastElement:0));
    }
    // The own shots in flight: each landing (or line) the ground pass would outline, brightening toward its touchdown.
    const ALDWorldViewRelay* Relay=PC.LocalView();
    const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
    const FLDWorldView* Frame=Read.Frame&&Read.Status==ELDObservedViewStatus::Current&&Read.Frame->MatchGeneration==Own.Match&&Read.Frame->ObserverLife==Own.Life?Read.Frame:nullptr;
    if(!Frame){return;}
    // Another player's marks keep to the observer's current sight, as the line pass clipped them (FGroundInk::Path).
    const FBox2D Coverage=LDObservation::MapCoverageBounds(PC.GetWorld());
    const TFunction<bool(const FVector&)> InSight=[Frame,Coverage](const FVector& Point)
    {return LDObservation::CoverageBit(Frame->Footprint.CurrentBits,LDObservation::CoverageIndex(Coverage,FVector2D(Point)));};
    // Other players' windups (every presented body; a basic attack's combo chevron stays a line) and a lock on the local body.
    for(const FLDObservedUnitView& Unit:Frame->Units)
    {
        const ULDHumanoidVisualComponent* Caster=Relay->ReadPresentedBody(Unit.Handle,Unit.ObservationEpoch);
        ULDHumanoidVisualComponent::FGroundWindup Other;
        if(!Caster||(OwnBody&&Caster==OwnBody->Body)||!Caster->ReadGroundWindup(Other)||Other.ComboStep!=0){continue;}
        CollectWindupMarks(Other,LDAimDecal::ThreatInk(1.f),true,false,Out,&InSight);
        const bool bLocksOwn=Frame->IncomingLocks.ContainsByPredicate([&Unit](const FLDObservedIncomingLock& Lock){return Lock.SourceHandle==Unit.Handle;});
        if(bLocksOwn&&OwnBody)
        {
            LDAimDecal::FMark Lock;Lock.Kind=LDAimDecal::EKind::Lock;Lock.At=OwnFeet+FVector(0,0,3);Lock.RadiusCm=62.f;
            Lock.Ink=LDAimDecal::ThreatInk(.95f);Lock.bThreat=true;Lock.Progress=FMath::Clamp(Other.Progress,0.f,1.f);Lock.RunSeconds=Other.WindupSeconds;
            Out.Add(Lock);
        }
    }
    // A living Boss stands in its slow dark-gold pulse (B3): a steady inner ring and a swelling, fading outer one.
    for(const FLDObservedUnitView& Unit:Frame->Units)
    {
        const FLDDemoMonsterDefinition* Monster=Content&&!Unit.bPeddler&&!Unit.bRestDummy?Content->Monsters.FindByPredicate([&Unit](const FLDDemoMonsterDefinition& M)
            {return M.NativeId==Unit.CreatureId;}):nullptr;
        const bool bBoss=(Monster&&Monster->Tier==ELDDemoCampTier::Boss)||(Unit.Kind!=ELDObservedUnitKind::Contender&&Unit.CreatureId==uint8(ELDDemoMonsterId::MonsterDean));
        if(!bBoss||Unit.Health.CurrentP2==0){continue;}
        const FVector2f Pulse=LDWorldLabels::BossPulse(FPlatformTime::Seconds());
        const FLinearColor DarkGold(.62f,.44f,.10f,1.f);
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Foot;Mark.At=FVector(Unit.FeetCm)+FVector(0,0,3);
        Mark.RadiusCm=float(LDWorldLabels::BossRingCm);Mark.Ink=DarkGold.CopyWithNewOpacity(.75f);
        Out.Add(Mark);
        Mark.RadiusCm=float(LDWorldLabels::BossRingCm+LDWorldLabels::BossRingSwellCm*Pulse.X);Mark.Ink=DarkGold.CopyWithNewOpacity(Pulse.Y);Mark.Strength=.5f;
        Out.Add(Mark);
    }
    using ELook=ELDObservedProjectileLook;
    const int32 FirstLanding=Out.Num();
    for(const FLDObservedProjectileView& Projectile:Frame->Projectiles)
    {
        FLDObservedProjectileView Effect;
        double Remaining,Span=0.;
        FLinearColor Color;
        if(!Relay->ReadGroundIndicator(Projectile.Handle,Effect,Remaining,Color,&Span)||Effect.RadiusCm<=1.f){continue;}
        const bool bCone=Effect.Look==ELook::ConeWarning;
        const double TimeLeft=FMath::Clamp(Remaining,0.,1.);
        // The run to touchdown over the whole warning as this view first saw it (one sweep from where it appears, never a
        // jump in at the last second's share); without a span, over its last second.
        const double RunLeft=Span>0.?FMath::Clamp(Remaining/FMath::Max(Span,Remaining),0.,1.):TimeLeft;
        LDAimDecal::FMark Mark;
        // An own landing is the skill's one colour from its elements (never the own-effect green blend); another's landing, a
        // cone warning (and the own in the dev warning preview) take the danger ink, closing over the last second to touchdown.
        const bool bThreat=bCone||!Effect.bOwn||bDevOwnAsThreat;
        const uint8 OwnElement=LDObservation::MainElementOf(Effect.Elements)!=0?LDObservation::MainElementOf(Effect.Elements)
            :PC.HUDUI?PC.HUDUI->RecentOwnCastElement():uint8(0);
        Mark.Ink=(bThreat?LDAimDecal::ThreatInk(1.f):LDHudNext::OwnSkillInk(OwnElement)).CopyWithNewOpacity(Remaining>0.?.92f:.8f);
        Mark.bThreat=bThreat;
        Mark.Element=bThreat?int8(-1):int8(OwnElement<6?OwnElement:0);
        Mark.Pulse=Remaining>0.?float(.5*(1.-TimeLeft)):0.f;
        Mark.Progress=Remaining>0.?float(1.-RunLeft):-1.f;
        Mark.RunSeconds=Remaining>0.&&Span>0.?float(FMath::Max(Span,Remaining)):0.f;
        Mark.RadiusCm=Effect.RadiusCm;
        const FVector Centre=FVector(Effect.PositionCm);
        if(bCone)
        {
            const double Heading=FMath::DegreesToRadians(double(Effect.Heading)*360./65536.);
            Mark.Kind=LDAimDecal::EKind::Cone;Mark.At=Centre;Mark.Along=FVector(FMath::Cos(Heading),FMath::Sin(Heading),0.);
            Mark.HalfAngleDeg=Effect.AngleDegrees*.5f;
        }
        else if(Effect.Look==ELook::LineWarning||Effect.Look==ELook::Road||Effect.Look==ELook::CordonTape||Effect.Look==ELook::BagWall)
        {
            const double Heading=FMath::DegreesToRadians(double(Effect.Heading)*360./65536.);
            const FVector Forward(FMath::Cos(Heading),FMath::Sin(Heading),0.);
            if(Effect.LengthCm<=1.f){continue;}
            Mark.Kind=LDAimDecal::EKind::Corridor;
            Mark.At=Effect.Look==ELook::LineWarning?Centre:Centre-Forward*(Effect.LengthCm*.5);
            Mark.Along=Forward;
            Mark.LengthCm=Effect.LengthCm;
            // Mechanics phase 2: a rising wall's footprint as wide as the strip it shoulders bodies out of.
            if(Effect.Look==ELook::BagWall){Mark.RadiusCm=Effect.RadiusCm+35.f;}
            if(Effect.Look==ELook::CordonTape&&Effect.Creation==uint8(LDObservation::CreationLinkLine)&&!LDMechanicFeel::Legacy())
            {
                // The own colour reads the mark's element first (no element: white), so the link drops it and carries violet.
                Mark.Ink=bThreat?FMath::Lerp(Mark.Ink,FLinearColor(.62f,.36f,1.f,Mark.Ink.A),.7f):FLinearColor(.62f,.36f,1.f,Mark.Ink.A);
                Mark.Element=-1;
            }
            if(!Effect.bOwn&&!ClipCorridorToSight(Mark,InSight)){continue;}
        }
        else{Mark.At=Centre;}
        // Another's landing or cone shows only while its centre (a cone's apex) is in sight.
        if(!Effect.bOwn&&Mark.Kind!=LDAimDecal::EKind::Corridor&&!InSight(Mark.At)){continue;}
        Out.Add(Mark);
    }
    // Mechanics phase 2: the owner's armed spring traps show which way each throws (a faint arrow its own colour); others see
    // only the plate.
    for(const FLDObservedProjectileView& Projectile:Frame->Projectiles)
    {
        if(!Projectile.bOwn||(Projectile.Look!=ELook::FlyerArmed&&Projectile.Look!=ELook::FlyerArming)||LDMechanicFeel::Legacy()){continue;}
        const double Heading=FMath::DegreesToRadians(double(Projectile.Heading)*360./65536.);
        LDAimDecal::FMark Arrow;Arrow.Kind=LDAimDecal::EKind::Corridor;Arrow.At=FVector(Projectile.PositionCm)+FVector(0,0,3);
        Arrow.Along=FVector(FMath::Cos(Heading),FMath::Sin(Heading),0.);Arrow.RadiusCm=14.f;Arrow.LengthCm=150.f;Arrow.Strength=.9f;Arrow.Fill=.22f;
        // An element's own colour; without one the own creation blue (white is lost on the pale street).
        const uint8 TrapElement=LDObservation::MainElementOf(Projectile.Elements);
        Arrow.Ink=(TrapElement!=0?LDHudNext::OwnSkillInk(TrapElement):FLinearColor(.16f,.58f,1.f)).CopyWithNewOpacity(.9f);
        Arrow.Element=TrapElement!=0?int8(TrapElement<6?TrapElement:0):int8(-1);
        Out.Add(Arrow);
    }
    // A fanned throw's landings (天女散花) in flight: the one in the middle of them is the main landing, the others are drawn as
    // its fanned secondaries, as the aim drew them (dimmer, no pack effects).
    TArray<int32,TInlineAllocator<6>> OwnLandings;
    for(int32 Index=FirstLanding;Index<Out.Num();++Index)
    {
        if(Out[Index].Kind==LDAimDecal::EKind::Area&&!Out[Index].bThreat){OwnLandings.Add(Index);}
    }
    if(OwnLandings.Num()>1)
    {
        FVector Middle=FVector::ZeroVector;
        for(const int32 Index:OwnLandings){Middle+=Out[Index].At;}
        Middle/=double(OwnLandings.Num());
        int32 Main=OwnLandings[0];
        for(const int32 Index:OwnLandings){if(FVector::DistSquared2D(Out[Index].At,Middle)<FVector::DistSquared2D(Out[Main].At,Middle)){Main=Index;}}
        for(const int32 Index:OwnLandings){if(Index!=Main){Out[Index].Strength=.65f;}}
    }
}

void ULDWorldLabels::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    if(bDisplayContentTried){return;}
    // Missing content stays visible: names then read as the HUD reports them (未知野怪 #n, stable status ids).
    bDisplayContentTried=true;FString Error;
    if(!LDDemoEntry::LoadRuntimeContent(DisplayContent,Error)||!DisplayContent){DisplayContent.Reset();UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_LABELS_CONTENT_UNAVAILABLE %s"),*Error);}
}

void ULDWorldLabels::ForgetUnits() const
{
    UnitTrails.Reset();
    UnitOcclusions.Reset();
    UnitCasts.Reset();
    UnitMarks.Reset();
    ShownBars.Reset();
    DyingBars.Reset();
    LeavingBars.Reset();
    UnitSeenAt.Reset();
    UnitFolds.Reset();
    TargetShown.Invalidate();
    OwnCastShare=-1.f;OwnCastReleasedAt=-1.;OwnCastBarAt=-1.;
}

int32 ULDWorldLabels::NativePaint(const FPaintArgs& A,const FGeometry& G,const FSlateRect& C,FSlateWindowElementList& E,int32 L,const FWidgetStyle& S,bool Enabled) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Paint);
    const int32 Base=Super::NativePaint(A,G,C,E,L,S,Enabled);
    SitePlates.Reset();
    BarEnds.Reset();
    bOwnBarEnd=false;
    UWorld* World=GetWorld();
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ALDGameState* Public=World&&!World->bIsTearingDown?World->GetGameState<ALDGameState>():nullptr;
    FSlateRenderer* Renderer=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetRenderer():nullptr;
    if(!bDisplayContentTried||!PC||!Public||!Renderer||(PC->HUDUI&&PC->HUDUI->IsFrozenForTeardown()))
    {
        ForgetUnits();
        return Base;
    }
    if(PC->HUDUI){TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Previews);PC->HUDUI->PaintWorldPreviews(G,E,Base+1);}
    const double UiNow=FPlatformTime::Seconds();
    const FLDOwnerState& Own=PC->OwnerState;
    const ALDWorldViewRelay* Relay=Own.LifePhase==ELDLifePhase::Alive?PC->LocalView():nullptr;
    const FLDObservedFrameRead Read=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();
    const FLDWorldView* Frame=Read.Frame&&Read.Status==ELDObservedViewStatus::Current&&Read.Frame->MatchGeneration==Own.Match&&Read.Frame->ObserverLife==Own.Life?Read.Frame:nullptr;
    const LDWorldLabels::FOwnBars SelfBars=LDWorldLabels::OwnBars(Own,Public->PublicMatch.Generation,PC->CombatView);
    const ALDCharacter* OwnBody=SelfBars.bVisible?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    const FString OwnNotice=PC->HUDUI?PC->HUDUI->GetOwnStatusNotice():FString();
    const ALDCharacter* NoticeBody=!OwnBody&&!OwnNotice.IsEmpty()&&Own.LifePhase==ELDLifePhase::Alive?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    int32 ViewW=0,ViewH=0;PC->GetViewportSize(ViewW,ViewH);
    if((!Frame&&!IsValid(OwnBody)&&!IsValid(NoticeBody))||ViewW<=0||ViewH<=0)
    {
        ForgetUnits();
        if(PC->HUDUI){PC->HUDUI->ReportOwnStatusRects({});}
        return Base+1;
    }
    const FVector2f Size=G.GetLocalSize();const float ToLocalX=Size.X/float(ViewW),ToLocalY=Size.Y/float(ViewH);
    const FLDWorldProjector Projector(PC);
    const ALDCharacter* MarkerBody = Own.LifePhase==ELDLifePhase::Alive && Own.BodyRef.IsValid() ? Cast<ALDCharacter>(PC->GetPawn()) : nullptr;
    FGroundInk GroundInk{G, E, Projector, Relay, Frame, LDObservation::MapCoverageBounds(World), FVector2D(ToLocalX, ToLocalY), Base+1};
    GroundInk.RingCache = &RingOcclusion;
    if (DisplayContent) { GroundInk.Danger = LDCastLook::DangerTermsOf(DisplayContent->Get().Parameters); }
    if (IsValid(MarkerBody))
    {
        GroundInk.ObserverFoot = MarkerBody->GetActorLocation();
        GroundInk.bObserver = true;
    }
    GroundInk.bOwnDecals = PC->HUDUI && PC->HUDUI->AimDecalsLive();
    PaintGroundIndicators(GroundInk, *PC, MarkerBody);
    auto Culled=[&Size](float X,float Y)
    {
        return X<-WorldLabelCullMargin||X>Size.X+WorldLabelCullMargin||Y<0.f||Y>Size.Y+WorldLabelCullMargin;
    };
    const float TextScale=PC->Controls?PC->Controls->TextScale:1.f;
    const bool bColorblind=PC->Controls&&PC->Controls->bColorblindMode;
    const FSlateFontInfo ContenderFont=WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeText,TextScale),CampFont=WorldLabelFont(TEXT("Regular"),LDHUDStyle::TypeText,TextScale),StatusFont=WorldLabelFont(TEXT("Regular"),LDHUDStyle::TypeSmall,TextScale);
    const FSlateFontInfo TinyBoldFont=WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeTiny,TextScale,1);
    const float BadgeSide=FMath::RoundToFloat(WorldBadgeSide*TextScale),BadgeRim=BadgeSide+3.f;
    const float ContenderNameMax=FMath::RoundToFloat(140.f*TextScale);
    const FSlateBrush* White=FCoreStyle::Get().GetBrush(TEXT("WhiteBrush"));
    const FLDDemoContentDefinitions* Content=DisplayContent?&DisplayContent->Get():nullptr;
    // 补刀: for a holder of the strength first tier (the own tiers only), a camp member's bar turns gold below the share of
    // its maximum where the basic attack is certain to crit. 掏兜: the own live stacks on a carrier ride over his bar.
    // A camp's stage: its own read from its health, else the stage every camp of this field segment has.
    const int32 StandingStage=Public?LDHUD::StandingCampStage(Content?&Content->Parameters:nullptr,Public->PublicMatch.Timeline):INDEX_NONE;
    int64 FinisherBp=0;
    if(const FLDProgressionView* Progression=Content?PC->ReadOwnProgression():nullptr;Progression&&Progression->bValid
        &&LDMilestones::TiersOf(Content->Parameters.Milestone,LDHUD::OwnMilestonePoints(*Progression,*Content)).Has(ELDMilestoneStat::Strength,1))
    {FinisherBp=Content->Parameters.Milestone.FinisherHPBp;}
    int64 LabelNowMs=0;
    const bool bLabelClock=PC->ReadDemoAuthorityTimeMs(LabelNowMs);
    const FLDCombatOwnerView& OwnCombatView=PC->CombatView;
    // 吨位碾压: its holder sees a 重锤 tag beside each bar its own health share presses now (LDWorldLabels::PressesHealth).
    const FLDProgressionView* TonnageBuild=Content&&OwnCombatView.bHasBody&&OwnCombatView.Generation==Own.Match&&OwnCombatView.Life==Own.Life
        ?PC->ReadOwnProgression():nullptr;
    const bool bTonnage=TonnageBuild&&TonnageBuild->bValid&&LDHUD::HoldsSkillCardOp(*TonnageBuild,Content,ELDDemoEffectOp::HpLead);
    // The own camp read: recomputed only when the own build, level or max HP changed (FLDCampThreatCache).
    const FLDProgressionView* ThreatProgression=DisplayContent?PC->ReadOwnProgression():nullptr;
    const bool bThreat=ThreatProgression&&OwnCombatView.Generation==Own.Match
        &&CampThreat.Observe(*ThreatProgression,OwnCombatView,*DisplayContent);
    const bool bPickpocket=bLabelClock&&Content&&OwnCombatView.PickpocketStacks>0&&OwnCombatView.PickpocketUntilMs>LabelNowMs
        &&OwnCombatView.Generation==Own.Match&&OwnCombatView.Life==Own.Life;

    // Phase 4 A4: a focus-layer label that meets HUD chrome stays on its body and fades (LDWorldLabels::ChromeStep); every
    // other paint keeps full ink (LabelFade 1).
    float LabelFade=1.f;
    const auto Faded=[&LabelFade](const FLinearColor& Tint){return LabelFade>=1.f?Tint:Tint.CopyWithNewOpacity(Tint.A*LabelFade);};
    // The layer's own geometry or, while a status mark pops, a scaled copy of it: text keeps its one rasterised size.
    const FGeometry* Pen=&G;
    const auto Fx=[&](){return LDUIPaint::FContext(E,Base,*Pen,LabelFade);};
    auto Box=[&](int32 Layer,const FVector2f& At,const FVector2f& Extent,const FLinearColor& Tint)
    {FSlateDrawElement::MakeBox(E,Base+Layer,Pen->ToPaintGeometry(Extent,FSlateLayoutTransform(At)),White,ESlateDrawEffect::None,Faded(Tint));};
    auto Disc=[&](int32 Layer,const FVector2f& At,float Diameter,const FLinearColor& Tint)
    {FSlateDrawElement::MakeBox(E,Base+Layer,Pen->ToPaintGeometry(FVector2f(Diameter,Diameter),FSlateLayoutTransform(At-FVector2f(Diameter*.5f,Diameter*.5f))),WorldDiscBrush(),ESlateDrawEffect::None,Faded(Tint));};
    auto Diamond=[&](int32 Layer,const FVector2f& At,float Edge,const FLinearColor& Tint)
    {FSlateDrawElement::MakeRotatedBox(E,Base+Layer,G.ToPaintGeometry(FVector2f(Edge,Edge),FSlateLayoutTransform(At-FVector2f(Edge*.5f,Edge*.5f))),White,ESlateDrawEffect::None,UE_PI*.25f,TOptional<FVector2f>(),FSlateDrawElement::RelativeToElement,Faded(Tint));};
    auto DrawSegmentedBar=[&](float BarLeft,float BarTop,float BarW,float BarH,int64 CurrentHPP2,int64 MaxHPP2,int64 ShieldP2,
        const FLinearColor& HPFill,const LDWorldLabels::FBarTrailState& Trail,bool bHasMomentum,float MomentumFrac,
        const FLinearColor* AccentFrame,bool bEmpowerReady=false,float AccentWidth=1.f,const FLinearColor& AccentGlow=FLinearColor::Transparent,
        bool bGloss=false,bool bOwnBar=false)
    {
        // bGloss: the lit finish, only for the own bar and the current target's, so a crowd stays cheap. bOwnBar: a heal's
        // fill follows its pale lead run.
        const double ShakeAge=UiNow-Trail.LastShakeAtSec;
        const float ShakeOffset=LDMotion::ShakeOffset(ShakeAge,LDWorldLabels::BarShakeSeconds,Trail.ShakePx);
        const bool bRimFlash=ShakeAge>=0.&&ShakeAge<.09&&Trail.ShakePx>=4.f;
        const float X0=BarLeft+ShakeOffset;
        const float TotalInnerH=BarH+(bHasMomentum?ContenderMomentumHeight+1.f:0.f);
        if(AccentFrame)
        {
            // The accent shows AccentWidth outside the dark rim; a camp's top band also glows (LDHUDStyle::CampBandGlow).
            const float AccentOut=1.5f+AccentWidth;
            if(AccentGlow.A>0.f)
            {
                LDUIPaint::Halo(E,Base,G,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(X0-AccentOut,BarTop-AccentOut),FVector2D(X0+BarW+AccentOut,BarTop+TotalInnerH+AccentOut)),1.f,AccentGlow,10.f);
            }
            Box(1,FVector2f(X0-AccentOut,BarTop-AccentOut),FVector2f(BarW+2.f*AccentOut,TotalInnerH+2.f*AccentOut),*AccentFrame);
        }
        Box(1,FVector2f(X0-1.5f,BarTop-1.5f),FVector2f(BarW+3.f,TotalInnerH+3.f),bRimFlash?FLinearColor::White:WorldOuterRim);
        Box(2,FVector2f(X0,BarTop),FVector2f(BarW,BarH),LDHUDStyle::BarTrack);

        const int64 SafeCur=FMath::Max<int64>(0,CurrentHPP2);
        const int64 SafeShield=FMath::Max<int64>(0,ShieldP2);
        const int64 SpanP2=FMath::Max<int64>(FMath::Max<int64>(1,MaxHPP2),SafeCur+SafeShield);
        const float HPFrac=FMath::Clamp(float(double(SafeCur)/double(SpanP2)),0.f,1.f);
        const float TrailFrac=FMath::Clamp(float(Trail.TrailHPP2/double(SpanP2)),HPFrac,1.f);
        const float ShieldFrac=FMath::Clamp(float(double(SafeShield)/double(SpanP2)),0.f,1.f-HPFrac);

        if(TrailFrac>HPFrac+.002f)
        {
            Box(3,FVector2f(X0+BarW*HPFrac,BarTop),FVector2f(BarW*(TrailFrac-HPFrac),BarH),FLinearColor::White);
        }
        const float HealAge=float(UiNow-Trail.LastHealedAtSec);
        // The pale run reaches the real health at once; only the colour behind it catches up.
        float FillFrac=HPFrac;
        if(bOwnBar&&HealAge>=0.f&&double(HealAge)<LDWorldLabels::HealLeadSeconds&&Trail.HealToHPP2>Trail.HealFromHPP2)
        {
            const double Filled=FMath::Lerp(double(Trail.HealFromHPP2),double(Trail.HealToHPP2),double(LDTween::Progress(HealAge,LDWorldLabels::HealLeadSeconds,LDTween::ECurve::EaseOut)));
            FillFrac=FMath::Clamp(float(Filled/double(SpanP2)),0.f,HPFrac);
            if(HPFrac>FillFrac+.002f)
            {Box(3,FVector2f(X0+BarW*FillFrac,BarTop),FVector2f(BarW*(HPFrac-FillFrac),BarH),FMath::Lerp(HPFill,FLinearColor::White,.65f).CopyWithNewOpacity(.95f));}
        }
        if(FillFrac>0.f)
        {
            Box(3,FVector2f(X0,BarTop),FVector2f(BarW*FillFrac,BarH),HPFill);
        }
        if(!bOwnBar&&HealAge>=0.f&&HealAge<.18f&&Trail.HealToHPP2>Trail.HealFromHPP2)
        {
            const float H0=FMath::Clamp(float(double(Trail.HealFromHPP2)/double(SpanP2)),0.f,HPFrac);
            const float H1=FMath::Clamp(float(double(Trail.HealToHPP2)/double(SpanP2)),H0,HPFrac);
            if(H1>H0+.002f)
            {
                Box(4,FVector2f(X0+BarW*H0,BarTop),FVector2f(BarW*(H1-H0),BarH),WorldHealFlashInk.CopyWithNewOpacity(1.f-HealAge/.18f));
            }
        }
        if(ShieldFrac>.002f)
        {
            const float SX=X0+BarW*HPFrac,SW=BarW*ShieldFrac;
            Box(3,FVector2f(SX,BarTop),FVector2f(SW,BarH),LDHUDStyle::Shield);
            // A dark cut where health ends, so the shield never reads as more health.
            if(HPFrac>.002f){Box(5,FVector2f(SX-1.f,BarTop),FVector2f(2.f,BarH),WorldOuterRim);}
        }
        else if(const double EndAge=UiNow-Trail.LastShieldEndAtSec;EndAge>=0.&&EndAge<LDWorldLabels::ShieldFadeSeconds)
        {
            const float Run=FMath::Min(1.f-HPFrac,float(double(Trail.ShieldEndP2)/double(SpanP2)));
            Box(3,FVector2f(X0+BarW*HPFrac,BarTop),FVector2f(BarW*Run,BarH),LDHUDStyle::Shield.CopyWithNewOpacity(1.f-float(EndAge/LDWorldLabels::ShieldFadeSeconds)));
        }
        const FBox2D BarBox(FVector2D(X0,BarTop),FVector2D(X0+BarW,BarTop+BarH));
        // Over the fills and under the ticks, each on its own layer: shapes and boxes of one layer keep no order.
        if(bGloss){LDFx::Gloss(Fx(),Base+4,FBox2D(BarBox.Min,FVector2D(X0+BarW*FMath::Min(1.f,HPFrac+ShieldFrac),BarBox.Max.Y)),UiNow,false);}
        TArray<LDWorldLabels::FBarTick> Ticks;
        LDWorldLabels::BuildHealthTicks(MaxHPP2,SafeCur,SafeShield,BarW,Ticks);
        for(const LDWorldLabels::FBarTick& Tick:Ticks)
        {
            if(Tick.bMajor)
            {
                Box(5,FVector2f(X0+Tick.X-1.5f,BarTop),FVector2f(.5f,BarH),LDInk::Light(.22f));
                Box(5,FVector2f(X0+Tick.X-1.f,BarTop),FVector2f(2.f,BarH),WorldMajorTickInk);
                Box(5,FVector2f(X0+Tick.X+1.f,BarTop),FVector2f(.5f,BarH),LDInk::Light(.22f));
            }
            else
            {
                Box(5,FVector2f(X0+Tick.X-.5f,BarTop),FVector2f(1.f,BarH*.5f),LDInk::Shade(.55f));
            }
        }
        LDFx::Cut(Fx(),Base+6,BarBox,HPFrac,UiNow-Trail.LastDamagedAtSec);
        LDFx::Sheen(Fx(),Base+6,BarBox,UiNow-Trail.LastShieldGainAtSec,FMath::Lerp(LDHUDStyle::Shield,FLinearColor::White,.35f).CopyWithNewOpacity(.95f));
        const float BreakAge=float(UiNow-Trail.LastShieldBreakAtSec);
        if(BreakAge>=0.f&&BreakAge<.24f)
        {
            LDFx::Burst(Fx(),Base+6,BarBox,LDHUDStyle::Shield,BreakAge,1.14f,.24,2.f);
            const float P=BreakAge/.24f;
            const FVector2f Origin(X0+BarW*FMath::Clamp(Trail.ShieldBreakFraction,.1f,.95f),BarTop+BarH*.5f);
            for(int32 Shard=0;Shard<6;++Shard)
            {
                const float Ang=float(Shard)*(UE_TWO_PI/6.f)+.35f;
                const FVector2f Offset(FMath::Cos(Ang)*(4.f+18.f*P),FMath::Sin(Ang)*(3.f+14.f*P));
                Diamond(6,Origin+Offset,4.8f*(1.f-.55f*P),LDHUDStyle::Shield.CopyWithNewOpacity(1.f-P));
            }
        }
        if(bHasMomentum)
        {
            const float MomTop=BarTop+BarH+1.f;
            Box(2,FVector2f(X0,MomTop),FVector2f(BarW,ContenderMomentumHeight),LDHUDStyle::BarTrack);
            if(MomentumFrac>0.f)
            {
                // Auto-empower: a contender whose next host action is empowered shows a gold bar.
                Box(3,FVector2f(X0,MomTop),FVector2f(BarW*FMath::Clamp(MomentumFrac,0.f,1.f),ContenderMomentumHeight),
                    bEmpowerReady?LDBroadcast::Gold:LDHUDStyle::Momentum);
            }
        }
    };

    auto RowLeft=[&Size](float CentreX,float Width)
    {
        constexpr float Edge=4.f;
        return Width+Edge*2.f>=Size.X?Edge:FMath::Clamp(CentreX-Width*.5f,Edge,Size.X-Width-Edge);
    };
    auto Line=[&](const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Ink,float CentreX,float& Bottom)
    {
        const FVector2f Extent=LDRingPaint::MeasureKept(Text,Font);const FVector2f At(RowLeft(CentreX,Extent.X),Bottom-Extent.Y);
        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At)),Text,Font,ESlateDrawEffect::None,Faded(Ink));
        Bottom=At.Y;
    };
    // Words that are not a unit's name sit on a chip (LDWorldLabels: bare text is only ever a name). At is the chip's top
    // left; returns its size.
    auto Chip=[&](const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Fill,const FLinearColor& Ink,const FVector2f& At)
    {
        const FVector2f Extent=LDRingPaint::MeasureKept(Text,Font);
        const FVector2f Size2(Extent.X+8.f,Extent.Y+2.f);
        Box(1,At-FVector2f(1.5f,1.5f),Size2+FVector2f(3.f,3.f),WorldOuterRim);
        Box(2,At,Size2,Fill);
        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Extent,FSlateLayoutTransform(At+FVector2f(4.f,1.f))),Text,Font,ESlateDrawEffect::None,Faded(Ink));
        return Size2;
    };
    // A chip centred on CentreX whose bottom rests on Bottom; Bottom moves to its top.
    auto ChipLine=[&](const FString& Text,const FSlateFontInfo& Font,const FLinearColor& Fill,const FLinearColor& Ink,float CentreX,float& Bottom)
    {
        const FVector2f Extent=LDRingPaint::MeasureKept(Text,Font);
        const float W=Extent.X+8.f,H=Extent.Y+2.f;
        Chip(Text,Font,Fill,Ink,FVector2f(RowLeft(CentreX,W),Bottom-H));
        Bottom-=H+1.5f;
    };
    // 免疫 / 抵抗 (LDObservation::EBodyEvent) on a pale chip whose left edge is Left, centred on MidY; returns its width.
    auto BodyTag=[&](uint8 Event,float Left,float MidY)
    {
        const FString Word=Event==LDObservation::EventImmune?FString(LDTerms::Immune):FString(LDTerms::Resisted);
        const FVector2f Extent=LDRingPaint::MeasureKept(Word,TinyBoldFont);
        return Chip(Word,TinyBoldFont,WorldBodyTagFill,LDBroadcast::Ink,FVector2f(Left,MidY-(Extent.Y+2.f)*.5f)).X;
    };
    // Status marks keep a readable size on small screens: never under these many physical pixels.
    const float PixelUnits=1.f/FMath::Max(G.GetAccumulatedLayoutTransform().GetScale(),.01f);
    const float OwnMarkSide=FMath::Max(FMath::RoundToFloat(OwnStatusSide*TextScale),FMath::RoundToFloat(18.f*PixelUnits));
    const float OtherMarkSide=FMath::Max(FMath::RoundToFloat(OwnStatusSide*.8f*TextScale),FMath::RoundToFloat(16.f*PixelUnits));
    // One status mark (LDWorldLabels' language): a dark tile with its tone's edge (a control's edge doubled), its picture or
    // the first character of its name, its stacks over 1 as a corner figure and, when Remaining >= 0, its time left as a
    // ring: the spent share darkens clockwise from the top (LoL's buff ring). An element held is a disc in its ink with its
    // character and its time left along the bottom. Overflow paints "+N" (Glyph) on a grey-edged tile.
    auto PaintMark=[&](const FVector2f& At,float Side,LDWorldLabels::EStatusTone Tone,bool bElement,const FLinearColor& ElementInk,
        const FSlateBrush* Picture,const FString& Glyph,uint8 Stacks,float Remaining,FName StatId,float Grow=1.f,float Alpha=1.f,float StackScale=1.f)
    {
        using ETone=LDWorldLabels::EStatusTone;
        // Grow scales the mark about its own centre; an element's stacks stand in its caption, so its whole disc knocks.
        if(bElement){Grow*=1.f+(StackScale-1.f)*.5f;}
        const FGeometry Grown=G.MakeChild(Size,FSlateLayoutTransform(),FSlateRenderTransform(Grow),(At+FVector2f(Side*.5f,Side*.5f))/Size);
        const FGeometry* Sheet=Grow==1.f?&G:&Grown;
        const TGuardValue<const FGeometry*> PenGuard(Pen,Sheet);
        const TGuardValue<float> FadeGuard(LabelFade,LabelFade*Alpha);
        const FLinearColor Edge=LDWorldLabels::ToneEdge(Tone,bColorblind);
        const FSlateFontInfo GlyphFont=WorldLabelFont(TEXT("Bold"),FMath::Max(8,FMath::RoundToInt(Side*.56f)),1.f,1);
        const FVector2f Centre=At+FVector2f(Side*.5f,Side*.5f);
        if(bElement)
        {
            Disc(1,Centre,Side+3.f,WorldOuterRim);
            Disc(2,Centre,Side,ElementInk);
            const FString Caption=Stacks>1?Glyph+FString::FromInt(Stacks):Glyph;
            FSlateFontInfo Face=GlyphFont;
            FVector2f GE=LDRingPaint::MeasureKept(Caption,Face);
            if(Stacks>1&&GE.X>Side)
            {
                Face.Size=FMath::Max(1,FMath::FloorToInt(Face.Size*Side/GE.X));
                GE=LDRingPaint::MeasureKept(Caption,Face);
            }
            FSlateDrawElement::MakeText(E,Base+5,Pen->ToPaintGeometry(GE,FSlateLayoutTransform(Centre-GE*.5f)),Caption,Face,ESlateDrawEffect::None,Faded(WorldOuterRim));
        }
        else
        {
            const float Rim=Tone==ETone::Control?2.f:1.f;
            Box(1,At-FVector2f(Rim,Rim),FVector2f(Side+2.f*Rim,Side+2.f*Rim),Edge);
            Box(2,At,FVector2f(Side,Side),LDInk::WorldChip);
            if(!StatId.IsNone())
            {
                LDRingPaint::FPainter Painter(E,*Pen,Base+3);
                LDRingPaint::StatGlyph(Painter,StatId,0,FVector2D(Centre),Side*.82f,Faded(LDBroadcast::Gold));
            }
            else if(Picture)
            {FSlateDrawElement::MakeBox(E,Base+3,Pen->ToPaintGeometry(FVector2f(Side,Side),FSlateLayoutTransform(At)),Picture,ESlateDrawEffect::None,Faded(FLinearColor::White));}
            else
            {
                const FSlateFontInfo& Font=Tone==ETone::Overflow?TinyBoldFont:GlyphFont;
                const FVector2f GE=LDRingPaint::MeasureKept(Glyph,Font);
                FSlateDrawElement::MakeText(E,Base+5,Pen->ToPaintGeometry(GE,FSlateLayoutTransform(Centre-GE*.5f)),Glyph,Font,ESlateDrawEffect::None,
                    Faded(Tone==ETone::Overflow?FLinearColor::White:Edge));
            }
        }
        if(Stacks>1&&!bElement)
        {
            const FString StackText=FString::FromInt(Stacks);const FVector2f StackExtent=LDRingPaint::MeasureKept(StackText,TinyBoldFont);
            const FVector2f StackAt(At.X+Side-StackExtent.X+1.f,At.Y+Side-StackExtent.Y+1.f);
            FSlateDrawElement::MakeText(E,Base+6,Pen->ToPaintGeometry(StackExtent,FSlateLayoutTransform(StackAt),FSlateRenderTransform(StackScale),FVector2f(.5f,.5f)),StackText,TinyBoldFont,ESlateDrawEffect::None,Faded(FLinearColor::White));
        }
        if(Remaining>=0.f&&bElement)
        {
            Box(4,FVector2f(At.X,At.Y+Side-2.f),FVector2f(Side,2.f),LDInk::Shade(.7f));
            if(Remaining>0.f){Box(5,FVector2f(At.X,At.Y+Side-2.f),FVector2f(Side*FMath::Clamp(Remaining,0.f,1.f),2.f),ElementInk);}
        }
        else if(Remaining>=0.f&&Remaining<1.f)
        {
            // The spent share as convex wedges of at most 90 degrees (the fan paint needs convex pieces), each from the
            // centre to the tile's edge.
            const float Spent=UE_TWO_PI*(1.f-FMath::Clamp(Remaining,0.f,1.f));
            const float Half=Side*.5f;
            const auto EdgeAt=[&](float Angle)
            {
                const FVector2f Dir(FMath::Sin(Angle),-FMath::Cos(Angle));
                return Centre+Dir*(Half/FMath::Max(FMath::Abs(Dir.X),FMath::Abs(Dir.Y)));
            };
            for(float From=0.f;From<Spent-.001f;From+=UE_HALF_PI)
            {
                const float To=FMath::Min(Spent,From+UE_HALF_PI);
                TArray<FVector2D> Wedge{FVector2D(Centre),FVector2D(EdgeAt(From))};
                // The tile corner inside this wedge, if any, keeps the wedge on the square.
                const float Corner=UE_PI*.25f+UE_HALF_PI*FMath::FloorToFloat((From+.001f)/UE_HALF_PI);
                if(Corner>From&&Corner<To){Wedge.Add(FVector2D(EdgeAt(Corner)));}
                Wedge.Add(FVector2D(EdgeAt(To)));
                LDUIPaint::Polygon(E,Base+4,*Pen,Wedge,LDUIPaint::FFill::Solid(Faded(LDInk::StackGround)));
            }
        }
    };
    // A status picture by its icon id, loaded once and kept while the widget lives; null without one.
    const auto PictureOf=[&](const FString& IconId)->const FSlateBrush*
    {
        if(IconId.IsEmpty()){return nullptr;}
        if(const FSlateBrush* Known=StatusBrushes.Find(IconId)){return Known;}
        UTexture2D* Texture=LDUIIcons::Find(IconId);
        if(!Texture){return nullptr;}
        StatusTextures.Add(IconId,Texture);
        FSlateBrush& Brush=StatusBrushes.Add(IconId);
        Brush.SetResourceObject(Texture);Brush.ImageSize=FVector2D(64,64);Brush.DrawAs=ESlateBrushDrawType::Image;
        return &Brush;
    };
    const auto StackScaleOf=[UiNow](const LDWorldLabels::FMarkMotion* Moved)
    {return Moved?FMath::Lerp(1.7f,1.f,LDTween::Progress(UiNow-Moved->KnockAt,LDWorldLabels::MarkKnockSeconds,LDTween::ECurve::EaseOut)):1.f;};
    // The marks of statuses that just ended shrink away where they last stood over this anchor.
    const auto PaintLeaving=[&](const LDWorldLabels::FMarkTrack& Track,const FVector2f& Anchor)
    {
        for(const TPair<LDWorldLabels::FMarkMotion,double>& Gone:Track.Leaving)
        {
            const float Rest=1.f-LDTween::Progress(UiNow-Gone.Value,LDWorldLabels::MarkLeaveSeconds,LDTween::ECurve::EaseIn);
            const LDWorldLabels::FLabel::FStatusPart& Part=Gone.Key.Part;
            if(Rest<=.02f){continue;}
            PaintMark(Anchor+Gone.Key.Offset,Gone.Key.Side,Part.Tone,Part.bElement,Part.ElementInk,Part.bElement?nullptr:PictureOf(Part.IconId),Part.Glyph,
                1,-1.f,Part.StatId,Rest,Rest);
        }
    };
    // The own active runes; runes lying in the world are colored cross models (ALDRecoveryOrbMarker), not icons.
    const auto PaintRune = [&](ELDFieldPickupKind Kind, const FVector2f& At, float Side)
    {
        static const TCHAR* Icons[] =
        {
            TEXT(""), TEXT("icon_dash"), TEXT("icon_stat_brains"), TEXT("icon_active_stare_down"),
            TEXT("icon_shield"), TEXT("icon_stat_strength")
        };
        const uint8 KindIndex = uint8(Kind);
        if (KindIndex == 0 || KindIndex >= UE_ARRAY_COUNT(Icons)) { return; }
        const FString Icon = Icons[KindIndex];
        FSlateBrush* Brush = StatusBrushes.Find(Icon);
        if (!Brush)
        {
            UTexture2D* Texture = LDUIIcons::Find(Icon);
            if (!Texture) { return; }
            StatusTextures.Add(Icon, Texture);
            Brush = &StatusBrushes.Add(Icon);
            Brush->SetResourceObject(Texture);
            Brush->ImageSize = FVector2D(64,64);
            Brush->DrawAs = ESlateBrushDrawType::Image;
        }
        Box(4, At - FVector2f(1.f,1.f), FVector2f(Side+2.f,Side+2.f), LDBroadcast::Gold);
        Box(5, At, FVector2f(Side,Side), WorldOuterRim);
        FSlateDrawElement::MakeBox(E, Base+6, G.ToPaintGeometry(FVector2f(Side,Side), FSlateLayoutTransform(At)),
            Brush, ESlateDrawEffect::None, FLinearColor::White);
    };
    if (Frame && Content)
    {
        for (const auto& Effect : Frame->Projectiles)
        {
            // A laid trap is named over its plate (its look alone reads as floor decoration); a landing's ring and a zone
            // are their own warning.
            if (Effect.Look!=ELDObservedProjectileLook::FlyerArmed && Effect.Look!=ELDObservedProjectileLook::FlyerArming) { continue; }
            const FVector Point=FVector(Effect.PositionCm)+FVector(0,0,35);
            FVector2D Screen;
            if (!Projector.Project(Point,Screen)) { continue; }
            const float X=float(Screen.X)*ToLocalX;
            float Bottom=float(Screen.Y)*ToLocalY;
            if (Culled(X,Bottom)) { continue; }
            ChipLine(TEXT("陷阱"),WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeSmall,TextScale),LDInk::WorldChip,LDInk::TrapWords,X,Bottom);
        }
    }
    // A standing wall's health over its time left: two thin bars above its middle, its owner's sky ink for the own wall and
    // the hostile red for anyone else's (no text; the life bar drains grey).
    if (Frame && !LDMechanicFeel::Legacy())
    {
        for (const auto& Effect : Frame->Projectiles)
        {
            if (Effect.Look!=ELDObservedProjectileLook::BagWall || Effect.HealthQ==0) { continue; }
            FVector2D Screen;
            if (!Projector.Project(FVector(Effect.PositionCm)+FVector(0,0,150),Screen)) { continue; }
            const float X=float(Screen.X)*ToLocalX, Y=float(Screen.Y)*ToLocalY;
            if (Culled(X,Y)) { continue; }
            const float W=58.f*TextScale, H=5.f*TextScale, Gap=2.f*TextScale;
            const FVector2f At(X-W*.5f,Y);
            const float Health=float(Effect.HealthQ)/float(LDObservation::CreationShareFull);
            const float Life=float(Effect.TimeQ)/float(LDObservation::CreationShareFull);
            Box(4,At-FVector2f(1.f,1.f),FVector2f(W+2.f,H*2.f+Gap+2.f),WorldOuterRim);
            Box(5,At,FVector2f(W*FMath::Clamp(Health,0.f,1.f),H),Effect.bOwn ? LDInk::MakeupSky : LDInk::HoverRed);
            Box(5,At+FVector2f(0.f,H+Gap),FVector2f(W*FMath::Clamp(Life,0.f,1.f),H),FLinearColor(.78f,.78f,.74f,.9f));
        }
    }
    TArray<FSlateRect> Placed;
    TArray<FSlateRect> OwnMarkRects;
    const TArray<FSlateRect> HudReserved=PC->HUDUI?PC->HUDUI->WorldLabelReservedAreas(G):TArray<FSlateRect>();
    const ULDWorkshop* Ring=PC->HUDUI?PC->HUDUI->Workshop.Get():nullptr;
    int64 NowServerMs=0;
    const bool bHasServerMs=PC->ReadDemoAuthorityTimeMs(NowServerMs);
    const double FrameServerSec=Frame?Frame->SampledAtServerSec:(bHasServerMs?double(NowServerMs)/1000.:0.);

    const FLinearColor OwnSilhouetteTint=LDInk::MakeupSky;
    const FLinearColor EnemySilhouetteTint=LDInk::EnemySilhouette;
    const FLinearColor HoverHighlightTint=LDInk::HoverRed.CopyWithNewOpacity(.92f);
    const bool bHasCamera=PC->PlayerCameraManager!=nullptr;
    const FVector CamLocation=bHasCamera?PC->PlayerCameraManager->GetCameraLocation():FVector::ZeroVector;
    const FVector CamRight=bHasCamera?FRotationMatrix(PC->PlayerCameraManager->GetCameraRotation()).GetScaledAxis(EAxis::Y):FVector(1.,0.,0.);
    auto SampleChestOccluded=[&](LDWorldLabels::FOcclusionSample& Sample,const FVector& PresentedFeet)->bool
    {
        if(!bHasCamera){return false;}
        if(LDWorldLabels::ShouldRefreshOcclusion(Sample.LastCheckedSec,UiNow))
        {
            Sample.LastCheckedSec=UiNow;
            Sample.bOccluded=LDWorldLabels::IsChestOccludedByStaticWorld(*World,CamLocation,PresentedFeet,OwnBody);
        }
        return Sample.bOccluded;
    };
    auto ProjectUnitCapsule=[&](const FVector& PresentedFeet,double HeightCm,double RadiusCm,FSlateRect& OutRect)->bool
    {
        FVector2D FootScreen,HeadScreen,SideScreen;
        if(!Projector.Project(PresentedFeet,FootScreen)
            ||!Projector.Project(PresentedFeet+FVector(0.,0.,HeightCm),HeadScreen)){return false;}
        const FVector2f FootPx(float(FootScreen.X)*ToLocalX,float(FootScreen.Y)*ToLocalY);
        const FVector2f HeadPx(float(HeadScreen.X)*ToLocalX,float(HeadScreen.Y)*ToLocalY);
        float HalfWidthPx=(FootPx.Y-HeadPx.Y)*.26f;
        if(Projector.Project(PresentedFeet+FVector(0.,0.,HeightCm*.5)+CamRight*RadiusCm,SideScreen))
        {
            HalfWidthPx=FMath::Abs(float(SideScreen.X)*ToLocalX-(FootPx.X+HeadPx.X)*.5f);
        }
        if(!LDWorldLabels::ComputeSilhouetteBounds(HeadPx,FootPx,HalfWidthPx,OutRect)){return false;}
        return !Culled((OutRect.Left+OutRect.Right)*.5f,OutRect.Bottom);
    };
    auto DrawCapsuleSilhouette=[&](const FSlateRect& Bounds,const FLinearColor& BaseTint)
    {
        const float W=Bounds.Right-Bounds.Left,H=Bounds.Bottom-Bounds.Top;
        const float Cx=(Bounds.Left+Bounds.Right)*.5f;
        const FLinearColor Fill=BaseTint.CopyWithNewOpacity(.25f);
        const FLinearColor Rim=BaseTint.CopyWithNewOpacity(.42f);
        const float HeadDiam=FMath::Clamp(W*.62f,8.f,H*.30f);
        Disc(1,FVector2f(Cx,Bounds.Top+HeadDiam*.5f),HeadDiam,Fill);
        const float TorsoTop=Bounds.Top+HeadDiam*.88f;
        const float TorsoH=FMath::Max(4.f,Bounds.Bottom-TorsoTop);
        const float R=FMath::Min(W*.5f,TorsoH*.45f);
        TArray<FVector2f> Poly;Poly.Reserve(26);
        for(int32 Step=0;Step<=12;++Step)
        {
            const float Ang=UE_PI+float(Step)*(UE_PI/12.f);
            Poly.Add(FVector2f(Cx+FMath::Cos(Ang)*R,TorsoTop+R+FMath::Sin(Ang)*R));
        }
        for(int32 Step=0;Step<=12;++Step)
        {
            const float Ang=float(Step)*(UE_PI/12.f);
            Poly.Add(FVector2f(Cx+FMath::Cos(Ang)*(R*.82f),Bounds.Bottom-R*.82f+FMath::Sin(Ang)*(R*.82f)));
        }
        const int32 TopRow=FMath::FloorToInt(TorsoTop),BotRow=FMath::CeilToInt(Bounds.Bottom);
        for(int32 Row=TopRow;Row<BotRow;++Row)
        {
            const float Mid=float(Row)+.5f;
            float MinX=1e6f,MaxX=-1e6f;int32 Crossings=0;
            for(int32 I=0,J=Poly.Num()-1;I<Poly.Num();J=I++)
            {
                if((Poly[J].Y>Mid)!=(Poly[I].Y>Mid))
                {
                    const float X=Poly[J].X+(Mid-Poly[J].Y)*(Poly[I].X-Poly[J].X)/(Poly[I].Y-Poly[J].Y);
                    MinX=FMath::Min(MinX,X);MaxX=FMath::Max(MaxX,X);++Crossings;
                }
            }
            if(Crossings>=2&&MaxX>MinX){Box(1,FVector2f(MinX,float(Row)),FVector2f(MaxX-MinX,1.f),Fill);}
        }
        const FVector2f First=Poly[0];Poly.Add(First);
        FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),Poly,ESlateDrawEffect::None,Rim,true,1.5f);
    };
    auto DrawBodyOutline=[&](const FSlateRect& Bounds,const FLinearColor& Tint)
    {
        const FSlateRect Pad(Bounds.Left-3.f,Bounds.Top-3.f,Bounds.Right+3.f,Bounds.Bottom+3.f);
        const float W=Pad.Right-Pad.Left,H=Pad.Bottom-Pad.Top;
        const float Arm=FMath::Clamp(FMath::Min(W,H)*.28f,6.f,16.f);
        const auto CornerBracket=[&](const FVector2f& Corner,float SX,float SY)
        {
            FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),
                {Corner+FVector2f(SX*Arm,0.f),Corner,Corner+FVector2f(0.f,SY*Arm)},
                ESlateDrawEffect::None,Tint,true,1.5f);
        };
        CornerBracket(FVector2f(Pad.Left,Pad.Top),1.f,1.f);
        CornerBracket(FVector2f(Pad.Right,Pad.Top),-1.f,1.f);
        CornerBracket(FVector2f(Pad.Right,Pad.Bottom),-1.f,-1.f);
        CornerBracket(FVector2f(Pad.Left,Pad.Bottom),1.f,-1.f);
    };
    FGuid HoveredHandle;uint32 HoveredEpoch=0;
    const bool bHasHovered=PC->Navigation&&PC->Navigation->ReadHovered(HoveredHandle,HoveredEpoch);
    // On air, a contender's overhead label is its level badge, its bar and, always over the bar, its name in its seat ink
    // (the own body has no name). A camp member's name shows only while it is the current target or under the pointer.
    FLDObservedUnitView Inspected;
    const bool bHasInspected=PC->ReadInspected(Inspected);
    // The level badge left of a bar: a dark hexagon on a rim in the seat ink with the level in white ("?" while unknown);
    // returns its left edge. It is centred on the bar block (BarTop, BarH), so it reaches LevelRadius above and below that
    // centre: layout and the text rows over it use those edges.
    const float LevelRadius=FMath::RoundToFloat(BadgeRim*.56f);
    const FSlateFontInfo LevelFigureFont=LDBroadcastPaint::FigureFont(LevelRadius*1.1f);
    // Scale shrinks it about its own centre (a folding crowd's badge going away); its place stays where the full badge's is.
    auto DrawHexBadge=[&](float BarLeft,float BarTop,float BarH,const FLinearColor& Rim,const FString& Figure,const FLinearColor& FigureInk,float Scale=1.f)
    {
        const float HalfW=LevelRadius*.866f;
        const FVector2D Centre(BarLeft-3.f-HalfW,BarTop+BarH*.5f);
        const auto Hex=[&Centre](float Radius)
        {
            TArray<FVector2D> Points;
            for(int32 Corner=0;Corner<6;++Corner)
            {const double Angle=FMath::DegreesToRadians(30.+60.*Corner);Points.Add(Centre+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Radius);}
            return Points;
        };
        LDUIPaint::Polygon(E,Base+2,G,Hex(LevelRadius*Scale),LDUIPaint::FFill::Solid(Faded(Rim)));
        LDUIPaint::Polygon(E,Base+3,G,Hex(FMath::Max(0.f,LevelRadius*Scale-3.f)),LDUIPaint::FFill::Solid(Faded(WorldLevelBadgeFill)));
        // The figure keeps its one rasterised size: it only fades out with a shrinking badge.
        if(Scale>.75f)
        {
            const FVector2f Extent=LDRingPaint::MeasureKept(Figure,LevelFigureFont);
            const TGuardValue<float> FigureFade(LabelFade,LabelFade*FMath::Clamp((Scale-.75f)/.25f,0.f,1.f));
            FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Extent,FSlateLayoutTransform(FVector2f(Centre)-Extent*.5f)),Figure,LevelFigureFont,
                ESlateDrawEffect::None,Faded(FigureInk));
        }
        return float(Centre.X)-HalfW;
    };
    auto DrawLevelBadge=[&](float BarLeft,float BarTop,float BarH,int32 Seat,uint8 Level,float Scale=1.f)
    {
        return DrawHexBadge(BarLeft,BarTop,BarH,Seat>=0&&Seat<8?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Raised,
            Level>0?FString::FromInt(Level):FString(TEXT("?")),FLinearColor::White,Scale);
    };

    // Own body segmented LoL bar (128x14 + 128x5 momentum + hex level badge).
    if(OwnTrailMatch!=Own.Match||OwnTrailLife!=Own.Life)
    {
        OwnTrail=LDWorldLabels::FBarTrailState();
        OwnMarkTrack=LDWorldLabels::FMarkTrack();
        OwnOcclusion=LDWorldLabels::FOcclusionSample();
        OwnTrailMatch=Own.Match;
        OwnTrailLife=Own.Life;
    }
    if(IsValid(OwnBody))
    {
        const FVector OwnFeet=OwnBody->PresentedLocation()-FVector(0.,0.,88.);
        FSlateRect OwnBounds;
        if(SampleChestOccluded(OwnOcclusion,OwnFeet)&&ProjectUnitCapsule(OwnFeet,176.,38.,OwnBounds))
        {
            DrawCapsuleSilhouette(OwnBounds,OwnSilhouetteTint);
        }
    }
    FVector2D OwnScreen;
    // P3-B CrowdLOD: the own body counts toward a crowd (always in the focus layer).
    FVector2f OwnAnchor=FVector2f::ZeroVector;
    bool bOwnAnchor=false;
    // The open build ring grows around the own body: its overhead plate steps aside so the element ring stays readable.
    const bool bBuildRingOpen=PC->HUDUI&&PC->HUDUI->Workshop&&PC->HUDUI->Workshop->IsOpen();
    if(!bBuildRingOpen&&IsValid(OwnBody)&&Projector.Project(OwnBody->PresentedLocation()+FVector(0,0,OwnBarsHeadroomCm),OwnScreen))
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Own);
        const float OwnX=float(OwnScreen.X)*ToLocalX,OwnBottom=float(OwnScreen.Y)*ToLocalY;
        if(!Culled(OwnX,OwnBottom))
        {
            OwnAnchor=FVector2f(OwnX,OwnBottom);bOwnAnchor=true;
            const FLDCombatOwnerView& Combat=PC->CombatView;
            LDWorldLabels::AdvanceBarTrail(OwnTrail,Combat.HPP2,Combat.MaxHPP2,Combat.ShieldP2,0,FGuid(),UiNow);
            const float TotalInnerH=ContenderBarHeight+(SelfBars.bMomentum?ContenderMomentumHeight+1.f:0.f);
            const float BarLeft=OwnX-ContenderBarWidth*.5f,BarTop=OwnBottom-TotalInnerH-1.5f;
            // The own bar is green (colour blind: sky blue), low the live red (colour blind: gold); no name. P1-D: gilded while the
            // own body holds its control immunity.
            const bool bOwnImmune=LDWorldLabels::BarFrameOf(Frame?Frame->OwnProtoFlags:0,false,false)==LDWorldLabels::EBarFrame::Immune;
            DrawSegmentedBar(BarLeft,BarTop,ContenderBarWidth,ContenderBarHeight,Combat.HPP2,Combat.MaxHPP2,Combat.ShieldP2,
                LDHUDStyle::OwnHealthFill(PC->HUDUI&&PC->HUDUI->IsOwnHealthLow(),bColorblind),
                OwnTrail,SelfBars.bMomentum,SelfBars.Momentum,bOwnImmune?&LDWorldLabels::ImmuneFrameInk:nullptr,false,
                bOwnImmune?LDWorldLabels::ImmuneFrameWidth:1.f,bOwnImmune?LDWorldLabels::ImmuneFrameGlow:FLinearColor::Transparent,true,true);

            const ALDCharacter* OwnCharacter=Cast<ALDCharacter>(OwnBody);
            float ReachLeft=BarLeft-2.f,ReachRight=BarLeft+ContenderBarWidth+2.f;
            // 免疫 / 抵抗 on the own body: a tag right of the bar while the newest such event is recent, never a float.
            float OwnTagRight=BarLeft+ContenderBarWidth+8.f;
            const uint8 OwnEvent=Combat.Cues.LastEventCue;
            if((OwnEvent==LDObservation::EventImmune||OwnEvent==LDObservation::EventResisted)&&bHasServerMs&&Combat.Cues.LastEventCueAtMs>0
                &&NowServerMs>=Combat.Cues.LastEventCueAtMs&&double(NowServerMs-Combat.Cues.LastEventCueAtMs)<LDWorldLabels::BodyTagSeconds*1000.)
            {
                OwnTagRight+=BodyTag(OwnEvent,OwnTagRight,BarTop+TotalInnerH*.5f)+6.f;
                ReachRight=FMath::Max(ReachRight,OwnTagRight);
            }
            OwnBarEnd=FVector2f(OwnTagRight,BarTop+TotalInnerH*.5f);bOwnBarEnd=true;
            float ReachTop=BarTop-2.f,ReachBottom=OwnBottom;
            if(OwnCharacter)
            {
                int32 Seat=LDHUD::SeatOf(Public->DemoLobby,Own.ContenderId);
                if(Seat==INDEX_NONE){Seat=OwnCharacter->PresentationKey;}
                const FLDProgressionView* OwnProgression=PC->ReadOwnProgression();
                const uint8 OwnLevel=OwnProgression&&OwnProgression->bValid?OwnProgression->Level:0;
                const float PlateLeft=DrawLevelBadge(BarLeft,BarTop,TotalInnerH,Seat,OwnLevel);
                // A level just gained: two orange rings leave the badge.
                const double LevelNow=FPlatformTime::Seconds();
                if(OwnLevelMatch!=Own.Match){OwnLevelMatch=Own.Match;OwnLevelSeen=0;OwnLevelAt=-1.;}
                if(OwnLevel>0)
                {
                    if(OwnLevelSeen>0&&OwnLevel>OwnLevelSeen){OwnLevelAt=LevelNow;}
                    OwnLevelSeen=OwnLevel;
                }
                if(OwnLevelAt>=0.&&LevelNow-OwnLevelAt<.8)
                {
                    const FVector2D Heart(PlateLeft+LevelRadius*.866f,BarTop+TotalInnerH*.5f);
                    const FBox2D Badge(Heart-FVector2D(LevelRadius),Heart+FVector2D(LevelRadius));
                    const LDUIPaint::FContext Rings(E,Base+6,G);
                    for(const double Late:{0.,.16}){LDFx::Burst(Rings,Base+6,Badge,LDBroadcast::Orange,LevelNow-OwnLevelAt-Late,2.8f,.56,4.f,true);}
                }
                ReachLeft=FMath::Min(ReachLeft,PlateLeft);
                ReachTop=FMath::Min(ReachTop,FMath::Min(BarTop-3.f,BarTop+TotalInnerH*.5f-LevelRadius-1.f));
                ReachBottom=FMath::Max(ReachBottom,BarTop+TotalInnerH*.5f+LevelRadius);
            }
            if(PC->HUDUI)
            {
                // The own skill's windup under the bars, as another body's cast reads; the dash cancelling it snaps it in two.
                const LDHudNext::FDashCancelWatch& Windup=PC->HUDUI->OwnWindup();
                const double ReadTop=BarTop+TotalInnerH+1.5f+CastReadGap;
                const FBox2D ReadBar(FVector2D(BarLeft,ReadTop),FVector2D(BarLeft+ContenderBarWidth,ReadTop+CastReadHeight));
                const float Wound=bHasServerMs?Windup.Windup(NowServerMs):-1.f;
                const double SnapAge=Windup.At>=0.?UiNow-Windup.At:-1.;
                // A new life (or match) starts with no bar, no flash and the authority's release as already seen.
                const FLDCombatCueFacts& OwnCues=Combat.Cues;
                if(OwnCastMatch!=Own.Match||OwnCastLife!=Own.Life)
                {
                    OwnCastMatch=Own.Match;OwnCastLife=Own.Life;
                    OwnCastShare=-1.f;OwnCastReleasedAt=-1.;OwnCastBarAt=-1.;OwnCastReleaseSeen=OwnCues.ReleasedAtMs;
                }
                // The bar takes the running cast's element ink and heavy breath (its public Commit mark) from the own body's
                // public windup look, as another body's bar reads them.
                FLinearColor OwnInk=LDHUDStyle::CastRead;
                bool bOwnHeavy=false;
                if(const ULDHumanoidVisualComponent* OwnLook=OwnCharacter?OwnCharacter->FindComponentByClass<ULDHumanoidVisualComponent>():nullptr)
                {
                    ULDHumanoidVisualComponent::FGroundWindup Tell;
                    if(OwnLook->ReadGroundWindup(Tell)){OwnInk=LDHudNext::OwnSkillInk(PC->HUDUI&&PC->CombatView.ActionEntry!=ELDCombatEntry::None
                ?PC->HUDUI->OwnEntryElement(PC->CombatView.ActionEntry):LDObservation::MainElementOf(Tell.Cast.Elements));bOwnHeavy=LDCastLook::Marks(Tell.Cast,LDCastLook::Commit);}
                }
                // The authority released a skill (not a basic) while the bar was up a moment ago: it flashes once. A dash cancel
                // releases nothing, so its snap never flashes.
                const bool bNewRelease=OwnCues.ReleasedAtMs!=OwnCastReleaseSeen;
                OwnCastReleaseSeen=OwnCues.ReleasedAtMs;
                if(bNewRelease&&OwnCues.ReleasedAtMs>0&&!OwnCues.bReleasedBasic&&OwnCastBarAt>=0.&&UiNow-OwnCastBarAt<.35)
                {OwnCastReleasedAt=UiNow;OwnCastBarAt=-1.;}
                if(Wound>=0.f)
                {
                    // Hand-built like the broadcast plates (LDHudNext::PaintCastBar, VFX.md §1).
                    LDHudNext::PaintCastBar(Fx(),Base+1,ReadBar,Wound,OwnInk,UiNow,bOwnHeavy);
                    OwnCastShare=Wound;OwnCastInk=OwnInk;OwnCastBarAt=UiNow;
                    ReachBottom=FMath::Max(ReachBottom,float(ReadBar.Max.Y)+2.f);
                }
                else if(SnapAge>=0.&&SnapAge<LDHudNext::CastSnapSeconds)
                {LDHudNext::PaintCastSnap(Fx(),Base+3,ReadBar,SnapAge);OwnCastShare=-1.f;OwnCastBarAt=-1.;OwnCastReleasedAt=-1.;}
                else
                {
                    OwnCastShare=-1.f;
                    if(OwnCastReleasedAt>=0.&&UiNow-OwnCastReleasedAt<LDHudNext::CastReleaseSeconds)
                    {
                        LDHudNext::PaintCastRelease(Fx(),Base+3,ReadBar,UiNow-OwnCastReleasedAt,OwnCastInk);
                        ReachBottom=FMath::Max(ReachBottom,float(ReadBar.Max.Y)+2.f);
                    }
                }
            }
            float BestCCFrac=0.f;FString BestCCName;
            for(const FLDCombatStatusView& St:Combat.Statuses)
            {
                const TCHAR* CCName=nullptr;
                if(WorldIsHardCC(St.StatusId,CCName)&&bHasServerMs&&St.ExpiresAtMs>NowServerMs)
                {
                    const float RemSec=float(St.ExpiresAtMs-NowServerMs)/1000.f;
                    const float Frac=FMath::Clamp(RemSec/2.5f,.08f,1.f);
                    if(Frac>BestCCFrac){BestCCFrac=Frac;BestCCName=CCName;}
                }
            }
            if(BestCCFrac>0.f)
            {
                // A hard control: the white bar of its time over the health bar and its name on a white chip.
                const float CCTop=ReachTop-WorldCCBarHeight-2.f;
                Box(2,FVector2f(BarLeft-1.f,CCTop-1.f),FVector2f(ContenderBarWidth+2.f,WorldCCBarHeight+2.f),WorldOuterRim);
                Box(3,FVector2f(BarLeft,CCTop),FVector2f(ContenderBarWidth*BestCCFrac,WorldCCBarHeight),WorldCCBarFill);
                const FVector2f CCE=LDRingPaint::MeasureKept(BestCCName,TinyBoldFont);
                const FVector2f ChipSize=Chip(BestCCName,TinyBoldFont,WorldCCBarFill,LDBroadcast::Ink,FVector2f(BarLeft,CCTop-3.5f-CCE.Y-2.f));
                ReachTop=CCTop-3.5f-ChipSize.Y;
            }
            const TArray<FLDOwnStatusMark>* Marks=PC->HUDUI?&PC->HUDUI->GetOwnStatusMarks():nullptr;
            if (Frame && Frame->OwnRuneFlags)
            {
                const float Side = FMath::RoundToFloat(OwnStatusSide * TextScale);
                TArray<ELDFieldPickupKind, TInlineAllocator<5>> Runes;
                for (uint8 Index = uint8(ELDFieldPickupKind::Speed); Index <= uint8(ELDFieldPickupKind::Damage); ++Index)
                {
                    if (Frame->OwnRuneFlags & (1U << Index)) { Runes.Add(ELDFieldPickupKind(Index)); }
                }
                const auto Squares = LDWorldLabels::OwnStatusIconRects(Runes.Num(), OwnX, ReachTop - WorldRowGap - 1.f,
                    Side, OwnStatusGap, OwnStatusPerRow);
                for (int32 Index = 0; Index < Squares.Num(); ++Index)
                {
                    const FSlateRect& Square = Squares[Index];
                    PaintRune(Runes[Index], FVector2f(Square.Left,Square.Top), Side);
                    ReachTop = FMath::Min(ReachTop, Square.Top - WorldRowGap);
                    ReachLeft = FMath::Min(ReachLeft, Square.Left);
                    ReachRight = FMath::Max(ReachRight, Square.Right);
                }
            }
            // The own marks in the HUD's order (control, hurts, helps), then the own short windows (免控, 站稳).
            const TArray<LDWorldLabels::FLabel::FStatusPart> OwnCues=LDWorldLabels::CueParts(Frame?Frame->OwnProtoFlags:0);
            const int32 MarkCount=Marks?Marks->Num():0;
            TArray<LDWorldLabels::FMarkKey,TInlineAllocator<16>> OwnKeys;
            for(int32 Index=0;Index<MarkCount;++Index)
            {OwnKeys.Add({LDWorldLabels::MarkKeyOf((*Marks)[Index].StatusId,(*Marks)[Index].Glyph),(*Marks)[Index].Stacks,nullptr});}
            for(const LDWorldLabels::FLabel::FStatusPart& Cue:OwnCues){OwnKeys.Add({LDWorldLabels::MarkKeyOf(0,Cue.Text),1,&Cue});}
            LDWorldLabels::AdvanceMarks(OwnMarkTrack,OwnKeys,UiNow);
            for(TPair<uint32,LDWorldLabels::FMarkMotion>& Each:OwnMarkTrack.Held){Each.Value.Side=0.f;}
            if(MarkCount+OwnCues.Num()>0)
            {
                const float Side=OwnMarkSide;
                const TArray<FSlateRect> Squares=LDWorldLabels::OwnStatusIconRects(MarkCount+OwnCues.Num(),OwnX,ReachTop-WorldRowGap-1.f,Side,OwnStatusGap,OwnStatusPerRow);
                for(int32 Index=0;Index<Squares.Num();++Index)
                {
                    const FSlateRect& Square=Squares[Index];
                    const FVector2f At(Square.Left,Square.Top);
                    LDWorldLabels::FMarkMotion* Motion=OwnMarkTrack.Held.Find(OwnKeys[Index].Key);
                    const float Grow=Motion?LDWorldLabels::MarkScale(*Motion,UiNow):1.f;
                    if(Motion){Motion->Offset=At-OwnAnchor;Motion->Side=Side;}
                    if(Index<MarkCount)
                    {
                        const FLDOwnStatusMark& Mark=(*Marks)[Index];
                        FString ElementGlyph;FLinearColor ElementInk=FLinearColor::White;
                        const bool bElement=Mark.StatusId!=0&&LDWorldLabels::ElementDisc(Mark.StatusId,ElementGlyph,ElementInk);
                        const LDWorldLabels::EStatusTone Tone=Mark.StatusId!=0?LDWorldLabels::StatusTone(Mark.StatusId)
                            :Mark.bPositive?LDWorldLabels::EStatusTone::Helps:LDWorldLabels::EStatusTone::Hurts;
                        const FLDCombatStatusView* Timed=Mark.StatusId!=0&&bHasServerMs?Combat.Statuses.FindByPredicate([&Mark](const FLDCombatStatusView& Each)
                            {return Each.StatusId==Mark.StatusId&&Each.ExpiresAtMs>0;}):nullptr;
                        const float Blink=Timed?LDWorldLabels::MarkBlink(Mark.Remaining,float(Timed->ExpiresAtMs-NowServerMs)/1000.f,UiNow):1.f;
                        if(Motion&&Motion->Part.Glyph.IsEmpty())
                        {
                            // Kept for the moment it leaves, when the HUD no longer lists it.
                            LDWorldLabels::FLabel::FStatusPart& Kept=Motion->Part;
                            Kept.StatusId=Mark.StatusId;Kept.Tone=Tone;Kept.bElement=bElement;Kept.ElementInk=ElementInk;Kept.Glyph=bElement?ElementGlyph:Mark.Glyph;
                            if(Mark.StatusId!=0){Kept.IconId=LDHUD::StatusIconId(Content,Mark.StatusId);}
                        }
                        PaintMark(At,Side,Tone,bElement,ElementInk,bElement?nullptr:PC->HUDUI->OwnStatusBrush(Mark.ViewIndex),
                            bElement?ElementGlyph:Mark.Glyph,Mark.Stacks,Mark.Remaining,NAME_None,Grow,Blink,StackScaleOf(Motion));
                        OwnMarkRects.Add(FSlateRect(FVector2D(G.LocalToAbsolute(FVector2f(Square.Left,Square.Top))),FVector2D(G.LocalToAbsolute(FVector2f(Square.Right,Square.Bottom)))));
                    }
                    else
                    {
                        const LDWorldLabels::FLabel::FStatusPart& Cue=OwnCues[Index-MarkCount];
                        PaintMark(At,Side,Cue.Tone,false,FLinearColor::White,nullptr,Cue.Glyph,1,-1.f,NAME_None,Grow);
                    }
                    ReachTop=FMath::Min(ReachTop,Square.Top-2.f);ReachLeft=FMath::Min(ReachLeft,Square.Left-2.f);ReachRight=FMath::Max(ReachRight,Square.Right+2.f);
                }
            }
            else if(!OwnNotice.IsEmpty())
            {
                const float NoticeHalf=LDRingPaint::MeasureKept(OwnNotice,StatusFont).X*.5f+4.f;
                float NoticeBottom=ReachTop-WorldRowGap;
                ChipLine(OwnNotice,StatusFont,LDInk::WorldChip,LDHUDStyle::TextSecondary,OwnX,NoticeBottom);
                ReachTop=NoticeBottom;ReachLeft=FMath::Min(ReachLeft,OwnX-NoticeHalf);ReachRight=FMath::Max(ReachRight,OwnX+NoticeHalf);
            }
            PaintLeaving(OwnMarkTrack,OwnAnchor);
            Placed.Add(FSlateRect(ReachLeft,ReachTop,ReachRight,ReachBottom));
        }
    }
    else if(IsValid(NoticeBody)&&Projector.Project(NoticeBody->PresentedLocation()+FVector(0,0,OwnBarsHeadroomCm),OwnScreen))
    {
        const float OwnX=float(OwnScreen.X)*ToLocalX,OwnBottom=float(OwnScreen.Y)*ToLocalY;
        if(!Culled(OwnX,OwnBottom))
        {
            const float NoticeHalf=LDRingPaint::MeasureKept(OwnNotice,StatusFont).X*.5f+4.f;
            float NoticeTop=OwnBottom;
            ChipLine(OwnNotice,StatusFont,LDInk::WorldChip,LDHUDStyle::TextSecondary,OwnX,NoticeTop);
            Placed.Add(FSlateRect(OwnX-NoticeHalf,NoticeTop,OwnX+NoticeHalf,OwnBottom));
        }
    }
    if(PC->HUDUI){PC->HUDUI->ReportOwnStatusRects(MoveTemp(OwnMarkRects));}
    // C-12: while a shown caster's unit skill locks the own body, a red mark over the own head points toward that caster.
    FVector2D LockScreen;
    if(Frame&&IsValid(OwnBody)&&!Frame->IncomingLocks.IsEmpty()
        &&Projector.Project(OwnBody->PresentedLocation()+FVector(0,0,OwnBarsHeadroomCm+60.),LockScreen))
    {
        const FVector2f Head(float(LockScreen.X)*ToLocalX,float(LockScreen.Y)*ToLocalY);
        const FLinearColor LockInk=LDWorldIndicatorStyle::Ink(WorldIncomingLockInk);
        Diamond(12,Head,BadgeSide,LockInk);
        for(const FLDObservedIncomingLock& Lock:Frame->IncomingLocks)
        {
            const FLDObservedUnitView* Caster=Frame->Units.FindByPredicate([&Lock](const FLDObservedUnitView& Unit){return Unit.Handle==Lock.SourceHandle;});
            FVector2D CasterScreen;
            if(!Caster||!Projector.Project(FVector(Caster->FeetCm)+FVector(0,0,OwnBarsHeadroomCm),CasterScreen)){continue;}
            const FVector2f Toward=FVector2f(float(CasterScreen.X)*ToLocalX,float(CasterScreen.Y)*ToLocalY)-Head;
            if(Toward.IsNearlyZero()){continue;}
            FSlateDrawElement::MakeLines(E,Base+12,G.ToPaintGeometry(),{Head,Head+Toward.GetSafeNormal()*(BadgeSide*2.2f)},
                ESlateDrawEffect::None,LockInk,true,2.f*LDWorldIndicatorStyle::StrokeScale);
        }
    }

    // C-10 prototype (-LDProtoAgency) 急眼了 and ST-01 免控 / 站稳 are marks in each body's status row (LDWorldLabels::CueParts).

    // Prune unit damage-trail and occlusion caches strictly to handles visible in this exact frame (no cross-visibility memory).
    TSet<FGuid> SeenHandles;
    if(Frame){for(const FLDObservedUnitView& Unit:Frame->Units){SeenHandles.Add(Unit.Handle);}}
    // A unit killed in sight leaves its bar behind for a moment; any other unit gone from the frame leaves nothing.
    if(Frame)
    {
        for(const TPair<FGuid,FShownBar>& Last:ShownBars)
        {
            if(SeenHandles.Contains(Last.Key)){continue;}
            if(Frame->RecentTerminations.ContainsByPredicate([&Last](const FLDObservedUnitTermination& Each){return Each.Handle==Last.Key;}))
            {DyingBars.Emplace(Last.Value,UiNow);}
            // Out of sight (not killed): its bar sinks away where it last stood (LDWorldLabels::LabelLeave).
            else{LeavingBars.Emplace(Last.Value,UiNow);}
        }
    }
    else{DyingBars.Reset();LeavingBars.Reset();}
    ShownBars.Reset();
    // When each unit came into sight: a new one rises into place (LDWorldLabels::LabelEnter).
    for(auto It=UnitSeenAt.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=UnitFolds.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(const FGuid& Seen:SeenHandles){if(!UnitSeenAt.Contains(Seen)){UnitSeenAt.Add(Seen,UiNow);}}
    for(auto It=UnitCasts.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=UnitMarks.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    if(const FGuid Chosen=bHasInspected?Inspected.Handle:FGuid();Chosen!=TargetShown){TargetShown=Chosen;TargetAt=Chosen.IsValid()?UiNow:-10.;}
    for(auto It=UnitTrails.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=UnitOcclusions.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=BodyTags.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=UnitStatusRings.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    for(auto It=CrowdNudges.CreateIterator();It;++It){if(!SeenHandles.Contains(It.Key())){It.RemoveCurrent();}}
    // Authority time for the status rings and body tags; a cast's read bar runs on the relay's presentation clock, so it
    // fills with the caster's delayed windup pose.
    const double TagNowSec=bHasServerMs?double(NowServerMs)/1000.:FrameServerSec;
    double PresentationAt=0.;
    const bool bPresentationClock=Relay&&Relay->ReadPresentationTime(PresentationAt);
    const FSlateFontInfo CastFont=WorldLabelFont(TEXT("Bold"),LDHUDStyle::TypeSmall,TextScale);

    struct FPending
    {
        LDWorldLabels::FLabel Label;
        int64 CurrentHPP2=0,MaxHPP2=0,ShieldP2=0;
        bool bPeddler=false;
        bool bHasMomentum=false;
        float MomentumFrac=0.f;
        bool bEmpowerReady=false;
        // The share of each status part's time left (-1: untimed or not a status), parallel to Label.StatusParts.
        TArray<float> PartRemaining;
        // Each part's seconds left (0: untimed) and its motion's key (LDWorldLabels::FMarkTrack), in the same order.
        TArray<float> PartLeft;
        TArray<uint32> PartKeys;
        // The body point the label hangs over.
        FVector AnchorCm=FVector::ZeroVector;
        // A windup cut off BrokenAge seconds ago (-1: none) at BrokenFrac of its bar.
        float BrokenAge=-1.f;
        float BrokenFrac=0.f;
        // A cast in its windup: the read bar's share (-1: none) and the cast's name under it.
        float CastFrac=-1.f;
        FString CastName;
        // The cast's bar ink (LDHudNext::CastBarInk) and whether it is a heavy (Commit) windup.
        FLinearColor CastInk=LDHUDStyle::CastRead;
        bool bCastHeavy=false;
        // 免疫 / 抵抗 tag beside the bar (LDObservation::EBodyEvent; 0 none).
        uint8 BodyEvent=0;
        float CCFrac=0.f;
        FString CCName;
        // The status row's marks in priority order and how many a "+N" mark stands for (LDWorldLabels::ShownStatusOrder).
        TArray<int32> MarkOrder;
        int32 HiddenMarks=0;
        LDWorldLabels::FBarTrailState TrailSnapshot;
        float CentreX=0.f,Bottom=0.f,LeftReach=0.f,RightReach=0.f,TextWidth=0.f,Height=0.f,Row=0.f;
        float Below=0.f;  // how far the level badge reaches under Bottom
        bool bPublicService=false;
        // The current target (inspected) or the unit under the pointer: its name shows and a contender's bar turns live red.
        bool bFocused=false;
        // 掏兜: the own stacks on this carrier ("2/3"); empty otherwise.
        FString Pickpocket;
        // The emblem carrier (public): his bar is framed in gold with the emblem's time left ("章 0:42").
        FString Carrier;
        // 吨位碾压: the own health share presses this unit (its holder only).
        bool bHammer=false;
        // P1-D 免控霸体: the unit's public cue flags, for its bar's gilded frame (LDWorldLabels::BarFrameOf).
        uint16 CueFlags=0;
        // P3-B CrowdLOD: a heavy windup is read now (CommitWindup, or a committing cast in its windup); the label is in the
        // focus layer (focused, a carrier or a heavy windup); it folds to the crowd's thin bar this frame.
        bool bHeavyWindup=false;
        bool bFocusLayer=false;
        bool bFolded=false;
        // HUD motion batch 3: how far it is folded now (0 open .. 1 folded; bFolded is where it is heading, the layout's
        // state) and, while it moves, the open row's marks the fold hides (they shrink to the bar as it folds).
        float FoldShare=0.f;
        TArray<int32> FoldingMarks;
    };
    TArray<FPending> Pending;
    {
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Gather);
    if(Public->PublicMatch.Generation==Own.Match&&Public->PublicMatch.Phase==ELDMatchPhase::Rest)
    {
        const auto PublicLabel=[&](const FVector& Position,const FString& Name)
        {
            FVector2D Screen;
            if(!Projector.Project(Position,Screen)){return;}
            FPending Entry;Entry.Label.Name=Name;Entry.bPublicService=true;
            Entry.CentreX=float(Screen.X)*ToLocalX;Entry.Bottom=float(Screen.Y)*ToLocalY;
            if(Culled(Entry.CentreX,Entry.Bottom)){return;}
            const FVector2f Extent=LDRingPaint::MeasureKept(Name,CampFont);
            Entry.TextWidth=Extent.X;Entry.Height=Extent.Y;
            Pending.Add(MoveTemp(Entry));
        };
    }
    if(Frame)
    {
        for(const FLDObservedUnitView& Unit:Frame->Units)
        {
            FVector Centre;
            bool bRecentAttacker=false;
            if(!Relay->ReadPresentedLocation(Unit.Handle,Unit.ObservationEpoch,Centre,&bRecentAttacker)){continue;}
            const bool bContender=Unit.Kind==ELDObservedUnitKind::Contender;
            FPending Entry;
            Entry.Label=LDWorldLabels::Build(Unit,bContender?LDHUD::ObservedContenderName(Public->DemoLobby,Unit.ContenderId)
                :FString(),Content,Frame->SampledAtServerSec);
            Entry.CurrentHPP2=Unit.Health.CurrentP2;
            Entry.MaxHPP2=Unit.Health.MaxP2;
            Entry.ShieldP2=Entry.MaxHPP2>0?FMath::RoundToInt64(double(Entry.Label.ShieldFraction)*double(Entry.MaxHPP2)):0;
            if(bContender&&(Unit.AuthorizedFieldMask&LDObservation::Momentum)!=0)
            {
                Entry.bHasMomentum=true;
                Entry.MomentumFrac=float(Unit.MomentumBar)/float(LDObservation::MomentumBarFull);
                Entry.bEmpowerReady=Unit.EmpowerReady!=0;
            }
            for(const FLDObservedStatus& St:Unit.Statuses)
            {
                const TCHAR* CCName=nullptr;
                if(WorldIsHardCC(St.StatusId,CCName)&&St.ExpiresAtServerMs>0)
                {
                    const double RemSec=(double(St.ExpiresAtServerMs)-FrameServerSec*1000.)/1000.;
                    if(RemSec>0.)
                    {
                        const float Frac=float(FMath::Clamp(RemSec/2.5,.08,1.));
                        if(Frac>Entry.CCFrac){Entry.CCFrac=Frac;Entry.CCName=CCName;}
                    }
                }
            }
            Entry.Label.StatusParts.Append(LDWorldLabels::CueParts(Unit.CueFlags));
            Entry.CueFlags=Unit.CueFlags;
            // Each timed status's ring: Build adds one part per listed status first, in the same order.
            {
                TMap<uint8,LDWorldLabels::FRingSpan>& Rings=UnitStatusRings.FindOrAdd(Unit.Handle);
                Entry.PartRemaining.Init(-1.f,Entry.Label.StatusParts.Num());
                Entry.PartLeft.Init(0.f,Entry.Label.StatusParts.Num());
                const int64 RingNowMs=FMath::RoundToInt64(TagNowSec*1000.);
                for(int32 Index=0;Index<Unit.Statuses.Num()&&Index<Entry.PartRemaining.Num();++Index)
                {
                    const FLDObservedStatus& St=Unit.Statuses[Index];
                    if(St.ExpiresAtServerMs<=0){continue;}
                    Entry.PartRemaining[Index]=LDWorldLabels::RingFraction(Rings.FindOrAdd(St.StatusId),St.ExpiresAtServerMs,RingNowMs);
                    Entry.PartLeft[Index]=float(double(St.ExpiresAtServerMs-RingNowMs)/1000.);
                }
                TArray<LDWorldLabels::FMarkKey,TInlineAllocator<16>> Keys;
                for(const LDWorldLabels::FLabel::FStatusPart& Part:Entry.Label.StatusParts)
                {
                    Keys.Add({LDWorldLabels::MarkKeyOf(Part.StatusId,Part.Text),Part.Stacks,&Part});
                    Entry.PartKeys.Add(Keys.Last().Key);
                }
                LDWorldLabels::FMarkTrack& Track=UnitMarks.FindOrAdd(Unit.Handle);
                LDWorldLabels::AdvanceMarks(Track,Keys,UiNow);
                for(TPair<uint32,LDWorldLabels::FMarkMotion>& Each:Track.Held){Each.Value.Side=0.f;}
                for(auto It=Rings.CreateIterator();It;++It)
                {
                    const uint8 Id=It.Key();
                    if(!Unit.Statuses.ContainsByPredicate([Id](const FLDObservedStatus& St){return St.StatusId==Id&&St.ExpiresAtServerMs>0;})){It.RemoveCurrent();}
                }
            }
            // A cast in its windup reads under the caster's bars instead of floating its name: the cue's public age and
            // impact delay (action start to release) give the share; an immediate cast has no windup and no bar.
            const bool bNamedCast=Unit.ActionCue==ELDObservedActionCue::Cast&&(Unit.ActionAbility!=0||(!bContender&&Unit.CreatureId!=0));
            if(bNamedCast&&Unit.ActionCueImpactDelayMs>0)
            {
                const double ClockSec=bPresentationClock?PresentationAt:TagNowSec;
                const double AgeMs=double(Unit.ActionCueAgeMs)+FMath::Max(0.,(ClockSec-Frame->SampledAtServerSec)*1000.);
                if(AgeMs<double(Unit.ActionCueImpactDelayMs))
                {
                    Entry.CastFrac=float(FMath::Clamp(AgeMs/double(Unit.ActionCueImpactDelayMs),0.,1.));
                    Entry.CastInk=LDHudNext::CastBarInk(Unit.ActionCast);Entry.bCastHeavy=LDCastLook::Marks(Unit.ActionCast,LDCastLook::Commit);
                }
            }
            // A windup cut off before its release (LDWorldLabels::CastCutOff) breaks its bar where it stood.
            {
                FCastWatch& Watch=UnitCasts.FindOrAdd(Unit.Handle);
                const double Sampled=Frame->SampledAtServerSec;
                if(Sampled>Watch.SampledSec)
                {
                    if(LDWorldLabels::CastCutOff(Watch.bWindup&&!Watch.Name.IsEmpty(),Watch.ImpactAtSec,Watch.SampledSec,
                        Unit.ActionCue==ELDObservedActionCue::Cast,Sampled)){Watch.BrokenAt=UiNow;}
                    const bool bWindup=bNamedCast&&Unit.ActionCueAgeMs<Unit.ActionCueImpactDelayMs;
                    if(bWindup)
                    {
                        if(!Watch.bWindup){Watch.Name.Reset();}
                        Watch.ImpactAtSec=Sampled+double(Unit.ActionCueImpactDelayMs-Unit.ActionCueAgeMs)/1000.;Watch.BrokenAt=-1.;
                    }
                    Watch.bWindup=bWindup;Watch.SampledSec=Sampled;
                }
                if(Entry.CastFrac>=0.f){Watch.Frac=Entry.CastFrac;}
                else if(Watch.BrokenAt>=0.&&UiNow-Watch.BrokenAt<LDWorldLabels::CastBreakSeconds)
                {Entry.BrokenAge=float(UiNow-Watch.BrokenAt);Entry.BrokenFrac=Watch.Frac;Entry.CastName=Watch.Name;}
            }
            // 免疫 / 抵抗: the newest such event of the unit holds its tag for BodyTagSeconds.
            if((Unit.EventCue==LDObservation::EventImmune||Unit.EventCue==LDObservation::EventResisted)&&Unit.EventCueAgePlusOneMs>0)
            {
                FBodyTag& Tag=BodyTags.FindOrAdd(Unit.Handle);
                const double At=Frame->SampledAtServerSec-double(Unit.EventCueAgePlusOneMs-1)/1000.;
                if(At>=Tag.AtSec){Tag.Event=Unit.EventCue;Tag.AtSec=At;}
            }
            if(const FBodyTag* Tag=BodyTags.Find(Unit.Handle);Tag&&TagNowSec-Tag->AtSec<LDWorldLabels::BodyTagSeconds){Entry.BodyEvent=Tag->Event;}
            if(Entry.Label.bHealth)
            {
                LDWorldLabels::FBarTrailState& Trail=UnitTrails.FindOrAdd(Unit.Handle);
                LDWorldLabels::AdvanceBarTrail(Trail,Entry.CurrentHPP2,Entry.MaxHPP2,Entry.ShieldP2,
                    Unit.RecentHitAgePlusOneMs!=0?Unit.HitFlags:0,Unit.RecentHitId,UiNow);
                Entry.TrailSnapshot=Trail;
            }
            if(bContender)
            {
                // Nobody can be attacked in a rest.
                Entry.Label.bPeaceful=Public->PublicMatch.Phase==ELDMatchPhase::Rest;
                if(bPickpocket&&Unit.ContenderId==OwnCombatView.PickpocketTarget)
                {Entry.Pickpocket=FString::Printf(TEXT("%d/%lld"),OwnCombatView.PickpocketStacks,Content->Parameters.Milestone.PickpocketStacks);}
                if(const FLDEmblemView* Carried=Public->PublicMatch.Emblems.FindByPredicate([&Unit](const FLDEmblemView& Emblem)
                    {return Emblem.Carrier.IsValid()&&Emblem.Carrier==Unit.ContenderId;}))
                {
                    Entry.Carrier=bLabelClock?TEXT("章 ")+LDHUD::Clock(Carried->ExpireAtMs-LabelNowMs):FString(TEXT("章"));
                }
                // 烫手山芋 and 悬赏: the bomb (with its fuse) and the bounty read over their carrier like the emblem.
                const FLDDailyView& Daily=Public->PublicMatch.Daily;
                if(Daily.Has(ELDDailyModifier::HotPotato)&&Daily.PotatoHolder.IsValid()&&Daily.PotatoHolder==Unit.ContenderId)
                {
                    Entry.Carrier=bLabelClock&&Daily.PotatoExplodeAtMs>0?TEXT("烫 ")+LDHUD::Clock(Daily.PotatoExplodeAtMs-LabelNowMs):FString(TEXT("烫"));
                }
                else if(Daily.Has(ELDDailyModifier::Bounty)&&Daily.Bounty.IsValid()&&Daily.Bounty==Unit.ContenderId){Entry.Carrier=TEXT("赏");}
                // Phase 2D 上热搜赏金池: the trending contender carries its saved bounty pool over its head (its killer takes
                // it, at least REWARD.BountyPoints and at most BountyMaxPoints).
                else if(const FLDLeaderView& Notice=Public->PublicMatch.Leader;
                    (Notice.Leader.IsValid()&&Notice.Leader==Unit.ContenderId)||(Notice.RunnerUp.IsValid()&&Notice.RunnerUp==Unit.ContenderId))
                {
                    const int32 Pool=Notice.Leader==Unit.ContenderId?Notice.BountyPool:Notice.RunnerUpBountyPool;
                    const int32 Pays=Content?FMath::Clamp<int32>(Pool,int32(Content->Parameters.BountyPoints),
                        FMath::Max(int32(Content->Parameters.BountyPoints),int32(Content->Parameters.BountyMaxPoints))):Pool;
                    Entry.Carrier=FString::Printf(TEXT("悬赏 +%d"),Pays);
                }
            }
            Entry.bHammer=!Entry.Label.bPeaceful&&LDWorldLabels::PressesHealth(bTonnage,OwnCombatView.HPP2,OwnCombatView.MaxHPP2,Unit);
            Entry.bFocused=(bHasHovered&&Unit.Handle==HoveredHandle&&Unit.ObservationEpoch==HoveredEpoch)||(bHasInspected&&Unit.Handle==Inspected.Handle);
            Entry.bHeavyWindup=(Unit.CueFlags&LDObservation::CommitWindup)!=0
                ||(Entry.CastFrac>=0.f&&(Unit.ActionCast.Threat&LDCastLook::Commit)!=0);
            Entry.bFocusLayer=Entry.bFocused||!Entry.Carrier.IsEmpty()||Entry.bHeavyWindup;
            // A camp member keeps its tier in its bar's size and accent; the Boss keeps its name.
            const bool bBossLabel=Entry.Label.CampTier==int8(ELDDemoCampTier::Boss)||Entry.Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean);
            if(!bContender&&!Entry.bFocused&&!bBossLabel&&!Unit.bPeddler){Entry.Label.Name.Reset();}
            const LDWorldLabels::FLabel& Label=Entry.Label;
            {
                const FVector UnitFeet=Centre-FVector(0.,0.,88.);
                const double UnitHeightCm=bContender?176.:WorldLabelHeadroomCm(Label)+48.;
                const double UnitRadiusCm=bContender?38.:44.;
                if(bBossLabel&&Unit.Health.CurrentP2!=0&&!(PC->HUDUI&&PC->HUDUI->AimDecalsLive()))
                {
                    // B3: the living Boss stands in a slow dark-gold pulse: a steady inner band and a swelling, fading outer one.
                    const FVector2f Pulse=LDWorldLabels::BossPulse(UiNow);
                    const FLinearColor DarkGold(.62f,.44f,.10f,1.f);
                    const auto FootRing=[&](double RadiusCm,const FLinearColor& Ink,float Thick)
                    {
                        constexpr int32 Steps=48;
                        TArray<FVector2f> Ring;
                        for(int32 Step=0;Step<=Steps;++Step)
                        {
                            const double Angle=UE_DOUBLE_TWO_PI*double(Step)/double(Steps);
                            FVector2D Screen;
                            if(!Projector.Project(UnitFeet+FVector(FMath::Cos(Angle)*RadiusCm,FMath::Sin(Angle)*RadiusCm,3.),Screen)){return;}
                            Ring.Add(FVector2f(float(Screen.X*ToLocalX),float(Screen.Y*ToLocalY)));
                        }
                        FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),Ring,ESlateDrawEffect::None,Faded(Ink),true,Thick);
                    };
                    FootRing(LDWorldLabels::BossRingCm,DarkGold.CopyWithNewOpacity(.55f),2.5f);
                    FootRing(LDWorldLabels::BossRingCm+LDWorldLabels::BossRingSwellCm*Pulse.X,DarkGold.CopyWithNewOpacity(Pulse.Y),3.5f);
                }
                if(Unit.bPeddler)
                {
                    Entry.bPeddler=true;
                    const FVector OwnFeetNow=IsValid(OwnBody)?OwnBody->PresentedLocation():(PC->GetPawn()?PC->GetPawn()->GetActorLocation():FVector(UE_BIG_NUMBER));
                    if(LDWorldLabels::GreetPeddler(bPeddlerNear,FVector::Dist2D(OwnFeetNow,Centre))){PeddlerGreetAt=UiNow;}
                }
                if(bContender&&!Label.bPeaceful)
                {
                    LDWorldLabels::FOcclusionSample& Occ=UnitOcclusions.FindOrAdd(Unit.Handle);
                    FSlateRect SilBounds;
                    if(SampleChestOccluded(Occ,UnitFeet)&&ProjectUnitCapsule(UnitFeet,UnitHeightCm,UnitRadiusCm,SilBounds))
                    {
                        DrawCapsuleSilhouette(SilBounds,EnemySilhouetteTint);
                    }
                }
                // The hover's corner brackets give way to the own targeted skill's reticle on the same unit (one lock language);
                // a recent attacker's orange brackets stay.
                const bool bLockedByReticle=PC->HUDUI&&PC->HUDUI->ShowsOwnLockOn(Unit.Handle);
                if(!Label.bPeaceful&&(bRecentAttacker||(bHasHovered&&!bLockedByReticle&&Unit.Handle==HoveredHandle&&Unit.ObservationEpoch==HoveredEpoch)))
                {
                    FSlateRect HoverBounds;
                    if(ProjectUnitCapsule(UnitFeet,UnitHeightCm,UnitRadiusCm,HoverBounds))
                    {
                        DrawBodyOutline(HoverBounds,bRecentAttacker?LDBroadcast::Orange:HoverHighlightTint);
                    }
                }
                const double ChosenAge=UiNow-TargetAt;
                if(Unit.Handle==TargetShown&&ChosenAge>=0.&&ChosenAge<LDWorldLabels::TargetShowSeconds)
                {
                    FSlateRect ChosenBounds;
                    if(ProjectUnitCapsule(UnitFeet,UnitHeightCm,UnitRadiusCm,ChosenBounds))
                    {
                        const float Gap=FMath::Lerp(LDWorldLabels::TargetGapFrom,LDWorldLabels::TargetGapTo,LDTween::Progress(ChosenAge,LDWorldLabels::TargetCloseSeconds,LDTween::ECurve::EaseOut));
                        const float Opacity=float(FMath::Min(1.,ChosenAge/.06)*FMath::Min(1.,(LDWorldLabels::TargetShowSeconds-ChosenAge)/.16));
                        LDFx::Brackets(Fx(),Base+10,FBox2D(FVector2D(ChosenBounds.Left,ChosenBounds.Top),FVector2D(ChosenBounds.Right,ChosenBounds.Bottom)),
                            Gap,FLinearColor::White.CopyWithNewOpacity(Opacity));
                    }
                }
            }
            FVector2D Screen;
            Entry.AnchorCm=Centre+FVector(0,0,WorldLabelHeadroomCm(Label));
            if((Label.Name.IsEmpty()&&Label.StatusParts.IsEmpty()&&!Label.bHealth)||!Projector.Project(Entry.AnchorCm,Screen)){continue;}
            Entry.CentreX=float(Screen.X)*ToLocalX;Entry.Bottom=float(Screen.Y)*ToLocalY;
            if(Culled(Entry.CentreX,Entry.Bottom)){continue;}
            // Text-only work for a label that is drawn (after the cull): the cast's name, the shown marks, the name's fit.
            if(Entry.CastFrac>=0.f)
            {
                if(!bContender)
                {
                    const FLDDemoMonsterDefinition* Caster=Content?Content->Monsters.FindByPredicate([&Unit](const FLDDemoMonsterDefinition& M)
                        {return M.NativeId==Unit.CreatureId;}):nullptr;
                    Entry.CastName=Caster?Caster->Skill.Name:FString();
                }
                else{Entry.CastName=LDHUD::AbilityName(Content,Unit.ActionAbility);}
                if(Entry.CastName.IsEmpty()){Entry.CastName=TEXT("施法");}
                UnitCasts.FindOrAdd(Unit.Handle).Name=Entry.CastName;
            }
            // A contender's name stays within its bar block: a longer one ends in "…".
            if(bContender&&LDRingPaint::MeasureKept(Entry.Label.Name,ContenderFont).X>ContenderNameMax)
            {
                FString& Name=Entry.Label.Name;
                while(Name.Len()>1&&LDRingPaint::MeasureKept(Name+TEXT("…"),ContenderFont).X>ContenderNameMax)
                {
                    // One whole character at a time: a surrogate pair leaves together.
                    Name.LeftChopInline(1);
                    if(Name.Len()>1&&StringConv::IsHighSurrogate(uint32(Name[Name.Len()-1]))){Name.LeftChopInline(1);}
                }
                Name+=TEXT("…");
            }
            Pending.Add(MoveTemp(Entry));
        }
    }
    // P3-B CrowdLOD: a crowd of bar-carrying units (Phase 4 A4: contenders, camp monsters and the Boss) folds its supporting
    // bodies in place (LDWorldLabels::CrowdFold); the own body counts toward it and never folds. The handles folded this frame keep folding a little longer (hysteresis).
    {
        TArray<LDWorldLabels::FCrowdMember> CrowdMembers;
        TArray<int32> CrowdEntries;
        if(bOwnAnchor)
        {
            LDWorldLabels::FCrowdMember& OwnMember=CrowdMembers.AddDefaulted_GetRef();
            OwnMember.Anchor=OwnAnchor;OwnMember.bFocus=true;
            CrowdEntries.Add(INDEX_NONE);
        }
        for(int32 PendingIndex=0;PendingIndex<Pending.Num();++PendingIndex)
        {
            const FPending& Candidate=Pending[PendingIndex];
            if(!LDWorldLabels::CountsInCrowd(Candidate.Label,Candidate.bPublicService)){continue;}
            LDWorldLabels::FCrowdMember& Member=CrowdMembers.AddDefaulted_GetRef();
            Member.Anchor=FVector2f(Candidate.CentreX,Candidate.Bottom);
            Member.bFocus=Candidate.bFocusLayer;
            Member.bWasFolded=Candidate.Label.Handle.IsValid()&&CrowdFolded.Contains(Candidate.Label.Handle);
            CrowdEntries.Add(PendingIndex);
        }
        const TArray<bool> CrowdFolds=LDWorldLabels::CrowdFold(CrowdMembers);
        CrowdFolded.Reset();
        for(int32 MemberIndex=0;MemberIndex<CrowdFolds.Num();++MemberIndex)
        {
            if(!CrowdFolds[MemberIndex]||!Pending.IsValidIndex(CrowdEntries[MemberIndex])){continue;}
            FPending& Folded=Pending[CrowdEntries[MemberIndex]];
            Folded.bFolded=true;
            if(Folded.Label.Handle.IsValid()){CrowdFolded.Add(Folded.Label.Handle);}
        }
        // HUD motion batch 3: the fold moves (LDWorldLabels::FLabelFold), the labels nearest the focus first. A label first
        // seen and the focus layer take their state at once (a hovered body still expands in place at once).
        TArray<FVector2f> FocusAnchors,TurnAnchors;
        TArray<int32> Turning;
        for(int32 MemberIndex=0;MemberIndex<CrowdMembers.Num();++MemberIndex)
        {
            if(CrowdMembers[MemberIndex].bFocus){FocusAnchors.Add(CrowdMembers[MemberIndex].Anchor);}
        }
        for(int32 PendingIndex=0;PendingIndex<Pending.Num();++PendingIndex)
        {
            FPending& Each=Pending[PendingIndex];
            if(!Each.Label.Handle.IsValid()||!Each.Label.bHealth||Each.bPublicService){continue;}
            LDWorldLabels::FLabelFold* Fold=UnitFolds.Find(Each.Label.Handle);
            if(!Fold||Each.bFocusLayer)
            {
                UnitFolds.FindOrAdd(Each.Label.Handle).Snap(Each.bFolded);
                continue;
            }
            if(Fold->bFolded!=Each.bFolded){Turning.Add(PendingIndex);TurnAnchors.Add(FVector2f(Each.CentreX,Each.Bottom));}
        }
        const TArray<int32> Ranks=LDWorldLabels::FoldRanks(TurnAnchors,FocusAnchors);
        for(int32 TurnIndex=0;TurnIndex<Turning.Num();++TurnIndex)
        {
            const FPending& Each=Pending[Turning[TurnIndex]];
            UnitFolds[Each.Label.Handle].Aim(Each.bFolded,UiNow,LDWorldLabels::FoldStepSeconds*double(Ranks[TurnIndex]));
        }
    }
    // The space each label takes: its bar row (full, or the folded thin bar) and its text rows.
    const auto MeasureLabel=[&](FPending& Measured)
    {
        if(Measured.bPublicService){return;}
        const LDWorldLabels::FLabel& MeasuredLabel=Measured.Label;
        // Progressive disclosure in a crowd: the focused unit shows every mark, the others their most urgent ones and every
        // key state; a folded bar keeps its key states only.
        Measured.MarkOrder=LDWorldLabels::CrowdStatusOrder(MeasuredLabel.StatusParts,Measured.bFocused?0:LDWorldLabels::UnfocusedStatusMax,
            Measured.bFolded,Measured.HiddenMarks);
        if(const LDWorldLabels::FLabelFold* Fold=MeasuredLabel.Handle.IsValid()?UnitFolds.Find(MeasuredLabel.Handle):nullptr)
        {
            Measured.FoldShare=Fold->Share(UiNow);
            // Folding in: the open row's marks the folded bar drops still stand, shrinking towards it (painted, not laid out).
            if(Measured.bFolded&&Measured.FoldShare<1.f)
            {
                int32 OpenHidden=0;
                for(const int32 Open:LDWorldLabels::CrowdStatusOrder(MeasuredLabel.StatusParts,Measured.bFocused?0:LDWorldLabels::UnfocusedStatusMax,false,OpenHidden))
                {if(!Measured.MarkOrder.Contains(Open)){Measured.FoldingMarks.Add(Open);}}
            }
        }
        if(MeasuredLabel.bHealth&&Measured.bFolded)
        {
            // P3-B folded: the thin bar with its rims, the seat diamond on its left and the control line over it.
            Measured.Row=LDWorldLabels::FoldedBarHeight+3.5f+(Measured.CCFrac>0.f?LDWorldLabels::FoldedControlLineHeight+2.f:0.f);
            Measured.LeftReach=LDWorldLabels::FoldedBarWidth*.5f+(MeasuredLabel.bContender?4.5f+(2.f*LDWorldLabels::FoldedDiamondSide+3.f)*.71f:1.5f);
            Measured.RightReach=LDWorldLabels::FoldedBarWidth*.5f+1.5f;
        }
        else if(MeasuredLabel.bHealth)
        {
            const FVector2f Dim=WorldBarDimensions(MeasuredLabel);
            const float BarRimW=Dim.X+3.f;
            const float TotalInnerH=Dim.Y+(Measured.bHasMomentum?ContenderMomentumHeight+1.f:0.f);
            const float TotalBarH=TotalInnerH+3.f;
            const bool bBadge=MeasuredLabel.bContender;
            const float ExtraTop=Measured.CCFrac>0.f?WorldCCBarHeight+LDRingPaint::MeasureKept(Measured.CCName,TinyBoldFont).Y+9.f:0.f;
            // The badge is centred on the bar block, whose bottom rim sits on Bottom: its top and bottom edges around it.
            Measured.Row=FMath::Max(TotalBarH,bBadge?TotalInnerH*.5f+1.5f+LevelRadius+1.f:0.f)+ExtraTop;
            Measured.Below=bBadge?FMath::Max(0.f,LevelRadius-TotalInnerH*.5f-1.5f):0.f;
            Measured.LeftReach=BarRimW*.5f+(bBadge?WorldBadgeGap+BadgeRim:0.f);
            Measured.RightReach=BarRimW*.5f;
            if(!Measured.Pickpocket.IsEmpty()){Measured.RightReach+=LDRingPaint::MeasureKept(Measured.Pickpocket,TinyBoldFont).X+12.f;}
            if(Measured.BodyEvent!=0)
            {
                Measured.RightReach+=LDRingPaint::MeasureKept(Measured.BodyEvent==LDObservation::EventImmune?LDTerms::Immune:LDTerms::Resisted,TinyBoldFont).X+14.f;
            }
            if(Measured.CastFrac>=0.f)
            {
                // The read bar and the cast's name hang under the bar block.
                const FVector2f NameExt=LDRingPaint::MeasureKept(Measured.CastName,CastFont);
                Measured.Below=FMath::Max(Measured.Below,CastReadGap+CastReadHeight+1.5f+NameExt.Y);
                Measured.LeftReach=FMath::Max(Measured.LeftReach,NameExt.X*.5f);
                Measured.RightReach=FMath::Max(Measured.RightReach,NameExt.X*.5f);
            }
            if(!Measured.Carrier.IsEmpty()){Measured.RightReach+=LDRingPaint::MeasureKept(Measured.Carrier,TinyBoldFont).X+14.f;}
        }
        float Lines=0.f;
        if(!MeasuredLabel.Name.IsEmpty()&&!Measured.bFolded)
        {
            const FVector2f Name=LDRingPaint::MeasureKept(MeasuredLabel.Name,MeasuredLabel.bContender?ContenderFont:CampFont);
            Measured.TextWidth=FMath::Max(Measured.TextWidth,Name.X);Lines+=Name.Y;
        }
        if(const int32 Count=Measured.MarkOrder.Num()+(Measured.HiddenMarks>0?1:0);Count>0)
        {
            // The status marks' rows (as painted below).
            const float Side=OtherMarkSide;
            const int32 Rows=(Count+OwnStatusPerRow-1)/OwnStatusPerRow;
            Measured.TextWidth=FMath::Max(Measured.TextWidth,float(FMath::Min(Count,OwnStatusPerRow))*(Side+OwnStatusGap));
            Lines+=float(Rows)*(Side+OwnStatusGap)+3.f;
        }
        Measured.Height=Measured.Row+(Measured.Row>0.f&&Lines>0.f?WorldRowGap:0.f)+Lines;
    };
    for(FPending& EachLabel:Pending){MeasureLabel(EachLabel);}
    }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Draw);
    Pending.Sort([](const FPending& A,const FPending& B){return A.Bottom>B.Bottom;});
    for(FPending& Entry:Pending)
    {
        LabelFade=1.f;
        float Bottom=Entry.Bottom;
        // The space the label really draws in: its bar row around the unit and its text rows where RowLeft puts them.
        const bool bBar=Entry.LeftReach>0.f||Entry.RightReach>0.f;
        const float TextLeft=RowLeft(Entry.CentreX,Entry.TextWidth);
        const float Left=bBar?FMath::Min(Entry.CentreX-Entry.LeftReach,TextLeft):TextLeft;
        const float Right=bBar?FMath::Max(Entry.CentreX+Entry.RightReach,TextLeft+Entry.TextWidth):TextLeft+Entry.TextWidth;
        // HUD chrome wins: a label whose rect meets the strip, score bug, target card, minimap or another HUD block is not
        // drawn (presentation only; the unit and its data are untouched). Labels never stack up past each other (P3-B): a
        // crowd folds in place and what overlap is left moves by a bounded nudge (LDWorldLabels::CrowdNudge).
        float NudgeX=0.f;
        const auto OnChrome=[&](float AtBottom)
        {
            const float AtLeft=Left+NudgeX,AtRight=Right+NudgeX;
            for(const FSlateRect& Other:HudReserved)
            {if(AtLeft-4.f<Other.Right&&AtRight+4.f>Other.Left&&AtBottom-Entry.Height-4.f<Other.Bottom&&AtBottom+Entry.Below>Other.Top){return true;}}
            // The open build ring wins too: a label that would sit on a ring part (band, host, card, table) is not drawn,
            // sampled at the label's corners and centre.
            if(Ring&&Ring->IsOpen())
            {
                const float Top=AtBottom-Entry.Height;
                const float Foot=AtBottom+Entry.Below;
                const FVector2D Samples[]={{AtLeft,Top},{AtRight,Top},{AtLeft,Foot},{AtRight,Foot},{(AtLeft+AtRight)*.5f,(Top+Foot)*.5f}};
                for(const FVector2D& Sample:Samples){if(Ring->IsHit(G.LocalToAbsolute(Sample))){return true;}}
            }
            return false;
        };
        // The focus layer (the current target, a carrier, a heavy windup) is never dropped for HUD chrome, and never leaves its
        // body either (Phase 4 A4): only a rigid offset inside the nudge bounds of its head anchor clears the chrome
        // (LDWorldLabels::ChromeStep); where none does it stays in place and fades. Any other label on chrome is not drawn.
        const bool bKeep=Entry.bFocusLayer;
        const auto MeetsChrome=[&](const FVector2f& By)
        {
            NudgeX=By.X;
            const bool bMeets=OnChrome(Bottom+By.Y);
            NudgeX=0.f;
            return bMeets;
        };
        LDWorldLabels::FChromeStep ChromeAvoid;
        if(MeetsChrome(FVector2f::ZeroVector))
        {
            if(!bKeep){continue;}
            ChromeAvoid=LDWorldLabels::ChromeStep(MeetsChrome);
        }
        // A public label pushed off the top flips under its anchor.
        if(Entry.bPublicService&&Bottom<Entry.Height){Bottom=Entry.Bottom+Entry.Height+2.f;}
        // Its own spot before any offset (the body's head anchor): the leader line runs back there.
        const float Settled=Bottom;
        {
            const FVector2f& Pre=ChromeAvoid.Offset;
            const FSlateRect Home(Left+Pre.X,Bottom+Pre.Y-Entry.Height,Right+Pre.X,Bottom+Pre.Y+Entry.Below);
            const FVector2f* Held=Entry.Label.Handle.IsValid()?CrowdNudges.Find(Entry.Label.Handle):nullptr;
            const FVector2f Nudge=LDWorldLabels::CrowdNudge(Home,Placed,Held);
            if(Entry.Label.Handle.IsValid())
            {
                if(Nudge.IsNearlyZero(.01f)){CrowdNudges.Remove(Entry.Label.Handle);}
                else{CrowdNudges.Add(Entry.Label.Handle,Nudge);}
            }
            const FVector2f Rigid=LDWorldLabels::RigidOffset(Pre,Nudge);
            NudgeX=Rigid.X;
            Bottom+=Rigid.Y;
        }
        if(Entry.bPublicService&&!bKeep&&Bottom>Size.Y){continue;}
        if(OnChrome(Bottom))
        {
            if(!bKeep){continue;}
            ChromeAvoid.bFade=true;
        }
        // A kept label stays on its body even at the screen's top edge (drawn partly off screen rather than pushed away).
        if(!bKeep&&Bottom<Entry.Height){continue;}
        LabelFade=ChromeAvoid.bFade?LDWorldLabels::ChromeFadeOpacity:1.f;
        Placed.Add(FSlateRect(Left+NudgeX,Bottom-Entry.Height,Right+NudgeX,Bottom+Entry.Below));
        const LDWorldLabels::FLabel& Label=Entry.Label;
        const float CentreX=Entry.CentreX+NudgeX;
        // HUD motion batch 3: a unit new in sight rises into its place (placed above at rest, so nothing else moves for it),
        // lands with a small overshoot and fills its bar from empty.
        const double* SeenAt=Label.Handle.IsValid()?UnitSeenAt.Find(Label.Handle):nullptr;
        const LDWorldLabels::FLabelEnter Enter=LDWorldLabels::LabelEnter(SeenAt?UiNow-*SeenAt:-1.);
        LabelFade*=Enter.Opacity;
        if(FMath::Abs(NudgeX)>1.5f||FMath::Abs(Bottom-Settled)>1.5f)
        {
            // The nudged bar's short leader line back to its body's head.
            const FVector2f LeadFrom(CentreX,Bottom<=Settled?Bottom+1.5f:Bottom-Entry.Row);
            const FVector2f LeadTo(Entry.CentreX,Settled);
            FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),{LeadFrom,LeadTo},ESlateDrawEffect::None,Faded(WorldOuterRim),true,3.f);
            FSlateDrawElement::MakeLines(E,Base+2,G.ToPaintGeometry(),{LeadFrom,LeadTo},ESlateDrawEffect::None,Faded(LDInk::LeadLine),true,1.f);
        }
        Bottom+=Enter.DropPx;
        // The bar's health and shield as shown while it fills (the trail never runs ahead of the fill).
        const int64 ShownHPP2=Enter.Fill>=1.f?Entry.CurrentHPP2:int64(double(Entry.CurrentHPP2)*double(Enter.Fill));
        const int64 ShownShieldP2=Enter.Fill>=1.f?Entry.ShieldP2:int64(double(Entry.ShieldP2)*double(Enter.Fill));
        LDWorldLabels::FBarTrailState ShownTrail=Entry.TrailSnapshot;
        if(Enter.Fill<1.f){ShownTrail.TrailHPP2=FMath::Min(ShownTrail.TrailHPP2,double(ShownHPP2));}
        // The crowd's fold as it moves (0 open .. 1 folded) and the label's ink while its open parts shrink away.
        const float Fold=Entry.FoldShare;
        const FVector2f OpenDim=Label.bHealth?WorldBarDimensions(Label):FVector2f::ZeroVector;
        const FVector2f FoldDim(LDWorldLabels::FoldedBarWidth,LDWorldLabels::FoldedBarHeight);
        const LDWorldLabels::FLabelFold* FoldMotion=Label.Handle.IsValid()?UnitFolds.Find(Label.Handle):nullptr;
        if(Label.bHealth&&Entry.bFolded)
        {
            // P3-B supporting body in a crowd: a thin health/shield bar (the immunity's gilded frame only), its seat diamond on
            // the left and a white hard-control line on top; no name, momentum, level, tags or secondary marks.
            // While it folds the bar narrows and thins from its open size.
            const FVector2f Shape=FMath::Lerp(OpenDim,FoldDim,Fold);
            const float BarW=Shape.X,BarH=Shape.Y;
            const float BarLeft=CentreX-BarW*.5f,BarTop=Bottom-BarH-1.5f;
            // Phase 4 A4: a folded camp member or Boss keeps its camp ink (gold under the 补刀 share) and the Boss its frame; it
            // has no seat, so no diamond.
            const bool bFoldedBoss=!Label.bContender&&(Label.CampTier==int8(ELDDemoCampTier::Boss)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean));
            const bool bFoldedFinisher=!Label.bContender&&FinisherBp>0&&Entry.MaxHPP2>0&&Entry.CurrentHPP2>0
                &&Entry.CurrentHPP2<LDMilestones::ShareP2(Entry.MaxHPP2,FinisherBp);
            const FLinearColor FoldedFill=!Label.bContender?(bFoldedFinisher?LDBroadcast::Gold:LDHUDStyle::CampHealth)
                :Label.bPeaceful?LDHUDStyle::PeacefulHealth:(bColorblind?LDHUDStyle::EnemyHealthColorblind:LDHUDStyle::EnemyHealth);
            const LDWorldLabels::EBarFrame FoldedFrame=LDWorldLabels::BarFrameOf(Entry.CueFlags,bFoldedBoss,false);
            const bool bFoldedImmune=FoldedFrame==LDWorldLabels::EBarFrame::Immune;
            const FLinearColor FoldedBossInk=WorldBossFrameInk;
            DrawSegmentedBar(BarLeft,BarTop,BarW,BarH,ShownHPP2,Entry.MaxHPP2,ShownShieldP2,FoldedFill,ShownTrail,false,0.f,
                bFoldedImmune?&LDWorldLabels::ImmuneFrameInk:FoldedFrame==LDWorldLabels::EBarFrame::Boss?&FoldedBossInk:nullptr,false,
                bFoldedImmune?LDWorldLabels::ImmuneFrameWidth:1.f,bFoldedImmune?LDWorldLabels::ImmuneFrameGlow:FLinearColor::Transparent);
            if(Label.bContender)
            {
                // The open label's level badge shrinks away while the seat diamond grows from its centre and rings once.
                if(Fold<1.f)
                {
                    const float OpenH=OpenDim.Y+(Entry.bHasMomentum?ContenderMomentumHeight+1.f:0.f);
                    const TGuardValue<float> BadgeFade(LabelFade,LabelFade*(1.f-Fold));
                    DrawLevelBadge(CentreX-OpenDim.X*.5f,Bottom-OpenH-1.5f,OpenH,Label.Presentation,Label.Level,1.f-.7f*Fold);
                }
                const FVector2f SeatAt(BarLeft-4.5f-LDWorldLabels::FoldedDiamondSide*.71f,BarTop+BarH*.5f);
                if(Fold>.01f)
                {
                    Diamond(3,SeatAt,(LDWorldLabels::FoldedDiamondSide+3.f)*Fold,WorldOuterRim);
                    Diamond(4,SeatAt,LDWorldLabels::FoldedDiamondSide*Fold,Label.Presentation<8?LDBroadcast::SeatInk(Label.Presentation):WorldLabelContenderInk);
                }
                if(const double FoldRingAge=FoldMotion?FoldMotion->BurstAge(UiNow):-1.;FoldRingAge>=0.&&!(PC->Controls&&PC->Controls->bReduceCombatEffects))
                {
                    const float Half=LDWorldLabels::FoldedDiamondSide*.71f+1.5f;
                    LDFx::Burst(Fx(),Base+6,FBox2D(FVector2D(SeatAt-FVector2f(Half,Half)),FVector2D(SeatAt+FVector2f(Half,Half))),LDHUDStyle::CampHealth,
                        FoldRingAge,3.2f,LDWorldLabels::FoldBurstSeconds,1.5f,true);
                }
            }
            if(Label.Handle.IsValid())
            {
                BarEnds.Add(Label.Handle,FVector2f(BarLeft+BarW+8.f,BarTop+BarH*.5f));
                ShownBars.Add(Label.Handle,FShownBar{Entry.AnchorCm,FVector2f(BarLeft-Entry.CentreX,BarTop-Enter.DropPx-Entry.Bottom),FVector2f(BarW,BarH),Label.HealthFraction,FoldedFill});
            }
            // The open row's marks the folded bar drops shrink towards it and fade.
            if(!Entry.FoldingMarks.IsEmpty()&&Fold<1.f)
            {
                const float Side=OtherMarkSide;
                const TArray<FSlateRect> Squares=LDWorldLabels::OwnStatusIconRects(Entry.FoldingMarks.Num(),CentreX,BarTop-4.f-(1.f-Fold)*18.f,Side,OwnStatusGap,OwnStatusPerRow);
                for(int32 Index=0;Index<Squares.Num()&&Entry.FoldingMarks.IsValidIndex(Index);++Index)
                {
                    const LDWorldLabels::FLabel::FStatusPart& Part=Label.StatusParts[Entry.FoldingMarks[Index]];
                    PaintMark(FVector2f(Squares[Index].Left,Squares[Index].Top),Side,Part.Tone,Part.bElement,Part.ElementInk,
                        Part.bElement?nullptr:PictureOf(Part.IconId),Part.Glyph,Part.Stacks,-1.f,Part.StatId,1.f-.5f*Fold,1.f-Fold);
                }
            }
            float FoldedTop=BarTop-2.f;
            if(Entry.CCFrac>0.f)
            {
                const float LineTop=FoldedTop-LDWorldLabels::FoldedControlLineHeight;
                Box(2,FVector2f(BarLeft-1.f,LineTop-1.f),FVector2f(BarW+2.f,LDWorldLabels::FoldedControlLineHeight+2.f),WorldOuterRim);
                Box(3,FVector2f(BarLeft,LineTop),FVector2f(BarW*Entry.CCFrac,LDWorldLabels::FoldedControlLineHeight),WorldCCBarFill);
                FoldedTop=LineTop-2.f;
            }
            Bottom=FoldedTop-WorldRowGap;
        }
        else if(Label.bHealth)
        {
            const FVector2f Dim=WorldBarDimensions(Label);
            const float TotalInnerH=Dim.Y+(Entry.bHasMomentum?ContenderMomentumHeight+1.f:0.f);
            const float BarLeft=CentreX-Dim.X*.5f;
            const float BarTop=Bottom-TotalInnerH-1.5f;
            const bool bBoss=Label.CampTier==int8(ELDDemoCampTier::Boss)||Label.CreatureId==uint8(ELDDemoMonsterId::MonsterDean);
            const FLinearColor TierAccent=WorldBossFrameInk;
            const bool bFinisher=!Label.bContender&&FinisherBp>0&&Entry.MaxHPP2>0&&Entry.CurrentHPP2>0
                &&Entry.CurrentHPP2<LDMilestones::ShareP2(Entry.MaxHPP2,FinisherBp);
            const FLinearColor HPFill=!Label.bContender?(bFinisher?LDBroadcast::Gold:LDHUDStyle::CampHealth):Label.bPeaceful?LDHUDStyle::PeacefulHealth
                :(bColorblind?LDHUDStyle::EnemyHealthColorblind:LDHUDStyle::EnemyHealth);
            const bool bTargetFrame=Label.bContender&&!Label.bPeaceful&&(Entry.bFocused||!Entry.Carrier.IsEmpty());
            const FLinearColor TargetFrame=Entry.Carrier.IsEmpty()?FLinearColor::White:LDBroadcast::Gold;
            const LDWorldLabels::EBarFrame FrameKind=LDWorldLabels::BarFrameOf(Entry.CueFlags,bBoss,bTargetFrame);
            const bool bImmuneFrame=FrameKind==LDWorldLabels::EBarFrame::Immune;
            const FLinearColor* AccentFrame=bImmuneFrame?&LDWorldLabels::ImmuneFrameInk:FrameKind==LDWorldLabels::EBarFrame::Boss?&TierAccent
                :FrameKind==LDWorldLabels::EBarFrame::Target?&TargetFrame:nullptr;
            {
                // Unfolding: the bar widens from the crowd's thin bar back to its own size (the rest of the label stands at once).
                const FVector2f Shape=FMath::Lerp(Dim,FoldDim,Fold);
                const float ShapeInnerH=Shape.Y+(Entry.bHasMomentum?ContenderMomentumHeight+1.f:0.f);
                DrawSegmentedBar(CentreX-Shape.X*.5f,Bottom-ShapeInnerH-1.5f,Shape.X,Shape.Y,ShownHPP2,Entry.MaxHPP2,ShownShieldP2,
                    HPFill,ShownTrail,Entry.bHasMomentum,Entry.MomentumFrac,
                    AccentFrame,Entry.bEmpowerReady,bImmuneFrame?LDWorldLabels::ImmuneFrameWidth:1.f,
                    bImmuneFrame?LDWorldLabels::ImmuneFrameGlow:FLinearColor::Transparent,Label.Handle.IsValid()&&Label.Handle==TargetShown);
                if(Label.bContender&&Fold>.01f)
                {
                    // The seat diamond shrinks back into the bar's left end.
                    const FVector2f SeatAt(CentreX-Shape.X*.5f-4.5f-LDWorldLabels::FoldedDiamondSide*.71f,Bottom-ShapeInnerH-1.5f+Shape.Y*.5f);
                    Diamond(3,SeatAt,(LDWorldLabels::FoldedDiamondSide+3.f)*Fold,WorldOuterRim);
                    Diamond(4,SeatAt,LDWorldLabels::FoldedDiamondSide*Fold,Label.Presentation<8?LDBroadcast::SeatInk(Label.Presentation):WorldLabelContenderInk);
                }
            }
            if(Label.Handle.IsValid())
            {ShownBars.Add(Label.Handle,FShownBar{Entry.AnchorCm,FVector2f(BarLeft-Entry.CentreX,BarTop-Enter.DropPx-Entry.Bottom),Dim,Label.HealthFraction,HPFill});}
            float RightTag=BarLeft+Dim.X+8.f;
            if(!Entry.Carrier.IsEmpty())
            {
                // The carrier tag: gold plate, dark figures, right of the bar.
                const FVector2f CE=LDRingPaint::MeasureKept(Entry.Carrier,TinyBoldFont);
                const FVector2f At(RightTag+1.f,BarTop+TotalInnerH*.5f-CE.Y*.5f);
                Box(1,At-FVector2f(4.f,2.f),CE+FVector2f(8.f,4.f),WorldOuterRim);
                Box(2,At-FVector2f(3.f,1.f),CE+FVector2f(6.f,2.f),LDBroadcast::Gold);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(CE,FSlateLayoutTransform(At)),Entry.Carrier,TinyBoldFont,
                    ESlateDrawEffect::None,Faded(LDBroadcast::Ink));
                RightTag+=CE.X+14.f;
            }
            if(!Entry.Pickpocket.IsEmpty())
            {
                const FVector2f PE=LDRingPaint::MeasureKept(Entry.Pickpocket,TinyBoldFont);
                const FVector2f At(RightTag,BarTop+TotalInnerH*.5f-PE.Y*.5f);
                Box(1,At-FVector2f(3.f,1.f),PE+FVector2f(6.f,2.f),WorldOuterRim);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(PE,FSlateLayoutTransform(At)),Entry.Pickpocket,TinyBoldFont,
                    ESlateDrawEffect::None,Faded(LDBroadcast::Gold));
                RightTag+=PE.X+12.f;
            }
            if(Entry.bHammer)
            {
                const FVector2f HE=LDRingPaint::MeasureKept(WorldHammerTagWord,TinyBoldFont);
                RightTag+=Chip(WorldHammerTagWord,TinyBoldFont,WorldHammerTagFill,LDBroadcast::Ink,FVector2f(RightTag,BarTop+TotalInnerH*.5f-(HE.Y+2.f)*.5f)).X+6.f;
            }
            // 免疫 / 抵抗 while recent: a tag, never a repeated float.
            if(Entry.BodyEvent!=0){RightTag+=BodyTag(Entry.BodyEvent,RightTag,BarTop+TotalInnerH*.5f)+6.f;}
            // The feedback layer pins this unit's merged reaction name here.
            if(Label.Handle.IsValid()){BarEnds.Add(Label.Handle,FVector2f(RightTag,BarTop+TotalInnerH*.5f));}
            if(Entry.CastFrac>=0.f)
            {
                // The cast's read bar under the bars, its name centred under it (replaces the cast-name float).
                const float ReadTop=BarTop+TotalInnerH+1.5f+CastReadGap;
                LDHudNext::PaintCastBar(Fx(),Base+1,FBox2D(FVector2D(BarLeft,ReadTop),FVector2D(BarLeft+Dim.X,ReadTop+CastReadHeight)),
                    Entry.CastFrac,Entry.CastInk,UiNow,Entry.bCastHeavy);
                const FVector2f NameExt=LDRingPaint::MeasureKept(Entry.CastName,CastFont);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(NameExt,FSlateLayoutTransform(FVector2f(CentreX-NameExt.X*.5f,ReadTop+CastReadHeight+1.5f))),
                    Entry.CastName,CastFont,ESlateDrawEffect::None,Faded(LDHUDStyle::CastRead));
            }
            else if(Entry.BrokenAge>=0.f)
            {
                // Cut off: the bar breaks along a slanted seam, its halves redden and fall away (LDHudNext::PaintCastSnap).
                const float Fall=FMath::Clamp(Entry.BrokenAge/float(LDWorldLabels::CastBreakSeconds),0.f,1.f),Sink=Fall*Fall;
                const float ReadTop=BarTop+TotalInnerH+1.5f+CastReadGap;
                LDHudNext::PaintCastSnap(Fx(),Base+1,FBox2D(FVector2D(BarLeft,ReadTop),FVector2D(BarLeft+Dim.X,ReadTop+CastReadHeight)),
                    double(Fall)*LDHudNext::CastSnapSeconds*.999);
                const TGuardValue<float> FadeGuard(LabelFade,LabelFade*(1.f-Sink));
                const FVector2f NameExt=LDRingPaint::MeasureKept(Entry.CastName,CastFont);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(NameExt,FSlateLayoutTransform(FVector2f(CentreX-NameExt.X*.5f,ReadTop+CastReadHeight+1.5f+9.f*Sink))),
                    Entry.CastName,CastFont,ESlateDrawEffect::None,Faded(LDBroadcast::LiveRed));
            }

            float UpperY=BarTop-2.f;
            // A training dummy is nobody's seat: it keeps its name and bar only.
            if(Label.bContender)
            {
                {
                    // Unfolding: the badge grows back as the diamond goes.
                    const TGuardValue<float> BadgeFade(LabelFade,LabelFade*(1.f-Fold));
                    DrawLevelBadge(BarLeft,BarTop,TotalInnerH,Label.Presentation,Label.Level,1.f-.7f*Fold);
                }
                UpperY=FMath::Min(UpperY,FMath::Min(BarTop-3.f,BarTop+TotalInnerH*.5f-LevelRadius-1.f));
            }
            else if(!bBoss&&Label.CampTier>=0&&DisplayContent)
            {
                // A camp member: the level the camp is recommended for, rimmed and figured in the own verdict's colour.
                const FLDDemoMonsterDefinition* Species=Content->Monsters.FindByPredicate([&Label](const FLDDemoMonsterDefinition& M)
                    {return M.NativeId==Label.CreatureId;});
                if(Species)
                {
                    const uint8 Stage=uint8(FMath::Clamp(Label.CampStage>=0?int32(Label.CampStage):StandingStage,0,int32(MAX_uint8)));
                    const FLinearColor Verdict=LDCampThreat::Ink(bThreat?CampThreat.Verdict(*Species,Stage):ELDCampThreat::Unknown);
                    const TGuardValue<float> BadgeFade(LabelFade,LabelFade*(1.f-Fold));
                    DrawHexBadge(BarLeft,BarTop,TotalInnerH,Verdict,
                        LDCampThreat::LevelText(LDCampThreat::CachedRecommendedLevel(*Species,Stage,*DisplayContent),*DisplayContent),Verdict,1.f-.7f*Fold);
                    UpperY=FMath::Min(UpperY,FMath::Min(BarTop-3.f,BarTop+TotalInnerH*.5f-LevelRadius-1.f));
                }
            }
            if(Entry.CCFrac>0.f)
            {
                // A hard control: the white bar of its time and its name on a white chip.
                const float CCTop=UpperY-WorldCCBarHeight-1.f;
                Box(2,FVector2f(BarLeft-1.f,CCTop-1.f),FVector2f(Dim.X+2.f,WorldCCBarHeight+2.f),WorldOuterRim);
                Box(3,FVector2f(BarLeft,CCTop),FVector2f(Dim.X*Entry.CCFrac,WorldCCBarHeight),WorldCCBarFill);
                const FVector2f CCE=LDRingPaint::MeasureKept(Entry.CCName,TinyBoldFont);
                const FVector2f ChipSize=Chip(Entry.CCName,TinyBoldFont,WorldCCBarFill,LDBroadcast::Ink,FVector2f(BarLeft,CCTop-3.5f-CCE.Y-2.f));
                UpperY=CCTop-3.5f-ChipSize.Y-1.f;
            }
            Bottom=UpperY-WorldRowGap;
        }
        if(!Label.Name.IsEmpty()&&!Entry.bFolded)
        {
            // Unfolding: the name comes back with the open label.
            const TGuardValue<float> NameFade(LabelFade,LabelFade*(1.f-Fold));
            const FLinearColor Ink=Label.bContender?(Label.Presentation<8?LDBroadcast::SeatInk(Label.Presentation):WorldLabelContenderInk)
                :Label.CampTier==int8(ELDDemoCampTier::Boss)?WorldBossNameInk
                :Label.CampTier>=0?FLinearColor::White:WorldLabelCampInk;
            const double GreetAge=Entry.bPeddler&&PeddlerGreetAt>=0.?UiNow-PeddlerGreetAt:-1.;
            if(GreetAge>=0.&&GreetAge<LDWorldLabels::PeddlerGreetSeconds)
            {
                // B3: the greeted peddler's name pops and a shop-green sheen crosses it.
                FSlateFontInfo Popped=CampFont;
                Popped.Size=FMath::Max(1.f,float(Popped.Size)*LDWorldLabels::PeddlerGreetScale(GreetAge));
                const float NameBottom=Bottom;
                Line(Label.Name,Popped,Ink,CentreX,Bottom);
                const FVector2f Extent=LDRingPaint::MeasureKept(Label.Name,Popped);
                const FBox2D NameBox(FVector2D(CentreX-Extent.X*.5f-4.f,Bottom-1.f),FVector2D(CentreX+Extent.X*.5f+4.f,NameBottom+1.f));
                LDFx::Sheen(Fx(),Base+6,NameBox,GreetAge,LDBroadcast::DockGreen,LDWorldLabels::PeddlerGreetSeconds,true);
            }
            else{Line(Label.Name,Label.bContender?ContenderFont:CampFont,Ink,CentreX,Bottom);}
        }
        LDWorldLabels::FMarkTrack* Track=Label.Handle.IsValid()?UnitMarks.Find(Label.Handle):nullptr;
        if(Track){PaintLeaving(*Track,FVector2f(Entry.CentreX,Entry.Bottom));}
        if(const int32 Count=Entry.MarkOrder.Num()+(Entry.HiddenMarks>0?1:0);Count>0)
        {
            // The status row over the name (LDWorldLabels' language), in priority order, a "+N" mark for the rest.
            const float Side=OtherMarkSide;
            const TArray<FSlateRect> Squares=LDWorldLabels::OwnStatusIconRects(Count,CentreX,Bottom-2.f,Side,OwnStatusGap,OwnStatusPerRow);
            float Top=Bottom;
            for(int32 Index=0;Index<Squares.Num();++Index)
            {
                const FSlateRect& Square=Squares[Index];
                const FVector2f At(Square.Left,Square.Top);
                if(!Entry.MarkOrder.IsValidIndex(Index))
                {
                    PaintMark(At,Side,LDWorldLabels::EStatusTone::Overflow,false,FLinearColor::White,nullptr,
                        FString::Printf(TEXT("+%d"),Entry.HiddenMarks),1,-1.f,NAME_None);
                }
                else
                {
                    const LDWorldLabels::FLabel::FStatusPart& Part=Label.StatusParts[Entry.MarkOrder[Index]];
                    const int32 PartIndex=Entry.MarkOrder[Index];
                    const float Remaining=Entry.PartRemaining.IsValidIndex(PartIndex)?Entry.PartRemaining[PartIndex]:-1.f;
                    LDWorldLabels::FMarkMotion* Motion=Track&&Entry.PartKeys.IsValidIndex(PartIndex)?Track->Held.Find(Entry.PartKeys[PartIndex]):nullptr;
                    if(Motion){Motion->Offset=At-FVector2f(Entry.CentreX,Entry.Bottom);Motion->Side=Side;}
                    // Unfolding: a mark the folded bar did not keep grows back out of the bar (key states stood all along).
                    const float Opened=Entry.bFolded||Part.bKey?0.f:Fold;
                    PaintMark(At+FVector2f(0.f,18.f*Opened),Side,Part.Tone,Part.bElement,Part.ElementInk,Part.bElement?nullptr:PictureOf(Part.IconId),Part.Glyph,Part.Stacks,
                        Remaining,Part.StatId,(Motion?LDWorldLabels::MarkScale(*Motion,UiNow):1.f)*(1.f-.5f*Opened),
                        (Entry.PartLeft.IsValidIndex(PartIndex)?LDWorldLabels::MarkBlink(Remaining,Entry.PartLeft[PartIndex],UiNow):1.f)*(1.f-Opened),StackScaleOf(Motion));
                }
                Top=FMath::Min(Top,Square.Top-2.f);
            }
            Bottom=Top;
        }
    }
    // The bars of units just killed in sight drop a little and fade, their last health draining white.
    DyingBars.RemoveAll([UiNow](const TPair<FShownBar,double>& Gone){return UiNow-Gone.Value>=LDWorldLabels::DeathDropSeconds;});
    for(const TPair<FShownBar,double>& Gone:DyingBars)
    {
        FVector2D Screen;
        if(!Projector.Project(Gone.Key.AnchorCm,Screen)){continue;}
        const float Fall=float((UiNow-Gone.Value)/LDWorldLabels::DeathDropSeconds);
        const FVector2f At=FVector2f(float(Screen.X)*ToLocalX,float(Screen.Y)*ToLocalY)+Gone.Key.Offset+FVector2f(0.f,16.f*Fall*Fall);
        const FVector2f& Dim=Gone.Key.Extent;
        if(HudReserved.ContainsByPredicate([&](const FSlateRect& Area){return At.X<Area.Right&&At.X+Dim.X>Area.Left&&At.Y<Area.Bottom&&At.Y+Dim.Y>Area.Top;})){continue;}
        LabelFade=1.f-Fall*Fall;
        Box(1,At-FVector2f(1.5f,1.5f),Dim+FVector2f(3.f,3.f),WorldOuterRim);
        Box(2,At,Dim,LDHUDStyle::BarTrack);
        const float Drained=Gone.Key.Fraction*FMath::Square(1.f-Fall);
        if(Drained>.002f){Box(3,At,FVector2f(Dim.X*Drained,Dim.Y),FLinearColor::White);}
    }
    // HUD motion batch 3: the bars of units that only left sight sink where they last stood, shrink a little and fade.
    LeavingBars.RemoveAll([UiNow](const TPair<FShownBar,double>& Gone){return UiNow-Gone.Value>=LDWorldLabels::LabelLeaveSeconds;});
    for(const TPair<FShownBar,double>& Gone:LeavingBars)
    {
        FVector2D Screen;
        if(!Projector.Project(Gone.Key.AnchorCm,Screen)){continue;}
        const LDWorldLabels::FLabelLeave Leave=LDWorldLabels::LabelLeave(UiNow-Gone.Value);
        const FVector2f& Full=Gone.Key.Extent;
        const FVector2f Dim=Full*Leave.Scale;
        // It shrinks about the bar's own centre.
        const FVector2f At=FVector2f(float(Screen.X)*ToLocalX,float(Screen.Y)*ToLocalY)+Gone.Key.Offset+(Full-Dim)*.5f+FVector2f(0.f,Leave.SinkPx);
        if(HudReserved.ContainsByPredicate([&](const FSlateRect& Area){return At.X<Area.Right&&At.X+Dim.X>Area.Left&&At.Y<Area.Bottom&&At.Y+Dim.Y>Area.Top;})){continue;}
        LabelFade=Leave.Opacity;
        Box(1,At-FVector2f(1.5f,1.5f),Dim+FVector2f(3.f,3.f),WorldOuterRim);
        Box(2,At,Dim,LDHUDStyle::BarTrack);
        if(Gone.Key.Fraction>.002f){Box(3,At,FVector2f(Dim.X*FMath::Clamp(Gone.Key.Fraction,0.f,1.f),Dim.Y),Gone.Key.Fill);}
    }
    LabelFade=1.f;
    // Field sites (the airdrop, the mid-field objective, the delivery lockers out now): one plate over each, so a ring on
    // the ground says what it is and how long it lasts. A one-character block in the site's state colour (white: coming,
    // orange: open to take, gold: the airdrop), its name, the time left as m:ss. A mini flag carries its spray under
    // the plate in the sprayer's seat colour (live red while contested); a locker someone is opening shows its channel's
    // progress (FL-06: the own channel reads 你在开). Each name carries the points the site pays, or instead the state the
    // player cannot see (LDHUD::ObjectivePlateName and its kin).
    {
        const FLDPublicMatchView& Match=Public->PublicMatch;
        int64 NowMs=0;
        const bool bField=Match.Generation!=0&&Match.Generation==Own.Match&&(Match.Phase==ELDMatchPhase::Development||Match.Phase==ELDMatchPhase::CaptureOpen);
        if(bField&&!bBuildRingOpen&&PC->ReadDemoAuthorityTimeMs(NowMs))
        {
            TRACE_CPUPROFILER_EVENT_SCOPE(LDWorldLabels_Sites);
            const int64 T=LDMatchTimeline::FieldNowFromView(Match.Timeline,NowMs);
            const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(18.f,true,TextScale),GlyphFont=LDBroadcastPaint::LabelFont(20.f,true,TextScale);
            const FSlateFontInfo FigureFont=LDBroadcastPaint::FigureFont(24.f,TextScale);
            const float Side=FMath::RoundToFloat(32.f*TextScale);
            // Progress < 0: no bar; Progress > 1: the running bar.
            // A goal off screen: an arrow on the screen's edge towards it, with its glyph block, the seconds it has left and how
            // far it is from the own body in compact metres: every active public contest target (F1's both flags, the F2 arena
            // and its cold-zone locker, the F3 box and its dock, the airdrop, the Boss and peddler in the own sight), the final's
            // goals and the nearest own commission camp.
            const FVector OwnAt=IsValid(OwnBody)?OwnBody->PresentedLocation():(PC->GetPawn()?PC->GetPawn()->GetActorLocation():FVector::ZeroVector);
            TArray<FBox2D> EdgeAvoid;
            for(const FSlateRect& Area:HudReserved){EdgeAvoid.Emplace(FVector2D(Area.Left,Area.Top),FVector2D(Area.Right,Area.Bottom));}
            // A site has one edge mark per pass: a plate falling back to its mark and the caller's own off-screen branch
            // would otherwise draw it twice.
            TArray<TPair<FVector,FString>> EdgeDrawn;
            // Every off-screen mark of the pass is gathered first (EdgeMark) and drawn at its end (DrawEdgeMark), each arrow's
            // angle spread off its neighbours (LDWorldLabels::SpreadEdgeAngles), so marks towards nearby goals never stack.
            struct FEdgePending
            {
                FVector SiteCm=FVector::ZeroVector;
                FString Glyph;
                FLinearColor Ink=FLinearColor::White;
                int64 LeftMs=0;
                TOptional<FLinearColor> GlyphFill;
                TOptional<FLinearColor> Rim;
                FVector2f To=FVector2f::ZeroVector;
            };
            TArray<FEdgePending> EdgePending;
            const auto EdgeMark=[&](const FVector& SiteCm,const TCHAR* Glyph,const FLinearColor& Ink,int64 LeftMs,const FLinearColor* GlyphFill=nullptr,const FLinearColor* Rim=nullptr)
            {
                if(EdgeDrawn.ContainsByPredicate([&](const TPair<FVector,FString>& Each){return Each.Value==Glyph&&Each.Key.Equals(SiteCm,1.);})){return;}
                EdgeDrawn.Emplace(SiteCm,Glyph);
                FVector2D Screen;
                const bool bFront=Projector.Project(SiteCm,Screen);
                FVector2f To(float(Screen.X)*ToLocalX-Size.X*.5f,float(Screen.Y)*ToLocalY-Size.Y*.5f);
                if(!bFront){To=-To;}
                if(To.IsNearlyZero()){return;}
                FEdgePending& Queued=EdgePending.AddDefaulted_GetRef();
                Queued.SiteCm=SiteCm;Queued.Glyph=Glyph;Queued.Ink=Ink;Queued.LeftMs=LeftMs;Queued.To=To;
                if(GlyphFill){Queued.GlyphFill=*GlyphFill;}
                if(Rim){Queued.Rim=*Rim;}
            };
            const auto DrawEdgeMark=[&](const FVector& SiteCm,const TCHAR* Glyph,const FLinearColor& Ink,int64 LeftMs,const FLinearColor* GlyphFill,const FLinearColor* Rim,
                const FVector2f& To)
            {
                // Compact metres ("42m"), so a row of marks stays short.
                const FString Far=LDHUD::CompactMetres(FVector::Dist2D(OwnAt,SiteCm));
                // m:ss, so the time never reads as a second distance next to the metres.
                const FString Seconds=LeftMs>0?LDHUD::Clock(LeftMs):FString();
                const FVector2f FarExt=LDRingPaint::MeasureKept(Far,FigureFont),SecExt=LDRingPaint::MeasureKept(Seconds,FigureFont),GlyphExt=LDRingPaint::MeasureKept(Glyph,GlyphFont);
                const float Side=FMath::RoundToFloat(32.f*TextScale);
                const float W=Side+10.f+(Seconds.IsEmpty()?0.f:SecExt.X+12.f)+FarExt.X+12.f;
                // The chip sits inward of the arrow, both moved off the HUD chrome (LDHUD::EdgeMarkPlace).
                // Only the movable arrow yields to already placed nameplates and this pass's site plates, not the anchored site itself.
                TArray<FBox2D> Avoid=EdgeAvoid;
                Avoid.Append(SitePlates);
                for(const FSlateRect& NameRect:Placed)
                {Avoid.Emplace(FVector2D(NameRect.Left,NameRect.Top),FVector2D(NameRect.Right,NameRect.Bottom));}
                const LDHUD::FEdgeMarkPlace Place=LDHUD::EdgeMarkPlace(FVector2D(To),FVector2D(Size),FVector2D(W,Side),Avoid,46.f,30.f);
                const FVector2f Dir(Place.Dir),Tip(Place.Tip),Centre(Place.ChipCentre);
                const FVector2f Across(-Dir.Y,Dir.X);
                FSlateDrawElement::MakeLines(E,Base+4,G.ToPaintGeometry(),{Tip+Dir*14.f,Tip-Dir*10.f+Across*14.f,Tip-Dir*10.f-Across*14.f,Tip+Dir*14.f},
                    ESlateDrawEffect::None,LDBroadcast::Orange,true,4.f);
                const FVector2f At(FMath::RoundToFloat(Centre.X-W*.5f),FMath::RoundToFloat(Centre.Y-Side*.5f));
                SitePlates.Emplace(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+3.5f));
                // The next edge mark keeps off this one, as off the HUD.
                EdgeAvoid.Emplace(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+3.5f));
                if(Rim){Box(1,At-FVector2f(3.5f,3.5f),FVector2f(W+7.f,Side+7.f),*Rim);}
                Box(1,At-FVector2f(1.5f,1.5f),FVector2f(W+3.f,Side+3.f),WorldOuterRim);
                Box(2,At,FVector2f(W,Side),LDInk::WorldChipCool);
                Box(3,At,FVector2f(Side,Side),GlyphFill?*GlyphFill:Ink);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(GlyphExt,FSlateLayoutTransform(At+FVector2f((Side-GlyphExt.X)*.5f,(Side-GlyphExt.Y)*.5f))),Glyph,GlyphFont,
                    ESlateDrawEffect::None,LDInk::OuterRim);
                float TX=At.X+Side+10.f;
                if(!Seconds.IsEmpty())
                {
                    FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(SecExt,FSlateLayoutTransform(FVector2f(TX,At.Y+(Side-SecExt.Y)*.5f))),Seconds,FigureFont,ESlateDrawEffect::None,Ink);
                    TX+=SecExt.X+12.f;
                }
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(FarExt,FSlateLayoutTransform(FVector2f(TX,At.Y+(Side-FarExt.Y)*.5f))),Far,FigureFont,ESlateDrawEffect::None,FLinearColor::White);
            };
            const auto OnScreen=[&](const FVector& SiteCm)
            {
                FVector2D Screen;
                if(!Projector.Project(SiteCm,Screen)){return false;}
                const float X=float(Screen.X)*ToLocalX,Y=float(Screen.Y)*ToLocalY;
                return X>=0.f&&Y>=0.f&&X<=Size.X&&Y<=Size.Y;
            };
            const auto Plate=[&](const FVector& SiteCm,const TCHAR* Glyph,const TCHAR* Name,const FLinearColor& Ink,int64 LeftMs,float Progress,const FLinearColor& ProgressInk,
                LDHUD::EChannelShield Hold=LDHUD::EChannelShield::None,const FLinearColor* ZoneRim=nullptr,const FLinearColor* GlyphFill=nullptr,
                const FLinearColor& Glow=FLinearColor::Transparent)
            {
                FVector2D Screen;
                // High enough to clear the own bars and status row when the own body stands on the site.
                if(!Projector.Project(SiteCm+FVector(0.,0.,520.),Screen)){return;}
                const float X=float(Screen.X)*ToLocalX,Y=float(Screen.Y)*ToLocalY;
                if(Culled(X,Y)){return;}
                // m:ss like the edge marks, so a time never reads as a count or a distance.
                const FString Seconds=LeftMs>0?LDHUD::Clock(LeftMs):FString();
                const FVector2f NameExt=LDRingPaint::MeasureKept(Name,NameFont),GlyphExt=LDRingPaint::MeasureKept(Glyph,GlyphFont),SecondsExt=LDRingPaint::MeasureKept(Seconds,FigureFont);
                const float W=Side+10.f+NameExt.X+(Seconds.IsEmpty()?0.f:12.f+SecondsExt.X)+12.f;
                const FVector2f At(FMath::RoundToFloat(X-W*.5f),FMath::RoundToFloat(Y-Side));
                // HUD chrome wins here too: a plate that would sit on a HUD block (the score bug, the field chip) reads as its
                // edge mark instead, which keeps off them.
                const FBox2D Room(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+(Progress>=0.f?12.f:3.5f)));
                for(const FBox2D& Chrome:EdgeAvoid){if(Chrome.Intersect(Room)){EdgeMark(SiteCm,Glyph,Ink,LeftMs,GlyphFill,ZoneRim);return;}}
                // The plate with its rims and, when shown, the progress bar under it.
                SitePlates.Emplace(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+(Progress>=0.f?12.f:3.5f)));
                // 画地: the own zone counts on this circle, so its plate is ruled in the own seat ink.
                if(Glow.A>0.f){LDUIPaint::Halo(E,Base,G,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(At)-FVector2D(3.5,3.5),FVector2D(At)+FVector2D(W+3.5f,Side+3.5f)),1.f,Glow,12.f);}
                if(ZoneRim){Box(1,At-FVector2f(3.5f,3.5f),FVector2f(W+7.f,Side+7.f),*ZoneRim);}
                Box(1,At-FVector2f(1.5f,1.5f),FVector2f(W+3.f,Side+3.f),WorldOuterRim);
                Box(2,At,FVector2f(W,Side),LDInk::WorldChipCool);
                Box(3,At,FVector2f(Side,Side),GlyphFill?*GlyphFill:Ink);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(GlyphExt,FSlateLayoutTransform(At+FVector2f((Side-GlyphExt.X)*.5f,(Side-GlyphExt.Y)*.5f))),Glyph,GlyphFont,
                    ESlateDrawEffect::None,LDInk::OuterRim);
                FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(NameExt,FSlateLayoutTransform(At+FVector2f(Side+10.f,(Side-NameExt.Y)*.5f))),Name,NameFont,
                    ESlateDrawEffect::None,FLinearColor::White);
                if(!Seconds.IsEmpty())
                {
                    FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(SecondsExt,FSlateLayoutTransform(At+FVector2f(W-12.f-SecondsExt.X,(Side-SecondsExt.Y)*.5f))),Seconds,FigureFont,
                        ESlateDrawEffect::None,Ink);
                }
                if(Progress>=0.f)
                {
                    const FVector2f BarAt=At+FVector2f(0.f,Side+3.f);
                    Box(1,BarAt-FVector2f(1.5f,1.5f),FVector2f(W+3.f,9.f),WorldOuterRim);
                    Box(2,BarAt,FVector2f(W,6.f),LDHUDStyle::BarTrack);
                    if(Progress>1.f)
                    {
                        const float Run=float(FMath::Fmod(UiNow,1.2)/1.2),Piece=W*.3f;
                        const float From=FMath::Clamp(-Piece+(W+Piece)*Run,0.f,W),To=FMath::Clamp((W+Piece)*Run,0.f,W);
                        if(To>From){Box(3,BarAt+FVector2f(From,0.f),FVector2f(To-From,6.f),ProgressInk);}
                    }
                    else if(Progress>0.f){Box(3,BarAt,FVector2f(W*FMath::Min(Progress,1.f),6.f),ProgressInk);}
                    // 盾在人在: the own channel holds against control (a shield at the bar's end), cracked once the shield ran short.
                    if(Hold!=LDHUD::EChannelShield::None)
                    {
                        const FVector2D C(BarAt.X+W+12.f,BarAt.Y+3.f);
                        const auto Pt=[&C](float DX,float DY){return C+FVector2D(DX,DY);};
                        const TArray<FVector2D> Outline{Pt(0,-8),Pt(7,-5),Pt(7,.5f),Pt(0,8),Pt(-7,.5f),Pt(-7,-5)};
                        LDUIPaint::Polygon(E,Base+3,G,Outline,LDUIPaint::FFill::Solid(Hold==LDHUD::EChannelShield::Held?LDHUDStyle::Shield:LDBroadcast::Grey));
                        if(Hold==LDHUD::EChannelShield::Broken)
                        {
                            FSlateDrawElement::MakeLines(E,Base+4,G.ToPaintGeometry(),{FVector2f(Pt(-2,-9)),FVector2f(Pt(2,-3)),FVector2f(Pt(-2,2)),FVector2f(Pt(2,9))},
                                ESlateDrawEffect::None,LDBroadcast::LiveRed,true,2.f);
                        }
                    }
                }
            };
            const FLDDemoContentParameters* Params=Content?&Content->Parameters:nullptr;
            // Some sites exclude a protected foot; the arena still enrolls it.
            const bool bOwnProtected=LDHUD::OwnProtected(Own,true,NowMs);
            const auto OwnInside=[&](const FVector& CentreCm,double RadiusCm)
            {return bOwnProtected&&RadiusCm>0.&&FVector::DistSquared2D(CentreCm,OwnAt)<=RadiusCm*RadiusCm;};
            const auto RationalCm=[](const FLDDemoRational& Value){return Value.Denominator>0?double(Value.Numerator)/double(Value.Denominator):0.;};
            const int32 OwnSeat=LDHUD::SeatOf(Public->DemoLobby,Own.ContenderId);
            const FLinearColor OwnZoneInk=OwnSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(OwnSeat)):LDBroadcast::Orange;
            const uint8 ZoneMask=Own.Pacing.ZoneContestMask;
            const bool bOwnCombat=OwnCombatView.Generation==Own.Match&&OwnCombatView.Life==Own.Life;
            // Phase 2B: every objective row of the segment (F1's two flags, the arena, the F3 escort's dock and box); every live
            // row off screen draws its edge mark (F1's both flags, the F3 box and its green-lit dock), spread apart at the end.
            for(const FLDObjectiveView& Goal:Match.Objectives)
            {
                if(Goal.Phase!=ELDObjectivePhase::Announced&&Goal.Phase!=ELDObjectivePhase::Open){continue;}
                const bool bFlag=Goal.Kind==ELDObjectiveKind::MiniFlag,bOpen=Goal.Phase==ELDObjectivePhase::Open;
                const bool bEscort=Goal.Kind==ELDObjectiveKind::Escort;
                if(bEscort)
                {
                    // F3: the green-lit dock (its read as the progress) and the black-and-yellow box where it lies or its
                    // carrier's public marker.
                    const float DockRead=bOpen&&Goal.SprayNeedMs>0&&(Goal.DeliverDueAtMs>0||Goal.bDeliverHeld)
                        ?FMath::Clamp(float(double(Goal.bDeliverHeld?Goal.DeliverKeptMs:Goal.SprayNeedMs-(Goal.DeliverDueAtMs-NowMs))/double(Goal.SprayNeedMs)),0.f,1.f):-1.f;
                    const FLinearColor DockInk=bOpen?LDBroadcast::DockGreen:LDBroadcast::White;
                    const int32 CarrierSeat=Goal.Carrier.IsValid()?LDHUD::SeatOf(Public->DemoLobby,Goal.Carrier):INDEX_NONE;
                    Plate(Goal.CentreCm,LDTerms::DockGlyph,*LDHUD::ObjectivePlateName(Goal,Params,false),DockInk,
                        (bOpen?Goal.ClosesAtT:Goal.OpensAtT)-T,DockRead,Goal.bDeliverHeld?LDBroadcast::LiveRed:CarrierSeat>=0?LDBroadcast::SeatInk(uint8(CarrierSeat)):LDBroadcast::White);
                    if(!SitePlates.IsEmpty()){EdgeAvoid.Add(SitePlates.Last());}
                    if(bOpen)
                    {
                        const LDHUD::FSonarLook BoxSonar=LDHUD::SonarLook(Goal.Ping,Goal.Carrier.IsValid(),true,NowMs);
                        FString BoxName=Goal.Carrier.IsValid()?FString::Printf(TEXT("%s · %s"),LDTerms::EscortBox,
                            Goal.Carrier==Own.ContenderId?TEXT("你扛着"):TEXT("被扛走")):FString(LDTerms::EscortBox);
                        // Phase 2F: the same sonar pulse, live exposure and overheat as the final's emblem.
                        if(BoxSonar.bShown&&!BoxSonar.Tag.IsEmpty()){BoxName+=TEXT(" · ")+BoxSonar.Tag;}
                        Plate(Goal.BoxCm,LDTerms::EscortGlyph,*BoxName,LDBroadcast::HazardYellow,FMath::Max<int64>(0,Goal.BoxExpireAtMs-NowMs),-1.f,
                            CarrierSeat>=0?LDBroadcast::SeatInk(uint8(CarrierSeat)):LDBroadcast::White);
                        if(!OnScreen(Goal.BoxCm)){EdgeMark(Goal.BoxCm,LDTerms::EscortGlyph,LDBroadcast::HazardYellow,FMath::Max<int64>(0,Goal.BoxExpireAtMs-NowMs));}
                        if(!SitePlates.IsEmpty()){EdgeAvoid.Add(SitePlates.Last());}
                    }
                    if(!OnScreen(Goal.CentreCm)){EdgeMark(Goal.CentreCm,LDTerms::DockGlyph,DockInk,(bOpen?Goal.ClosesAtT:Goal.OpensAtT)-T);}
                    continue;
                }
                const int32 Seat=Goal.Sprayer.IsValid()?LDHUD::SeatOf(Public->DemoLobby,Goal.Sprayer):INDEX_NONE;
                const float Spray=bFlag&&bOpen&&Goal.SprayNeedMs>0?FMath::Clamp(float(double(Goal.SprayMs)/double(Goal.SprayNeedMs)),0.f,1.f):-1.f;
                const LDHUD::EChannelShield Hold=bFlag&&bOpen&&bOwnCombat&&Goal.Sprayer==Own.ContenderId&&!Goal.bContested
                    ?LDHUD::ChannelShield(&OwnCombatView):LDHUD::EChannelShield::None;
                FString Name=LDHUD::ObjectivePlateName(Goal,Params,bOpen&&OwnInside(Goal.CentreCm,Goal.RadiusCm));
                if(bFlag&&bOpen&&Goal.SprayNeedMs>0&&Goal.Sprayer.IsValid()&&!OwnInside(Goal.CentreCm,Goal.RadiusCm))
                {
                    Name=Goal.bContested?TEXT("小旗争抢中 · 暂停"):
                        FString::Printf(TEXT("小旗 · 喷漆 %.1f / %.1f 秒"),Goal.SprayMs/1000.,Goal.SprayNeedMs/1000.);
                }
                const TCHAR* Glyph=bFlag?LDTerms::FlagGlyph:LDTerms::ArenaGlyph;
                const FLinearColor GoalInk=bFlag&&bOpen&&Goal.bContested?LDBroadcast::LiveRed:bOpen?LDBroadcast::Orange:LDBroadcast::White;
                Plate(Goal.CentreCm,Glyph,*Name,GoalInk,
                    (bOpen?Goal.ClosesAtT:Goal.OpensAtT)-T,Spray,Goal.bContested?LDBroadcast::LiveRed:Seat>=0?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::White,
                    Hold,bFlag&&(ZoneMask&FLDOwnerPacingView::ZoneObjectiveBitOf(Goal.Slot))!=0?&OwnZoneInk:nullptr);
                if(!OnScreen(Goal.CentreCm)){EdgeMark(Goal.CentreCm,Glyph,GoalInk,(bOpen?Goal.ClosesAtT:Goal.OpensAtT)-T);}
                if(!SitePlates.IsEmpty()){EdgeAvoid.Add(SitePlates.Last());}
            }
            // The field airdrop and the 外卖雨 daily's extra hotspot drop share the same plate and edge mark.
            for(const FLDAirdropView* Shown:{&Match.Airdrop,&Match.Daily.RainDrop})
            {
                const FLDAirdropView& Drop=*Shown;
                if(Drop.Phase!=ELDAirdropPhase::Announced&&Drop.Phase!=ELDAirdropPhase::Landed){continue;}
                const bool bLanded=Drop.Phase==ELDAirdropPhase::Landed;
                const FString Name=LDHUD::AirdropPlateName(Drop,Params,bLanded&&Params&&OwnInside(Drop.PositionCm,RationalCm(Params->AirdropPickupRadiusCm)));
                const FLinearColor Ink=bLanded?LDBroadcast::Gold:LDBroadcast::White;
                Plate(Drop.PositionCm,TEXT("外"),*Name,Ink,(bLanded?Drop.ExpireAtMs:Drop.LandAtMs)-T,-1.f,Ink);
                if(!OnScreen(Drop.PositionCm)){EdgeMark(Drop.PositionCm,TEXT("外"),Ink,(bLanded?Drop.ExpireAtMs:Drop.LandAtMs)-T);}
            }
            const int32 OwnLocker=LDHUD::OwnOpeningLocker(Match.Lockers,Own.Pacing.bLockerOpening,OwnAt);
            for(int32 Index=0;Index<Match.Lockers.Num();++Index)
            {
                const FLDLockerView& Locker=Match.Lockers[Index];
                const LDHUD::FSitePlate Site=LDHUD::LockerPlate(Locker,Params,T,Index==OwnLocker,
                    Params&&OwnInside(Locker.PositionCm,RationalCm(Params->Explore.LockerRadiusCm)));
                // Without content the channel's length is unknown: the bar only runs.
                const float Progress=Site.Progress>=0.f?Site.Progress:Locker.bChanneling?2.f:-1.f;
                Plate(Locker.PositionCm,TEXT("柜"),*Site.Name,LDBroadcast::Orange,Locker.ClosesAtT-T,Progress,LDBroadcast::Orange);
                // The F2 cold-zone locker is a public contest target: off screen it gets its edge mark (stocked lockers do not).
                if(Locker.bCold&&!OnScreen(Locker.PositionCm)){EdgeMark(Locker.PositionCm,TEXT("柜"),LDBroadcast::Orange,Locker.ClosesAtT-T);}
            }
            // FL-06: a revealed camp marker gets a plate over its camp (no seconds: the segment's clock already shows them).
            for(const FLDFieldMarkerView& Marker:Match.Markers)
            {
                const FString Name=LDHUD::MarkerPlateName(Marker,Params);
                if(!Name.IsEmpty()){Plate(Marker.PositionCm,TEXT("牌"),*Name,LDHUD::MarkerColor(),0,-1.f,LDHUD::MarkerColor());}
            }
            // The Boss and the peddler point off screen only while their bodies are already this screen's to see (the
            // observed frame: in its own sight); a fogged body is never marked.
            if(Frame)
            {
                for(const FLDObservedUnitView& Seen:Frame->Units)
                {
                    if(Seen.Kind!=ELDObservedUnitKind::CampMember){continue;}
                    const FLDDemoMonsterDefinition* Row=Content&&!Seen.bPeddler?Content->Monsters.FindByPredicate([&Seen](const FLDDemoMonsterDefinition& Each)
                        {return Each.NativeId==Seen.CreatureId;}):nullptr;
                    const bool bBossBody=Row&&Row->Tier==ELDDemoCampTier::Boss&&Match.Boss.Phase==ELDBossPhase::Alive;
                    if(!bBossBody&&!Seen.bPeddler){continue;}
                    FVector SeenAt(Seen.FeetCm);
                    if(!Relay->ReadPresentedLocation(Seen.Handle,Seen.ObservationEpoch,SeenAt)){SeenAt=FVector(Seen.FeetCm);}
                    if(OnScreen(SeenAt)){continue;}
                    if(bBossBody){EdgeMark(SeenAt,TEXT("饼"),WorldBossNameInk,0);}
                    else{EdgeMark(SeenAt,TEXT("贩"),LDBroadcast::DockGreen,0);}
                }
            }
            // D3 personal commission (owner view only): a teal 委 plate over each camp still to clear, and the nearest one off
            // screen gets the edge arrow.
            if(Own.Pacing.Commission.IsOpen())
            {
                const FLDCommissionView& Commission=Own.Pacing.Commission;
                const FLinearColor Ink=LDHUD::CommissionColor();
                // The glyph square takes the camps' growth band; the teal rim and time stay the commission's.
                const int32 CommissionBand=LDHUDStyle::CampBand(StandingStage);
                const FLinearColor BandInk=LDHUDStyle::CampBandInk(CommissionBand);
                const FLDCommissionCampView* Nearest=nullptr;
                for(const FLDCommissionCampView& Camp:Commission.Camps)
                {
                    if(Camp.bDone||Camp.bVoid){continue;}
                    Plate(Camp.PositionCm,LDTerms::CommissionGlyph,Camp.bElite?LDTerms::CommissionEliteCamp:LDTerms::CommissionMidCamp,Ink,Commission.EndsAtT-T,-1.f,Ink,
                        LDHUD::EChannelShield::None,&Ink,&BandInk,LDHUDStyle::CampBandGlow(CommissionBand));
                    if(!OnScreen(Camp.PositionCm)&&(!Nearest||FVector::DistSquared2D(OwnAt,Camp.PositionCm)<FVector::DistSquared2D(OwnAt,Nearest->PositionCm))){Nearest=&Camp;}
                }
                // The arrow gives the distance only: the time left is on the minimap's commission strip.
                if(Nearest){EdgeMark(Nearest->PositionCm,LDTerms::CommissionGlyph,Ink,0,&BandInk,&Ink);}
            }
            // Turf Rush (App Spec §2.2): the turf's block (orange while it is the goal) with the own spray bar in the own seat
            // ink and, while it is shut, the seconds until it opens; the gate's block, gold while the player carries; every
            // emblem out as a gold diamond at its public position, ringed in its carrier's seat ink, or struck with its
            // time left (m:ss) on the ground. The one goal of the guidance (LDHUD::TurfBar) off screen gets the edge arrow.
            const FVector OwnFeetCm=OwnAt;
            const LDHUD::FTurfBarView Turf=LDHUD::TurfBar(Match,Own.ContenderId,[&](const FGuid& Id){return LDHUD::SeatOf(Public->DemoLobby,Id);},true,NowMs,&OwnFeetCm);
            if(Turf.bShown)
            {
                const bool bTurfGoal=Turf.Goal==LDHUD::ETurfGoal::Spray||Turf.Goal==LDHUD::ETurfGoal::Wait;
                if(Match.TurfRadiusCm>0.f)
                {
                    const int64 ShutMs=Match.CircleState==ELDCircleState::NotOpen?Match.OpenAtMs-NowMs
                        :Match.CircleState==ELDCircleState::Closed&&Match.ReopenAtMs>0?Match.ReopenAtMs-NowMs:0;
                    const bool bTurfOpen=Match.CircleState==ELDCircleState::Empty||Match.CircleState==ELDCircleState::Spraying;
                    Plate(Match.TurfCentreCm,LDTerms::TurfGlyph,bTurfOpen&&OwnInside(Match.TurfCentreCm,Match.TurfRadiusCm)?LDTerms::SiteProtected:
                        bTurfOpen&&Turf.bOwnFrozen?*Turf.Head:TEXT(""),
                        Turf.Goal==LDHUD::ETurfGoal::Spray?LDBroadcast::Orange:LDBroadcast::White,ShutMs,
                        Turf.Goal==LDHUD::ETurfGoal::Spray?Turf.OwnProgress:-1.f,Turf.bOwnFrozen?LDBroadcast::Grey:OwnZoneInk,
                        Turf.Goal==LDHUD::ETurfGoal::Spray&&Turf.bOwnChannel&&bOwnCombat?LDHUD::ChannelShield(&OwnCombatView):LDHUD::EChannelShield::None,
                        (ZoneMask&1u)!=0?&OwnZoneInk:nullptr);
                    if(bTurfGoal&&!OnScreen(Match.TurfCentreCm)){EdgeMark(Match.TurfCentreCm,LDTerms::TurfGlyph,LDBroadcast::Orange,ShutMs);}
                }
                LDHUD::FTurfDefense Defense=PC->HUDUI?PC->HUDUI->GetTurfDefense():LDHUD::FTurfDefense();
                const APawn* DefenderPawn=PC->GetPawn();
                const FVector DefenderAt=DefenderPawn?DefenderPawn->GetActorLocation():FVector::ZeroVector;
                const TCHAR* GateNote=Defense.Observe(Match,Own,DefenderPawn?&DefenderAt:nullptr,NowMs);
                for(const FLDDeliveryGateView& Gate:Match.Gates)
                {
                    Plate(Gate.CentreCm,LDTerms::GateGlyph,Turf.bCarrying&&Turf.bOwnFrozen?LDTerms::TurfDeliverHeld:GateNote,Turf.bCarrying?LDBroadcast::Gold:LDBroadcast::White,0,
                        Turf.bDelivering?Turf.OwnProgress:-1.f,Turf.bCarrying&&Turf.bOwnFrozen?LDBroadcast::Grey:LDBroadcast::Gold);
                    if(Turf.bCarrying&&!OnScreen(Gate.CentreCm)){EdgeMark(Gate.CentreCm,LDTerms::GateGlyph,LDBroadcast::Gold,0);}
                }
                if((Turf.Goal==LDHUD::ETurfGoal::Intercept||Turf.Goal==LDHUD::ETurfGoal::Pickup)&&!OnScreen(Turf.GoalCm))
                {
                    EdgeMark(Turf.GoalCm,LDTerms::EmblemGlyph,LDBroadcast::Gold,0);
                }
                // Phase 2F 加速带: each pad of the final (a final_boost_* the level placed, or derived from the side route;
                // none: nothing drawn), its green ground ring drawn by the HUD (ULDHUD::SyncBoostRings).
                for(const FVector& Pad:Match.Showdown.BoostPadsCm)
                {
                    Plate(Pad,LDTerms::BoostGlyph,LDTerms::BoostPad,LDBroadcast::DockGreen,0,-1.f,LDBroadcast::DockGreen);
                }
                // Phase 2F 声呐脉冲: a thin ring on the ground under a carried marker counts down to the next pulse (red and whole
                // while the marker is live), and every earlier pulse leaves a fading footprint.
                const auto GroundRing=[&](const FVector& CentreCm,double RadiusCm,float Fraction,const FLinearColor& Ink,float Thick,int32 Layer)
                {
                    constexpr int32 Steps=40;
                    TArray<FVector2f> Arc;
                    const int32 Count=FMath::Max(1,FMath::CeilToInt32(Steps*FMath::Clamp(Fraction,0.f,1.f)));
                    for(int32 Step=0;Step<=Count;++Step)
                    {
                        const double Angle=-UE_DOUBLE_HALF_PI+UE_DOUBLE_TWO_PI*double(Step)/double(Steps);
                        FVector2D Screen;
                        if(!Projector.Project(CentreCm+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.)*RadiusCm,Screen)){return;}
                        Arc.Add(FVector2f(float(Screen.X*ToLocalX),float(Screen.Y*ToLocalY)));
                    }
                    FSlateDrawElement::MakeLines(E,Base+Layer,G.ToPaintGeometry(),Arc,ESlateDrawEffect::None,Ink,true,Thick);
                };
                if(PC->HUDUI)
                {
                    for(const LDHUD::FSonarEchoes::FEcho& Echo:PC->HUDUI->GetSonarEchoes().Echoes)
                    {
                        const float Alpha=Match.Emblems.ContainsByPredicate([&Echo](const FLDEmblemView& Each){return Each.Serial==Echo.Key;})
                            ?LDHUD::FSonarEchoes::Alpha(Echo,NowMs):0.f;
                        if(Alpha>0.f){GroundRing(Echo.At,60.,1.f,LDHUDStyle::SonarBlue.CopyWithNewOpacity(.6f*Alpha),LDHUDStyle::SonarLineWidth,1);}
                    }
                }
                for(const FLDEmblemView& Emblem:Match.Emblems)
                {
                    const LDHUD::FSonarLook Sonar=LDHUD::SonarLook(Emblem.Ping,Emblem.Carrier.IsValid(),true,NowMs);
                    if(Sonar.bShown&&Emblem.Carrier!=Own.ContenderId)
                    {
                        if(Sonar.bLive){GroundRing(Emblem.PositionCm,110.,1.f,LDBroadcast::LiveRed,2.5f,1);}
                        else if(Sonar.Ring>=0.f){GroundRing(Emblem.PositionCm,110.,Sonar.Ring,LDHUDStyle::SonarBlue,LDHUDStyle::SonarLineWidth,1);}
                    }
                    // Review1-B: the carrier himself reads the same 3.5 s pulse clock as a thin ring at his own feet (none while
                    // he shows live: then everyone sees him anyway).
                    const float OwnRing=LDHUD::OwnSonarRing(Emblem.Ping,Emblem.Carrier.IsValid()&&Emblem.Carrier==Own.ContenderId,NowMs);
                    if(OwnRing>=0.f){GroundRing(OwnFeetCm,110.,OwnRing,LDHUDStyle::SonarBlue,LDHUDStyle::SonarLineWidth,1);}
                    if(Emblem.Carrier.IsValid()&&Emblem.Carrier==Own.ContenderId){continue;}
                    FVector2D Screen;
                    if(!Projector.Project(Emblem.PositionCm+FVector(0.,0.,Emblem.Carrier.IsValid()?300.:60.),Screen)){continue;}
                    const FVector2D Spot(Screen.X*ToLocalX,Screen.Y*ToLocalY);
                    if(Culled(float(Spot.X),float(Spot.Y))){continue;}
                    const int32 CarrierSeat=Emblem.Carrier.IsValid()?LDHUD::SeatOf(Public->DemoLobby,Emblem.Carrier):INDEX_NONE;
                    const float Radius=FMath::RoundToFloat((Emblem.Carrier.IsValid()?22.f:16.f)*TextScale);
                    // A carried emblem hangs on a gold beam from the carrier's public spot, so it reads in a crowd.
                    if(FVector2D GroundScreen;Emblem.Carrier.IsValid()&&Projector.Project(Emblem.PositionCm,GroundScreen))
                    {
                        const FVector2D Ground(GroundScreen.X*ToLocalX,GroundScreen.Y*ToLocalY);
                        FSlateDrawElement::MakeLines(E,Base+1,G.ToPaintGeometry(),{FVector2f(Ground),FVector2f(Spot+FVector2D(0.,Radius))},
                            ESlateDrawEffect::None,WorldOuterRim,true,5.f);
                        FSlateDrawElement::MakeLines(E,Base+2,G.ToPaintGeometry(),{FVector2f(Ground),FVector2f(Spot+FVector2D(0.,Radius))},
                            ESlateDrawEffect::None,LDBroadcast::Gold,true,2.5f);
                    }
                    const auto Rhomb=[&](float Rim,int32 Layer,const FLinearColor& Color)
                    {
                        LDUIPaint::Polygon(E,Base+Layer,G,{Spot+FVector2D(0.,-Rim),Spot+FVector2D(Rim,0.),Spot+FVector2D(0.,Rim),Spot+FVector2D(-Rim,0.)},LDUIPaint::FFill::Solid(Color));
                    };
                    Rhomb(Radius+2.f,1,WorldOuterRim);
                    Rhomb(Radius,2,CarrierSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(CarrierSeat)):LDBroadcast::Ink);
                    Rhomb(Radius-4.f,3,LDBroadcast::Gold);
                    if(!Emblem.Carrier.IsValid())
                    {
                        FSlateDrawElement::MakeLines(E,Base+4,G.ToPaintGeometry(),{FVector2f(Spot+FVector2D(-Radius*.6,Radius*.6)),FVector2f(Spot+FVector2D(Radius*.6,-Radius*.6))},
                            ESlateDrawEffect::None,LDBroadcast::LiveRed,true,3.f);
                    }
                    {
                        const FString Seconds=LDHUD::Clock(Emblem.ExpireAtMs-NowMs);
                        const FVector2f Ext=LDRingPaint::MeasureKept(Seconds,FigureFont);
                        FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(Ext,FSlateLayoutTransform(FVector2f(float(Spot.X)+Radius+6.f,float(Spot.Y)-Ext.Y*.5f))),Seconds,FigureFont,
                            ESlateDrawEffect::None,LDBroadcast::Gold);
                        // The sonar's word under the seconds: the next pulse, 实时显形 or 过热.
                        if(Sonar.bShown&&!Sonar.Tag.IsEmpty())
                        {
                            const FVector2f TagExt=LDRingPaint::MeasureKept(Sonar.Tag,FigureFont);
                            FSlateDrawElement::MakeText(E,Base+5,G.ToPaintGeometry(TagExt,FSlateLayoutTransform(FVector2f(float(Spot.X)+Radius+6.f,float(Spot.Y)+Ext.Y*.5f))),
                                Sonar.Tag,FigureFont,ESlateDrawEffect::None,Sonar.bLive||Sonar.bOverheated?LDBroadcast::LiveRed:LDBroadcast::Gold);
                        }
                    }
                }
            }
            // Every gathered edge mark, its arrow's angle spread off its neighbours round the screen's middle.
            {
                TArray<float> Angles;Angles.Reserve(EdgePending.Num());
                for(const FEdgePending& Each:EdgePending){Angles.Add(FMath::Atan2(Each.To.Y,Each.To.X));}
                const TArray<float> Spread=LDWorldLabels::SpreadEdgeAngles(Angles);
                for(int32 Index=0;Index<EdgePending.Num();++Index)
                {
                    const FEdgePending& Each=EdgePending[Index];
                    const FVector2f Toward=FVector2f(FMath::Cos(Spread[Index]),FMath::Sin(Spread[Index]))*Each.To.Size();
                    DrawEdgeMark(Each.SiteCm,*Each.Glyph,Each.Ink,Each.LeftMs,Each.GlyphFill.GetPtrOrNull(),Each.Rim.GetPtrOrNull(),Toward);
                }
            }
        }
    }
    // The highest layer used above (the incoming lock mark).
    return Base+12;
}
