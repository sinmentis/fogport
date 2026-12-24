#include "UI/LDHUD.h"
#include "Framework/LDRuleset.h"
#include "Framework/LDBrawlBoard.h"
#include "UI/LDAimDecals.h"
#include "Misc/App.h"
#include "UI/LDRecapChain.h"
#include "LDAstraStyle.h"
#include "UI/LDArtPerformance.h"
#include "Combat/LDCombatSourceRules.h"
#include "Core/LDLog.h"
#include "HAL/IConsoleManager.h"
#include "UI/LDHUDModel.h"
#include "UI/LDUIInks.h"
#include "UI/LDWorldProject.h"
#include "UI/LDWorldLabels.h"
#include "UI/LDResultReport.h"
#include "UI/LDChainCodex.h"
#include "Combat/LDChainRules.h"
#include "Combat/LDCombatBagBlocker.h"
#include "Combat/LDGroundFan.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDHUDNext.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDTween.h"
#include "UI/LDMotion.h"
#include "UI/LDFxPaint.h"
#include "UI/LDTerms.h"
#include "UI/LDFirstMatchGuide.h"

#include "UI/LDChoicesPanel.h"
#include "UI/LDComponentStorage.h"
#include "UI/LDWorkshop.h"
#include "UI/LDBrawlPick.h"
#include "UI/LDWorkshopModel.h"
#include "Scalability.h"
#include "Engine/Texture2D.h"
#include "UI/LDStatBar.h"
#include "UI/LDDevTestPanel.h"
#include "UI/LDMinimap.h"
#include "UI/LDMinimapRaster.h"
#include "UI/LDWidgets.h"
#include "Components/RichTextBlock.h"
#include "UI/LDPopup.h"
#include "Engine/DataTable.h"
#include "UI/LDControlSettings.h"
#include "UI/LDControlsPanel.h"
#include "UI/LDUIRoot.h"
#include "UI/LDUIIcons.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Framework/LDGameState.h"
#include "Framework/LDFieldRewardEvents.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDDemoEntry.h"
#include "World/LDShowdownRingMarker.h"
#include "World/LDLayoutPoint.h"
#include "EngineUtils.h"
#include "Character/LDCharacter.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Character/LDHitFeel.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Components/CapsuleComponent.h"
#include "Development/LDDemoContentCatalog.h"
#include "Navigation/LDNavigationComponent.h"
#include "Navigation/LDOrderRules.h"
#include "Region/LDMapRegistry.h"
#include "Region/LDMapGeometry.h"
#include "Vision/LDWorldViewRelay.h"
#include "Vision/LDVisionDirector.h"
#include "Combat/LDFlightPath.h"
#include "Combat/LDCombatDirector.h"
#include "Audio/LDAudioSubsystem.h"
#include "Audio/LDAudioFeel.h"
#include "Components/AudioComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateNoResource.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Brushes/SlateColorBrush.h"
#include "Components/Border.h"
#include "Components/BorderSlot.h"
#include "Components/ButtonSlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"

#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WrapBox.h"
#include "Components/WrapBoxSlot.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Framework/Application/SlateApplication.h"
#include "Fonts/FontMeasure.h"
#include "Rendering/SlateRenderer.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"

namespace
{
void HudSetText(UTextBlock* Text,const FString& Value)
{
    if(Text&&!Text->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Text->SetText(FText::FromString(Value));}
}
void HudSetShown(UWidget* Widget,bool bShown,ESlateVisibility Shown)
{
    if(!Widget){return;}
    const ESlateVisibility Next=bShown?Shown:ESlateVisibility::Collapsed;
    if(Widget->GetVisibility()!=Next){Widget->SetVisibility(Next);}
}
// Shows or hides with the shared motion (LDMotion::Present); whoever asks whether such a widget is open uses LDMotion::IsShown.
void HudPresent(UWidget* Widget,bool bShown,ESlateVisibility Shown,LDMotion::EFrom From,float Travel=16.f,double In=LDHUDStyle::MotionEnter,double Delay=0.)
{
    LDMotion::FPresence How;How.From=From;How.Travel=Travel;How.In=In;How.Delay=Delay;How.Shown=Shown;
    LDMotion::Present(Widget,bShown,How);
}
void HudSetColor(UTextBlock* Text,const FLinearColor& Color)
{
    if(Text&&Text->GetColorAndOpacity().GetSpecifiedColor()!=Color){Text->SetColorAndOpacity(FSlateColor(Color));}
}
// The level's nearest named place (ALDLayoutPoint::PlaceName, plan distance) to a point; empty when the level names none.
FString HudPlaceName(const UWorld* World,const FVector& At)
{
    if(!World){return FString();}
    FString Best;double BestSq=TNumericLimits<double>::Max();
    for(TActorIterator<ALDLayoutPoint> It(World);It;++It)
    {
        if(It->PlaceName.IsEmpty()){continue;}
        const double Sq=FVector::DistSquared2D(It->GetActorLocation(),At);
        if(Sq<BestSq){BestSq=Sq;Best=It->PlaceName;}
    }
    return Best;
}
// Bold where the text leads its group; a dark outline where it sits on bright or changing fills.
void HudFace(UTextBlock* Text,bool bBold,int32 Outline)
{
    auto Font=Text->GetFont();
    if(bBold){Font.TypefaceFontName=FName(TEXT("Bold"));}
    if(Outline>0){Font.OutlineSettings.OutlineSize=Outline;Font.OutlineSettings.OutlineColor=LDHUDStyle::Rim;}
    Text->SetFont(Font);
}
// Rounded face that takes its fill from the border's brush colour; the edge fades with that colour and the widget opacity.
FSlateRoundedBoxBrush HudRound(float Radius,const FLinearColor& Edge,float EdgeWidth)
{
    FSlateRoundedBoxBrush Brush(FLinearColor::White,Radius,Edge,EdgeWidth);Brush.OutlineSettings.bUseBrushTransparency=true;return Brush;
}
// 盾在人在 on an own channel bar: a cyan shield centred at Centre; cracked live red (a zigzag through it) when the shield
// fell short of the requirement.
void HudPaintChannelShield(const LDUIPaint::FContext& P,int32 Layer,FVector2D Centre,bool bBroken)
{
    const auto At=[&Centre](float X,float Y){return Centre+FVector2D(X,Y);};
    const TArray<FVector2D> Outline{At(0,-7),At(6,-4.5f),At(6,.5f),At(0,7),At(-6,.5f),At(-6,-4.5f),At(0,-7)};
    const FLinearColor Ink=bBroken?LDBroadcast::Grey:LDHUDStyle::Shield;
    P.Polygon(Layer,Outline,LDUIPaint::FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.9f)));
    P.Stroke(Layer+1,Outline,Ink,2.f);
    if(bBroken){P.Stroke(Layer+2,{At(-1.5f,-8),At(1.5f,-2.5f),At(-1.5f,1.5f),At(1.5f,8)},LDBroadcast::LiveRed,2.f);}
}
// The band's slots in LDHUD::EActionSlot order (Q W E | dash), which is also the order they are shown in.
const FName HudActionBindings[]={TEXT("Skill1"),TEXT("Skill2"),TEXT("SkillE"),TEXT("Dash")};
const ELDCombatEntry HudActionEntries[]={ELDCombatEntry::Q,ELDCombatEntry::W,ELDCombatEntry::E,ELDCombatEntry::Dash};
const FName HudActionNames[]={TEXT("HUDActionQ"),TEXT("HUDActionW"),TEXT("HUDActionE"),TEXT("HUDActionDash")};
constexpr int32 HudActionCount=UE_ARRAY_COUNT(HudActionEntries);
// Status control bits that forbid each entry kind: character actives cast, the dash displaces.
const uint8 HudActionControl[]={uint8(ELDCombatControlBlock::Cast),uint8(ELDCombatControlBlock::Cast),
    uint8(ELDCombatControlBlock::Cast),uint8(ELDCombatControlBlock::Displacement)};
static_assert(UE_ARRAY_COUNT(HudActionBindings)==HudActionCount && UE_ARRAY_COUNT(HudActionNames)==HudActionCount
    && UE_ARRAY_COUNT(HudActionControl)==HudActionCount,"Every HUD action entry has a binding, a name and a control bit.");
// The server slot (0..2) of a Q/W/E combat entry, or -1.
int32 HudServerSlot(ELDCombatEntry Entry)
{
    return Entry==ELDCombatEntry::Q?0:Entry==ELDCombatEntry::W?1:Entry==ELDCombatEntry::E?2:-1;
}
// The key each server slot is fired with, as its HUD slot shows it (the local slot order puts the slot under a skill key).
LDHUD::FSlotKeys HudSlotKeys(const ALDPlayerController& PC)
{
    LDHUD::FSlotKeys Keys;
    for(int32 Index=0;Index<3;++Index)
    {
        const int32 Slot=HudServerSlot(PC.SkillAtKey[Index]);
        if(Slot>=0){Keys.Keys[Slot]=PC.BindingLabel(HudActionBindings[Index]);Keys.Visual[Slot]=Index;}
    }
    return Keys;
}
// On-air geometry in Slate units at the 1080p reference (720p draws the same layout at ~0.667): a safe margin round the
// screen, the top-left score bug, the top-centre target card, the top-right feed and the bottom strip centred under the
// character. Sizes follow LDBroadcastStyle's type scale.
constexpr float HudSafeSide=28.f;
constexpr float HudSafeTop=22.f;
constexpr float HudSafeBottom=20.f;
// A press on a slot becomes a drag once the pointer moves this far (screen units).
constexpr float HudDragStartPx=8.f;
// The score bug: its top row height, the clock block's width, the modifier badges, the beat bar and the seat plates.
constexpr float HudBugRowH=46.f;
constexpr float HudBugClockW=112.f;
constexpr float HudBugBadge=34.f;
constexpr float HudBugWidth=8*34.f+7*6.f;
constexpr float HudBugBeatH=6.f;
constexpr float HudBugPlateW=34.f;
constexpr float HudBugPlateGap=6.f;
constexpr float HudBugPlateH=32.f;
// HUD motion batch 3 (01): the plate's face and, in the final field, the 章数 tag under it (the strip grows to HudBugTaggedH).
constexpr float HudBugPlateFace=26.f;
constexpr float HudBugTagH=15.f;
constexpr float HudBugTaggedH=54.f;
// The target card (P3-A compact, LDHUDStyle::TopCardH tall): the plate, the name's cap, the bar and the Q/W/E, milestone
// and key-state tiles.
constexpr float HudTargetPlateW=LDHUDStyle::TopCardH;
constexpr float HudTargetPlateH=LDHUDStyle::TopCardH;
constexpr float HudTargetNameMax=200.f;
constexpr float HudTargetBarW=170.f;
constexpr float HudTargetBarH=14.f;
constexpr float HudTargetActiveSide=26.f;
constexpr float HudTargetStatusSide=24.f;
// The card's key states (LDHUD::KeyStatusChips) show at most this many squares before the "+N" square; milestone pills
// likewise.
constexpr int32 HudTargetKeyMax=3;
constexpr int32 HudTargetMilestoneMax=2;
// The explanation dock (VISION_AND_UI.md 界面分区与共存): right of the middle, under the feed's usual rows.
constexpr float HudExplainDockTop=.30f;
// The rest actions stand under the target card's old 52 px row (unchanged by the P3-A compact card).
constexpr float HudTopCentreY=HudSafeTop+52.f+14.f;
// P4-B 重连中: the small gold tag over a parked contender, lifted above its head (cm) and padded (px).
constexpr float HudReconnectTagFont=17.f;
constexpr double HudReconnectTagLiftCm=150.;
constexpr double HudReconnectTagPadX=8.,HudReconnectTagPadY=3.;
// The hold-Tab board (1080p units; rows and header grow with the text size).
constexpr float HudScoreWidth=1260.f;
constexpr float HudScoreHeadH=78.f;
constexpr float HudScoreRowH=60.f;
constexpr float HudScoreGap=7.f;
// Mock 5's result page: the whole width, the gap between its cards and the winner's rule board inside its card.
constexpr float HudResultWidth=1640.f;
constexpr float HudResultGap=20.f;
constexpr float HudResultBoardWidth=600.f;
// The minimap's side (combat HUD review §6: 232 -> 280, about LoL's default at 1080p).
constexpr float HudMapSize=280.f;
// The stat milestone corner over the minimap: icon side, gap between icons and the pip row's height.
constexpr float HudFeedWidth=520.f;
constexpr float HudFeedRowH=34.f;
constexpr float HudFeedGap=6.f;
// Another contender's kill in the live feed: two faces and no words.
constexpr float HudFeedKillH=44.f;
constexpr float HudFeedKillW=156.f;
// The strip: the seat block, its columns and gaps, the health figure, the square slots over their key bands.
constexpr float HudStripH=106.f;
constexpr float HudStripPanelTop=12.f;
constexpr float HudStripPanelBottom=96.f;
constexpr float HudStripPadR=18.f;
// A slim seat block (the jersey number): the width goes to the health figure.
constexpr float HudSeatW=64.f;
constexpr float HudSeatGap=20.f;
constexpr float HudLevelW=86.f;
constexpr float HudColGap=18.f;
// Action bar C (combat HUD review, PO 2026-12-12): the same band, re-weighted in place: a 348 x 20 green health bar with
// a 46 px figure, and under it an orange momentum bar of the same width with a threshold line per installed skill.
constexpr float HudHealthW=348.f;
constexpr float HudHealthFigure=46.f;
constexpr float HudHealthBarH=20.f;
constexpr float HudMomentumBarH=9.f;
constexpr float HudSlotSide=84.f;
constexpr float HudKeyBandH=18.f;
constexpr float HudSlotTop=0.f;
constexpr float HudSlotGap=6.f;
constexpr float HudGroupGap=16.f;
constexpr float HudDetailWidth=LDHUDStyle::DetailPopupW;
// The bar's status row: icon side, gap, the seconds line above each icon and the icons per row before it wraps upward.
constexpr float HudStatusSide=32.f;
constexpr float HudStatusGap=7.f;
constexpr float HudStatusSecH=18.f;
constexpr int32 HudStatusPerRow=int32((HudHealthW+HudStatusGap)/(HudStatusSide+HudStatusGap));
// Momentum-short slot ink (the mock's #7a3d12 frame and key band, #ffd0a8 key).
const FLinearColor HudShortEdge=LDInk::ShortEdge;
const FLinearColor HudShortKey=LDInk::ShortKey;
// 脑子转得快's arcs round a slot face (LDHUD::FActionView::bQuickWitArc): their cyan, how often they are struck anew, the
// step between kinks along the rim, how far a kink strays from it and how far inside the face's edge they run (px).
const FLinearColor HudQuickWitArcInk=LDInk::QuickWit;
constexpr float HudQuickWitArcHz=14.f;
constexpr double HudQuickWitArcStepPx=7.;
constexpr float HudQuickWitArcJitterPx=3.f;
constexpr double HudQuickWitArcInsetPx=2.;
// P1-B 预输入上膛's slot ring (LDHUD::FSlotPrime): the breathing gold edge's period, how many turns a second the two gold runs
// make round the face, and the share of the rim each run covers.
constexpr double HudPrimedBreathSeconds=.35;
constexpr double HudPrimedTurnHz=1.6;
constexpr double HudPrimedRunShare=.18;
// 手感火热's sweet spot on the own aim preview (LDHUD::SweetSpotTicks): fine gold ticks across a flight's path every
// HudSweetTickStepCm from where it starts to crit (each reaching HudSweetTickSpan of the path's half width to either side),
// thin gold rings for a landing's bull's-eye and a held self skill's outer band (only while aimed).
const FLinearColor HudSweetTickInk(1.f,.82f,.26f,.95f);
constexpr double HudSweetTickStepCm=60.;
constexpr double HudSweetTickSpan=1.15;
// P1-B 地面投掷超射程规则's previews: the amber of a landing the body walks to (a dashed ring and its dashed walk line), and the
// dashes (and their gaps) of those lines and of a rim cast's rod toward the pointer, in world centimetres.
const FLinearColor HudOverreachAmber(1.f,.72f,.18f,.95f);
constexpr double HudOverreachDashCm=28.;
constexpr double HudOverreachGapCm=18.;
// P1-C 圈界预警 (own body only, presentation): the delivery circle's ground line from the own feet to its centre; within
// HudRimWarnCm of its edge the HudRimArcDegrees of the edge facing him pulse amber at HudRimPulseHz and the TurfSprayLoop take
// plays raised to HudRimWarnPitch; stepping out snaps the line (its pieces fall apart over HudRimSnapSeconds) with the
// TurfPaused take lowered to HudRimSnapPitch.
const FLinearColor HudRimLineInk(.55f,.92f,1.f,.6f);
const FLinearColor HudRimWarnAmber(1.f,.66f,.12f,1.f);
constexpr double HudRimWarnCm=35.;
constexpr double HudRimArcDegrees=60.;
constexpr double HudRimPulseHz=7.;
constexpr double HudRimSnapSeconds=.35;
constexpr float HudRimWarnPitch=1.45f;
constexpr float HudRimSnapPitch=.62f;
// The corner key plate.
constexpr float HudCornerH=46.f;
// How far the pieces on the left and right edges come in on a screen wider than 16:9, so a glance never has to travel further.
float HudSafeInset(const FVector2D& Screen){return FMath::RoundToFloat(float(FMath::Max(0.,(Screen.X-Screen.Y*16./9.)*.5)));}
// The vote band (menus redesign 2026-12-12, after/Vote; 1080p px): its width and top, the cards' gap, width and rule
// height, a voter's square, the glyph chip and the face under the pointer.
constexpr float HudVoteWidth=1160.f;
constexpr float HudVoteTop=112.f;
constexpr float HudVoteGap=12.f;
// Three cards across; the ballot button adds a few pixels around its card, so each keeps ten pixels of slack.
constexpr float HudVoteCardW=float(int32((HudVoteWidth-2.f*HudVoteGap)/3.f))-10.f;
constexpr float HudVoteRuleH=64.f;
constexpr float HudVoterSide=18.f;
const FLinearColor HudVoteGlyphFill=LDInk::VoteChip;
// The personal commission strip on the minimap's top edge: its height.
constexpr float HudCommissionH=30.f;
// The death panel's column (combat death recap): wide enough for the attacker list at its fixed readable size; with the
// 24 px plate it stays under a third of the 1080p reference width, left of the bottom strip's slots.
constexpr float HudDeathWidth=580.f;
constexpr float HudDeathMinWidth=320.f;
constexpr float HudDeathRing=44.f;
// ST-03 timeline chart: the control band, the heavy hits' amounts, the line area and the axis marks (LDRecapChain).
constexpr float HudDeathChartH=LDRecapChain::TimelineH;
constexpr float HudDeathCentreY=-74.f;
const FLinearColor HudPromptFill=LDInk::PromptGold;
const FLinearColor HudGlassEmber=LDInk::GlassEmber;
const FLinearColor HudGlassMist=LDInk::GlassMist;
void HudGlassButton(ULDCommandButton* Button,bool bSelected=false)
{
    const FLinearColor Clear=LDInk::GlassDeep.CopyWithNewOpacity(.5f);
    FButtonStyle Style=Button->GetStyle();
    Style.Normal=FSlateRoundedBoxBrush(bSelected?HudGlassEmber.CopyWithNewOpacity(.16f):Clear,7.f,
        bSelected?HudGlassEmber:FLinearColor::White.CopyWithNewOpacity(.20f),bSelected?1.6f:1.f);
    Style.Hovered=FSlateRoundedBoxBrush(Clear,7.f,FLinearColor::White.CopyWithNewOpacity(.86f),1.4f);
    Style.Pressed=FSlateRoundedBoxBrush(Clear,7.f,HudGlassEmber,1.6f);
    Style.Disabled=Style.Normal;
    Button->SetStyle(Style);
    if(auto* Label=Cast<UTextBlock>(Button->GetContent())){Label->SetColorAndOpacity(bSelected?HudGlassEmber:FLinearColor::White);}
}
// The personal lane (通知 ②): its gap over the action bar's stack, the line's wrap width and each tone's time on screen
// with its closing fade (local real seconds).
constexpr float HudLaneGap=10.f;
constexpr float HudLaneActionGap=LDHUD::DashCancelCapsuleGap+LDHUD::DashCancelCapsuleH+2.f;
constexpr float HudLaneWrap=560.f;
constexpr double HudNoticeFade=.4;
double HudNoticeSeconds(uint8 Tone)
{
    // Info, Gain, Milestone, Reject, Guide, Card, Stage (ULDHUD::ENoticeTone order).
    static const double Seconds[]={3.5,3.5,4.5,4.,8.,1.2+HudNoticeFade,8.};
    return Tone<UE_ARRAY_COUNT(Seconds)?Seconds[Tone]:3.5;
}
// The lead block's ink: white for a plain line, orange for a gain (something to act on), gold for a milestone, live red
// for a refusal, a white key cap for a first-match hint.
FLinearColor HudNoticeInk(uint8 Tone)
{
    switch(Tone)
    {
    case 1: return LDBroadcast::Orange;
    case 2: return LDBroadcast::Gold;
    case 3: return LDBroadcast::LiveRed;
    default: return LDBroadcast::White;
    }
}
struct FHudLookStyle
{
    FLinearColor Fill;
    FLinearColor Edge;
    float EdgeWidth=1.f;
    // The key band under the face and its key ink.
    FLinearColor Band;
    FLinearColor KeyInk;
};
// The 2 px rule round the face names the state: white when it can act (its key band orange), orange while armed, live red
// while controlled, grey while cooling or short of momentum, faint when blocked or empty.
// The slot face's mask, painted under the countdown: while cooling, the remainder as a dark clock sweep from 12 o'clock with
// its leading edge lit (the edge is what moves, so the eye reads "not yet"); when the cooldown ends, a light sheen crosses
// the face once (the refresh) under the ready flash. Momentum short dims the picture and badges instead (P3-A, SlotShortDim).
void HudPaintActionMask(const LDUIPaint::FContext& P,const FLDHUDActionSlot& Entry,double UiNow)
{
    const FVector2D Size(P.Geometry.GetLocalSize());
    if(Size.X<2.||Size.Y<2.){return;}
    const FVector2D C=Size*.5;
    const auto Edge=[&C](float Degrees)
    {
        // Where a ray clockwise from straight up leaves the square face.
        const float R=FMath::DegreesToRadians(Degrees);
        const FVector2D D(FMath::Sin(R),-FMath::Cos(R));
        const double T=FMath::Min(FMath::Abs(D.X)>1e-4?C.X/FMath::Abs(D.X):1e9,FMath::Abs(D.Y)>1e-4?C.Y/FMath::Abs(D.Y):1e9);
        return C+D*T;
    };
    if(Entry.CooldownFraction>0.f)
    {
        // The remainder runs from the sweep's edge round to 12 o'clock; corners split it so every piece is a true triangle.
        const float From=360.f*(1.f-FMath::Clamp(Entry.CooldownFraction,0.f,1.f));
        TArray<float> Cuts{From};
        for(float Corner=45.f;Corner<360.f;Corner+=90.f){if(Corner>From){Cuts.Add(Corner);}}
        Cuts.Add(360.f);
        const LDUIPaint::FFill Dark=LDUIPaint::FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.78f));
        for(int32 Index=0;Index+1<Cuts.Num();++Index)
        {
            if(Cuts[Index+1]-Cuts[Index]<.01f){continue;}
            P.Polygon(P.Layer,{C,Edge(Cuts[Index]),Edge(Cuts[Index+1])},Dark);
        }
        // 分期: the extra cooldown the momentum shortfall added runs down first, tinted momentum orange.
        if(Entry.InstallmentFraction>0.f)
        {
            const float To=FMath::Min(360.f,From+360.f*FMath::Clamp(Entry.InstallmentFraction,0.f,1.f));
            TArray<float> Owed{From};
            for(float Corner=45.f;Corner<To;Corner+=90.f){if(Corner>From){Owed.Add(Corner);}}
            Owed.Add(To);
            const LDUIPaint::FFill Debt=LDUIPaint::FFill::Solid(LDBroadcast::Orange.CopyWithNewOpacity(.42f));
            for(int32 Index=0;Index+1<Owed.Num();++Index)
            {
                if(Owed[Index+1]-Owed[Index]<.01f){continue;}
                P.Polygon(P.Layer,{C,Edge(Owed[Index]),Edge(Owed[Index+1])},Debt);
            }
        }
        // The sweep's lit hand, and the rim drawn round the face as the wait runs out, both in the skill's element ink.
        const FBox2D Face(FVector2D::ZeroVector,Size);
        LDFx::Hand(P,P.Layer+1,Face,From/360.f,Entry.FxInk);
        LDFx::FrameProgress(P,P.Layer+2,Face,From/360.f,Entry.FxInk.CopyWithNewOpacity(.95f),3.f);
    }
    if(Entry.bQuickWitArc)
    {
        // 脑子转得快: two jagged cyan strands crawl round the face's rim, struck anew HudQuickWitArcHz times a second.
        const int32 Beat=FMath::FloorToInt(float(UiNow)*HudQuickWitArcHz);
        const double In=HudQuickWitArcInsetPx;
        const FVector2D Corners[4]={FVector2D(In,In),FVector2D(Size.X-In,In),FVector2D(Size.X-In,Size.Y-In),FVector2D(In,Size.Y-In)};
        for(int32 Strand=0;Strand<2;++Strand)
        {
            FRandomStream Jag(Beat*7+Strand*131);
            const FLinearColor Ink=HudQuickWitArcInk.CopyWithNewOpacity(Strand==0?.95f:.5f);
            for(int32 Side=0;Side<4;++Side)
            {
                const FVector2D A=Corners[Side],B=Corners[(Side+1)%4];
                const FVector2D Normal=FVector2D(-(B-A).Y,(B-A).X).GetSafeNormal();
                const int32 Steps=FMath::Max(2,FMath::CeilToInt(float(FVector2D::Distance(A,B)/HudQuickWitArcStepPx)));
                FVector2D Last=A;
                for(int32 Step=1;Step<=Steps;++Step)
                {
                    const FVector2D Next=Step==Steps?B:A+(B-A)*(double(Step)/Steps)
                        +Normal*double(Jag.FRandRange(-HudQuickWitArcJitterPx,HudQuickWitArcJitterPx));
                    P.Line(P.Layer+3,Last,Next,Ink,Strand==0?1.6f:1.f);
                    Last=Next;
                }
            }
        }
    }
    if(Entry.FlashAt>=0.)
    {
        const float T=float((UiNow-Entry.FlashAt)/LDHUDStyle::ReadyFlashSeconds);
        if(T>=0.f&&T<1.f)
        {
            // A soft diagonal band sweeping from the top-left corner to the bottom-right one (the face clips it).
            const double Span=Size.X+Size.Y,Band=Span*.22,At=-Band+(Span+2.*Band)*T;
            const FLinearColor Light=LDBroadcast::White.CopyWithNewOpacity(.55f*(1.f-T*T));
            const auto Point=[](double Along,double Across){return FVector2D(Along-Across,Across);};
            P.Polygon(P.Layer,{Point(At-Band*.5,0.),Point(At+Band*.5,0.),Point(At+Band*.5+Size.Y,Size.Y),Point(At-Band*.5+Size.Y,Size.Y)},
                LDUIPaint::FFill::Linear(90.f,{{0.f,Light.CopyWithNewOpacity(0.f)},{.5f,Light},{1.f,Light.CopyWithNewOpacity(0.f)}}));
        }
    }
    if(LDHUD::SlotPrimed(Entry.Prime,UiNow))
    {
        // P1-B 预输入上膛: a breathing gold edge with two gold runs turning round the rim while the server holds the press.
        const double In=1.5;
        const FVector2D Lo(In,In),Hi(Size.X-In,Size.Y-In);
        const double PrimeW=Hi.X-Lo.X,PrimeH=Hi.Y-Lo.Y,Around=2.*(PrimeW+PrimeH);
        const auto Rim=[&Lo,&Hi,PrimeW,PrimeH,Around](double S)
        {
            S=FMath::Fmod(S,Around);if(S<0.){S+=Around;}
            if(S<PrimeW){return FVector2D(Lo.X+S,Lo.Y);}
            S-=PrimeW;if(S<PrimeH){return FVector2D(Hi.X,Lo.Y+S);}
            S-=PrimeH;if(S<PrimeW){return FVector2D(Hi.X-S,Hi.Y);}
            S-=PrimeW;return FVector2D(Lo.X,Hi.Y-S);
        };
        const FLinearColor PrimeEdge=LDBroadcast::Gold.CopyWithNewOpacity(.3f+.35f*LDTween::PingPong(UiNow-Entry.Prime.At,HudPrimedBreathSeconds));
        const FVector2D Corners[4]={Lo,FVector2D(Hi.X,Lo.Y),Hi,FVector2D(Lo.X,Hi.Y)};
        for(int32 Side=0;Side<4;++Side){P.Line(P.Layer+4,Corners[Side],Corners[(Side+1)%4],PrimeEdge,1.5f);}
        const double Head=FMath::Fmod((UiNow-Entry.Prime.At)*HudPrimedTurnHz,1.)*Around;
        const int32 Steps=FMath::Max(4,FMath::CeilToInt(float(Around*HudPrimedRunShare/3.)));
        for(int32 Run=0;Run<2;++Run)
        {
            const double From=Head+Run*Around*.5;
            for(int32 Step=0;Step<Steps;++Step)
            {
                const double A=From-Around*HudPrimedRunShare*double(Step)/Steps,B=From-Around*HudPrimedRunShare*double(Step+1)/Steps;
                const float Tail=1.f-float(Step)/float(Steps);
                P.Line(P.Layer+5,Rim(A),Rim(B),LDBroadcast::Gold.CopyWithNewOpacity(.95f*Tail),2.6f);
            }
        }
    }
}
// The slot's light outside its face: a cast leaves it as a frame of the element, the element again (wider) when the cooldown is
// over, and a smaller orange one when the momentum bar reaches its cost, which is the moment it can be pressed.
void HudPaintSlotLight(const LDUIPaint::FContext& P,const FLDHUDActionSlot& Entry,double UiNow)
{
    const FBox2D Box(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));
    const auto Age=[UiNow](double At){return At>=0.?UiNow-At:-1.;};
    LDFx::Burst(P,P.Layer,Box,Entry.FxInk,Age(Entry.CastAt),1.5f,.3,3.f);
    LDFx::Burst(P,P.Layer,Box,Entry.FxInk,Age(Entry.ReadyAt),1.42f,.42,3.f);
    LDFx::Burst(P,P.Layer,Box,LDBroadcast::Orange,Age(Entry.AffordAt),1.26f,.36,3.f);
}
// A dark wedge over Box from 12 o'clock clockwise to Degrees: a status icon's used time (the status row, the target card).
void HudPaintWedge(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,float Degrees,const FLinearColor& Ink)
{
    if(Degrees<=.5f){return;}
    const FVector2D C=Box.GetCenter(),Half=Box.GetExtent();
    const auto Edge=[&C,&Half](float At)
    {
        const float R=FMath::DegreesToRadians(At);
        const FVector2D D(FMath::Sin(R),-FMath::Cos(R));
        const double T=FMath::Min(FMath::Abs(D.X)>1e-4?Half.X/FMath::Abs(D.X):1e9,FMath::Abs(D.Y)>1e-4?Half.Y/FMath::Abs(D.Y):1e9);
        return C+D*T;
    };
    const float To=FMath::Min(Degrees,360.f);
    TArray<float> Cuts{0.f};
    for(float Corner=45.f;Corner<To;Corner+=90.f){Cuts.Add(Corner);}
    Cuts.Add(To);
    for(int32 Index=0;Index+1<Cuts.Num();++Index)
    {
        if(Cuts[Index+1]-Cuts[Index]<.01f){continue;}
        P.Polygon(Layer,{C,Edge(Cuts[Index]),Edge(Cuts[Index+1])},LDUIPaint::FFill::Solid(Ink));
    }
}
// One status icon (combat HUD review, PO 2026-12-12): a dark square with its tone rim, the picture (or the glyph), a dark
// wedge for the time used when timed (Left: remaining share, <0 untimed), the stacks over 1 in the bottom-right corner and
// the whole seconds above the square.
void HudPaintStatusTile(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,UTexture2D* Picture,const FString& Glyph,
    const FLinearColor& Rim,float Left,int32 Stacks,const FString& Seconds,float Scale)
{
    const float Side=float(Box.GetSize().X);
    LDBroadcastPaint::Block(P,Layer,Box,LDInk::ChipGround);
    const FBox2D Inner(Box.Min+FVector2D(2.,2.),Box.Max-FVector2D(2.,2.));
    if(Picture){LDUIPaint::Picture(P.Elements,Layer+1,P.Geometry,LDUIPaint::EShape::Rounded,Inner,0.f,Picture,FLinearColor::White.CopyWithNewOpacity(P.Opacity));}
    else{LDBroadcastPaint::Text(P,Layer+1,Glyph,LDBroadcastPaint::LabelFont(Side*.5f,true),Box.GetCenter(),Rim,FVector2D(.5,.5));}
    if(Left>=0.f){HudPaintWedge(P,Layer+2,Inner,360.f*(1.f-FMath::Clamp(Left,0.f,1.f)),LDInk::CooldownShade.CopyWithNewOpacity(.78f));}
    LDBroadcastPaint::Frame(P,Layer+3,Box,Rim,2.f);
    const FLinearColor Outline=LDHUDStyle::Rim;
    const auto Outlined=[&P,Layer,&Outline](const FString& Words,const FSlateFontInfo& Font,FVector2D At,FVector2D Align)
    {
        for(const FVector2D& Off:{FVector2D(-1.,0.),FVector2D(1.,0.),FVector2D(0.,-1.),FVector2D(0.,1.)})
        {LDBroadcastPaint::Text(P,Layer+4,Words,Font,At+Off,Outline,Align);}
        LDBroadcastPaint::Text(P,Layer+5,Words,Font,At,LDBroadcast::White,Align);
    };
    if(Stacks>1){Outlined(FString::FromInt(Stacks),LDBroadcastPaint::FigureFont(15.f,Scale),FVector2D(Box.Max.X+1.,Box.Max.Y+2.),FVector2D(1.,1.));}
    if(!Seconds.IsEmpty()){Outlined(Seconds,LDBroadcastPaint::FigureFont(16.f,Scale),FVector2D(Box.GetCenter().X,Box.Min.Y-1.),FVector2D(.5,1.));}
}
FHudLookStyle HudLookStyle(LDHUD::EActionLook Look)
{
    const FLinearColor Face=LDBroadcast::Ink.CopyWithNewOpacity(.92f);
    const FLinearColor DarkBand=LDBroadcast::Ink.CopyWithNewOpacity(.92f);
    switch(Look)
    {
    // Orange is kept for what can be pressed now (a rank-up "+", points to spend, a waiting choice); a ready key is white.
    case LDHUD::EActionLook::Ready: return {Face,LDBroadcast::White,LDBroadcast::RuleWidth,LDBroadcast::White,LDBroadcast::Ink};
    case LDHUD::EActionLook::Armed: return {Face,LDBroadcast::Orange,3.f,LDBroadcast::White,LDBroadcast::Ink};
    case LDHUD::EActionLook::Cooling: return {Face,LDBroadcast::Mute,LDBroadcast::RuleWidth,DarkBand,LDBroadcast::White};
    case LDHUD::EActionLook::MomentumShort: return {Face,HudShortEdge,LDBroadcast::RuleWidth,HudShortEdge,HudShortKey};
    case LDHUD::EActionLook::Controlled: return {Face,LDBroadcast::LiveRed,3.f,LDBroadcast::LiveRed,LDBroadcast::White};
    default: return {LDBroadcast::Ink.CopyWithNewOpacity(.8f),LDBroadcast::White.CopyWithNewOpacity(.28f),LDBroadcast::RuleWidth,DarkBand,LDBroadcast::Grey};
    }
}
// The kind of icon a slot holds (an active, the innate dash, nothing): with the look it keys the slot's applied style. Every
// kind sits on the same ink backing.
enum class EHudIconKind : uint8 { Active, Dash, Empty };
// The state on the icon picture is a modest, even dim (the same artwork, its hues kept): missing momentum at
// LDHUDStyle::SlotShortDim with the whole slot, control and blocks a little darker; the cooldown mask darkens a cooling icon on
// its own.
enum class EHudIconTint : uint8 { Normal, MomentumShort, Controlled, Blocked };
EHudIconTint HudIconTintOf(LDHUD::EActionLook Look)
{
    switch(Look)
    {
    case LDHUD::EActionLook::MomentumShort: return EHudIconTint::MomentumShort;
    case LDHUD::EActionLook::Controlled: return EHudIconTint::Controlled;
    case LDHUD::EActionLook::Blocked: case LDHUD::EActionLook::Empty: return EHudIconTint::Blocked;
    default: return EHudIconTint::Normal;
    }
}
FLinearColor HudIconTint(EHudIconTint Tint)
{
    switch(Tint)
    {
    // Dimmed as a whole (P3-A): the picture at LDHUDStyle::SlotShortDim.
    case EHudIconTint::MomentumShort: return FLinearColor(LDHUDStyle::SlotShortDim,LDHUDStyle::SlotShortDim,LDHUDStyle::SlotShortDim);
    case EHudIconTint::Controlled: return LDInk::IconControlled;
    case EHudIconTint::Blocked: return LDInk::IconBlocked;
    default: return FLinearColor::White;
    }
}
// Camp tiers are named after their approved creature, never a guessed or hidden attacker.
void HudCampNames(const FLDDemoContentDefinitions* Content,FString& Low,FString& High,FString& Elite,FString& Boss)
{
    Low=LDTerms::CampLow;High=LDTerms::CampHigh;Elite=LDTerms::CampElite;Boss=LDTerms::Boss;
    if(Content){Boss=LDHUD::ContentName(Content,Content->Boss.Id);}
}
// ---- Hotspots (APP_SPEC §2.1), painted in the vote stage's proportions (1080p reference) ----
// The leading hotspot's art: gold into orange.
LDUIPaint::FFill HudHotFill()
{
    return LDUIPaint::FFill::Linear(160.f,{{0.f,LDBroadcast::Gold},{1.f,LDBroadcast::Orange}});
}
// Greedy line breaks at MaxW (CJK text breaks anywhere); a closing mark never starts a line. At most MaxLines, the last
// ending in "…" when cut.
TArray<FString> HudWrap(const FString& Text,const FSlateFontInfo& Font,double MaxW,int32 MaxLines)
{
    TArray<FString> Lines;FString Line;
    const auto Closing=[](TCHAR C){return C==TEXT('，')||C==TEXT('。')||C==TEXT('、')||C==TEXT('）')||C==TEXT('；')||C==TEXT('：');};
    for(int32 Index=0;Index<Text.Len();++Index)
    {
        const TCHAR C=Text[Index];
        FString Next=Line;Next.AppendChar(C);
        if(!Line.IsEmpty()&&!Closing(C)&&LDBroadcastPaint::Measure(Next,Font).X>MaxW)
        {
            Lines.Add(Line.TrimStartAndEnd());Line.Reset();Line.AppendChar(C);
            if(Lines.Num()==MaxLines){Lines.Last()+=TEXT("…");return Lines;}
            continue;
        }
        Line=Next;
    }
    if(!Line.TrimStartAndEnd().IsEmpty()){Lines.Add(Line.TrimStartAndEnd());}
    return Lines;
}
// A row of voter avatars (seat plates) from Left at the vertical centre Mid; returns the right edge.
double HudVoterRow(const LDUIPaint::FContext& P,int32 Layer,const TArray<int32>& Seats,double Left,double Mid,double Side,double Gap)
{
    double X=Left;
    for(const int32 Seat:Seats)
    {
        LDBroadcastPaint::SeatPlate(P,Layer,FBox2D(FVector2D(X,Mid-Side*.5),FVector2D(X+Side,Mid+Side*.5)),Seat);
        X+=Side+Gap;
    }
    return Seats.IsEmpty()?Left:X-Gap;
}
void HudSetRich(URichTextBlock* Rich,const FString& Markup)
{
    if(Rich&&!Rich->GetText().ToString().Equals(Markup,ESearchCase::CaseSensitive)){Rich->SetText(FText::FromString(Markup));}
}
// The caption of an LDPopup::Key keycap (its size box holds the painted overlay, the caption last).
UTextBlock* HudKeyCaption(UWidget* Key)
{
    const auto* Box=Cast<USizeBox>(Key);
    const auto* Stack=Box?Cast<UPanelWidget>(Box->GetContent()):nullptr;
    return Stack&&Stack->GetChildrenCount()>0?Cast<UTextBlock>(Stack->GetChildAt(Stack->GetChildrenCount()-1)):nullptr;
}
// A hotspot's tile: its imported icon (LDUIIcons::DailyIcon), or while that texture is missing the gold art square with the
// glyph in ink.
void HudHotTile(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,ELDDailyModifier Modifier,float GlyphPx)
{
    const TArray<FVector2D> Square{Box.Min,FVector2D(Box.Max.X,Box.Min.Y),Box.Max,FVector2D(Box.Min.X,Box.Max.Y)};
    const FString IconId=LDUIIcons::DailyIcon(Modifier);
    if(UTexture2D* Picture=IconId.IsEmpty()?nullptr:LDUIIcons::Find(IconId)){P.PicturePolygon(Layer,Square,Box,Picture);return;}
    P.Polygon(Layer,Square,HudHotFill());
    LDBroadcastPaint::Text(P,Layer+1,LDTerms::DailyGlyph(Modifier),LDBroadcastPaint::LabelFont(GlyphPx,true),Box.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
}
// 事件播报's colour tag: the event's one-character block in the ink of its world plate (ULDWorldLabels' field sites).
const TCHAR* HudEventGlyph(LDHUD::EPublicEvent Kind,FLinearColor& OutInk)
{
    switch(Kind)
    {
    case LDHUD::EPublicEvent::Flags: OutInk=LDBroadcast::Orange;return LDTerms::FlagGlyph;
    case LDHUD::EPublicEvent::Arena: OutInk=LDBroadcast::Orange;return LDTerms::ArenaGlyph;
    case LDHUD::EPublicEvent::Escort: OutInk=LDBroadcast::HazardYellow;return LDTerms::EscortGlyph;
    case LDHUD::EPublicEvent::Airdrop: OutInk=LDBroadcast::Gold;return TEXT("外");
    case LDHUD::EPublicEvent::ColdLocker: OutInk=LDBroadcast::Orange;return TEXT("柜");
    case LDHUD::EPublicEvent::Boss: OutInk=LDAstra::Hot;return TEXT("饼");
    case LDHUD::EPublicEvent::Leader: OutInk=LDBroadcast::LiveRed;return TEXT("热");
    case LDHUD::EPublicEvent::CampMark: OutInk=LDHUD::MarkerColor();return TEXT("牌");
    case LDHUD::EPublicEvent::Overtime: OutInk=LDBroadcast::LiveRed;return TEXT("狂");
    default: OutInk=LDBroadcast::White;return TEXT("!");
    }
}
}

TSharedRef<SWidget> ULDHUD::RebuildWidget()
{
    SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    if(!Band)
    {
        auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
        if(!PC){return Super::RebuildWidget();}
        auto* Canvas=WidgetTree->ConstructWidget<UCanvasPanel>();Canvas->SetVisibility(ESlateVisibility::SelfHitTestInvisible);WidgetTree->RootWidget=Canvas;
        auto Text=[&](const FString& S,int32 Size){return LDWidgets::Text(WidgetTree,S,Size);};
        // A text in a panel that sizes to its content has no stable width to wrap at: it stays on one line, or wraps at a fixed
        // width, so an empty or collapsed frame can never shrink the next text into a one-glyph column.
        auto OneLine=[&](const FString& S,int32 Size,float WrapAt){UTextBlock* Label=Text(S,Size);Label->SetAutoWrapText(false);if(WrapAt>0){Label->SetWrapTextAt(WrapAt);}return Label;};
        auto Panel=[&](UWidget* Child,bool bHit)
        {
            auto* Border=LDWidgets::Panel(WidgetTree,Child,FMargin(12,8));
            if(bHit){HitPanels.Add(Border);}else{Border->SetVisibility(ESlateVisibility::HitTestInvisible);}
            return Border;
        };
        auto Place=[&](UWidget* Widget,FAnchors Anchors,FVector2D Alignment,FVector2D Position)
        {auto* S=Canvas->AddChildToCanvas(Widget);S->SetAnchors(Anchors);S->SetAlignment(Alignment);S->SetPosition(Position);S->SetAutoSize(true);return S;};
        DiagnosticsText=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeSmall,TEXT("NetworkDiagnosticsText"));
        DiagnosticsText->SetAutoWrapText(false);
        DiagnosticsText->SetJustification(ETextJustify::Right);
        DiagnosticsPanel=Panel(DiagnosticsText,false);
        DiagnosticsPanel->SetVisibility(ESlateVisibility::Collapsed);
        ArtPerformanceText=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeSmall,TEXT("ArtPerformanceText"));
        ArtPerformanceText->SetJustification(ETextJustify::Right);
        ArtPerformancePanel=Panel(ArtPerformanceText,false);
        ArtPerformancePanel->SetVisibility(ESlateVisibility::Collapsed);
        NetSpikeText=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeCaption,TEXT("HUDNetSpikeText"));
        NetSpikeText->SetAutoWrapText(false);
        NetSpikeText->SetJustification(ETextJustify::Right);
        NetSpikeText->SetColorAndOpacity(LDBroadcast::White);
        NetSpikePanel=Panel(NetSpikeText,false);
        // A network warning is danger: the live-red rule on ink, the line in white.
        NetSpikePanel->SetBrush(HudRound(0.f,LDBroadcast::LiveRed,2.f));
        NetSpikePanel->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        NetSpikePanel->SetPadding(FMargin(10,4));
        NetSpikePanel->SetVisibility(ESlateVisibility::Collapsed);
        // P4-B: the reconnect countdown and the bench line, gold on ink: a session state, not an error.
        SessionNoticeText=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeCaption,TEXT("HUDSessionNotice"));
        SessionNoticeText->SetAutoWrapText(false);
        SessionNoticeText->SetJustification(ETextJustify::Right);
        SessionNoticeText->SetColorAndOpacity(LDBroadcast::White);
        SessionNoticePanel=Panel(SessionNoticeText,false);
        SessionNoticePanel->SetBrush(HudRound(0.f,LDBroadcast::Gold,2.f));
        SessionNoticePanel->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        SessionNoticePanel->SetPadding(FMargin(10,4));
        SessionNoticePanel->SetVisibility(ESlateVisibility::Collapsed);
        auto Portraits=[&](float Size,int32 GlyphSize,UBorder*& OutFrame,UTextBlock*& OutGlyph,FName Name=NAME_None)
        {
            // The glyph sits on any of the eight identity tints, bright ones included; an outline keeps it readable on each.
            OutGlyph=OneLine(TEXT(""),GlyphSize,0);OutGlyph->SetJustification(ETextJustify::Center);HudFace(OutGlyph,true,2);
            OutFrame=WidgetTree->ConstructWidget<UBorder>();OutFrame->SetBrush(FSlateColorBrush(FLinearColor::White));
            OutFrame->SetHorizontalAlignment(HAlign_Center);OutFrame->SetVerticalAlignment(VAlign_Center);OutFrame->SetContent(OutGlyph);
            auto* Box=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),Name);Box->SetWidthOverride(Size);Box->SetHeightOverride(Size);Box->SetContent(OutFrame);
            return Box;
        };

        // ---- On-air chrome helpers (LDBroadcastStyle): figures in the condensed italic face, labels in Source Han Bold or
        // Heavy, and a paint layer under content that fills the whole stack (slabs, plates and bars are painted, never
        // rounded panels). Sizes are 1080p pixels.
        auto Figure=[&](const FString& S,float Px,const FLinearColor& Ink)
        {
            UTextBlock* Label=LDWidgets::Text(WidgetTree,S,int32(LDBroadcastPaint::PointsOf(Px)),NAME_None,LDUIFonts::ERole::Figure);
            Label->SetAutoWrapText(false);Label->SetColorAndOpacity(Ink);return Label;
        };
        auto Words=[&](const FString& S,float Px,const FLinearColor& Ink,bool bHeavy=false)
        {
            UTextBlock* Label=LDWidgets::Text(WidgetTree,S,int32(LDBroadcastPaint::PointsOf(Px)),NAME_None,LDUIFonts::ERole::Strong);
            if(bHeavy){FSlateFontInfo Font=Label->GetFont();Font.TypefaceFontName=FName(TEXT("Heavy"));Label->SetFont(Font);}
            Label->SetAutoWrapText(false);Label->SetColorAndOpacity(Ink);return Label;
        };
        auto Painted=[&](UWidget* Content,TFunction<void(const LDUIPaint::FContext&)> Painter,FMargin Pad=FMargin(0))->UOverlay*
        {
            auto* Stack=WidgetTree->ConstructWidget<UOverlay>();Stack->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            auto* Layer=WidgetTree->ConstructWidget<ULDPaintLayer>();Layer->Painter=MoveTemp(Painter);Layer->SetVisibility(ESlateVisibility::HitTestInvisible);
            auto* LayerSlot=Stack->AddChildToOverlay(Layer);LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);
            if(Content)
            {
                auto* ContentSlot=Stack->AddChildToOverlay(Content);ContentSlot->SetHorizontalAlignment(HAlign_Fill);ContentSlot->SetVerticalAlignment(VAlign_Fill);
                ContentSlot->SetPadding(Pad);
            }
            return Stack;
        };
        auto Whole=[](const LDUIPaint::FContext& P){return FBox2D(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));};
        auto Slabbed=[&](UWidget* Content,TFunction<FLinearColor()> Ink,FMargin Pad)
        {
            return Painted(Content,[Ink=MoveTemp(Ink),Whole](const LDUIPaint::FContext& P){LDBroadcastPaint::FillSlab(P,P.Layer,Whole(P),Ink());},Pad);
        };
        auto Fixed=[&](UWidget* Content,float W,float H)
        {
            auto* Box=WidgetTree->ConstructWidget<USizeBox>();if(W>0.f){Box->SetWidthOverride(W);}if(H>0.f){Box->SetHeightOverride(H);}
            Box->SetContent(Content);return Box;
        };

        // Top centre: the current authorized target only, as one compact lower third (P3-A, LDHUDStyle::TopCardH): seat plate,
        // name, public level and the health figure over the fixed health/shield bar (public momentum under it), then its key
        // public states, its public milestone top tiers and its Q/W/E as small tiles. It disappears with the observation (a
        // 2.5 s lost-vision snapshot aside) and never greys into history.
        {
            auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();Head->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            // The plate: a contender's seat ink and jersey number; a camp's tint block with its first character.
            TargetGlyph=Figure(TEXT(""),HudTargetPlateH*.62f,LDBroadcast::Ink);TargetGlyph->SetJustification(ETextJustify::Center);
            {FSlateFontInfo Font=LDUIFonts::Font(LDUIFonts::ERole::Title,LDBroadcastPaint::PointsOf(HudTargetPlateH*.5f));Font.SkewAmount=0.f;TargetGlyph->SetFont(Font);}
            UOverlay* Plate=Painted(TargetGlyph,[this,Whole](const LDUIPaint::FContext& P)
            {
                const FBox2D Box=Whole(P);
                if(TargetPaint.bContender){LDBroadcastPaint::SeatPlate(P,P.Layer,Box,TargetPaint.Seat);}
                else{LDBroadcastPaint::FillSlab(P,P.Layer,Box,TargetPaint.CreatureInk);}
            });
            if(UOverlaySlot* GlyphSlot=Cast<UOverlaySlot>(TargetGlyph->Slot)){GlyphSlot->SetHorizontalAlignment(HAlign_Center);GlyphSlot->SetVerticalAlignment(VAlign_Center);}
            TargetPortrait=Fixed(Plate,HudTargetPlateW,HudTargetPlateH);
            Head->AddChildToHorizontalBox(TargetPortrait)->SetVerticalAlignment(VAlign_Center);
            auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
            TargetTitle=Words(TEXT(""),LDBroadcast::TypeLabel,LDBroadcast::White,true);TargetTitle->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
            Line->AddChildToHorizontalBox(Fixed(TargetTitle,0.f,0.f))->SetVerticalAlignment(VAlign_Center);
            if(USizeBox* TitleWidth=Cast<USizeBox>(TargetTitle->GetParent())){TitleWidth->SetMaxDesiredWidth(HudTargetNameMax);}
            TargetLevelText=Figure(TEXT(""),LDBroadcast::TypeBody,LDBroadcast::Grey);
            Line->AddChildToHorizontalBox(TargetLevelText)->SetPadding(FMargin(12,2,0,0));
            if(auto* LevelSlot=Cast<UHorizontalBoxSlot>(TargetLevelText->Slot)){LevelSlot->SetVerticalAlignment(VAlign_Center);}
            TargetHealth=Figure(TEXT(""),LDBroadcast::TypeTitle,LDBroadcast::LiveRed);
            Line->AddChildToHorizontalBox(TargetHealth)->SetPadding(FMargin(18,0,0,0));
            if(auto* HealthSlot=Cast<UHorizontalBoxSlot>(TargetHealth->Slot)){HealthSlot->SetVerticalAlignment(VAlign_Center);}
            UOverlay* Bars=Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                const FBox2D Box=Whole(P);
                const double Now=FPlatformTime::Seconds();
                // The fixed fallback health and shield bar (P3-A keeps it: an overhead bar may be cut by the screen edge).
                // A new target's bar draws in from the left; after that every loss is cut at once.
                const float Draw=TargetAt>=0.?LDTween::Progress(Now-TargetAt-.06,.28,LDTween::ECurve::EaseOut):1.f;
                LDBroadcastPaint::FBar HealthBar;HealthBar.Fraction=TargetPaint.bHealth?TargetPaint.Health*Draw:0.f;HealthBar.Time=Now;
                HealthBar.CutAge=TargetHitAt>=0.?Now-TargetHitAt:-1.;
                HealthBar.Trail=TargetPaint.bHealth?TargetTrail.Advance(TargetPaint.Health,Now):-1.f;HealthBar.Fill=TargetPaint.HealthInk;
                if(Draw<1.f){HealthBar.Trail=-1.f;}
                HealthBar.Shield=TargetPaint.bHealth?FMath::Clamp(TargetPaint.Shield,0.f,FMath::Max(0.f,1.f-TargetPaint.Health))*Draw:0.f;
                HealthBar.ShieldInk=LDHUDStyle::Shield;
                const float BarH=TargetPaint.bMomentum?Box.GetSize().Y*.62f:Box.GetSize().Y;
                LDBroadcastPaint::Bar(P,P.Layer,FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+BarH)),HealthBar);
                if(TargetPaint.bMomentum)
                {
                    LDBroadcastPaint::FBar Momentum;Momentum.Fraction=TargetPaint.Momentum*Draw;Momentum.Fill=LDHUDStyle::Momentum;
                    LDBroadcastPaint::Bar(P,P.Layer+5,FBox2D(FVector2D(Box.Min.X,Box.Max.Y-Box.GetSize().Y*.26f),Box.Max),Momentum);
                }
            });
            TargetBarSpot=Fixed(Bars,HudTargetBarW,HudTargetBarH);
            Line->AddChildToHorizontalBox(TargetBarSpot)->SetPadding(FMargin(14,0,4,0));
            if(auto* BarSlot=Cast<UHorizontalBoxSlot>(TargetBarSpot->Slot)){BarSlot->SetVerticalAlignment(VAlign_Center);}
            UOverlay* Slab=Slabbed(Line,[](){return LDBroadcast::Ink.CopyWithNewOpacity(.9f);},FMargin(22,0,18,0));
            Head->AddChildToHorizontalBox(Fixed(Slab,0.f,HudTargetPlateH))->SetPadding(FMargin(-6,0,0,0));
            // Key public states only (LDHUD::KeyStatusChips): square tiles, a green or red rule naming help or harm; stacks
            // over 1 in the corner; the rest in one "+N" square.
            TargetStatusRow=WidgetTree->ConstructWidget<UWrapBox>();TargetStatusRow->SetInnerSlotPadding(FVector2D(3,3));
            TargetStatusRow->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            Head->AddChildToHorizontalBox(TargetStatusRow)->SetPadding(FMargin(8,0,0,0));
            if(auto* StatusSlot=Cast<UHorizontalBoxSlot>(TargetStatusRow->Slot)){StatusSlot->SetVerticalAlignment(VAlign_Center);}
            // SC-06: the contender's public milestone top tiers as gold pills; never its build cards or cooldowns.
            TargetMilestoneRow=WidgetTree->ConstructWidget<UHorizontalBox>();TargetMilestoneRow->SetVisibility(ESlateVisibility::Collapsed);
            for(int32 Index=0;Index<=HudTargetMilestoneMax;++Index)
            {
                UTextBlock* PillName=Words(TEXT(""),LDBroadcast::TypeSmall,LDInk::PillCream,true);
                auto* Pill=WidgetTree->ConstructWidget<UBorder>();Pill->SetBrush(HudRound(0.f,LDBroadcast::Gold,1.f));
                Pill->SetBrushColor(LDInk::PillBrown.CopyWithNewOpacity(.94f));
                Pill->SetPadding(FMargin(5,1));Pill->SetHorizontalAlignment(HAlign_Center);Pill->SetVerticalAlignment(VAlign_Center);
                Pill->SetContent(PillName);Pill->SetVisibility(ESlateVisibility::Collapsed);
                auto* PillSlot=TargetMilestoneRow->AddChildToHorizontalBox(Pill);PillSlot->SetPadding(FMargin(Index?4.f:0.f,0,0,0));
                PillSlot->SetVerticalAlignment(VAlign_Center);
                TargetMilestonePills.Add(Pill);TargetMilestoneNames.Add(PillName);
            }
            Head->AddChildToHorizontalBox(TargetMilestoneRow)->SetPadding(FMargin(8,0,0,0));
            if(auto* MilestoneSlot=Cast<UHorizontalBoxSlot>(TargetMilestoneRow->Slot)){MilestoneSlot->SetVerticalAlignment(VAlign_Center);}
            // A visible contender's Q/W/E as dark square tiles; no cooldown is ever drawn. The key and name are the tooltip.
            auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            for(int32 Index=0;Index<3;++Index)
            {
                UTextBlock* Name=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::White);Name->SetJustification(ETextJustify::Center);
                auto* Tile=WidgetTree->ConstructWidget<UBorder>();Tile->SetBrush(HudRound(0.f,LDBroadcast::Mute,1.f));Tile->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.9f));
                Tile->SetPadding(FMargin(0));Tile->SetHorizontalAlignment(HAlign_Center);Tile->SetVerticalAlignment(VAlign_Center);Tile->SetContent(Name);
                UImage* Icon=WidgetTree->ConstructWidget<UImage>();Icon->SetVisibility(ESlateVisibility::Collapsed);
                auto* Face=WidgetTree->ConstructWidget<UOverlay>();
                for(UWidget* Layer:{static_cast<UWidget*>(Tile),static_cast<UWidget*>(Icon)})
                {auto* LayerSlot=Face->AddChildToOverlay(Layer);LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);LayerSlot->SetPadding(FMargin(Layer==Icon?1.f:0.f));}
                UTextBlock* TileElementGlyph=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::Ink,true);TileElementGlyph->SetJustification(ETextJustify::Center);
                auto* TileElementBadge=WidgetTree->ConstructWidget<UBorder>();TileElementBadge->SetBrush(FSlateColorBrush(FLinearColor::White));
                TileElementBadge->SetPadding(FMargin(2,0));TileElementBadge->SetContent(TileElementGlyph);TileElementBadge->SetVisibility(ESlateVisibility::Collapsed);
                {auto* TileBadgeSlot=Face->AddChildToOverlay(TileElementBadge);TileBadgeSlot->SetHorizontalAlignment(HAlign_Left);TileBadgeSlot->SetVerticalAlignment(VAlign_Top);}
                auto* Side=Fixed(Face,HudTargetActiveSide,HudTargetActiveSide);Side->SetVisibility(ESlateVisibility::Visible);
                Row->AddChildToHorizontalBox(Side)->SetPadding(FMargin(Index?3.f:0.f,0,0,0));
                TargetActiveTiles.Add(Tile);TargetActiveNames.Add(Name);TargetActiveIcons.Add(Icon);
                TargetActiveElements.Add(TileElementBadge);TargetActiveElementGlyphs.Add(TileElementGlyph);
            }
            TargetActivesRow=Row;Head->AddChildToHorizontalBox(Row)->SetPadding(FMargin(10,0,0,0));
            if(auto* ActivesSlot=Cast<UHorizontalBoxSlot>(Row->Slot)){ActivesSlot->SetVerticalAlignment(VAlign_Center);}
            TargetCard=WidgetTree->ConstructWidget<UBorder>();TargetCard->SetBrush(FSlateNoResource());TargetCard->SetPadding(FMargin(0));
            TargetCard->SetContent(Head);TargetCard->SetVisibility(ESlateVisibility::Collapsed);
            // It keeps its hover details but is no click area: a world click or an armed skill's confirmation passes through it.
            TargetCardSlot=Place(TargetCard,FAnchors(.5f,0),FVector2D(.5f,0),FVector2D(0,HudSafeTop));
        }

        // Top-left score bug (on air): LIVE · the beat's label · its clock · the day's modifiers, then the eight-beat match bar
        // and the eight seat plates (public facts only), then the flagpole line. It takes no pointer input except the
        // modifier badges' tooltips.
        auto* CircleBox=WidgetTree->ConstructWidget<UVerticalBox>();CircleBox->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        // A DEV test room is marked on every member's screen for the whole match (#78).
        DevMarkerText=OneLine(TEXT(""),LDHUDStyle::TypeTiny,0);DevMarkerText->SetJustification(ETextJustify::Right);DevMarkerText->SetColorAndOpacity(LDBroadcast::Grey);
        DevMarkerText->SetVisibility(ESlateVisibility::Collapsed);
        {
            auto* Top=WidgetTree->ConstructWidget<UHorizontalBox>();Top->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            ScoreLabelText=Words(TEXT(""),24.f,LDAstra::Linen,true);
            UOverlay* LabelSlab=Painted(ScoreLabelText,[Whole](const LDUIPaint::FContext& P)
            {
                LDAstra::GlassPanel(P,P.Layer,Whole(P));
                P.Arc(P.Layer+1,{24,23},11,1.f,LDAstra::Hot,2.f);
                P.Line(P.Layer+2,{13,23},{35,23},LDAstra::Hot,1.5f);
                P.Line(P.Layer+2,{24,12},{24,34},LDAstra::Hot,1.5f);
            },FMargin(48,0,18,0));
            if(UOverlaySlot* LabelSlot=Cast<UOverlaySlot>(ScoreLabelText->Slot)){LabelSlot->SetVerticalAlignment(VAlign_Center);}
            Top->AddChildToHorizontalBox(Fixed(LabelSlab,0.f,HudBugRowH))->SetPadding(FMargin(-4,0,0,0));
            ScoreClockText=Figure(TEXT(""),LDBroadcast::TypeTitle,LDAstra::Linen);ScoreClockText->SetJustification(ETextJustify::Center);
            UOverlay* ClockSlab=Painted(ScoreClockText,[this,Whole](const LDUIPaint::FContext& P)
            {
                const FBox2D Box=Whole(P);
                LDAstra::GlassPanel(P,P.Layer,Box,ShownBug.bUrgent?.8f:0.f);
                // 07 (bold): the last ten seconds flip on the slab itself (the text block steps aside meanwhile); the last three
                // beat white with a double red burst and a white flash, and the zero closes with a sheen. Paused clocks never flip.
                const double Now=FPlatformTime::Seconds();
                const int32 Left=ShownBug.bPaused?-1:LDHudBeats::SecondsOf(ShownBug.Clock);
                if(Left<0||Left>LDHudBeats::FlipFrom){ClockFlip.Reset();ClockFlipLeft=-1;return;}
                ClockFlip.Show(ShownBug.Clock,Now);ClockFlipLeft=Left;
                const double Age=ClockFlip.At>=0.?Now-ClockFlip.At:-1.;
                LDHudBeats::PaintFlip(P,P.Layer+4,Box,ClockFlip,ScoreClockText->GetFont(),Left<=LDHudBeats::BeatFrom?LDBroadcast::White:LDAstra::Bad,Now);
                if(Left<=LDHudBeats::BeatFrom&&Age>=0.)
                {
                    if(Age<LDHudBeats::ClockFlashSeconds)
                    {LDBroadcastPaint::Block(P,P.Layer+7,Box,LDBroadcast::White.CopyWithNewOpacity(.5f*(1.f-float(Age/LDHudBeats::ClockFlashSeconds))));}
                    LDFx::Burst(P,P.Layer+7,Box,LDBroadcast::LiveRed,Age,1.35f,.36,3.f);
                    LDFx::Burst(P,P.Layer+7,Box,LDBroadcast::LiveRed,Age-.12,1.2f,.32,2.f);
                    if(Left==0){LDFx::Sheen(P,P.Layer+8,Box,Age,LDInk::Light(.8f),.4,true);}
                }
            },FMargin(8,0));
            ScoreClockSlab=ClockSlab;
            if(UOverlaySlot* ClockSlot=Cast<UOverlaySlot>(ScoreClockText->Slot)){ClockSlot->SetVerticalAlignment(VAlign_Center);ClockSlot->SetHorizontalAlignment(HAlign_Center);}
            Top->AddChildToHorizontalBox(Fixed(ClockSlab,HudBugClockW,HudBugRowH))->SetPadding(FMargin(-4,0,0,0));
            // APP_SPEC §2.1: the segment's hotspot as one gold slab beside the clock: its full name, then the countdown to its
            // next trigger for a periodic one; the rule is the tooltip.
            {
                auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
                // The hotspot's icon before its full name (collapsed while its texture is missing: the name alone then).
                DailyBadgeIcon=WidgetTree->ConstructWidget<UImage>();DailyBadgeIcon->SetVisibility(ESlateVisibility::Collapsed);
                // A square 30 px box: the icon's 128 px brush never widens the slab row (it squashed to a 128 x 30 strip).
                auto* BadgeIconAt=Row->AddChildToHorizontalBox(Fixed(DailyBadgeIcon,30.f,30.f));BadgeIconAt->SetVerticalAlignment(VAlign_Center);BadgeIconAt->SetPadding(FMargin(0,0,8,0));
                DailyBadgeGlyph=Words(TEXT(""),22.f,LDAstra::Linen,true);
                Row->AddChildToHorizontalBox(DailyBadgeGlyph)->SetVerticalAlignment(VAlign_Center);
                DailyBadgeClock=Figure(TEXT(""),24.f,LDAstra::Gold);DailyBadgeClock->SetVisibility(ESlateVisibility::Collapsed);
                auto* ClockAt=Row->AddChildToHorizontalBox(DailyBadgeClock);ClockAt->SetVerticalAlignment(VAlign_Center);ClockAt->SetPadding(FMargin(8,0,0,0));
                UOverlay* Slab=Painted(Row,[Whole](const LDUIPaint::FContext& P)
                {LDAstra::GlassPanel(P,P.Layer,Whole(P));},FMargin(14,0));
                if(UOverlaySlot* RowSlot=Cast<UOverlaySlot>(Row->Slot)){RowSlot->SetVerticalAlignment(VAlign_Center);RowSlot->SetHorizontalAlignment(HAlign_Center);}
                DailyBadge=Fixed(Slab,0.f,HudBugRowH);DailyBadge->SetVisibility(ESlateVisibility::Collapsed);
                Top->AddChildToHorizontalBox(DailyBadge)->SetPadding(FMargin(12,0,0,0));
            }
            {
                // 终局狂潮: the final's second hotspot, a second slab of the same make right after the first (its icon in the
                // same square 30 px box, then its full name; a live-red rim tells it joined late); the rule is the tooltip.
                auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();Row->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
                SecondaryDailyBadgeIcon=WidgetTree->ConstructWidget<UImage>();SecondaryDailyBadgeIcon->SetVisibility(ESlateVisibility::Collapsed);
                auto* IconAt=Row->AddChildToHorizontalBox(Fixed(SecondaryDailyBadgeIcon,30.f,30.f));IconAt->SetVerticalAlignment(VAlign_Center);IconAt->SetPadding(FMargin(0,0,8,0));
                SecondaryDailyBadgeGlyph=Words(TEXT(""),22.f,LDAstra::Linen,true);
                Row->AddChildToHorizontalBox(SecondaryDailyBadgeGlyph)->SetVerticalAlignment(VAlign_Center);
                UOverlay* Slab=Painted(Row,[Whole](const LDUIPaint::FContext& P)
                {
                    const FBox2D Box=Whole(P);
                    LDAstra::GlassPanel(P,P.Layer,Box);
                    LDBroadcastPaint::Frame(P,P.Layer+1,Box,LDBroadcast::LiveRed,2.f);
                },FMargin(14,0));
                if(UOverlaySlot* RowSlot=Cast<UOverlaySlot>(Row->Slot)){RowSlot->SetVerticalAlignment(VAlign_Center);RowSlot->SetHorizontalAlignment(HAlign_Center);}
                SecondaryDailyBadge=Fixed(Slab,0.f,HudBugRowH);SecondaryDailyBadge->SetVisibility(ESlateVisibility::Collapsed);
                Top->AddChildToHorizontalBox(SecondaryDailyBadge)->SetPadding(FMargin(8,0,0,0));
            }
            {
                // The build page over an open vote leaves only this: "投票 0:17" on a gold slab beside the clock.
                DailyVoteChipText=Words(TEXT(""),24.f,LDBroadcast::Ink,true);
                UOverlay* ChipSlab=Slabbed(DailyVoteChipText,[](){return LDBroadcast::Gold;},FMargin(14,0,14,0));
                if(UOverlaySlot* ChipAt=Cast<UOverlaySlot>(DailyVoteChipText->Slot)){ChipAt->SetVerticalAlignment(VAlign_Center);ChipAt->SetHorizontalAlignment(HAlign_Center);}
                auto* Revote=LDWidgets::Button(WidgetTree,TEXT(""),[this](){ToggleWorkshop();},true,TEXT("HUDRevote"));
                Revote->SetContent(Fixed(ChipSlab,0.f,HudBugRowH));
                DailyVoteChip=Revote;DailyVoteChip->SetVisibility(ESlateVisibility::Collapsed);
                Top->AddChildToHorizontalBox(DailyVoteChip)->SetPadding(FMargin(-4,0,0,0));
            }
            CircleBox->AddChildToVerticalBox(Top);
            // The eight beats: past white, now orange (a rest beat is narrower than a field beat), ahead dim.
            ScoreBeatSpot=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                if(!ShownBug.bKnown){return;}
                const FBox2D Box=Whole(P);
                const float Gap=4.f,Unit=(float(Box.GetSize().X)-Gap*(LDHUD::ScoreBugBeats-1))/(4.f*1.f+4.f*1.6f);
                float X=float(Box.Min.X);
                for(int32 Beat=0;Beat<LDHUD::ScoreBugBeats;++Beat)
                {
                    const bool bRestBeat=Beat%2==0&&Beat<LDHUD::ScoreBugBeats-1;
                    const float W=Unit*(bRestBeat?1.f:1.6f);
                    const FLinearColor Ink=Beat<ShownBug.Beat?LDBroadcast::White:Beat==ShownBug.Beat?LDBroadcast::Orange:LDBroadcast::White.CopyWithNewOpacity(.25f);
                    LDBroadcastPaint::FillSlab(P,P.Layer,FBox2D(FVector2D(X,Box.Min.Y),FVector2D(X+W,Box.Max.Y)),Ink);
                    X+=W+Gap;
                }
                // 07: the last three seconds flash the beats red on their beat; 05: a vote's badge landing flashes them gold.
                const double Now=FPlatformTime::Seconds();
                if(ClockFlipLeft>=0&&ClockFlipLeft<=LDHudBeats::BeatFrom&&ClockFlip.At>=0.&&Now-ClockFlip.At<.3)
                {LDBroadcastPaint::Block(P,P.Layer+1,Box,LDBroadcast::LiveRed.CopyWithNewOpacity(.85f*(1.f-float((Now-ClockFlip.At)/.3))));}
                if(DailyLandAt>=0.&&Now-DailyLandAt<.36)
                {LDBroadcastPaint::Block(P,P.Layer+1,Box,LDBroadcast::Gold.CopyWithNewOpacity(.9f*(1.f-float((Now-DailyLandAt)/.36))));}
            }),HudBugWidth,HudBugBeatH);
            CircleBox->AddChildToVerticalBox(ScoreBeatSpot)->SetPadding(FMargin(4,6,0,0));
            // The seats: a plate each with the seat's avatar in its ink; the own seat underlined orange, the graffiti owner
            // crowned gold, the 上热搜 leader marked live red, a fresh public KO struck through.
            ScorePlateSpot=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                const FBox2D Box=Whole(P);
                const double Now=FPlatformTime::Seconds();
                const int32 Count=FMath::Max(1,ShownPlates.Num());
                const float W=FMath::Min(HudBugPlateW,(float(Box.GetSize().X)-(Count-1)*HudBugPlateGap)/Count);
                const float H=HudBugPlateFace,Step=W+HudBugPlateGap;
                // 01: in the final field the seats stand in order of delivered emblems (LDHudBeats::FScoreRace) with their count
                // on a tag under each plate; outside it they keep seat order and carry no tag.
                const auto PlaceOf=[this](int32 Index,int32 Seat,double At)
                {return bScoreTags&&ScoreRace.Rows.Contains(Seat)?ScoreRace.PlaceOf(Seat,At):float(Index);};
                const auto PlateAt=[&](int32 Index,int32 Seat,double At)
                {
                    const float X=float(Box.Min.X)+PlaceOf(Index,Seat,At)*Step;
                    const float Y=float(Box.Min.Y)+(bScoreTags?ScoreRace.LiftOf(Seat,At):0.f);
                    return FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+H));
                };
                const auto IndexOf=[this](int32 Seat){return ShownPlates.IndexOfByPredicate([Seat](const LDHUD::FSeatPlateView& Plate){return Plate.Seat==Seat;});};
                // 02: the gold holder mark leaves the old carrier's plate (or the ground) and lands on the new one's.
                const double HandAge=EmblemWatch.At>=0.?Now-EmblemWatch.At:-1.;
                const bool bHanding=HandAge>=0.&&HandAge<LDHudBeats::HandoffSeconds;
                const double LandAge=HandAge-(LDHudBeats::HandoffFlightAt+LDHudBeats::HandoffFlightSeconds);
                const auto MarkOf=[](const FBox2D& Plate){return FVector2D(Plate.Max.X-3.,Plate.Min.Y+1.);};
                for(int32 Pass=0;Pass<2;++Pass)
                {
                    for(int32 Index=0;Index<ShownPlates.Num();++Index)
                    {
                        const LDHUD::FSeatPlateView& Seat=ShownPlates[Index];
                        const LDHudBeats::FScoreRace::FRow* Row=bScoreTags?ScoreRace.Rows.Find(Seat.Seat):nullptr;
                        const bool bMoving=Row&&Row->MovedAt>=0.&&Now-Row->MovedAt<LDHudBeats::SwapDelay+LDHudBeats::SwapSeconds+.2;
                        // The seats on the move go over the others.
                        if(bMoving!=(Pass==1)){continue;}
                        // 06: after the bumper each plate waits for its own flight to land here.
                        float Scale=1.f;
                        double EntryAge=-1.;
                        if(EntranceAt>=0.)
                        {
                            EntryAge=Now-(EntranceAt+.04*double(Index)+.52);
                            if(EntryAge<0.){continue;}
                            if(EntryAge<.22){Scale=1.f+.18f*float(FMath::Sin(UE_DOUBLE_PI*EntryAge/.22));}
                        }
                        const double ScoreAge=Row&&Row->ScoreAt>=0.?Now-Row->ScoreAt:-1.;
                        Scale*=LDHudFx::Settle(ScoreAge,LDHudBeats::ScoreSettleFrom,LDHudBeats::ScoreSettleSeconds);
                        const FBox2D Base=PlateAt(Index,Seat.Seat,Now);
                        const float TagTop=float(Base.Max.Y)+7.f,TagH=bScoreTags?HudBugTagH:0.f;
                        const FVector2D Pivot(Base.GetCenter().X,(Base.Min.Y+double(TagTop+TagH))*.5);
                        const auto Swell=[Pivot,Scale](const FBox2D& In){return FBox2D(Pivot+(In.Min-Pivot)*double(Scale),Pivot+(In.Max-Pivot)*double(Scale));};
                        // The riser leaves three seat-ink afterimages behind it.
                        if(bMoving&&Row->bRose)
                        {
                            for(int32 Ghost=3;Ghost>=1;--Ghost)
                            {
                                const FBox2D Was=PlateAt(Index,Seat.Seat,Now-.028*Ghost);
                                LDBroadcastPaint::FillSlab(P,P.Layer,Was,LDBroadcast::SeatInk(uint8(Seat.Seat)).CopyWithNewOpacity(.16f*float(4-Ghost)/3.f));
                            }
                        }
                        const FBox2D Plate=Swell(Base);
                        const bool bDown=!Seat.RespawnSeconds.IsEmpty();
                        const float Dim=bScoreTags?ScoreRace.DimOf(Seat.Seat,Now):1.f;
                        const LDUIPaint::FContext Faded=P.WithOpacity((Seat.bRecentKO||bDown?.45f:1.f)*Dim);
                        const int32 L=P.Layer+(Pass?6:0);
                        LDBroadcastPaint::SeatPlate(Faded,L,Plate,Seat.Seat);
                        if(bDown)
                        {
                            // A downed seat counts its public respawn seconds down over its darkened plate (PO 2026-12-12).
                            LDBroadcastPaint::Block(P,L+3,Plate,LDBroadcast::Ink.CopyWithNewOpacity(.55f));
                            LDBroadcastPaint::Text(P,L+4,Seat.RespawnSeconds,LDBroadcastPaint::FigureFont(H*.8f),Plate.GetCenter(),LDBroadcast::White,FVector2D(.5,.5));
                        }
                        else if(Seat.bRecentKO){LDBroadcastPaint::Rule(P,L+3,FVector2D(Plate.Min.X+3.f,Plate.Max.Y-3.f),FVector2D(Plate.Max.X-3.f,Plate.Min.Y+3.f),LDBroadcast::LiveRed,3.f);}
                        if(Seat.bSelf){LDBroadcastPaint::FillSlab(Faded,L+2,FBox2D(FVector2D(Plate.Min.X,Plate.Max.Y+2.f),FVector2D(Plate.Max.X,Plate.Max.Y+5.f)),LDBroadcast::Orange);}
                        // The holder mark waits for the flying one to land.
                        const bool bMarkFlying=bHanding&&LandAge<0.&&Seat.Seat==HandoffToSeat;
                        if(Seat.bCarrier&&!bMarkFlying){LDBroadcastPaint::Block(P,L+2,FBox2D(FVector2D(Plate.Max.X-7.f,Plate.Min.Y-3.f),FVector2D(Plate.Max.X+1.f,Plate.Min.Y+5.f)),LDBroadcast::Gold);}
                        if(Seat.bLeader){LDBroadcastPaint::Block(P,L+2,FBox2D(FVector2D(Plate.Min.X-1.f,Plate.Min.Y-3.f),FVector2D(Plate.Min.X+7.f,Plate.Min.Y+5.f)),LDBroadcast::LiveRed);}
                        if(EntryAge>=0.){LDFx::Burst(P,L+5,Plate,LDBroadcast::SeatInk(uint8(Seat.Seat)),EntryAge,1.55f,.38,2.5f);}
                        if(!bScoreTags){continue;}
                        // The tag: its count on ink, the leader's on gold (cut away from the old leader, laid over the new one).
                        const FBox2D Tag=Swell(FBox2D(FVector2D(Base.Min.X,TagTop),FVector2D(Base.Max.X,TagTop+TagH)));
                        LDBroadcastPaint::FillSlab(Faded,L+1,Tag,LDBroadcast::Ink.CopyWithNewOpacity(.86f));
                        const double LeadAge=ScoreRace.LeaderAt>=0.?Now-ScoreRace.LeaderAt:-1.;
                        float Gold=0.f;
                        bool bCutting=false;
                        if(Seat.Seat==ScoreRace.Leader){Gold=LeadAge<0.?1.f:LDTween::Progress(LeadAge-LDHudBeats::GoldInAt,LDHudBeats::GoldInSeconds,LDTween::ECurve::EaseOut);}
                        else if(Seat.Seat==ScoreRace.OldLeader&&LeadAge>=0.)
                        {
                            Gold=1.f-LDTween::Progress(LeadAge-LDHudBeats::GoldCutAt,LDHudBeats::GoldCutSeconds,LDTween::ECurve::EaseOut);
                            bCutting=Gold>0.f&&Gold<1.f;
                        }
                        if(Gold>=1.f){LDBroadcastPaint::FillSlab(Faded,L+2,Tag,LDBroadcast::Gold);}
                        else if(Gold>0.f)
                        {
                            LDHudBeats::FClip Clip(P,FBox2D(Tag.Min,FVector2D(FMath::Lerp(Tag.Min.X,Tag.Max.X,double(Gold)),Tag.Max.Y)));
                            LDBroadcastPaint::FillSlab(Faded,L+2,Tag,LDBroadcast::Gold);
                        }
                        if(bCutting)
                        {
                            const double CutX=FMath::Lerp(Tag.Min.X,Tag.Max.X,double(Gold));
                            LDBroadcastPaint::Block(P,L+3,FBox2D(FVector2D(CutX-1.,Tag.Min.Y),FVector2D(CutX+2.,Tag.Max.Y)),LDBroadcast::White);
                        }
                        const FSlateFontInfo TagFont=LDBroadcastPaint::FigureFont(HudBugTagH);
                        const FLinearColor DigitInk=Row&&Row->Score<=0?LDBroadcast::Mute:Gold>.5f?LDBroadcast::Ink:LDBroadcast::White;
                        const FString Figure=FString::FromInt(Row?Row->Score:0);
                        if(ScoreAge>=0.&&ScoreAge<LDHudBeats::ScoreRollSeconds&&!Row->Was.IsEmpty())
                        {
                            // The old count leaves upward, the new one comes up from under the tag past its place and settles,
                            // white at first.
                            LDHudBeats::FClip Clip(P,Tag);
                            const float Out=LDTween::Progress(ScoreAge,LDHudBeats::ScoreRollSeconds,LDTween::ECurve::EaseOut);
                            const float In=LDHudFx::Arrive(ScoreAge,LDHudBeats::ScoreRollSeconds);
                            LDBroadcastPaint::Text(Faded.WithOpacity(1.f-Out),L+4,Row->Was,TagFont,Tag.GetCenter()-FVector2D(0.,double(TagH*Out)),DigitInk,FVector2D(.5,.5));
                            LDBroadcastPaint::Text(Faded,L+4,Figure,TagFont,Tag.GetCenter()+FVector2D(0.,double(TagH*(1.f-In))),LDBroadcast::White,FVector2D(.5,.5));
                        }
                        else{LDBroadcastPaint::Text(Faded,L+4,Figure,TagFont,Tag.GetCenter(),ScoreAge>=0.&&ScoreAge<.42?LDBroadcast::White:DigitInk,FVector2D(.5,.5));}
                        const FBox2D Group(Plate.Min,Tag.Max);
                        if(ScoreAge>=0.){LDFx::Burst(P,L+5,Group,LDBroadcast::SeatInk(uint8(Seat.Seat)),ScoreAge,1.5f,.42,2.5f);}
                        // The new leader: two gold sweeps over plate and tag and gold brackets that let go.
                        if(Seat.Seat==ScoreRace.Leader&&LeadAge>=0.)
                        {
                            const double Swept=LeadAge-LDHudBeats::GoldInAt-LDHudBeats::GoldInSeconds;
                            LDFx::Sheen(P,L+5,Plate,Swept,LDBroadcast::Gold.CopyWithNewOpacity(.9f),.34,true);
                            LDFx::Sheen(P,L+5,Tag,Swept-LDHudBeats::GoldSheenGap,LDInk::Light(.8f),.34,true);
                            if(Swept>=0.&&Swept<LDHudBeats::GoldBracketsSeconds)
                            {LDFx::Brackets(P,L+5,Group,3.f,LDBroadcast::Gold.CopyWithNewOpacity(1.f-float(Swept/LDHudBeats::GoldBracketsSeconds)),7.f,2.f);}
                        }
                    }
                }
                // The flying holder mark: an arc with eight points of afterglow; a drop turns over and falls under its plate.
                if(bHanding)
                {
                    const int32 FromIndex=IndexOf(HandoffFromSeat),ToIndex=IndexOf(HandoffToSeat);
                    const bool bDrop=EmblemWatch.Change==LDHudBeats::EEmblemChange::Drop;
                    if((FromIndex!=INDEX_NONE||ToIndex!=INDEX_NONE)&&(!bDrop||FromIndex!=INDEX_NONE))
                    {
                        const FVector2D To=ToIndex!=INDEX_NONE?MarkOf(PlateAt(ToIndex,HandoffToSeat,Now)):MarkOf(PlateAt(FromIndex,HandoffFromSeat,Now))+FVector2D(0.,LDHudBeats::HandoffFallPx);
                        const FVector2D From=FromIndex!=INDEX_NONE?MarkOf(PlateAt(FromIndex,HandoffFromSeat,Now)):To+FVector2D(0.,30.);
                        const auto MarkAt=[&](double Age,FVector2D& Out)
                        {
                            const double Fly=Age-LDHudBeats::HandoffFlightAt;
                            if(Fly<0.||Fly>=LDHudBeats::HandoffFlightSeconds){return false;}
                            const float T=float(Fly/LDHudBeats::HandoffFlightSeconds);
                            Out=bDrop?From+FVector2D(0.,double(LDHudBeats::HandoffFallPx*T*T)):LDFx::Flight(From,To,LDTween::Ease(LDTween::ECurve::EaseOut,T),LDHudBeats::HandoffLift);
                            return true;
                        };
                        FVector2D At;
                        if(MarkAt(HandAge,At))
                        {
                            for(int32 Glow=8;Glow>=1;--Glow)
                            {
                                FVector2D Trail;
                                if(MarkAt(HandAge-.02*Glow,Trail)){LDFx::Orb(P,P.Layer+12,Trail,LDBroadcast::Gold.CopyWithNewOpacity(.5f*(1.f-Glow/9.f)),3.f*(1.f-Glow/10.f));}
                            }
                            // A drop turns over as it falls.
                            const double Turn=bDrop?FMath::Abs(FMath::Cos(HandAge*18.)):1.;
                            LDBroadcastPaint::Block(P,P.Layer+13,FBox2D(At-FVector2D(4.*Turn,4.),At+FVector2D(4.*Turn,4.)),LDBroadcast::Gold);
                        }
                        if(LandAge>=0.)
                        {
                            if(bDrop)
                            {
                                LDHudFx::Shards(P,P.Layer+12,To,LDBroadcast::Gold,LandAge,.36);
                                LDFx::Burst(P,P.Layer+12,FBox2D(To-FVector2D(8.,8.),To+FVector2D(8.,8.)),LDBroadcast::Gold,LandAge,2.6f,.4,2.5f,true);
                            }
                            else if(ToIndex!=INDEX_NONE)
                            {
                                const FBox2D Landed=PlateAt(ToIndex,HandoffToSeat,Now);
                                LDFx::Burst(P,P.Layer+12,Landed,LDBroadcast::Gold,LandAge,1.6f,.4,3.f);
                                LDFx::Burst(P,P.Layer+12,Landed,LDBroadcast::SeatInk(uint8(HandoffToSeat)),LandAge-.06,1.35f,.34,2.f);
                                LDHudFx::Shards(P,P.Layer+12,To,LDBroadcast::Gold,LandAge,.3);
                            }
                        }
                    }
                }
            }),HudBugWidth,HudBugPlateH);
            ScorePlateSpot->SetVisibility(ESlateVisibility::Visible);
            CircleBox->AddChildToVerticalBox(ScorePlateSpot)->SetPadding(FMargin(4,6,0,0));
        }
        // #198: the rest step or the final field's closure under the bug, with its detail line.
        TimelineText=Words(TEXT(""),LDBroadcast::TypeBody,LDBroadcast::White,true);
        TimelineText->SetVisibility(ESlateVisibility::Collapsed);
        CircleBox->AddChildToVerticalBox(TimelineText)->SetPadding(FMargin(6,8,0,0));
        // The detail is information, not an action: grey, one line, shrunk to the bug's width rather than wrapped.
        TimelineDetailText=Words(TEXT(""),LDBroadcast::TypeBody,LDBroadcast::White);TimelineDetailText->SetAutoWrapText(false);
        TimelineDetailText->SetVisibility(ESlateVisibility::Collapsed);
        {
            UScaleBox* DetailFit=LDWidgets::Fit(WidgetTree,TimelineDetailText);
            if(auto* FitSlot=Cast<UScaleBoxSlot>(DetailFit->GetContentSlot())){FitSlot->SetHorizontalAlignment(HAlign_Left);}
            auto* DetailWidth=WidgetTree->ConstructWidget<USizeBox>();DetailWidth->SetWidthOverride(HudBugWidth+60.f);DetailWidth->SetContent(DetailFit);
            DetailWidth->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            CircleBox->AddChildToVerticalBox(DetailWidth)->SetPadding(FMargin(6,2,0,0));
        }
        {
            // The flagpole: its state over a gold progress bar, then the graffiti owner and the guard state.
            PhaseText=Words(TEXT(""),LDBroadcast::TypeBody,LDBroadcast::White,true);
            CircleBox->AddChildToVerticalBox(PhaseText)->SetPadding(FMargin(6,8,0,0));
            CircleSpot=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                LDBroadcastPaint::FBar Bar;Bar.Fraction=CircleFraction;Bar.Fill=LDBroadcast::Gold;Bar.Track=LDBroadcast::Ink.CopyWithNewOpacity(.75f);
                LDBroadcastPaint::Bar(P,P.Layer,Whole(P),Bar);
            }),HudBugWidth,6.f);
            CircleBox->AddChildToVerticalBox(CircleSpot)->SetPadding(FMargin(6,4,0,0));
            // Who holds the flag, then the aside under it: each on its own line across the bug's width (side by side
            // the two ran into each other), cut with an ellipsis at the width.
            auto* Foot=WidgetTree->ConstructWidget<UVerticalBox>();
            PhaseOwnerText=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::Grey);PhaseOwnerText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
            PhaseAsideText=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::Grey);PhaseAsideText->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
            for(UTextBlock* Line:{PhaseOwnerText.Get(),PhaseAsideText.Get()}){Line->SetClipping(EWidgetClipping::ClipToBounds);Foot->AddChildToVerticalBox(Line)->SetHorizontalAlignment(HAlign_Fill);}
            Foot->SetVisibility(ESlateVisibility::Collapsed);PhaseFootRow=Foot;
            CircleBox->AddChildToVerticalBox(Fixed(Foot,HudBugWidth,0.f))->SetPadding(FMargin(6,4,0,0));
        }
        PhaseBanner=WidgetTree->ConstructWidget<UBorder>();PhaseBanner->SetBrush(FSlateNoResource());PhaseBanner->SetPadding(FMargin(0));PhaseBanner->SetContent(CircleBox);
        SideSlots.Reset();SideRest.Reset();SafeInset=0.f;
        const auto OnSide=[this](UCanvasPanelSlot* Side){SideSlots.Add(Side);SideRest.Add(float(Side->GetPosition().X));};
        // Over the held board's blur, so the clock stays readable while it is up.
        auto* PhaseSide=Place(PhaseBanner,FAnchors(0,0),FVector2D(0,0),FVector2D(HudSafeSide,HudSafeTop));
        PhaseSide->SetZOrder(1);OnSide(PhaseSide);
        {
            // The rest actions sit in their own hit panel right under the click-through banner, shown only in a rest (the
            // ready button); the stack grows downward from the top edge, so a taller banner never covers it.
            auto* RestLine=WidgetTree->ConstructWidget<UHorizontalBox>();
            RestReadyButton=LDWidgets::Button(WidgetTree,TEXT("准备完毕"),[this](){SubmitRestReady();},true,TEXT("HUDRestReady"));
            // On air: a parallelogram block. 准备完毕 is the orange actionable block (a panel with a white rule once ready, when
            // it cancels). The button keeps a flat transparent brush of its own, so no rounded face is painted under the slab.
            for(ULDCommandButton* Action:{RestReadyButton.Get()})
            {
                UTextBlock* Caption=Cast<UTextBlock>(Action->GetContent());
                if(!Caption){continue;}
                Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,LDBroadcastPaint::PointsOf(LDBroadcast::TypeLabel)));
                auto Style=Action->GetStyle();
                Style.Normal=FSlateColorBrush(FLinearColor::Transparent);Style.Hovered=Style.Normal;Style.Pressed=Style.Normal;Style.Disabled=Style.Normal;
                Style.NormalPadding=FMargin(0);Style.PressedPadding=FMargin(0);Action->SetStyle(Style);
                const bool bReady=Action==RestReadyButton;
                if(bReady){RestReadyCaption=Caption;}
                Caption->RemoveFromParent();
                TWeakObjectPtr<ULDCommandButton> Weak(Action);
                Action->SetContent(Painted(Caption,[this,Weak,bReady,Whole](const LDUIPaint::FContext& P)
                {
                    const FBox2D Box=Whole(P);
                    const bool bHot=Weak.IsValid()&&Weak->IsHovered()&&Weak->GetIsEnabled();
                    const bool bOrange=bReady&&bRestReadyPrimary;
                    if(!bOrange){LDBroadcastPaint::FillSlab(P,P.Layer,Box,LDBroadcast::White);}
                    const FBox2D Inner(Box.Min+FVector2D(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth),Box.Max-FVector2D(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth));
                    const FLinearColor Fill=bOrange?(bHot?LDBroadcast::Gold:LDBroadcast::Orange):(bHot?LDBroadcast::Raised:LDBroadcast::Panel);
                    LDBroadcastPaint::FillSlab(P,P.Layer+1,bOrange?Box:Inner,Weak.IsValid()&&!Weak->GetIsEnabled()?Fill.CopyWithNewOpacity(.5f):Fill);
                    if(bReady)
                    {
                        // On its way to the server light keeps crossing it; accepted, it flares once.
                        const double Now=FPlatformTime::Seconds();
                        if(bRestReadyInFlight){LDFx::Band(P,P.Layer+2,Box,float(FMath::Fmod(Now,.8)/.8)*1.4f-.2f,70.f,LDBroadcast::White.CopyWithNewOpacity(.6f));}
                        LDFx::Sheen(P,P.Layer+2,Box,RestReadyAt>=0.?Now-RestReadyAt:-1.,LDBroadcast::White.CopyWithNewOpacity(.85f),.4,true);
                        LDFx::Burst(P,P.Layer+2,Box,LDBroadcast::White,RestReadyAt>=0.?Now-RestReadyAt:-1.,1.16f,.45,3.f);
                    }
                },FMargin(30,10,30,10)));
                Caption->SetColorAndOpacity(bReady?LDBroadcast::Ink:LDBroadcast::White);
            }
            RestLine->AddChildToHorizontalBox(RestReadyButton);
            RestAnswerText=OneLine(TEXT(""),LDHUDStyle::TypeSmall,420);RestAnswerText->SetColorAndOpacity(LDBroadcast::Grey);RestAnswerText->SetVisibility(ESlateVisibility::Collapsed);
            auto* ResultSlot=RestLine->AddChildToHorizontalBox(RestAnswerText);ResultSlot->SetVerticalAlignment(VAlign_Center);ResultSlot->SetPadding(FMargin(10,0,0,0));
            // On air the rest actions stand bare under the target card, without a rounded panel behind them.
            RestActionsPanel=Panel(RestLine,true);RestActionsPanel->SetBrush(FSlateNoResource());RestActionsPanel->SetVisibility(ESlateVisibility::Collapsed);
            auto* TopCentre=WidgetTree->ConstructWidget<UVerticalBox>();TopCentre->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            auto* RestSlot=TopCentre->AddChildToVerticalBox(RestActionsPanel);RestSlot->SetHorizontalAlignment(HAlign_Center);RestSlot->SetPadding(FMargin(0,6,0,0));
            {
                // APP_SPEC §2.1 (mock b2): the closed vote's winner under the ready button until the field starts: a gold rule,
                // the glyph tile, the segment it rules, its name and rule, then its voters over the tally.
                constexpr float StripW=680.f,StripH=124.f,TileW=96.f;
                DailyResultStrip=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
                {
                    const FDailyStrip& S=DailyResultShown;
                    if(S.Modifier==ELDDailyModifier::None){return;}
                    const FBox2D Box=Whole(P);
                    DailyStripPaintedBottom=P.Geometry.LocalToAbsolute(Box.Max);DailyStripPaintedFrame=GFrameCounter;
                    DailyStripPaintedBox=FBox2D(FVector2D(P.Geometry.LocalToAbsolute(Box.Min)),FVector2D(P.Geometry.LocalToAbsolute(Box.Max)));
                    LDBroadcastPaint::Block(P,P.Layer,Box,LDBroadcast::Ink.CopyWithNewOpacity(.93f));
                    LDBroadcastPaint::Block(P,P.Layer+1,FBox2D(Box.Min,FVector2D(Box.Min.X+6.,Box.Max.Y)),LDBroadcast::Gold);
                    HudHotTile(P,P.Layer+1,FBox2D(FVector2D(Box.Min.X+6.,Box.Min.Y),FVector2D(Box.Min.X+6.+TileW,Box.Max.Y)),S.Modifier,62.f);
                    // The voters and the tally on the right, the words between.
                    const FSlateFontInfo TallyFont=LDBroadcastPaint::FigureFont(22.f);
                    const double Side=30.,Gap=4.;
                    const double VotersW=S.Seats.IsEmpty()?0.:S.Seats.Num()*(Side+Gap)-Gap;
                    const double RightW=FMath::Max(VotersW,LDBroadcastPaint::Measure(S.Tally,TallyFont).X);
                    const double Right=Box.Max.X-14.;
                    if(!S.Seats.IsEmpty()){HudVoterRow(P,P.Layer+1,S.Seats,Right-VotersW,Box.GetCenter().Y-14.,Side,Gap);}
                    LDBroadcastPaint::Text(P,P.Layer+1,S.Tally,TallyFont,FVector2D(Right,Box.GetCenter().Y+20.),LDBroadcast::Grey,FVector2D(1.,.5));
                    const double Left=Box.Min.X+6.+TileW+18.,TextW=Right-RightW-14.-Left;
                    LDBroadcastPaint::Text(P,P.Layer+1,S.Head,LDBroadcastPaint::LabelFont(17.f,true),FVector2D(Left,Box.Min.Y+10.),LDBroadcast::Grey);
                    LDBroadcastPaint::Text(P,P.Layer+1,LDTerms::DailyName(S.Modifier),LDBroadcastPaint::LabelFont(34.f,true),FVector2D(Left,Box.Min.Y+30.),LDBroadcast::White);
                    const FSlateFontInfo LineFont=LDBroadcastPaint::LabelFont(19.f,false);
                    double Y=Box.Min.Y+74.;
                    for(const FString& Line:HudWrap(S.Line,LineFont,TextW,2)){LDBroadcastPaint::Text(P,P.Layer+1,Line,LineFont,FVector2D(Left,Y),LDInk::RuleGrey);Y+=24.;}
                }),StripW,StripH);
                DailyResultStrip->SetVisibility(ESlateVisibility::Collapsed);
                auto* StripSlot=TopCentre->AddChildToVerticalBox(DailyResultStrip);StripSlot->SetHorizontalAlignment(HAlign_Center);StripSlot->SetPadding(FMargin(0,10,0,0));
            }
            {
                // The open arena's own line while the own foot stands in its circle (LDHUD::ArenaLine).
                ArenaLineText=OneLine(TEXT(""),LDHUDStyle::TypeSmall,0);ArenaLineText->SetColorAndOpacity(LDBroadcast::White);
                ArenaLinePanel=Panel(ArenaLineText,false);ArenaLinePanel->SetVisibility(ESlateVisibility::Collapsed);
                auto* ArenaSlot=TopCentre->AddChildToVerticalBox(ArenaLinePanel);ArenaSlot->SetHorizontalAlignment(HAlign_Center);ArenaSlot->SetPadding(FMargin(0,6,0,0));
            }
            UndoButton=LDWidgets::Button(WidgetTree,TEXT("← 撤回"),[this](){if(ChoicesPanel){ChoicesPanel->UndoLast();}},true,TEXT("HUDUndo"));
            UndoPanel=Panel(UndoButton,true);UndoPanel->SetVisibility(ESlateVisibility::Collapsed);
            auto* UndoSlot=TopCentre->AddChildToVerticalBox(UndoPanel);UndoSlot->SetHorizontalAlignment(HAlign_Center);UndoSlot->SetPadding(FMargin(0,6,0,0));
            // Under the target card: the rest actions and the undo.
            Place(TopCentre,FAnchors(.5f,0),FVector2D(.5f,0),FVector2D(0,HudTopCentreY));
            // Above the workshop (its rest actions stay usable in the full view), below the tray and the storage.
            TopCentreSlot=Cast<UCanvasPanelSlot>(TopCentre->Slot);if(TopCentreSlot){TopCentreSlot->SetZOrder(9);}
        }
        {
            // The vote band (menus redesign 2026-12-12, after/Vote; 1080p px): no shade. The head (title, the segment it
            // decides, the countdown), the time bar, then the three candidate cards across, each the ballot's button. Only
            // the cards take the pointer. It shows only while the build page is closed.
            const auto Shadowed=[](UTextBlock* Label){Label->SetShadowOffset(FVector2D(0.,2.));Label->SetShadowColorAndOpacity(LDInk::Shade(.85f));return Label;};
            auto* VoteColumn=WidgetTree->ConstructWidget<UVerticalBox>();VoteColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            auto* VoteHead=WidgetTree->ConstructWidget<UHorizontalBox>();VoteHead->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            VoteHead->AddChildToHorizontalBox(Shadowed(LDPopup::Line(WidgetTree,TEXT("下一段，玩哪种？"),26.f,LDAstra::Linen,1.f,LDUIFonts::ERole::Title)))
                ->SetVerticalAlignment(VAlign_Bottom);
            DailyVoteSegment=Shadowed(LDPopup::Line(WidgetTree,TEXT(""),16.f,LDPopup::Sub,1.f));
            UHorizontalBoxSlot* SegmentSlot=VoteHead->AddChildToHorizontalBox(DailyVoteSegment);
            SegmentSlot->SetVerticalAlignment(VAlign_Bottom);SegmentSlot->SetPadding(FMargin(16.f,0.f,0.f,4.f));
            VoteHead->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            DailyVoteClock=Shadowed(LDPopup::Line(WidgetTree,TEXT(""),30.f,LDPopup::SlabFill,1.f,LDUIFonts::ERole::Figure));
            VoteHead->AddChildToHorizontalBox(DailyVoteClock)->SetVerticalAlignment(VAlign_Center);
            VoteBuildButton=LDWidgets::Button(WidgetTree,TEXT("直接去构筑"),[this](){ToggleWorkshop();},true,TEXT("HUDVoteBuild"));
            HudGlassButton(VoteBuildButton);
            VoteHead->AddChildToHorizontalBox(VoteBuildButton)->SetPadding(FMargin(20,0,0,0));
            VoteColumn->AddChildToVerticalBox(VoteHead)->SetPadding(FMargin(0.f,0.f,0.f,6.f));
            // The time bar: the share of the vote still to run.
            USizeBox* TimeBar=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                const FBox2D Box=Whole(P);
                LDBroadcastPaint::Block(P,P.Layer,Box,LDPopup::Divider);
                if(DailyVoteShown.Left>0.f)
                {LDBroadcastPaint::Block(P,P.Layer+1,FBox2D(Box.Min,FVector2D(Box.Min.X+Box.GetSize().X*DailyVoteShown.Left,Box.Max.Y)),LDPopup::SlabFill);}
            }),0.f,5.f);
            TimeBar->SetVisibility(ESlateVisibility::HitTestInvisible);
            VoteColumn->AddChildToVerticalBox(TimeBar)->SetPadding(FMargin(0.f,0.f,0.f,10.f));
            auto* DailyVoteRow=WidgetTree->ConstructWidget<UHorizontalBox>();DailyVoteRow->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            DailyVoteCards.Reset();DailyVoteGlyphs.Reset();DailyVoteNames.Reset();DailyVoteKeys.Reset();
            DailyVoteIcons.Reset();DailyVoteGlyphChips.Reset();
            DailyVoteRules.Reset();DailyVoteCounts.Reset();
            for(int32 Index=0;Index<LDPacing::MaxDailyCandidates;++Index)
            {
                ULDCommandButton* Ballot=LDWidgets::Button(WidgetTree,TEXT(""),[this,Index](){SubmitDailyVote(Index);},true,FName(*FString::Printf(TEXT("HUDDailyVote%d"),Index)));
                FButtonStyle BallotStyle=Ballot->GetStyle();
                BallotStyle.Normal=FSlateNoResource();BallotStyle.Hovered=BallotStyle.Normal;BallotStyle.Pressed=BallotStyle.Normal;BallotStyle.Disabled=BallotStyle.Normal;
                BallotStyle.NormalPadding=FMargin(0);BallotStyle.PressedPadding=FMargin(0);Ballot->SetStyle(BallotStyle);
                TWeakObjectPtr<ULDCommandButton> Weak(Ballot);
                auto* CardColumn=WidgetTree->ConstructWidget<UVerticalBox>();CardColumn->SetVisibility(ESlateVisibility::HitTestInvisible);
                // Head: the glyph chip, the name, the key.
                auto* CardHead=WidgetTree->ConstructWidget<UHorizontalBox>();
                UTextBlock* GlyphText=LDPopup::Line(WidgetTree,TEXT(""),26.f,LDAstra::Deep,1.f,LDUIFonts::ERole::Strong);
                {FSlateFontInfo Heavy=GlyphText->GetFont();Heavy.TypefaceFontName=FName(TEXT("Heavy"));GlyphText->SetFont(Heavy);}
                auto* GlyphChip=WidgetTree->ConstructWidget<UBorder>();GlyphChip->SetBrush(FSlateColorBrush(HudVoteGlyphFill));
                GlyphChip->SetPadding(FMargin(10.f,2.f));GlyphChip->SetContent(GlyphText);
                CardHead->AddChildToHorizontalBox(GlyphChip)->SetVerticalAlignment(VAlign_Center);
                // The hotspot's icon in the chip's place; the chip shows only while the texture is missing.
                UImage* HotIcon=WidgetTree->ConstructWidget<UImage>();HotIcon->SetVisibility(ESlateVisibility::Collapsed);
                CardHead->AddChildToHorizontalBox(HotIcon)->SetVerticalAlignment(VAlign_Center);
                UTextBlock* NameText=LDPopup::Line(WidgetTree,TEXT(""),22.f,LDPopup::TextInk,1.f,LDUIFonts::ERole::Title);
                auto* NameFit=WidgetTree->ConstructWidget<UScaleBox>();NameFit->SetStretch(EStretch::ScaleToFit);NameFit->SetStretchDirection(EStretchDirection::DownOnly);
                NameFit->SetContent(NameText);
                UHorizontalBoxSlot* NameSlot=CardHead->AddChildToHorizontalBox(NameFit);
                NameSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));NameSlot->SetHorizontalAlignment(HAlign_Left);NameSlot->SetVerticalAlignment(VAlign_Center);
                NameSlot->SetPadding(FMargin(12.f,0.f));
                UWidget* KeyCap=LDPopup::Key(WidgetTree,FString::FromInt(Index+1),1.f);
                CardHead->AddChildToHorizontalBox(KeyCap)->SetVerticalAlignment(VAlign_Center);
                CardColumn->AddChildToVerticalBox(CardHead);
                // The rule with its numbers lit.
                auto* RuleLine=WidgetTree->ConstructWidget<URichTextBlock>();RuleLine->SetAutoWrapText(true);
                auto* RuleBox=WidgetTree->ConstructWidget<USizeBox>();RuleBox->SetMinDesiredHeight(HudVoteRuleH);RuleBox->SetContent(RuleLine);
                auto* RuleSlot=CardColumn->AddChildToVerticalBox(RuleBox);
                RuleSlot->SetPadding(FMargin(0.f,6.f,0.f,0.f));
                RuleSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
                // Foot: the voters' seat squares and the count.
                auto* CardFoot=WidgetTree->ConstructWidget<UHorizontalBox>();
                UHorizontalBoxSlot* VotersSlot=CardFoot->AddChildToHorizontalBox(Fixed(Painted(nullptr,[this,Index,Whole](const LDUIPaint::FContext& P)
                {
                    if(!DailyVoteShown.Candidates.IsValidIndex(Index)){return;}
                    const FBox2D Box=Whole(P);
                    double X=Box.Min.X;
                    const double Now=FPlatformTime::Seconds();
                    for(const int32 Seat:DailyVoteShown.Candidates[Index].VoterSeats)
                    {
                        if(X+HudVoterSide>Box.Max.X){break;}
                        // A seat that just voted, or changed its vote, lands on this card.
                        float Landed=1.f;
                        if(Seat!=INDEX_NONE)
                        {
                            TPair<int32,double>& Seen=DailyVoterLanded.FindOrAdd(Seat,TPair<int32,double>(INDEX_NONE,0.));
                            if(Seen.Key!=Index){Seen=TPair<int32,double>(Index,Now);}
                            Landed=LDHudFx::Arrive(Now-Seen.Value,.26);
                        }
                        if(Landed>0.f){LDBroadcastPaint::Block(P,P.Layer,LDHudFx::Scaled(FBox2D(FVector2D(X,Box.Min.Y),FVector2D(X+HudVoterSide,Box.Min.Y+HudVoterSide)),Landed),
                            Seat==INDEX_NONE?LDPopup::Sub:LDBroadcast::SeatInk(uint8(Seat)));}
                        X+=HudVoterSide+6.;
                    }
                }),0.f,HudVoterSide));
                VotersSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));VotersSlot->SetVerticalAlignment(VAlign_Center);
                UTextBlock* CountText=LDPopup::Line(WidgetTree,TEXT("0"),22.f,LDPopup::Sub,1.f,LDUIFonts::ERole::Figure);
                CardFoot->AddChildToHorizontalBox(LDHudFx::RollingFace(WidgetTree,CountText))->SetVerticalAlignment(VAlign_Center);
                CardColumn->AddChildToVerticalBox(CardFoot);
                // The face, its top line (lit for the leader and the own ballot) and a lighter face under the pointer.
                UOverlay* CardFace=Painted(CardColumn,[this,Weak,Index,Whole](const LDUIPaint::FContext& P)
                {
                    const FBox2D Box=Whole(P);
                    const bool bLit=DailyVoteShown.Candidates.IsValidIndex(Index)&&DailyVoteShown.Candidates[Index].Lit();
                    const bool bHot=Weak.IsValid()&&Weak->GetIsEnabled()&&Weak->IsHovered();
                    LDAstra::GlassPanel(P,P.Layer,Box,bHot?1.f:bLit?.65f:0.f);
                    if(bLit){P.Frame(P.Layer+1,LDUIPaint::EShape::Rounded,Box,HudGlassEmber,2.f,8.f);}
                    // The card in the lead alone carries the bold white rule along its top.
                    if(bLit&&DailyVoteShown.Candidates[Index].bLead)
                    {LDBroadcastPaint::Block(P,P.Layer+2,FBox2D(FVector2D(Box.Min.X+10.,Box.Min.Y),FVector2D(Box.Max.X-10.,Box.Min.Y+4.)),LDBroadcast::White);}
                },FMargin(16.f,10.f));
                USizeBox* CardBox=Fixed(CardFace,HudVoteCardW,0.f);
                auto* BallotSlot=CastChecked<UButtonSlot>(Ballot->SetContent(CardBox));
                BallotSlot->SetVerticalAlignment(VAlign_Fill);
                BallotSlot->SetHorizontalAlignment(HAlign_Fill);
                Ballot->SetVisibility(ESlateVisibility::Collapsed);
                auto* Column=DailyVoteRow->AddChildToHorizontalBox(Ballot);
                Column->SetVerticalAlignment(VAlign_Fill);
                Column->SetPadding(FMargin(Index?HudVoteGap:0.f,0,0,0));
                DailyVoteCards.Add(Ballot);DailyVoteGlyphs.Add(GlyphText);DailyVoteNames.Add(NameText);
                DailyVoteIcons.Add(HotIcon);DailyVoteGlyphChips.Add(GlyphChip);
                DailyVoteKeys.Add(KeyCap);DailyVoteRules.Add(RuleLine);DailyVoteCounts.Add(CountText);
            }
            VoteColumn->AddChildToVerticalBox(DailyVoteRow)->SetHorizontalAlignment(HAlign_Center);
            DailyVoteWidth=Fixed(Painted(VoteColumn,[Whole](const LDUIPaint::FContext& P)
            {LDAstra::GlassPanel(P,P.Layer,Whole(P),0.f,.88f);},
                FMargin(16,10)),HudVoteWidth+32.f,0.f);
            DailyVoteWidth->SetVisibility(ESlateVisibility::Collapsed);
            DailyVoteStage=DailyVoteWidth;
            // Below the rest actions.
            Place(DailyVoteWidth,FAnchors(.5f,0.f),FVector2D(.5f,0.f),FVector2D(0.f,HudVoteTop))->SetZOrder(8);
        }
        // APP_SPEC §6/§7 阵亡画面: one column left of centre, no mask over the world. The title, then the cause, the ring and its
        // countdown, the damage recap, the field spawn choice and 「构筑 [B]」. Placed per frame (a compact plate under the
        // top-centre block while the build page is open).
        auto* DeathBox=WidgetTree->ConstructWidget<UVerticalBox>();
        DeathTitle=Words(TEXT(""),LDBroadcast::TypeLabel,LDBroadcast::LiveRed,true);
        DeathTitle->SetJustification(ETextJustify::Left);DeathBox->AddChildToVerticalBox(DeathTitle)->SetHorizontalAlignment(HAlign_Left);
        {
            // The cause: the killer's seat plate (a contender's kill), then the line with the skill and the reaction.
            auto* CauseRow=WidgetTree->ConstructWidget<UHorizontalBox>();
            UOverlay* KillerPlate=Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {if(DeathKillerSeat!=INDEX_NONE){LDBroadcastPaint::SeatPlate(P,P.Layer,Whole(P),DeathKillerSeat);}});
            DeathKillerPlate=Fixed(KillerPlate,HudBugPlateW,HudBugPlateH);DeathKillerPlate->SetVisibility(ESlateVisibility::Collapsed);
            auto* PlateSlot=CauseRow->AddChildToHorizontalBox(DeathKillerPlate);PlateSlot->SetVerticalAlignment(VAlign_Center);PlateSlot->SetPadding(FMargin(0,0,10,0));
            DeathCauseText=OneLine(TEXT(""),LDHUDStyle::TypeLead+4,HudDeathWidth-HudBugPlateW-10.f);DeathCauseText->SetColorAndOpacity(LDBroadcast::White);
            DeathCauseText->SetJustification(ETextJustify::Left);
            CauseRow->AddChildToHorizontalBox(DeathCauseText)->SetVerticalAlignment(VAlign_Center);
            DeathBox->AddChildToVerticalBox(CauseRow)->SetPadding(FMargin(0,4,0,0));
        }
        {
            // The ring sweeps the share of the wait still to run (live red), the countdown beside it.
            auto* RingRow=WidgetTree->ConstructWidget<UHorizontalBox>();
            auto* Ring=WidgetTree->ConstructWidget<ULDPaintLayer>();Ring->SetVisibility(ESlateVisibility::HitTestInvisible);
            Ring->Painter=[this](const LDUIPaint::FContext& P)
            {
                const FVector2D Size(P.Geometry.GetLocalSize());
                const FVector2D Centre=Size*.5;
                const float Radius=float(FMath::Min(Size.X,Size.Y))*.5f-3.f;
                if(Radius<=0.f){return;}
                P.Arc(P.Layer,Centre,Radius,1.f,LDBroadcast::White.CopyWithNewOpacity(.18f),4.f);
                if(DeathRingFraction>0.f){P.Arc(P.Layer+1,Centre,Radius,FMath::Min(DeathRingFraction,1.f),LDBroadcast::LiveRed,4.f);}
            };
            RingRow->AddChildToHorizontalBox(Fixed(Ring,HudDeathRing,HudDeathRing))->SetVerticalAlignment(VAlign_Center);
            DeathCountdown=OneLine(TEXT(""),LDHUDStyle::TypeLead,0);DeathCountdown->SetColorAndOpacity(LDBroadcast::White);
            auto* CountSlot=RingRow->AddChildToHorizontalBox(DeathCountdown);CountSlot->SetVerticalAlignment(VAlign_Center);CountSlot->SetPadding(FMargin(12,0,0,0));
            DeathBox->AddChildToVerticalBox(RingRow)->SetPadding(FMargin(0,8,0,0));
        }
        // The recap at a fixed readable size (combat death recap): the tally, 控制来源, the timeline and the attacker list; text
        // never shrinks to fit, long names end in "…" (LDRecapChain).
        {
            DeathRecapHeading=OneLine(TEXT(""),15,0);DeathRecapHeading->SetColorAndOpacity(LDBroadcast::White);
            DeathBox->AddChildToVerticalBox(DeathRecapHeading)->SetPadding(FMargin(0,12,0,0));
            {
                auto* Sources=WidgetTree->ConstructWidget<ULDPaintLayer>();Sources->SetVisibility(ESlateVisibility::HitTestInvisible);
                Sources->Painter=[this](const LDUIPaint::FContext& P)
                {LDRecapChain::PaintControlSources(P,DeathTimelineShown.Sources,AppliedScale>0.f?AppliedScale:1.f);};
                DeathControlBox=Fixed(Sources,HudDeathWidth,LDRecapChain::ControlSourcesHeight(0,1.f));DeathControlBox->SetVisibility(ESlateVisibility::Collapsed);
                DeathBox->AddChildToVerticalBox(DeathControlBox)->SetPadding(FMargin(0,8,0,0));
            }
            {
                // ST-03 (mock C1), redrawn: the merged control band, health and shield steps with the heavy hits marked and
                // only the -15/-10/-5 s and 阵亡 marks with the 100%/50% lines.
                auto* Chart=WidgetTree->ConstructWidget<ULDPaintLayer>();Chart->SetVisibility(ESlateVisibility::HitTestInvisible);
                // The health line draws from the left once, and the killing blow lands last.
                Chart->Painter=[this](const LDUIPaint::FContext& P){LDRecapChain::PaintTimeline(P,DeathTimelineShown,
                    DeathTimelineAt>=0.?LDTween::Progress(FPlatformTime::Seconds()-DeathTimelineAt-.2,.9,LDTween::ECurve::EaseOut):1.f);};
                DeathTimelineChart=Fixed(Chart,HudDeathWidth,HudDeathChartH);DeathTimelineChart->SetVisibility(ESlateVisibility::Collapsed);
                DeathBox->AddChildToVerticalBox(DeathTimelineChart)->SetPadding(FMargin(0,8,0,4));
            }
            auto* Attackers=WidgetTree->ConstructWidget<ULDPaintLayer>();Attackers->SetVisibility(ESlateVisibility::HitTestInvisible);
            Attackers->Painter=[this](const LDUIPaint::FContext& P){LDRecapChain::PaintAttackers(P,DeathAttackersShown,AppliedScale>0.f?AppliedScale:1.f);};
            DeathAttackersBox=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("HUDDeathRecap"));
            DeathAttackersBox->SetWidthOverride(HudDeathWidth);DeathAttackersBox->SetHeightOverride(0.f);DeathAttackersBox->SetContent(Attackers);
            DeathRecapContainer=DeathAttackersBox;
            auto* RecapSlot=DeathBox->AddChildToVerticalBox(DeathAttackersBox);RecapSlot->SetHorizontalAlignment(HAlign_Left);RecapSlot->SetPadding(FMargin(0,4,0,0));
        }
        {
            // APP_SPEC §6: the spawn choice, one row per candidate: its key, the place and where it lies (Shift+N; the
            // numbers alone take cards). Hovering a row flashes its circle on the minimap.
            auto* ChoiceList=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* ChoiceTitle=OneLine(LDTerms::SpawnChoice,LDHUDStyle::TypeSmall,0);ChoiceTitle->SetColorAndOpacity(LDBroadcast::Grey);
            SpawnChoiceTitle=ChoiceTitle;
            ChoiceList->AddChildToVerticalBox(ChoiceTitle)->SetHorizontalAlignment(HAlign_Left);
            for(int32 Index=0;Index<LDPacing::MaxSpawnChoices;++Index)
            {
                ULDCommandButton* Choice=LDWidgets::Button(WidgetTree,LDTerms::SpawnCandidate(Index),[this,Index](){SelectSpawnCandidate(Index);},true,
                    FName(*FString::Printf(TEXT("HUDSpawnChoice%d"),Index+1)));
                Choice->SetVisibility(ESlateVisibility::Collapsed);
                ChoiceList->AddChildToVerticalBox(Choice)->SetPadding(FMargin(0,4,0,0));
                SpawnChoiceButtons.Add(Choice);
            }
            ChoiceList->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            // Over the rows: the white rule that glides to the chosen one and closes round it once it is settled.
            auto* Choices=WidgetTree->ConstructWidget<UOverlay>();
            auto* ListLayer=Choices->AddChildToOverlay(ChoiceList);ListLayer->SetHorizontalAlignment(HAlign_Fill);ListLayer->SetVerticalAlignment(VAlign_Fill);
            auto* RuleOver=WidgetTree->ConstructWidget<ULDPaintLayer>();RuleOver->SetVisibility(ESlateVisibility::HitTestInvisible);
            RuleOver->Painter=[this](const LDUIPaint::FContext& P){PaintSpawnRule(P);};
            auto* RuleLayer=Choices->AddChildToOverlay(RuleOver);RuleLayer->SetHorizontalAlignment(HAlign_Fill);RuleLayer->SetVerticalAlignment(VAlign_Fill);
            Choices->SetVisibility(ESlateVisibility::Collapsed);
            SpawnChoicePanel=Choices;
            DeathBox->AddChildToVerticalBox(Choices)->SetPadding(FMargin(0,12,0,0));
        }
        DeathWorkshopButton=LDWidgets::Button(WidgetTree,TEXT("构筑 [B]"),[this](){ToggleWorkshop();},true,TEXT("HUDDeathWorkshopButton"));
        LDWidgets::SetLook(DeathWorkshopButton,LDUIPaint::EButton::Primary);
        DeathWorkshopButton->SetVisibility(ESlateVisibility::Collapsed);
        auto* DeathBtnSlot=DeathBox->AddChildToVerticalBox(DeathWorkshopButton);DeathBtnSlot->SetHorizontalAlignment(HAlign_Left);DeathBtnSlot->SetPadding(FMargin(0,12,0,0));
        auto* DeathWidth=WidgetTree->ConstructWidget<USizeBox>();DeathWidth->SetMinDesiredWidth(HudDeathMinWidth);DeathWidth->SetMaxDesiredWidth(HudDeathWidth+24.f);
        auto* DeathFit=WidgetTree->ConstructWidget<UScaleBox>();
        DeathFit->SetStretch(EStretch::ScaleToFit);DeathFit->SetStretchDirection(EStretchDirection::DownOnly);
        DeathFit->SetContent(DeathBox);
        DeathWidth->SetMaxDesiredHeight(836.f);DeathWidth->SetContent(DeathFit);
        DeathBanner=Panel(DeathWidth,false);DeathBanner->SetVisibility(ESlateVisibility::Collapsed);
        Place(DeathBanner,FAnchors(0.f,.5f),FVector2D(0.f,.5f),FVector2D(HudSafeSide,HudDeathCentreY));
        ApplyRichScale(1.f);

        // The one frozen result (ULDResultReport, the approved 积分榜 composition): after the winner moment it fills the screen
        // and replaces the gameplay HUD. Its footer strip: the quiet links on the left (leaving, 构筑蓝图, the Host's 现在回房间),
        // the votes line and the orange 再来一局 on the right.
        {
            auto* Page=WidgetTree->ConstructWidget<UOverlay>();
            ResultReport=CreateWidget<ULDResultReport>(PC);
            if(ResultReport){auto* ReportSlot=Page->AddChildToOverlay(ResultReport);ReportSlot->SetHorizontalAlignment(HAlign_Fill);ReportSlot->SetVerticalAlignment(VAlign_Fill);}
            else{UE_LOG(LogLDUI,Error,TEXT("LD_HUD_RESULT_REPORT_CREATION_FAILED"));}
            ResultSyncText=Text(TEXT("结算同步中…"),LDHUDStyle::TypeHeading);ResultSyncText->SetColorAndOpacity(LDBroadcast::Grey);
            ResultSyncPage=Painted(nullptr,[](const LDUIPaint::FContext& P)
            {
                const FVector2D Area(P.Geometry.GetLocalSize());
                const double Now=FPlatformTime::Seconds(),Left=Area.X*.16,Right=Area.X*.84,Top=Area.Y*.2;
                LDFx::Waiting(P,P.Layer,FBox2D(FVector2D(Left,Top),FVector2D(Left+Area.X*.24,Top+46.)),Now);
                for(int32 Row=0;Row<6;++Row)
                {
                    const double Y=Top+78.+Row*62.;
                    LDFx::Waiting(P,P.Layer,FBox2D(FVector2D(Left,Y),FVector2D(Right,Y+52.)),Now-Row*.08);
                }
            });
            if(auto* PageSlot=Page->AddChildToOverlay(ResultSyncPage)){PageSlot->SetHorizontalAlignment(HAlign_Fill);PageSlot->SetVerticalAlignment(VAlign_Fill);}
            if(auto* SyncSlot=Page->AddChildToOverlay(ResultSyncText)){SyncSlot->SetHorizontalAlignment(HAlign_Center);SyncSlot->SetVerticalAlignment(VAlign_Bottom);SyncSlot->SetPadding(FMargin(0.f,0.f,0.f,150.f));}
            auto* ResultActions=WidgetTree->ConstructWidget<UHorizontalBox>();
            ResultActionsBox=ResultActions;
            const auto AddLink=[ResultActions](ULDCommandButton* Link)
            {
                LDWidgets::SetLook(Link,LDUIPaint::EButton::Ghost);
                if(auto* LinkSlot=ResultActions->AddChildToHorizontalBox(Link)){LinkSlot->SetVerticalAlignment(VAlign_Center);LinkSlot->SetPadding(FMargin(0,0,24,0));}
            };
            // A guest just leaves; the Host's press ends the room for everyone, so it asks once more (a second press within 4 s).
            LeaveRoomButton=LDWidgets::Button(WidgetTree,TEXT("离开房间"),[this,PC]()
            {
                if(!PC->RootUI){return;}
                const double Now=GetWorld()?GetWorld()->GetRealTimeSeconds():0.;
                if(PC->OwnerState.bLobbyHost&&Now>CloseRoomArmedUntil)
                {
                    CloseRoomArmedUntil=Now+4.;
                    HudSetText(Cast<UTextBlock>(LeaveRoomButton->GetContent()),TEXT("再点一次：所有人回主菜单"));
                    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
                    return;
                }
                CloseRoomArmedUntil=-1.;
                PC->RootUI->LeaveRoom();
            },false,TEXT("ResultLeaveRoom"));
            AddLink(LeaveRoomButton);
            AddLink(LDWidgets::Button(WidgetTree,LDTerms::BuildBlueprint,[PC](){if(PC->BuildBlueprints){PC->BuildBlueprints->ToggleViewer();}},false,TEXT("ResultBuildBlueprint")));
            ReturnButton=LDWidgets::Button(WidgetTree,TEXT("现在回房间"),[PC](){PC->ReturnDemoToLobby();},false,TEXT("ResultReturnToLobby"));
            AddLink(ReturnButton);
            ResultActions->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            RematchPlates=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                const FBox2D Box=Whole(P);
                const double Now=FPlatformTime::Seconds(),Side=Box.GetSize().Y;
                for(int32 Index=0;Index<RematchRoom;++Index)
                {
                    const FBox2D Plate(FVector2D(Box.Min.X+Index*(Side+6.),Box.Min.Y),FVector2D(Box.Min.X+Index*(Side+6.)+Side,Box.Max.Y));
                    LDBroadcastPaint::FillSlab(P,P.Layer,Plate,LDBroadcast::White.CopyWithNewOpacity(.14f));
                    if(!RematchSeats.IsValidIndex(Index)){continue;}
                    const double Landed=RematchLanded.FindOrAdd(RematchSeats[Index],Now);
                    LDBroadcastPaint::SeatPlate(P,P.Layer+1,LDHudFx::Scaled(Plate,FMath::Max(.1f,LDHudFx::Arrive(Now-Landed,.3))),RematchSeats[Index]);
                    LDFx::Burst(P,P.Layer+5,Plate,LDBroadcast::White,Now-Landed-.1,1.5f,.36,3.f);
                }
            }),0.f,40.f);
            RematchPlates->SetVisibility(ESlateVisibility::HitTestInvisible);
            if(auto* PlatesSlot=ResultActions->AddChildToHorizontalBox(RematchPlates)){PlatesSlot->SetVerticalAlignment(VAlign_Center);PlatesSlot->SetPadding(FMargin(0,0,20,0));}
            RematchLine=Text(TEXT(""),LDHUDStyle::TypeTitle);RematchLine->SetColorAndOpacity(LDBroadcast::Grey);RematchLine->SetAutoWrapText(false);
            if(auto* LineSlot=ResultActions->AddChildToHorizontalBox(RematchLine)){LineSlot->SetVerticalAlignment(VAlign_Center);LineSlot->SetPadding(FMargin(0,0,28,0));}
            // P4-B 等我十秒: one press per result asks the room to wait ten more seconds (the server's timer, shown by everyone).
            RematchWaitButton=LDWidgets::Button(WidgetTree,TEXT("等我十秒"),[PC](){PC->ExtendRematch();},false,TEXT("ResultRematchWait"));
            LDWidgets::SetLook(RematchWaitButton,LDUIPaint::EButton::Ghost);
            RematchWaitButton->SetVisibility(ESlateVisibility::Collapsed);
            if(auto* WaitSlot=ResultActions->AddChildToHorizontalBox(RematchWaitButton)){WaitSlot->SetVerticalAlignment(VAlign_Center);WaitSlot->SetPadding(FMargin(0,0,24,0));}
            // The vote toggles: a second press withdraws it (the receipt and the public room say which it is now).
            RematchButton=LDWidgets::Button(WidgetTree,TEXT("再来一局"),[PC]()
            {
                const auto* Room=PC->GetWorld()?PC->GetWorld()->GetGameState<ALDGameState>():nullptr;
                PC->VoteRematch(!(Room&&Room->DemoLobby.RematchVotes.Contains(PC->OwnerState.ContenderId)));
            },false,TEXT("ResultRematch"));
            LDWidgets::SetLook(RematchButton,LDUIPaint::EButton::Primary);
            if(auto* RematchCaption=Cast<UTextBlock>(RematchButton->GetContent())){RematchCaption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Title,LDBroadcastPaint::PointsOf(40.f)));}
            auto* RematchSize=WidgetTree->ConstructWidget<USizeBox>();RematchSize->SetMinDesiredWidth(360.f);RematchSize->SetMinDesiredHeight(84.f);
            {
                // The room's automatic return runs out round the button.
                auto* RematchFace=WidgetTree->ConstructWidget<UOverlay>();
                auto* FaceLayer=RematchFace->AddChildToOverlay(RematchButton);FaceLayer->SetHorizontalAlignment(HAlign_Fill);FaceLayer->SetVerticalAlignment(VAlign_Fill);
                auto* Ring=WidgetTree->ConstructWidget<ULDPaintLayer>();Ring->SetVisibility(ESlateVisibility::HitTestInvisible);
                Ring->Painter=[this,Whole](const LDUIPaint::FContext& P)
                {
                    if(RematchLeft<0.||RematchSpan<=0.){return;}
                    LDFx::FrameProgress(P,P.Layer+1,LDUIPaint::Grow(Whole(P),7.f),float(RematchLeft/RematchSpan),RematchLeft<=5.?LDBroadcast::LiveRed:LDBroadcast::White,4.f);
                };
                auto* RingLayer=RematchFace->AddChildToOverlay(Ring);RingLayer->SetHorizontalAlignment(HAlign_Fill);RingLayer->SetVerticalAlignment(VAlign_Fill);
                RematchSize->SetContent(RematchFace);
            }
            if(auto* ButtonSlot=ResultActions->AddChildToHorizontalBox(RematchSize)){ButtonSlot->SetVerticalAlignment(VAlign_Center);}
            if(auto* ActionsSlot=Page->AddChildToOverlay(ResultActions)){ActionsSlot->SetHorizontalAlignment(HAlign_Fill);ActionsSlot->SetVerticalAlignment(VAlign_Bottom);ActionsSlot->SetPadding(FMargin(64,0,64,40));}
            ResultPanel=WidgetTree->ConstructWidget<UBorder>();ResultPanel->SetBrush(FSlateColorBrush(FLinearColor::White));ResultPanel->SetBrushColor(LDBroadcast::Ink);
            ResultPanel->SetPadding(FMargin(0));ResultPanel->SetContent(Page);ResultPanel->SetVisibility(ESlateVisibility::Collapsed);
            HitPanels.Add(ResultPanel);
            UCanvasPanelSlot* PageSlot=Canvas->AddChildToCanvas(ResultPanel);PageSlot->SetAnchors(FAnchors(0,0,1,1));PageSlot->SetOffsets(FMargin(0));PageSlot->SetZOrder(40);
        }

        // Centre: the hold-Tab scoreboard (on air), read-only and click-through over the running match; painted from the
        // read model (PaintScoreboard), its height following the rows.
        {
            // The world under the open board is shaded 40% (combat HUD review §7, as the in-match menu does).
            ScoreShade=WidgetTree->ConstructWidget<UBorder>();ScoreShade->SetBrush(FSlateColorBrush(FLinearColor::White));
            ScoreShade->SetBrushColor(LDInk::Shade(.4f));ScoreShade->SetPadding(FMargin(0));
            // Held and short-lived, so the one page in play that may blur the world behind it.
            ScoreShade->SetContent(Painted(nullptr,[](const LDUIPaint::FContext& P){LDFx::Blur(P,P.Layer,FVector2D(P.Geometry.GetLocalSize()),9.f);}));
            if(auto* ShadeFill=Cast<UBorderSlot>(ScoreShade->GetContentSlot())){ShadeFill->SetHorizontalAlignment(HAlign_Fill);ShadeFill->SetVerticalAlignment(VAlign_Fill);}
            ScoreShade->SetVisibility(ESlateVisibility::Collapsed);
            {UCanvasPanelSlot* ShadeSlot=Canvas->AddChildToCanvas(ScoreShade);ShadeSlot->SetAnchors(FAnchors(0,0,1,1));ShadeSlot->SetOffsets(FMargin(0));}
            ScoreSpot=WidgetTree->ConstructWidget<USizeBox>();ScoreSpot->SetWidthOverride(HudScoreWidth);ScoreSpot->SetHeightOverride(HudScoreHeadH);
            ScoreSpot->SetContent(Painted(nullptr,[this](const LDUIPaint::FContext& P){PaintScoreboard(P);}));
            ScorePanel=WidgetTree->ConstructWidget<UBorder>();ScorePanel->SetBrush(FSlateNoResource());ScorePanel->SetPadding(FMargin(0));
            ScorePanel->SetContent(ScoreSpot);ScorePanel->SetVisibility(ESlateVisibility::Collapsed);
            Place(ScorePanel,FAnchors(.5f,.5f),FVector2D(.5f,.5f),FVector2D(0,-40));
        }

        // Bottom-left corner: the minimap right on the screen corner, no frame; over it the open personal commission's strip
        // and the elapsed match time; the map's own markers carry the public events (2026-11-12 user decision).
        auto* MapBox=WidgetTree->ConstructWidget<UVerticalBox>();
        // A square frame: the minimap fits either the field or the rest room (ULDMinimap), each with one uniform scale.
        Minimap=CreateWidget<ULDMinimap>(PC);MapFrame=WidgetTree->ConstructWidget<USizeBox>();MapFrame->SetWidthOverride(HudMapSize);MapFrame->SetHeightOverride(HudMapSize);MapFrame->SetContent(Minimap);
        auto* MapStack=WidgetTree->ConstructWidget<UVerticalBox>();
        MatchTimerText=Figure(TEXT(""),LDBroadcast::TypeBody,LDBroadcast::Grey);
        MatchTimerText->SetVisibility(ESlateVisibility::Collapsed);
        MapStack->AddChildToVerticalBox(MatchTimerText)->SetHorizontalAlignment(HAlign_Left);
        {
            // FL-01: the commission strip: the 委 square, the time left and each route's progress; the rewards are its
            // tooltip. It belongs to the minimap, so it hides with it.
            auto* CommissionRow=WidgetTree->ConstructWidget<UHorizontalBox>();CommissionRow->SetVisibility(ESlateVisibility::HitTestInvisible);
            UTextBlock* MarkText=Words(LDTerms::CommissionGlyph,18.f,LDBroadcast::Ink,true);MarkText->SetJustification(ETextJustify::Center);
            UOverlay* MarkSlab=Painted(MarkText,[Whole](const LDUIPaint::FContext& P){LDBroadcastPaint::Block(P,P.Layer,Whole(P),LDHUD::CommissionColor());});
            if(UOverlaySlot* MarkAt=Cast<UOverlaySlot>(MarkText->Slot)){MarkAt->SetVerticalAlignment(VAlign_Center);}
            CommissionRow->AddChildToHorizontalBox(Fixed(MarkSlab,HudCommissionH,HudCommissionH));
            CommissionClockText=Figure(TEXT(""),20.f,LDHUD::CommissionColor());
            UHorizontalBoxSlot* ClockAt=CommissionRow->AddChildToHorizontalBox(CommissionClockText);
            ClockAt->SetVerticalAlignment(VAlign_Center);ClockAt->SetPadding(FMargin(8,0,0,0));
            CommissionProgressText=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::White);
            UHorizontalBoxSlot* ProgressAt=CommissionRow->AddChildToHorizontalBox(CommissionProgressText);
            ProgressAt->SetSize(FSlateChildSize(ESlateSizeRule::Fill));ProgressAt->SetVerticalAlignment(VAlign_Center);ProgressAt->SetPadding(FMargin(10,0,6,0));
            UOverlay* CommissionSlab=Painted(CommissionRow,[Whole](const LDUIPaint::FContext& P)
            {LDBroadcastPaint::Block(P,P.Layer,Whole(P),LDBroadcast::Ink.CopyWithNewOpacity(.88f));});
            // At least the map's width, wider when the progress needs it (small screens, large text): never cut.
            auto* StripBox=WidgetTree->ConstructWidget<USizeBox>();StripBox->SetMinDesiredWidth(HudMapSize);StripBox->SetHeightOverride(HudCommissionH);
            StripBox->SetContent(CommissionSlab);StripBox->SetVisibility(ESlateVisibility::Collapsed);CommissionBar=StripBox;
            MapStack->AddChildToVerticalBox(CommissionBar)->SetHorizontalAlignment(HAlign_Left);
        }
        MapStack->AddChildToVerticalBox(MapFrame)->SetHorizontalAlignment(HAlign_Left);
        MapBox->AddChildToVerticalBox(MapStack)->SetHorizontalAlignment(HAlign_Left);
        MapColumn=WidgetTree->ConstructWidget<UBorder>();MapColumn->SetBrush(FSlateNoResource());MapColumn->SetPadding(FMargin(0));MapColumn->SetContent(MapBox);
        HitPanels.Add(MapColumn);
        OnSide(Place(MapColumn,FAnchors(0,1),FVector2D(0,1),FVector2D(0,0)));
        // Top-right corner: the room's event feed (LDHUD::FEventFeed) painted as lower thirds, newest at the bottom. It takes
        // no pointer input; the DEV marker and the network diagnostics stand under it.
        EventFeedSpot=WidgetTree->ConstructWidget<USizeBox>();EventFeedSpot->SetWidthOverride(HudFeedWidth);EventFeedSpot->SetHeightOverride(0.f);
        EventFeedSpot->SetContent(Painted(nullptr,[this](const LDUIPaint::FContext& P){PaintFeed(P);}));
        EventFeedPanel=WidgetTree->ConstructWidget<UBorder>();EventFeedPanel->SetBrush(FSlateNoResource());EventFeedPanel->SetPadding(FMargin(0));
        EventFeedPanel->SetContent(EventFeedSpot);EventFeedPanel->SetVisibility(ESlateVisibility::Collapsed);
        auto* TopRight=WidgetTree->ConstructWidget<UVerticalBox>();TopRight->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        MatchLinks=WidgetTree->ConstructWidget<UHorizontalBox>();
        ScoreToggle=LDWidgets::Button(WidgetTree,TEXT("战况"),[this](){bBoardPinned=!bBoardPinned;MarkReadModelDirty();},true,TEXT("HUDScoreToggle"));
        auto* MenuButton=LDWidgets::Button(WidgetTree,TEXT("菜单"),[this]()
        {
            if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());Owner&&Owner->RootUI)
            {bBoardPinned=false;Owner->RootUI->ToggleMenu();}
        },true,TEXT("HUDMenu"));
        MatchLinks->AddChildToHorizontalBox(ScoreToggle)->SetPadding(FMargin(0,0,12,0));
        MatchLinks->AddChildToHorizontalBox(MenuButton);
        HudGlassButton(MenuButton);HudGlassButton(ScoreToggle);
        TopRight->AddChildToVerticalBox(MatchLinks)->SetHorizontalAlignment(HAlign_Right);
        if(auto* NoticeSlot=TopRight->AddChildToVerticalBox(SessionNoticePanel)){NoticeSlot->SetHorizontalAlignment(HAlign_Right);NoticeSlot->SetPadding(FMargin(0,6,0,0));}
        auto* ArtSlot=TopRight->AddChildToVerticalBox(ArtPerformancePanel);
        ArtSlot->SetHorizontalAlignment(HAlign_Right);ArtSlot->SetPadding(FMargin(0,0,0,6));
        TopRight->AddChildToVerticalBox(EventFeedPanel)->SetHorizontalAlignment(HAlign_Right);
        TopRight->AddChildToVerticalBox(DevMarkerText)->SetHorizontalAlignment(HAlign_Right);
        TopRight->AddChildToVerticalBox(NetSpikePanel)->SetHorizontalAlignment(HAlign_Right);
        TopRight->AddChildToVerticalBox(DiagnosticsPanel)->SetHorizontalAlignment(HAlign_Right);
        for(UWidget* Below:{static_cast<UWidget*>(DevMarkerText.Get()),static_cast<UWidget*>(NetSpikePanel.Get()),static_cast<UWidget*>(DiagnosticsPanel.Get())})
        {if(auto* BelowSlot=Cast<UVerticalBoxSlot>(Below->Slot)){BelowSlot->SetPadding(FMargin(0,6,0,0));}}
        OnSide(Place(TopRight,FAnchors(1,0),FVector2D(1,0),FVector2D(-HudSafeSide,HudSafeTop)));
        // Settings open from the Back menu (its 设置 entry); the HUD has no separate settings button.

        // Bottom lower-third strip, centred on the screen: the seat block (own jersey number), level and experience, the health
        // figure over its segmented bar, momentum, then Q/W/E | D over their key bands. Weight follows
        // importance: the health figure and the slots lead; the level, numbers and keys stay small. The five stats do not live
        // here (the build ring allocates on its radar; the corner entry shows the unspent points).
        auto* StripRow=WidgetTree->ConstructWidget<UHorizontalBox>();StripRow->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        // The seat block: painted by PaintStrip; it takes hover so its tooltip names the own roster name.
        Portrait=WidgetTree->ConstructWidget<UBorder>();Portrait->SetBrush(FSlateNoResource());Portrait->SetPadding(FMargin(0));
        Portrait->SetVisibility(ESlateVisibility::Visible);
        BodySlot=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("HUDActionBody"));BodySlot->SetWidthOverride(HudSeatW);BodySlot->SetHeightOverride(HudStripH);
        BodySlot->SetContent(Portrait);
        StripRow->AddChildToHorizontalBox(BodySlot)->SetVerticalAlignment(VAlign_Top);
        {
            // Level and experience: a small "LV" over nothing louder than the level figure; the bar's tooltip has the numbers.
            auto* LevelCol=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* LevelLine=WidgetTree->ConstructWidget<UHorizontalBox>();
            UTextBlock* LV=Figure(TEXT("LV"),LDBroadcast::TypeSmall,LDBroadcast::Grey);
            LevelLine->AddChildToHorizontalBox(LV)->SetVerticalAlignment(VAlign_Bottom);
            if(auto* LVSlot=Cast<UHorizontalBoxSlot>(LV->Slot)){LVSlot->SetPadding(FMargin(0,0,6,6));}
            LevelBadgeText=Figure(TEXT(""),LDBroadcast::TypeTitle+4.f,LDBroadcast::White);
            LevelLine->AddChildToHorizontalBox(LevelBadgeText)->SetVerticalAlignment(VAlign_Bottom);
            LevelCol->AddChildToVerticalBox(LevelLine);
            LevelBar=WidgetTree->ConstructWidget<UProgressBar>();
            {
                FProgressBarStyle Style;Style.SetBackgroundImage(FSlateColorBrush(LDBroadcast::White.CopyWithNewOpacity(.18f)))
                    .SetFillImage(FSlateColorBrush(FLinearColor::White)).SetMarqueeImage(FSlateNoResource());
                LevelBar->SetWidgetStyle(Style);LevelBar->SetFillColorAndOpacity(LDBroadcast::White);LevelBar->SetPercent(0);
            }
            LevelCol->AddChildToVerticalBox(Fixed(LevelBar,HudLevelW-10.f,6.f))->SetPadding(FMargin(0,2,0,0));
            LevelColumn=LevelCol;
            StripRow->AddChildToHorizontalBox(Fixed(LevelCol,HudLevelW,0.f))->SetPadding(FMargin(HudSeatGap,0,0,0));
            if(auto* LevelSlot=Cast<UHorizontalBoxSlot>(LevelCol->GetParent()->Slot)){LevelSlot->SetVerticalAlignment(VAlign_Center);}
        }
        {
            // Health (action bar C): the figure with its maximum, momentum ("劲 27", orange) and the regen or shield aside to its
            // right, then the green health bar and under it the orange momentum bar of the same width, a threshold line per
            // installed skill's cost.
            auto* HealthCol=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Numbers=WidgetTree->ConstructWidget<UHorizontalBox>();
            HealthText=Figure(TEXT(""),HudHealthFigure,LDBroadcast::White);
            Numbers->AddChildToHorizontalBox(HealthText)->SetVerticalAlignment(VAlign_Bottom);
            HealthMaxText=Figure(TEXT(""),LDBroadcast::TypeLabel,LDBroadcast::Grey);
            auto* MaxSlot=Numbers->AddChildToHorizontalBox(HealthMaxText);MaxSlot->SetVerticalAlignment(VAlign_Bottom);MaxSlot->SetPadding(FMargin(4,0,0,3));
            Numbers->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            auto* Side=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* MomentumLine=WidgetTree->ConstructWidget<UHorizontalBox>();
            MomentumLabel=Words(LDTerms::Momentum,LDBroadcast::TypeSmall,LDHUDStyle::Momentum,true);
            MomentumLine->AddChildToHorizontalBox(MomentumLabel)->SetVerticalAlignment(VAlign_Center);
            MomentumText=Figure(TEXT(""),LDBroadcast::TypeLabel,LDHUDStyle::Momentum);MomentumText->SetJustification(ETextJustify::Right);
            auto* MomentumFigure=MomentumLine->AddChildToHorizontalBox(MomentumText);MomentumFigure->SetVerticalAlignment(VAlign_Center);MomentumFigure->SetPadding(FMargin(5,0,0,0));
            Side->AddChildToVerticalBox(MomentumLine)->SetHorizontalAlignment(HAlign_Right);
            // The shield and regen aside belongs to health: it says "回血" and stands under the momentum figure, right-aligned.
            HealthRegenText=Figure(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::Grey);HealthRegenText->SetJustification(ETextJustify::Right);
            Side->AddChildToVerticalBox(HealthRegenText)->SetHorizontalAlignment(HAlign_Right);
            auto* SideSlot=Numbers->AddChildToHorizontalBox(Side);SideSlot->SetVerticalAlignment(VAlign_Bottom);SideSlot->SetPadding(FMargin(8,0,0,2));
            // A larger text scale shrinks the row to the column instead of pushing into the slots (no overflow, no scroll).
            HealthCol->AddChildToVerticalBox(LDWidgets::Fit(WidgetTree,Numbers));
            HealthBarSpot=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                // A loss is cut at once (its edge lights up, the white trail follows); a gain shows its full length pale at once
                // and the fill runs up to it.
                const double Now=FPlatformTime::Seconds();
                const auto Since=[Now](double At){return At>=0.?Now-At:-1.;};
                LDBroadcastPaint::FBar Bar;Bar.bLean=true;Bar.Time=Now;Bar.CutAge=Since(OwnFx.HitAt);
                Bar.Fraction=StripPaint.bHealth?float(HealthLead.Advance(StripPaint.Health,Now,9.,true)):0.f;
                if(StripPaint.bHealth&&StripPaint.Health-Bar.Fraction>.002f){Bar.Lead=StripPaint.Health;}Bar.Shield=StripPaint.bHealth?StripPaint.Shield:0.f;
                Bar.ShieldInk=LDHUDStyle::Shield;
                Bar.Trail=StripPaint.bHealth?StripTrail.Advance(StripPaint.Health,Now):-1.f;
                Bar.Fill=StripPaint.HealthInk;Bar.Track=LDHUDStyle::BarTrack;Bar.Segment=StripPaint.HealthSegment;Bar.HeavySegment=StripPaint.HealthHeavy;
                // 10: after the confirmed respawn the bar lights cell by cell, each white first, then its green.
                const double Back=Since(OwnFx.RespawnAt);
                const bool bLighting=StripPaint.bHealth&&Back>=0.&&Back<LDHudBeats::RespawnSeconds();
                if(bLighting){Bar.Fraction=LDHudBeats::RespawnShown(Back,StripPaint.Health);Bar.Lead=-1.f;Bar.Trail=-1.f;}
                const FBox2D Area=Whole(P);
                LDBroadcastPaint::Bar(P,P.Layer,Area,Bar);
                if(bLighting)
                {
                    for(int32 Cell=0;Cell<LDHudBeats::RespawnCells;++Cell)
                    {
                        const float Flash=LDHudBeats::CellFlash(Cell,Back);
                        const float From=float(Cell)/float(LDHudBeats::RespawnCells),To=FMath::Min(float(Cell+1)/float(LDHudBeats::RespawnCells),Bar.Fraction);
                        if(Flash<=0.f||To<=From){continue;}
                        LDBroadcastPaint::Block(P,P.Layer+6,FBox2D(FVector2D(LDBroadcastPaint::BarX(Area,From)+1.,Area.Min.Y),FVector2D(LDBroadcastPaint::BarX(Area,To)-1.,Area.Max.Y)),
                            LDBroadcast::White.CopyWithNewOpacity(.9f*Flash));
                    }
                }
                if(StripPaint.bHealth)
                {
                    const FBox2D Filled(Area.Min,FVector2D(LDBroadcastPaint::BarX(Area,StripPaint.Health+StripPaint.Shield),Area.Max.Y));
                    LDFx::Sheen(P,P.Layer+5,Filled,Since(OwnFx.HealAt),LDInk::Light(.85f),.45,true);
                    LDFx::Sheen(P,P.Layer+5,Area,Since(OwnFx.ShieldAt),LDHUDStyle::Shield.CopyWithNewOpacity(.95f),.4,true);
                    // The shield gives way: the bar's frame flares in its cyan and splinters leave where it ended.
                    LDFx::Burst(P,P.Layer+5,Area,LDHUDStyle::Shield,Since(OwnFx.BreakAt),1.08f,.34,3.f);
                    LDHudFx::Shards(P,P.Layer+6,FVector2D(LDBroadcastPaint::BarX(Area,OwnFx.BreakEnd),Area.GetCenter().Y),LDHUDStyle::Shield,Since(OwnFx.BreakAt));
                    if(bOwnLowHealth){LDBroadcastPaint::FillSlab(P,P.Layer+4,FBox2D(Area.Min,FVector2D(LDBroadcastPaint::BarX(Area,StripPaint.Health),Area.Max.Y)),
                        LDBroadcast::White.CopyWithNewOpacity(.4f*LDFx::Heartbeat(Now)));}
                }
                if(StripPaint.bHealth&&StripPaint.Reclaim>0.f)
                {
                    const FBox2D Box=Whole(P);const double W=Box.GetSize().X;
                    const double From=Box.Min.X+W*FMath::Clamp(StripPaint.Health,0.f,1.f);
                    const double To=Box.Min.X+W*FMath::Clamp(StripPaint.Health+StripPaint.Reclaim,0.f,1.f);
                    if(To>From+1.){LDUIPaint::Edge(P.Elements,P.Layer+3,P.Geometry,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(From,Box.Min.Y),FVector2D(To,Box.Max.Y)),0.f,LDBroadcast::LiveRed.CopyWithNewOpacity(.85f),1.f);}
                }
            }),HudHealthW,HudHealthBarH);
            HealthCol->AddChildToVerticalBox(HealthBarSpot)->SetPadding(FMargin(0,0,0,0));
            MomentumBarSpot=Fixed(Painted(nullptr,[this,Whole](const LDUIPaint::FContext& P)
            {
                const double Now=FPlatformTime::Seconds();
                LDBroadcastPaint::FBar Bar;Bar.Fraction=StripPaint.bMomentum?StripPaint.Momentum:0.f;Bar.Time=Now;
                // What a cast just took stays white for a moment, then runs down to what is left.
                const double SpendAge=OwnFx.SpendAt>=0.?Now-OwnFx.SpendAt:-1.;
                if(StripPaint.bMomentum&&SpendAge>=0.&&SpendAge<.6)
                {Bar.Trail=FMath::Lerp(OwnFx.SpendFrom,StripPaint.Momentum,LDTween::Progress(SpendAge-.28,.32,LDTween::ECurve::EaseIn));}
                Bar.Fill=StripPaint.bEmpowerReady?LDBroadcast::Gold:LDHUDStyle::Momentum;Bar.Track=LDHUDStyle::BarTrack;
                Bar.Thresholds=StripPaint.bMomentum?StripPaint.Thresholds:TArray<float,TInlineAllocator<4>>();
                Bar.Notch=StripPaint.bMomentum?StripPaint.Notch:-1.f;Bar.NotchInk=StripPaint.bEmpowerReady?LDBroadcast::Gold:LDBroadcast::White;
                const FBox2D Area=Whole(P);
                LDBroadcastPaint::Bar(P,P.Layer,Area,Bar);
                if(StripPaint.bMomentum&&OwnFx.GainAt>=0.)
                {LDFx::Sheen(P,P.Layer+5,FBox2D(Area.Min,FVector2D(LDBroadcastPaint::BarX(Area,StripPaint.Momentum),Area.Max.Y)),Now-OwnFx.GainAt,LDInk::Light(.8f),.32,true);}
            }),HudHealthW,HudMomentumBarH);
            HealthCol->AddChildToVerticalBox(MomentumBarSpot)->SetPadding(FMargin(0,4,0,0));
            StripRow->AddChildToHorizontalBox(Fixed(HealthCol,HudHealthW,0.f))->SetPadding(FMargin(HudColGap,0,0,0));
            if(auto* HealthSlot=Cast<UHorizontalBoxSlot>(HealthCol->GetParent()->Slot)){HealthSlot->SetVerticalAlignment(VAlign_Center);}
        }
        for(int32 Index=0;Index<HudActionCount;++Index)
        {
            FLDHUDActionSlot& Entry=ActionSlots.AddDefaulted_GetRef();
            // The face: the icon filling the square on one ink backing under a 2 px rule naming the state, the cooldown mask over
            // it, and fixed zones that never overlap (LDHUD::SlotFaceLayout): the element badge (top-left), the charges
            // (top-right), the main card's emblem (bottom-left), the momentum cost (bottom-right) and the centre's one item. The
            // refusal capsule stands above the slot; the key rides on the band under the face.
            const float FaceSide=HudSlotSide-2.f*LDBroadcast::RuleWidth;
            const LDHUD::FSlotFaceLayout FaceZones=LDHUD::SlotFaceLayout(FaceSide,LDBroadcast::RuleWidth);
            auto* Face=WidgetTree->ConstructWidget<UOverlay>();Face->SetClipping(EWidgetClipping::ClipToBounds);
            auto FillLayer=[](UOverlaySlot* Layer){Layer->SetHorizontalAlignment(HAlign_Fill);Layer->SetVerticalAlignment(VAlign_Fill);};
            // A zone of the face: a corner badge keeps its own size up to the zone's and sits in the zone's corner (Across,
            // Down); a centre item fills the zone with its content centred.
            auto Zoned=[&](UWidget* Item,const FBox2D& Zone,EHorizontalAlignment Across,EVerticalAlignment Down,bool bFill)
            {
                auto* ZoneBox=WidgetTree->ConstructWidget<USizeBox>();ZoneBox->SetVisibility(ESlateVisibility::HitTestInvisible);
                const FVector2D ZoneSize=Zone.GetSize();
                if(bFill){ZoneBox->SetWidthOverride(float(ZoneSize.X));ZoneBox->SetHeightOverride(float(ZoneSize.Y));}
                else{ZoneBox->SetMaxDesiredWidth(float(ZoneSize.X));ZoneBox->SetMaxDesiredHeight(float(ZoneSize.Y));}
                ZoneBox->SetContent(Item);
                if(auto* ItemSlot=Cast<USizeBoxSlot>(Item->Slot))
                {ItemSlot->SetHorizontalAlignment(bFill?HAlign_Center:HAlign_Fill);ItemSlot->SetVerticalAlignment(bFill?VAlign_Center:VAlign_Fill);}
                auto* ZoneLayer=Face->AddChildToOverlay(ZoneBox);ZoneLayer->SetHorizontalAlignment(Across);ZoneLayer->SetVerticalAlignment(Down);
                ZoneLayer->SetPadding(FMargin(Across==HAlign_Right?0.f:float(Zone.Min.X),Down==VAlign_Bottom?0.f:float(Zone.Min.Y),
                    Across==HAlign_Right?float(FaceSide-Zone.Max.X):0.f,Down==VAlign_Bottom?float(FaceSide-Zone.Max.Y):0.f));
                return ZoneBox;
            };
            Entry.Glyph=Words(TEXT(""),LDBroadcast::TypeTitle,LDBroadcast::White,true);Entry.Glyph->SetJustification(ETextJustify::Center);
            // One constant ink backing in every state: the state reads from the mask, the rule and a modest dim, never from a
            // changed square behind the picture.
            Entry.Icon=WidgetTree->ConstructWidget<UBorder>();Entry.Icon->SetBrush(HudRound(0.f,FLinearColor::Transparent,0.f));Entry.Icon->SetBrushColor(LDBroadcast::Ink);
            Entry.Icon->SetHorizontalAlignment(HAlign_Fill);Entry.Icon->SetVerticalAlignment(VAlign_Fill);Entry.Icon->SetPadding(FMargin(0));
            // A charge spent dips the picture inside the face (HUD motion 11): the face keeps it.
            Entry.Icon->SetClipping(EWidgetClipping::ClipToBounds);
            {
                auto* IconFace=WidgetTree->ConstructWidget<UOverlay>();
                // The main element's colour under the line art, so a skill is told by its colour before its picture is read.
                auto* Colour=WidgetTree->ConstructWidget<ULDPaintLayer>();Colour->SetVisibility(ESlateVisibility::HitTestInvisible);
                Colour->Painter=[this,SlotIndex=Index](const LDUIPaint::FContext& P){PaintSlotFace(P,SlotIndex);};
                FillLayer(IconFace->AddChildToOverlay(Colour));
                Entry.Picture=WidgetTree->ConstructWidget<UImage>();Entry.Picture->SetVisibility(ESlateVisibility::Collapsed);
                FillLayer(IconFace->AddChildToOverlay(Entry.Picture));
                auto* GlyphLayer=IconFace->AddChildToOverlay(Entry.Glyph);GlyphLayer->SetHorizontalAlignment(HAlign_Center);GlyphLayer->SetVerticalAlignment(VAlign_Center);
                Entry.Icon->SetContent(IconFace);
            }
            FillLayer(Face->AddChildToOverlay(Entry.Icon));
            auto Chip=[&](UTextBlock*& OutText,const FLinearColor& Ink,const FLinearColor& Fill,bool bFigure,float Px=LDBroadcast::TypeSmall)
            {
                OutText=bFigure?Figure(TEXT(""),Px,Ink):Words(TEXT(""),Px,Ink,true);
                OutText->SetJustification(ETextJustify::Center);
                auto* Border=WidgetTree->ConstructWidget<UBorder>();Border->SetBrush(FSlateColorBrush(FLinearColor::White));Border->SetBrushColor(Fill);
                Border->SetPadding(FMargin(5,0));Border->SetContent(OutText);Border->SetVisibility(ESlateVisibility::Collapsed);
                return Border;
            };
            UTextBlock* ChipText=nullptr;
            // The momentum cost on its own dark corner badge, flush in the bottom-right corner and above the masks (combat HUD
            // review C): momentum orange, grey while the bar is short of it (P3-A: never the danger red); a refused short press
            // flashes the missing momentum there. It is layered in after the mask.
            Entry.CostChip=Chip(ChipText,LDHUDStyle::Momentum,LDBroadcast::Ink.CopyWithNewOpacity(.9f),true);Entry.Cost=ChipText;Entry.CostChip->SetPadding(FMargin(3,0));
            UTextBlock* ControlText=nullptr;
            Entry.ControlChip=Chip(ControlText,LDBroadcast::White,LDBroadcast::LiveRed,false,LDHUD::SlotControlFontPx);Entry.ControlBadge=ControlText;
            Entry.ControlChip->SetPadding(FMargin(3,0));
            {
                UTextBlock* ElementText=nullptr;
                Entry.ElementChip=Chip(ElementText,LDBroadcast::Ink,FLinearColor::Transparent,false);Entry.ElementGlyph=ElementText;
                Entry.ElementChip->SetPadding(FMargin(0));
                auto* ElementFace=WidgetTree->ConstructWidget<UOverlay>();
                Entry.ElementPicture=WidgetTree->ConstructWidget<UImage>();
                Entry.ElementPicture->SetVisibility(ESlateVisibility::Collapsed);
                ElementFace->AddChildToOverlay(Entry.ElementPicture);
                auto* ElementGlyphLayer=ElementFace->AddChildToOverlay(ElementText);ElementGlyphLayer->SetHorizontalAlignment(HAlign_Center);ElementGlyphLayer->SetVerticalAlignment(VAlign_Center);
                Entry.ElementChip->SetContent(ElementFace);
                Zoned(Entry.ElementChip,FaceZones.Element,HAlign_Left,VAlign_Top,false);
            }
            {
                // P3-A: the main card's emblem sits on the face with no black frame; without its imported picture the corner
                // stays empty (no bare character over the icon).
                UTextBlock* EmblemText=nullptr;
                Entry.EmblemChip=Chip(EmblemText,LDBroadcast::White,FLinearColor::Transparent,false);Entry.EmblemGlyph=EmblemText;
                Entry.EmblemChip->SetPadding(FMargin(0));
                auto* EmblemFace=WidgetTree->ConstructWidget<UOverlay>();
                Entry.EmblemPicture=WidgetTree->ConstructWidget<UImage>();
                Entry.EmblemPicture->SetVisibility(ESlateVisibility::Collapsed);
                EmblemFace->AddChildToOverlay(Entry.EmblemPicture);
                auto* EmblemGlyphLayer=EmblemFace->AddChildToOverlay(EmblemText);EmblemGlyphLayer->SetHorizontalAlignment(HAlign_Center);EmblemGlyphLayer->SetVerticalAlignment(VAlign_Center);
                Entry.EmblemChip->SetContent(EmblemFace);
                Zoned(Entry.EmblemChip,FaceZones.Emblem,HAlign_Left,VAlign_Bottom,false);
            }
            UTextBlock* ChargeText=nullptr;
            Entry.ChargeChip=Chip(ChargeText,LDBroadcast::White,LDBroadcast::Ink.CopyWithNewOpacity(.9f),true);Entry.ChargeCount=ChargeText;Entry.ChargeChip->SetPadding(FMargin(4,0));
            Zoned(Entry.ChargeChip,FaceZones.Charge,HAlign_Right,VAlign_Top,false);
            // The cooldown mask goes over the icon and every badge on it, so the whole face reads as cooling; only its
            // remaining time is drawn above the mask.
            Entry.Cooldown=WidgetTree->ConstructWidget<ULDPaintLayer>();
            Entry.Cooldown->Painter=[this,SlotIndex=Index](const LDUIPaint::FContext& P){if(ActionSlots.IsValidIndex(SlotIndex)&&GetWorld()){HudPaintActionMask(P,ActionSlots[SlotIndex],GetWorld()->GetRealTimeSeconds());}};
            Entry.Cooldown->SetVisibility(ESlateVisibility::HitTestInvisible);FillLayer(Face->AddChildToOverlay(Entry.Cooldown));
            Entry.Countdown=Figure(TEXT(""),LDHUD::SlotCooldownFontPx,LDBroadcast::White);Entry.Countdown->SetJustification(ETextJustify::Center);
            Entry.Countdown->SetVisibility(ESlateVisibility::Collapsed);
            Zoned(Entry.Countdown,FaceZones.Centre,HAlign_Left,VAlign_Top,true);
            // P3-A: under a control tag the cooldown's seconds stand beside the tag on the centre's one compact row.
            Entry.EdgeCountdown=Figure(TEXT(""),LDHUD::SlotControlFontPx,LDBroadcast::White);Entry.EdgeCountdown->SetJustification(ETextJustify::Center);
            Entry.EdgeCountdown->SetShadowOffset(FVector2D(1.,1.));Entry.EdgeCountdown->SetShadowColorAndOpacity(LDHUDStyle::Rim);
            Entry.EdgeCountdown->SetVisibility(ESlateVisibility::Collapsed);
            Zoned(Entry.CostChip,FaceZones.Cost,HAlign_Right,VAlign_Bottom,false);
            // A slot not open yet: the rest that opens it in small grey, centred.
            Entry.LockLabel=Figure(TEXT(""),22.f,LDBroadcast::Grey);Entry.LockLabel->SetJustification(ETextJustify::Center);
            Entry.LockLabel->SetVisibility(ESlateVisibility::Collapsed);
            Zoned(Entry.LockLabel,FaceZones.Centre,HAlign_Left,VAlign_Top,true);
            {
                // The control tag and its seconds hold the centre over every other layer (LDHUD::SlotFace).
                auto* ControlRow=WidgetTree->ConstructWidget<UHorizontalBox>();ControlRow->SetVisibility(ESlateVisibility::HitTestInvisible);
                ControlRow->AddChildToHorizontalBox(Entry.ControlChip)->SetVerticalAlignment(VAlign_Center);
                auto* SecondsSlot=ControlRow->AddChildToHorizontalBox(Entry.EdgeCountdown);SecondsSlot->SetVerticalAlignment(VAlign_Center);SecondsSlot->SetPadding(FMargin(3,0,0,0));
                Zoned(ControlRow,FaceZones.Centre,HAlign_Left,VAlign_Top,true);
            }
            Entry.Frame=WidgetTree->ConstructWidget<UBorder>();Entry.Frame->SetPadding(FMargin(LDBroadcast::RuleWidth));
            Entry.Frame->SetHorizontalAlignment(HAlign_Fill);Entry.Frame->SetVerticalAlignment(VAlign_Fill);Entry.Frame->SetContent(Face);
            // The ready flash covers the whole face; neither layer takes input, the button under them does.
            auto* Stack=WidgetTree->ConstructWidget<UOverlay>();
            FillLayer(Stack->AddChildToOverlay(Entry.Frame));
            Entry.Flash=WidgetTree->ConstructWidget<UBorder>();Entry.Flash->SetVisibility(ESlateVisibility::Collapsed);FillLayer(Stack->AddChildToOverlay(Entry.Flash));
            {
                auto* Feedback=WidgetTree->ConstructWidget<ULDPaintLayer>();Feedback->SetVisibility(ESlateVisibility::HitTestInvisible);
                const FVector2D RuleOffset(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth);
                Feedback->Painter=[this,SlotIndex=Index,
                    Capsule=FBox2D(FaceZones.DashCancelCapsule.Min+RuleOffset,FaceZones.DashCancelCapsule.Max+RuleOffset)](const LDUIPaint::FContext& P)
                {
                    if(!ActionSlots.IsValidIndex(SlotIndex)||!GetWorld()){return;}
                    PaintSlotOver(P,SlotIndex,Capsule);
                    HudPaintSlotLight(P,ActionSlots[SlotIndex],GetWorld()->GetRealTimeSeconds());
                    PaintChargeLip(P,SlotIndex,Capsule,GetWorld()->GetRealTimeSeconds());
                };
                FillLayer(Stack->AddChildToOverlay(Feedback));
            }
            // The key band under the face.
            Entry.Key=Figure(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::Ink);Entry.Key->SetJustification(ETextJustify::Center);Entry.Key->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);
            Entry.KeyBand=WidgetTree->ConstructWidget<UBorder>();Entry.KeyBand->SetBrush(FSlateColorBrush(FLinearColor::White));Entry.KeyBand->SetBrushColor(LDBroadcast::White);
            Entry.KeyBand->SetPadding(FMargin(2,0));Entry.KeyBand->SetHorizontalAlignment(HAlign_Center);Entry.KeyBand->SetVerticalAlignment(VAlign_Center);Entry.KeyBand->SetContent(Entry.Key);
            auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();
            Column->AddChildToVerticalBox(Fixed(Stack,HudSlotSide,HudSlotSide));
            Column->AddChildToVerticalBox(Fixed(Entry.KeyBand,HudSlotSide,HudKeyBandH))->SetPadding(FMargin(0,2,0,0));
            // The icon sends exactly what its hotkey sends; Combat decides Self casts and the armed target forms.
            const ELDCombatEntry Activated=HudActionEntries[Index];
            // A Q/W/E slot fires the entry the local slot order puts there; a press that became a drag fires nothing.
            Entry.Button=LDWidgets::Button(WidgetTree,TEXT(""),[this,PC,Activated,Index]()
            {
                if(bDragging&&DragFrom==Index){return;}
                const ELDCombatEntry Fired=Index<3?PC->SkillAtKey[Index]:Activated;
                if(Fired!=ELDCombatEntry::None){PC->ActivateCombatEntry(Fired);}
            },true,HudActionNames[Index]);
            // The face draws every state itself, so the button keeps no chrome of its own.
            auto ButtonStyle=Entry.Button->GetStyle();ButtonStyle.Normal=FSlateNoResource();ButtonStyle.Hovered=FSlateNoResource();ButtonStyle.Pressed=FSlateNoResource();ButtonStyle.Disabled=FSlateNoResource();
            ButtonStyle.NormalPadding=FMargin(0);ButtonStyle.PressedPadding=FMargin(0);Entry.Button->SetStyle(ButtonStyle);
            Entry.Button->SetContent(Column);
            if(UButtonSlot* ColumnSlot=Cast<UButtonSlot>(Column->Slot)){ColumnSlot->SetPadding(FMargin(0));ColumnSlot->SetHorizontalAlignment(HAlign_Fill);ColumnSlot->SetVerticalAlignment(VAlign_Fill);}
            Entry.Box=WidgetTree->ConstructWidget<USizeBox>();Entry.Box->SetWidthOverride(HudSlotSide);Entry.Box->SetHeightOverride(HudSlotSide+2.f+HudKeyBandH);
            Entry.Box->SetRenderTransformPivot(FVector2D(.5f,.4f));
            Entry.Box->SetContent(Entry.Button);
        }
        // Character actives (Q/W/E) and the innate dash (D) are separate groups after the resources.
        for(int32 Index=0;Index<HudActionCount;++Index)
        {
            auto* SlotAt=StripRow->AddChildToHorizontalBox(ActionSlots[Index].Box);
            SlotAt->SetPadding(FMargin(Index==0?HudColGap:Index==3?HudGroupGap:HudSlotGap,HudSlotTop,0,0));SlotAt->SetVerticalAlignment(VAlign_Top);
        }
        Band=WidgetTree->ConstructWidget<UBorder>();Band->SetBrush(FSlateNoResource());Band->SetPadding(FMargin(0));
        Band->SetContent(Painted(StripRow,[this](const LDUIPaint::FContext& P){PaintStrip(P);},FMargin(0,0,HudStripPadR,0)));
        HitPanels.Add(Band);

        // Above the strip: the life line. The stack grows upward from the strip, so a larger text scale never overlaps it. The
        // stat bar is the points' commit queue (its stat cells keep the design order); the build page draws the stat rows.
        auto* BandStack=WidgetTree->ConstructWidget<UVerticalBox>();BandStack->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        StatBar=CreateWidget<ULDStatBar>(PC);
        if(StatBar)
        {
            BandStack->AddChildToVerticalBox(StatBar);
            StatBar->SetVisibility(ESlateVisibility::Collapsed);
        }
        else{UE_LOG(LogLDUI,Error,TEXT("LD_HUD_STAT_BAR_CREATION_FAILED"));}
        LifeText=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::White,true);LifeText->SetVisibility(ESlateVisibility::Collapsed);
        BandStack->AddChildToVerticalBox(LifeText)->SetPadding(FMargin(6,0,0,6));
        if(auto* LifeSlot=Cast<UVerticalBoxSlot>(LifeText->Slot)){LifeSlot->SetHorizontalAlignment(HAlign_Left);}
        {
            // The status row stands on the band over the health column (PaintBarStatus); its height follows its rows.
            auto* BarColumn=WidgetTree->ConstructWidget<UVerticalBox>();BarColumn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
            BarStatusSpot=WidgetTree->ConstructWidget<USizeBox>();BarStatusSpot->SetWidthOverride(HudHealthW);BarStatusSpot->SetHeightOverride(0.f);
            BarStatusSpot->SetContent(Painted(nullptr,[this](const LDUIPaint::FContext& P){PaintBarStatus(P);}));
            BarStatusSpot->SetVisibility(ESlateVisibility::Collapsed);
            auto* RowSlot=BarColumn->AddChildToVerticalBox(BarStatusSpot);RowSlot->SetHorizontalAlignment(HAlign_Left);
            RowSlot->SetPadding(FMargin(HudSeatW+HudSeatGap+HudLevelW+HudColGap,0,0,4));
            BarColumn->AddChildToVerticalBox(Band);
            BandStack->AddChildToVerticalBox(BarColumn)->SetHorizontalAlignment(HAlign_Center);
        }
        Place(BandStack,FAnchors(.5f,1),FVector2D(.5f,1),FVector2D(0,-HudSafeBottom));
        BandBlock=BandStack;
        BandStackBox=BandStack;
        {
            // The on-air moments over everything but the open panels; never hit-tested.
            auto* Moments=WidgetTree->ConstructWidget<ULDPaintLayer>();Moments->Painter=[this](const LDUIPaint::FContext& P){PaintMoments(P);};
            Moments->SetVisibility(ESlateVisibility::HitTestInvisible);
            UCanvasPanelSlot* MomentSlot=Canvas->AddChildToCanvas(Moments);MomentSlot->SetAnchors(FAnchors(0,0,1,1));MomentSlot->SetOffsets(FMargin(0));
            MomentSlot->SetZOrder(13);
        }
        {
            // 通知 ②: the personal lane right above the action bar's stack, PersonalLaneRows rows, the newest at the bottom; each
            // row a lead block (tone ink or a key cap) and one line on an ink slab. Above the build page, never hit-tested.
            PersonalLaneBox=WidgetTree->ConstructWidget<UVerticalBox>();
            PersonalLaneBox->SetVisibility(ESlateVisibility::Collapsed);
            PersonalLaneLines.Reset();PersonalLaneLeads.Reset();PersonalLaneLeadTexts.Reset();PersonalLaneTexts.Reset();
            for(int32 Row=0;Row<PersonalLaneRows;++Row)
            {
                auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
                UTextBlock* LeadText=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::Ink,true);LeadText->SetVisibility(ESlateVisibility::Collapsed);
                auto* Lead=WidgetTree->ConstructWidget<UBorder>();Lead->SetBrush(FSlateColorBrush(FLinearColor::White));Lead->SetBrushColor(LDBroadcast::White);
                Lead->SetPadding(FMargin(5,0));Lead->SetHorizontalAlignment(HAlign_Center);Lead->SetVerticalAlignment(VAlign_Center);Lead->SetContent(LeadText);
                Line->AddChildToHorizontalBox(Lead)->SetVerticalAlignment(VAlign_Fill);
                UTextBlock* LineText=Words(TEXT(""),LDBroadcast::TypeSmall,LDBroadcast::White,true);LineText->SetWrapTextAt(HudLaneWrap);
                // A row is about 32 px at 1080p (combat HUD review §4: 43 -> 32); the lead keeps the tone's ink.
                auto* TextSlot=Line->AddChildToHorizontalBox(LineText);TextSlot->SetPadding(FMargin(12,3,14,3));TextSlot->SetVerticalAlignment(VAlign_Center);
                auto* Card=WidgetTree->ConstructWidget<UBorder>();Card->SetBrush(FSlateColorBrush(FLinearColor::White));
                Card->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.9f));
                Card->SetPadding(FMargin(0));Card->SetContent(Line);Card->SetVisibility(ESlateVisibility::Collapsed);
                PersonalLaneBox->AddChildToVerticalBox(Card)->SetPadding(FMargin(0,2,0,0));
                if(auto* RowSlot=Cast<UVerticalBoxSlot>(Card->Slot)){RowSlot->SetHorizontalAlignment(HAlign_Center);}
                PersonalLaneLines.Add(Card);PersonalLaneLeads.Add(Lead);PersonalLaneLeadTexts.Add(LeadText);PersonalLaneTexts.Add(LineText);
            }
            PersonalLaneSlot=Canvas->AddChildToCanvas(PersonalLaneBox);
            PersonalLaneSlot->SetAnchors(FAnchors(.5f,1.f));PersonalLaneSlot->SetAlignment(FVector2D(.5f,1.f));
            PersonalLaneSlot->SetAutoSize(true);PersonalLaneSlot->SetZOrder(22);
            PersonalLaneSlot->SetPosition(FVector2D(0.f,-HudSafeBottom-HudStripH-HudLaneActionGap));
        }
        {
            // The hovered slot's description (#328 §3 live skill tooltip + Alt/C expandable formula box).
            auto* DetailBox=WidgetTree->ConstructWidget<UVerticalBox>();
            auto FixedWrap=[&](int32 Size){UTextBlock* Line=Text(TEXT(""),Size);Line->SetAutoWrapText(false);Line->SetWrapTextAt(HudDetailWidth-28.f);return Line;};
            ActionDetailName=FixedWrap(LDHUDStyle::TypeLabel);
            {
                // P1-E: the 折算 chip floats over the name row's right end; it takes no room, so nothing under it moves.
                auto* NameRow=WidgetTree->ConstructWidget<UOverlay>();
                NameRow->AddChildToOverlay(ActionDetailName);
                ActionDetailFold=Text(TEXT(""),LDHUDStyle::TypeMicro);ActionDetailFold->SetColorAndOpacity(LDHUDStyle::FoldAmber);
                ActionDetailFoldChip=WidgetTree->ConstructWidget<UBorder>();ActionDetailFoldChip->SetBrush(HudRound(0.f,LDHUDStyle::FoldAmber,1.f));
                ActionDetailFoldChip->SetBrushColor(LDInk::Shade(.85f));ActionDetailFoldChip->SetPadding(FMargin(5,1));
                ActionDetailFoldChip->SetContent(ActionDetailFold);ActionDetailFoldChip->SetVisibility(ESlateVisibility::Collapsed);
                UOverlaySlot* FoldSlot=NameRow->AddChildToOverlay(ActionDetailFoldChip);
                FoldSlot->SetHorizontalAlignment(HAlign_Right);FoldSlot->SetVerticalAlignment(VAlign_Top);
                DetailBox->AddChildToVerticalBox(NameRow);
            }
            ActionDetailSummary=FixedWrap(LDHUDStyle::TypeCaption);ActionDetailSummary->SetColorAndOpacity(LDBroadcast::Orange);DetailBox->AddChildToVerticalBox(ActionDetailSummary)->SetPadding(FMargin(0,2,0,0));
            ActionDetailBody=FixedWrap(LDHUDStyle::TypeBody);DetailBox->AddChildToVerticalBox(ActionDetailBody)->SetPadding(FMargin(0,8,0,0));

            {
                // Each attribute of a formula line in its build-page ink (LDHUD::FormulaMarkup), the rest in its line kind's ink.
                FormulaFont=Text(TEXT(""),LDHUDStyle::TypeTiny)->GetFont();
                ActionFormulaText=WidgetTree->ConstructWidget<URichTextBlock>();
                BuildFormulaStyles(1.f);
                // Its lines are broken by LDHUD::WrapFormulaLine alone: a second wrap could still cut a term.
                ActionFormulaText->SetAutoWrapText(false);ActionFormulaText->SetWrapTextAt(0.f);
            }
            ActionFormulaPanel=WidgetTree->ConstructWidget<UBorder>();
            ActionFormulaPanel->SetBrush(HudRound(0.f,LDInk::Light(.14f),1.f));
            ActionFormulaPanel->SetBrushColor(LDBroadcast::Panel.CopyWithNewOpacity(.96f));
            ActionFormulaPanel->SetPadding(FMargin(10,8));
            ActionFormulaPanel->SetContent(ActionFormulaText);
            ActionFormulaPanel->SetVisibility(ESlateVisibility::Collapsed);
            DetailBox->AddChildToVerticalBox(ActionFormulaPanel)->SetPadding(FMargin(0,8,0,0));

            ActionDetailFooter=FixedWrap(LDHUDStyle::TypeMicro);
            ActionDetailFooter->SetColorAndOpacity(LDBroadcast::Grey);
            ActionDetailFooter->SetVisibility(ESlateVisibility::Collapsed);
            DetailBox->AddChildToVerticalBox(ActionDetailFooter)->SetPadding(FMargin(0,6,0,0));

            auto* DetailPanel=WidgetTree->ConstructWidget<UBorder>();DetailPanel->SetBrush(HudRound(0.f,LDBroadcast::White.CopyWithNewOpacity(.35f),1.f));
            DetailPanel->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.95f));DetailPanel->SetPadding(FMargin(14,12));DetailPanel->SetContent(DetailBox);
            auto* DetailWidth=WidgetTree->ConstructWidget<USizeBox>();DetailWidth->SetWidthOverride(HudDetailWidth);DetailWidth->SetContent(DetailPanel);
            DetailWidth->SetVisibility(ESlateVisibility::Collapsed);
            ActionDetailSlot=Canvas->AddChildToCanvas(DetailWidth);ActionDetailSlot->SetAutoSize(true);ActionDetailSlot->SetAlignment(FVector2D(0,0));ActionDetailSlot->SetZOrder(20);
        }
        // Bottom-right corner: in a DEV test room, the test panel as a key plate. The stat rows and the banked batches' count are
        // the build page's field chip beside the strip (ULDWorkshop); the HUD draws no second one.
        auto* CornerRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        {
            // In a DEV test room only, the test panel.
            auto KeyPlate=[&](const FString& Word,FName Name,TFunction<void()> Callback)
            {
                ULDCommandButton* Button=LDWidgets::Button(WidgetTree,TEXT(""),MoveTemp(Callback),true,Name);
                auto Style=Button->GetStyle();Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();
                Style.Disabled=FSlateNoResource();Style.NormalPadding=FMargin(0);Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
                UTextBlock* Text=Words(Word,LDBroadcast::TypeSmall,LDBroadcast::White,true);
                TWeakObjectPtr<ULDCommandButton> Weak(Button);
                UOverlay* Plate=Slabbed(Text,[Weak](){return Weak.IsValid()&&Weak->IsHovered()?LDBroadcast::Raised:LDBroadcast::Ink.CopyWithNewOpacity(.85f);},FMargin(14,0,14,0));
                if(UOverlaySlot* TextSlot=Cast<UOverlaySlot>(Text->Slot)){TextSlot->SetVerticalAlignment(VAlign_Center);}
                Button->SetContent(Fixed(Plate,0.f,HudCornerH*.78f));
                CornerRow->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0,0,6,0));
                if(auto* PlateSlot=Cast<UHorizontalBoxSlot>(Button->Slot)){PlateSlot->SetVerticalAlignment(VAlign_Bottom);}
                return Button;
            };
            ULDCommandButton* Dev=KeyPlate(TEXT("测试"),TEXT("HUDDevTest"),[PC](){if(PC->RootUI){PC->RootUI->ToggleMainPanel(ELDUIMainPanel::DevTest);}});
            Dev->SetVisibility(ESlateVisibility::Collapsed);
            Commands.Add(TEXT("DevTest"),Dev);
        }
        PromptFrame=WidgetTree->ConstructWidget<UBorder>();PromptFrame->SetBrush(FSlateNoResource());PromptFrame->SetPadding(FMargin(0));PromptFrame->SetContent(CornerRow);
        HitPanels.Add(PromptFrame);
        PromptSlot=Canvas->AddChildToCanvas(PromptFrame);PromptSlot->SetAnchors(FAnchors(1,1));PromptSlot->SetAlignment(FVector2D(1,1));PromptSlot->SetAutoSize(true);
        PromptSlot->SetPosition(FVector2D(-HudSafeSide,-HudSafeBottom));OnSide(PromptSlot);
        {
            // The dragged slot's ghost follows the pointer; it takes no input.
            DragGhostGlyph=Words(TEXT(""),LDBroadcast::TypeTitle,LDBroadcast::White,true);DragGhostGlyph->SetJustification(ETextJustify::Center);
            DragGhost=WidgetTree->ConstructWidget<UBorder>();DragGhost->SetBrush(HudRound(0.f,LDBroadcast::Orange,LDBroadcast::RuleWidth));
            DragGhost->SetHorizontalAlignment(HAlign_Fill);DragGhost->SetVerticalAlignment(VAlign_Fill);
            {
                auto* GhostFace=WidgetTree->ConstructWidget<UOverlay>();
                DragGhostPicture=WidgetTree->ConstructWidget<UImage>();DragGhostPicture->SetVisibility(ESlateVisibility::Collapsed);
                auto* PictureLayer=GhostFace->AddChildToOverlay(DragGhostPicture);PictureLayer->SetHorizontalAlignment(HAlign_Fill);PictureLayer->SetVerticalAlignment(VAlign_Fill);
                auto* GlyphLayer=GhostFace->AddChildToOverlay(DragGhostGlyph);GlyphLayer->SetHorizontalAlignment(HAlign_Center);GlyphLayer->SetVerticalAlignment(VAlign_Center);
                DragGhost->SetContent(GhostFace);
            }
            auto* GhostBox=Fixed(DragGhost,HudSlotSide,HudSlotSide);
            GhostBox->SetRenderOpacity(.8f);GhostBox->SetVisibility(ESlateVisibility::Collapsed);
            DragGhostSlot=Canvas->AddChildToCanvas(GhostBox);DragGhostSlot->SetAutoSize(true);DragGhostSlot->SetAlignment(FVector2D(.5f,.5f));DragGhostSlot->SetZOrder(30);
        }

        // The build page (ULDWorkshop) draws every build decision; the 构筑 panel and the card storage below hold its commands.
        Workshop=CreateWidget<ULDWorkshop>(PC);
        if(Workshop)
        {
            auto* WorkshopSlot=Canvas->AddChildToCanvas(Workshop);WorkshopSlot->SetAnchors(FAnchors(0,0,1,1));WorkshopSlot->SetOffsets(FMargin(0));WorkshopSlot->SetZOrder(7);
            Workshop->Notify=[this](const FString& Notice){PushBuildNotice(Notice);};
            Workshop->OpenPage=[this](){ToggleWorkshop();};
            // The page's side scrims lie under the band, the minimap and the rest of the HUD chrome.
            WorkshopGround=CreateWidget<ULDWorkshopGround>(PC);
            if(WorkshopGround)
            {
                WorkshopGround->Page=Workshop;
                auto* GroundSlot=Canvas->AddChildToCanvas(WorkshopGround);GroundSlot->SetAnchors(FAnchors(0,0,1,1));GroundSlot->SetOffsets(FMargin(0));GroundSlot->SetZOrder(-1);
            }
            BrawlPick=CreateWidget<ULDBrawlPick>(PC);
            if(BrawlPick)
            {
                BrawlPick->Arrange=[this](){bBrawlArrange=true;};
                auto* PickSlot=Canvas->AddChildToCanvas(BrawlPick);PickSlot->SetAnchors(FAnchors(0,0,1,1));PickSlot->SetOffsets(FMargin(0));PickSlot->SetZOrder(8);
            }
        }
        else{UE_LOG(LogLDUI,Error,TEXT("LD_HUD_WORKSHOP_CREATION_FAILED"));}
        // The main panels the root opens one at a time. The 构筑 panel draws nothing (the ring shows its decisions), so only the
        // DEV panel joins the canvas, filling it with a hit-transparent frame so the world beside it keeps its input.
        ChoicesPanel=CreateWidget<ULDChoicesPanel>(PC);
        DevTestPanel=CreateWidget<ULDDevTestPanel>(PC);
        const TPair<ELDUIMainPanel,ULDPanel*> Docked[]={{ELDUIMainPanel::Choices,ChoicesPanel.Get()},{ELDUIMainPanel::DevTest,DevTestPanel.Get()}};
        for(const TPair<ELDUIMainPanel,ULDPanel*>& Entry:Docked)
        {
            if(!Entry.Value){UE_LOG(LogLDUI,Error,TEXT("LD_HUD_PANEL_CREATION_FAILED %d"),int32(Entry.Key));continue;}
            if(Entry.Value==DevTestPanel)
            {auto* PanelSlot=Canvas->AddChildToCanvas(Entry.Value);PanelSlot->SetAnchors(FAnchors(0,0,1,1));PanelSlot->SetOffsets(FMargin(0));PanelSlot->SetZOrder(10);}
            if(PC->RootUI){PC->RootUI->RegisterMainPanel(Entry.Key,Entry.Value);}
        }
        // #227: the card storage's commands (installs, moves, replaces); the ring draws the library and the installed cards.
        Storage=NewObject<ULDComponentStorage>(this);
        Storage->Notify=[this](const FString& Notice){PushBuildNotice(Notice);};
        if(ChoicesPanel){ChoicesPanel->Notify=[this](const FString& Notice){PushBuildNotice(Notice);};}
        // Growth's owning-connection entries; the panels only build commands from the views they showed.
        const TWeakObjectPtr<ALDPlayerController> WeakPC(PC);
        if(ChoicesPanel)
        {
            ChoicesPanel->SubmitBuild=[WeakPC](const FLDBuildCommand& Command,ELDGrowthReason& Reason)->uint64
            {if(ALDPlayerController* Owner=WeakPC.Get()){return Owner->SubmitBuild(Command,Reason);}Reason=ELDGrowthReason::DataNotReady;return 0;};
            ChoicesPanel->PeekRequestId=[WeakPC]()->uint64{const ALDPlayerController* Owner=WeakPC.Get();return Owner?Owner->PeekGrowthRequestId(ELDGrowthFamily::Build):0;};
        }
        if(Storage)
        {
            Storage->SubmitBuild=[WeakPC](const FLDBuildCommand& Command,ELDGrowthReason& Reason)->uint64
            {if(ALDPlayerController* Owner=WeakPC.Get()){return Owner->SubmitBuild(Command,Reason);}Reason=ELDGrowthReason::DataNotReady;return 0;};
            Storage->PeekRequestId=[WeakPC]()->uint64{const ALDPlayerController* Owner=WeakPC.Get();return Owner?Owner->PeekGrowthRequestId(ELDGrowthFamily::Build):0;};
        }
        if(StatBar)
        {
            StatBar->Notify=[this](const FString& Notice){PushBuildNotice(Notice);};
            StatBar->NotifyRefusal=[this](const FString& Notice){PushNotice(Notice,ENoticeTone::Reject);};
            StatBar->SubmitBuild=[WeakPC](const FLDBuildCommand& Command,ELDGrowthReason& Reason)->uint64
            {if(ALDPlayerController* Owner=WeakPC.Get()){return Owner->SubmitBuild(Command,Reason);}Reason=ELDGrowthReason::DataNotReady;return 0;};
            StatBar->PeekRequestId=[WeakPC]()->uint64{const ALDPlayerController* Owner=WeakPC.Get();return Owner?Owner->PeekGrowthRequestId(ELDGrowthFamily::Build):0;};
        }
        if(Workshop){Workshop->Storage=Storage;Workshop->StatBar=StatBar;Workshop->Choices=ChoicesPanel;}
        if(ChoicesPanel)
        {
            const TWeakObjectPtr<ULDWorkshop> WeakWorkshop(Workshop.Get());
        }
        if(StatBar)
        {
            const TWeakObjectPtr<ULDWorkshop> WeakWorkshop(Workshop.Get());
            StatBar->AllocationApplied=[WeakWorkshop](const FLDBuildReceipt& Receipt)
            {if(ULDWorkshop* Current=WeakWorkshop.Get()){Current->AllocationApplied(Receipt);}};
        }
        PC->OnGrowthSubmit.AddUObject(this,&ULDHUD::HandleGrowthSubmit);
        PC->OnBuildReceipt.AddUObject(this,&ULDHUD::HandleBuildReceipt);
        PC->OnRestReady.AddUObject(this,&ULDHUD::HandleRestReady);
        PC->OnSpawnChoice.AddUObject(this,&ULDHUD::HandleSpawnChoice);
        PC->OnDailyVote.AddUObject(this,&ULDHUD::HandleDailyVote);
        if(DevTestPanel)
        {
            // The controller's single DEV test entry; the authority admits and commits every command.
            DevTestPanel->Submit=[WeakPC](ELDDevTestOp Op,int64 Amount,ELDGrowthReason& Reason,FName Definition,uint8 SlotIndex,uint8 Stat)->uint64
            {if(ALDPlayerController* Owner=WeakPC.Get()){return Owner->SubmitDevTest(Op,Amount,Reason,Definition,SlotIndex,Stat);}Reason=ELDGrowthReason::DataNotReady;return 0;};
            PC->OnDevTestResult.AddUObject(this,&ULDHUD::HandleDevTestResult);
        }
    }
    return Super::RebuildWidget();
}
bool ULDHUD::PointerOverUI(bool bAllowMinimapHover) const
{
    if(!IsVisible()||!FSlateApplication::IsInitialized()){return false;}
    return IsUIAt(FSlateApplication::Get().GetCursorPos(),bAllowMinimapHover);
}
TArray<FSlateRect> ULDHUD::WorldLabelReservedAreas(const FGeometry& PaintGeometry) const
{
    TArray<FSlateRect> Areas;
    const auto Add=[&](const UWidget* Widget)
    {
        if(!Widget||!Widget->IsVisible()){return;}
        const FGeometry& Geometry=Widget->GetCachedGeometry();
        const FVector2D TopLeft=PaintGeometry.AbsoluteToLocal(Geometry.LocalToAbsolute(FVector2D::ZeroVector));
        const FVector2D BottomRight=PaintGeometry.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize()));
        Areas.Add(FSlateRect(TopLeft.X,TopLeft.Y,BottomRight.X,BottomRight.Y));
    };
    Add(Band);
    Add(BarStatusSpot);
    Add(PromptFrame);
    Add(TargetCard);
    Add(MatchLinks);
    Add(MapColumn);
    Add(PhaseBanner);
    Add(RestActionsPanel);
    Add(UndoPanel);
    Add(DeathBanner);
    Add(EventFeedPanel);
    Add(PersonalLaneBox);
    // The centre and corner blocks that came later: the scoreboard, an explanation, the vote, the diagnostics and the TurfBar.
    Add(ScorePanel);
    Add(ActionDetailSlot?ActionDetailSlot->Content.Get():nullptr);
    Add(DailyVoteStage);
    Add(DailyResultStrip);
    Add(ArenaLinePanel);
    Add(ArtPerformancePanel);
    Add(NetSpikePanel);
    Add(SessionNoticePanel);
    Add(DiagnosticsPanel);
    if(SpineView().bShown&&TurfBarAbsolute.bIsValid)
    {
        const FVector2D TopLeft=PaintGeometry.AbsoluteToLocal(TurfBarAbsolute.Min),BottomRight=PaintGeometry.AbsoluteToLocal(TurfBarAbsolute.Max);
        Areas.Add(FSlateRect(TopLeft.X,TopLeft.Y,BottomRight.X,BottomRight.Y));
    }
    if(const FBox2D Ring=Workshop?Workshop->RingAbsoluteBounds():FBox2D(ForceInit);Ring.bIsValid)
    {
        const FVector2D TopLeft=PaintGeometry.AbsoluteToLocal(Ring.Min),BottomRight=PaintGeometry.AbsoluteToLocal(Ring.Max);
        Areas.Add(FSlateRect(TopLeft.X,TopLeft.Y,BottomRight.X,BottomRight.Y));
    }
    if(const FBox2D Chip=Workshop?Workshop->ChipAbsoluteBounds():FBox2D(ForceInit);Chip.bIsValid)
    {
        const FVector2D TopLeft=PaintGeometry.AbsoluteToLocal(Chip.Min),BottomRight=PaintGeometry.AbsoluteToLocal(Chip.Max);
        Areas.Add(FSlateRect(TopLeft.X,TopLeft.Y,BottomRight.X,BottomRight.Y));
    }
    if(StageCountPainted.bIsValid&&GFrameCounter-StageCountPaintedFrame<=1)
    {
        const FVector2D TopLeft=PaintGeometry.AbsoluteToLocal(StageCountPainted.Min),BottomRight=PaintGeometry.AbsoluteToLocal(StageCountPainted.Max);
        Areas.Add(FSlateRect(TopLeft.X,TopLeft.Y,BottomRight.X,BottomRight.Y));
    }
    if(CalloutPainted.bIsValid&&GFrameCounter-CalloutPaintedFrame<=1)
    {
        const FVector2D TopLeft=PaintGeometry.AbsoluteToLocal(CalloutPainted.Min),BottomRight=PaintGeometry.AbsoluteToLocal(CalloutPainted.Max);
        Areas.Add(FSlateRect(TopLeft.X,TopLeft.Y,BottomRight.X,BottomRight.Y));
    }
    return Areas;
}
bool ULDHUD::IsBrawlPickShown() const{return BrawlPick&&BrawlPick->IsShown();}
void ULDHUD::PresentBrawlPick(bool bWanted,bool bCovered,const FLDDemoContentDefinitions* Content,const FLDBrawlBoardRow* Me,int32 MySeat,const FLDBrawlBoardRow* Foe,int32 FoeSeat)
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!BrawlPick||!PC){return;}
    if(!bWanted){bBrawlArrange=false;}
    ULDBrawlPick::FInput In;
    In.bShown=bWanted&&!bCovered&&!bBrawlArrange;
    if(In.bShown)
    {
        BrawlPick->Choices=ChoicesPanel;
        In.Page=Workshop;In.Content=Content;In.Keys=HudSlotKeys(*PC);
        In.Me=Me;In.MySeat=MySeat;In.Foe=Foe;In.FoeSeat=FoeSeat;
        if(const FLDProgressionView* Own=PC->ReadOwnProgression();Own&&Own->bValid){In.OwnFamily=Own->BrawlFamily;}
        const TConstArrayView<FName> Picks=LDControlActions::Picks();
        for(int32 Index=0;Index<UE_ARRAY_COUNT(In.PickKeys)&&Index<Picks.Num();++Index){In.PickKeys[Index]=PC->BindingLabel(Picks[Index]);}
    }
    const bool bWas=BrawlPick->IsShown();
    BrawlPick->Present(In);
    if(bWas!=BrawlPick->IsShown()){MarkReadModelDirty();}
}
bool ULDHUD::IsUIAt(FVector2D P,bool bAllowMinimapHover) const
{
    if(Minimap&&Minimap->IsDragging()){return true;}
    // P4-C: the practice room's toggle strip takes its own clicks.
    if(DevTestPanel&&DevTestPanel->IsStripHit(P)){return true;}
    if(MatchLinks&&MatchLinks->IsVisible()&&MatchLinks->GetCachedGeometry().IsUnderLocation(P)){return true;}
    if(BrawlPick&&BrawlPick->IsHit(P)){return true;}
    if(Workshop&&Workshop->IsHit(P)){return true;}
    // The vote's cards and the death view's spawn rows take the pointer; the rest of either lets it through.
    if(DailyVoteStage&&DailyVoteStage->IsVisible())
    {
        if(VoteBuildButton&&VoteBuildButton->GetCachedGeometry().IsUnderLocation(P)){return true;}
        for(const ULDCommandButton* Ballot:DailyVoteCards){if(Ballot&&Ballot->IsVisible()&&Ballot->GetCachedGeometry().IsUnderLocation(P)){return true;}}
    }
    if(DailyVoteChip&&DailyVoteChip->IsVisible()&&DailyVoteChip->GetCachedGeometry().IsUnderLocation(P)){return true;}
    if(DeathBanner&&DeathBanner->IsVisible())
    {
        if(DeathWorkshopButton&&DeathWorkshopButton->IsVisible()&&DeathWorkshopButton->GetCachedGeometry().IsUnderLocation(P)){return true;}
        for(const ULDCommandButton* Choice:SpawnChoiceButtons)
        {if(Choice&&Choice->IsVisible()&&Choice->GetCachedGeometry().IsUnderLocation(P)){return true;}}
    }
    for(const ULDPanel* Open:MainPanels()){if(Open&&Open->IsPanelHit(P)){return true;}}
    for(const auto& Panel:HitPanels)
    {
        if(!Panel||!Panel->IsVisible()||!Panel->GetCachedGeometry().IsUnderLocation(P)){continue;}
        if(bAllowMinimapHover&&Panel.Get()==MapColumn.Get()&&Minimap&&Minimap->IsVisible()
            &&Minimap->GetCachedGeometry().IsUnderLocation(P)){continue;}
        return true;
    }
    return false;
}
TArray<ULDPanel*,TInlineAllocator<4>> ULDHUD::MainPanels() const
{
    TArray<ULDPanel*,TInlineAllocator<4>> Result;
    for(ULDPanel* Panel:{static_cast<ULDPanel*>(ChoicesPanel.Get()),static_cast<ULDPanel*>(DevTestPanel.Get())}){if(Panel){Result.Add(Panel);}}
    return Result;
}
void ULDHUD::ToggleWorkshop()
{
    MarkReadModelDirty();
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->RootUI||!ChoicesPanel){return;}
    // The build page opens anywhere in play: a rest and the death wait change the build, the field only looks (read-only).
    const bool bOpen=ChoicesPanel->IsTrayOpen();
    const bool bReady=Workshop&&Workshop->IsVisible()&&bBuildPageOpenable;
    if(bOpen||bReady){PC->RootUI->ToggleMainPanel(ELDUIMainPanel::Choices);}
}
void ULDHUD::HandleDevTestResult(const FLDDevTestResult& Result)
{
    MarkReadModelDirty();
    if(DevTestPanel){DevTestPanel->HandleResult(Result);}
}
FReply ULDHUD::NativeOnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{return IsUIAt(E.GetScreenSpacePosition())?FReply::Handled():Super::NativeOnMouseButtonDown(G,E);}
FReply ULDHUD::NativeOnPreviewMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{
    const FVector2D At=E.GetScreenSpacePosition();
    // A left press on a filled Q/W/E slot may become a drag (UpdateDrag); the press still reaches the button.
    if(E.GetEffectingButton()==EKeys::LeftMouseButton&&Band&&Band->IsVisible())
    {
        DragFrom=INDEX_NONE;bDragging=false;
        for(int32 Index=0;Index<FMath::Min(3,ActionSlots.Num());++Index)
        {
            const FLDHUDActionSlot& Entry=ActionSlots[Index];
            if(Entry.bHasSource&&Entry.Box&&Entry.Box->GetCachedGeometry().IsUnderLocation(At)){DragFrom=Index;DragStart=At;break;}
        }
    }
    return Super::NativeOnPreviewMouseButtonDown(G,E);
}
void ULDHUD::UpdateDrag()
{
    if(DragFrom==INDEX_NONE||!FSlateApplication::IsInitialized()){return;}
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    UWidget* Ghost=DragGhostSlot?DragGhostSlot->Content.Get():nullptr;
    const FVector2D At=FSlateApplication::Get().GetCursorPos();
    const bool bHeld=FSlateApplication::Get().GetPressedMouseButtons().Contains(EKeys::LeftMouseButton);
    if(!PC||!ActionSlots.IsValidIndex(DragFrom)||!Band||!Band->IsVisible())
    {
        DragFrom=INDEX_NONE;bDragging=false;if(Ghost){Ghost->SetVisibility(ESlateVisibility::Collapsed);}return;
    }
    if(!bDragging&&bHeld&&FVector2D::Distance(At,DragStart)>=HudDragStartPx)
    {
        bDragging=true;
        const FLDHUDActionSlot& From=ActionSlots[DragFrom];
        if(DragGhost){DragGhost->SetBrushColor(From.Icon->GetBrushColor());}
        HudSetText(DragGhostGlyph,From.Glyph->GetText().ToString());
        const bool bPicture=From.Picture->GetVisibility()!=ESlateVisibility::Collapsed;
        if(bPicture){DragGhostPicture->SetBrush(From.Picture->GetBrush());}
        HudSetShown(DragGhostPicture,bPicture,ESlateVisibility::HitTestInvisible);
        HudSetShown(DragGhostGlyph,!bPicture,ESlateVisibility::HitTestInvisible);
        if(Ghost){Ghost->SetVisibility(ESlateVisibility::HitTestInvisible);}
    }
    if(bDragging&&Ghost)
    {
        const FVector2D Place=GetCachedGeometry().AbsoluteToLocal(At);
        if(!DragGhostSlot->GetPosition().Equals(Place,.5f)){DragGhostSlot->SetPosition(Place);}
    }
    if(bHeld){return;}
    if(bDragging)
    {
        // Dropped on another Q/W/E slot: the two trade places.
        for(int32 To=0;To<FMath::Min(3,ActionSlots.Num());++To)
        {
            if(To==DragFrom||!ActionSlots[To].Box->GetCachedGeometry().IsUnderLocation(At)){continue;}
            Swap(PC->SkillAtKey[DragFrom],PC->SkillAtKey[To]);
            for(FLDHUDActionSlot& Changed:ActionSlots){Changed.AppliedLook=-1;Changed.bCooling=false;}
            break;
        }
    }
    DragFrom=INDEX_NONE;bDragging=false;
    if(Ghost){Ghost->SetVisibility(ESlateVisibility::Collapsed);}
}
FReply ULDHUD::NativeOnMouseWheel(const FGeometry& G,const FPointerEvent& E)
{return IsUIAt(E.GetScreenSpacePosition())?FReply::Handled():Super::NativeOnMouseWheel(G,E);}
const FLDDemoContentDefinitions* ULDHUD::DisplayDefinitions()
{
#if WITH_DEV_AUTOMATION_TESTS
    // Under DEV content hot reload each match pins its own snapshot; the labels follow it instead of the first one.
    if(bDisplayContentTried&&LDDemoEntry::IsDevContentReload()){bDisplayContentTried=false;}
#endif
    if(!bDisplayContentTried)
    {
        bDisplayContentTried=true;FString Error;
        if(!LDDemoEntry::LoadRuntimeContent(DisplayContent,Error)||!DisplayContent){DisplayContent.Reset();UE_LOG(LogLDUI,Error,TEXT("LD_HUD_CONTENT_UNAVAILABLE %s"),*Error);}
    }
    return DisplayContent?&DisplayContent->Get():nullptr;
}
void ULDHUD::FreezeForWorldTeardown()
{
    bFrozenForTeardown=true;
    SetHeart(false);
    bDragging=false;
    DragFrom=INDEX_NONE;
    if(Minimap){Minimap->FreezeForWorldTeardown();Minimap->SetVisibility(ESlateVisibility::Collapsed);}
    for(ULDPanel* Open:MainPanels()){if(Open&&Open->IsPanelOpen()){Open->ClosePanel();}}
    SetVisibility(ESlateVisibility::Collapsed);
}

bool ULDHUD::ToggleArtPerformance()
{
    if (!ArtPerformancePanel || bFrozenForTeardown) { return false; }
    const bool bEnabled=!ArtPerformancePanel->IsVisible();
    HudSetShown(ArtPerformancePanel,bEnabled,ESlateVisibility::HitTestInvisible);
    if (bEnabled)
    {
        NextArtSampleAt=FPlatformTime::Seconds()+LDArtPerformance::SampleIntervalSeconds;
        HudSetText(ArtPerformanceText,LDArtPerformance::ReadText(GetOwningLocalPlayer()));
    }
    return bEnabled;
}

void ULDHUD::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_NativeTick);
    Super::NativeTick(Geometry,DeltaSeconds);
    UWorld* World=GetWorld();
    const auto* GI=World?World->GetGameInstance<ULDGameInstance>():nullptr;
    if(bFrozenForTeardown||!World||World->bIsTearingDown||(GI&&GI->IsLeavingWorld(World))){ReleaseAimDecals();return;}
    if(!AimDecals.IsValid()&&FApp::CanEverRender()&&World->IsGameWorld()&&World->GetNetMode()!=NM_DedicatedServer)
    {
        // The aim preview's decals stand on a local actor of their own (ALDAimDecalsActor): never replicated, never hidden.
        FActorSpawnParameters Spawn;
        Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Spawn.ObjectFlags|=RF_Transient;
        Spawn.Owner=GetOwningPlayer();
        if(ALDAimDecalsActor* Carrier=World->SpawnActor<ALDAimDecalsActor>(ALDAimDecalsActor::StaticClass(),FTransform::Identity,Spawn))
        {
            Carrier->SetActorHiddenInGame(false);
            Carrier->Bind(this);
            AimDecals=Carrier;
        }
    }
    UpdateDrag();
    // The stat bar usually sits in a closed flyout, where Slate does not tick it: its queued points still leave on time.
    if(StatBar){StatBar->Pump();}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    ApplySafeInset();
    AnimateCombatFx(FPlatformTime::Seconds(),PC&&PC->Controls&&PC->Controls->bReduceCombatEffects);
    if (!PC || !DiagnosticsPanel) { return; }
    const double Now=FPlatformTime::Seconds();
    if (ArtPerformancePanel && ArtPerformancePanel->IsVisible() && Now>=NextArtSampleAt)
    {
        NextArtSampleAt=Now+LDArtPerformance::SampleIntervalSeconds;
        HudSetText(ArtPerformanceText,LDArtPerformance::ReadText(PC->GetLocalPlayer()));
    }
    // #337 §3.3: automatic compact yellow network spike warning on remote clients (RTT >= 180 ms, Loss >= 5%, or Corrections >= 3/s for >= 2s; hides after 5s calm).
    if (NetSpikePanel)
    {
        if (World->GetNetMode()==NM_Client)
        {
            const auto* Driver=World->GetNetDriver();
            const auto* Connection=Driver?Driver->ServerConnection.Get():nullptr;
            if (Connection && Connection->GetLastRecvAckTime()>0 && NetSpikeTickAt>0 && Now-NetSpikeTickAt>=.25)
            {
                const double Elapsed=Now-NetSpikeTickAt;
                const double RttMs=(Connection->AvgLag>0 ? Connection->AvgLag : Connection->RawPingInSeconds)*1000.;
                const double LossPct=100.*FMath::Max(Connection->GetInLossPercentage().GetLossPercentage(),Connection->GetOutLossPercentage().GetLossPercentage());
                auto* Body=Cast<ALDCharacter>(PC->GetPawn());
                const auto* Movement=Body?Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement()):nullptr;
                const double CorrRate=(Movement && NetSpikeBody.Get()==Body) ? double(Movement->CorrectionCount-NetSpikeCorrections)/Elapsed : 0.;
                NetSpikeBody=Body;
                NetSpikeCorrections=Movement?Movement->CorrectionCount:0;
                NetSpikeTickAt=Now;
                const bool bBad=RttMs>=180. || LossPct>=5. || CorrRate>=3.;
                if (bBad)
                {
                    NetSpikeGoodSince=-1.;
                    if (NetSpikeBadSince<0.) { NetSpikeBadSince=Now; }
                    if (Now-NetSpikeBadSince>=2.)
                    {
                        bNetSpikeShown=true;
                        HudSetText(NetSpikeText,FString::Printf(TEXT("⚠ 网络波动 · %.0f ms · 丢包 %.0f%%"),RttMs,LossPct));
                        if (!bNetSpikeLogged)
                        {
                            bNetSpikeLogged=true;
                            UE_LOG(LogLDMatch,Warning,TEXT("LD_NET_SPIKE rtt_ms=%.0f loss_pct=%.1f corr_per_s=%.1f"),RttMs,LossPct,CorrRate);
                        }
                    }
                }
                else
                {
                    NetSpikeBadSince=-1.;
                    if (bNetSpikeShown)
                    {
                        if (NetSpikeGoodSince<0.) { NetSpikeGoodSince=Now; }
                        else if (Now-NetSpikeGoodSince>=5.) { bNetSpikeShown=false; bNetSpikeLogged=false; }
                    }
                }
            }
            else if (NetSpikeTickAt<=0.)
            {
                NetSpikeTickAt=Now;
                auto* Body=Cast<ALDCharacter>(PC->GetPawn());
                const auto* Movement=Body?Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement()):nullptr;
                NetSpikeBody=Body;
                NetSpikeCorrections=Movement?Movement->CorrectionCount:0;
            }
            HudSetShown(NetSpikePanel,bNetSpikeShown,ESlateVisibility::HitTestInvisible);
        }
        else
        {
            bNetSpikeShown=false;bNetSpikeLogged=false;
            HudSetShown(NetSpikePanel,false,ESlateVisibility::HitTestInvisible);
        }
    }
    RefreshSessionNotice(*PC);
    const bool Network=PC->Controls && PC->Controls->bShowNetworkDiagnostics;
    const bool FPS=PC->Controls && PC->Controls->bShowFPS;
    HudSetShown(DiagnosticsPanel,Network||FPS,ESlateVisibility::HitTestInvisible);
    if (!Network && !FPS)
    {
        DiagnosticsTickAt=-1; FrameDiagnostics={}; DiagnosticsSampleAt=0;
        DiagnosticsBody.Reset(); DiagnosticsCorrections=0;
        return;
    }
    const double Previous=DiagnosticsTickAt;
    DiagnosticsTickAt=Now;
    if (Previous<0 || !FrameDiagnostics.AddFrame(Now-Previous)) { return; }
    // Diagnostics yield first (VISION_AND_UI.md 界面分区与共存): while the event feed or an explanation shares the screen they
    // shrink to one summary line; the full rows return once those clear.
    const bool bCompact=(EventFeedPanel&&EventFeedPanel->IsVisible())||ExplainBox.bIsValid;
    FString Text,Summary;
    if (FPS)
    {
        Text=FString::Printf(TEXT("FPS %.0f · 帧耗时 %.1f ms · 峰值 %.1f ms"),FrameDiagnostics.FPS,FrameDiagnostics.FrameMs,FrameDiagnostics.PeakMs);
        Summary=FString::Printf(TEXT("FPS %.0f"),FrameDiagnostics.FPS);
    }
    if (Network)
    {
        if (!Text.IsEmpty()) { Text+=TEXT("\n"); }
        if (!Summary.IsEmpty()) { Summary+=TEXT(" · "); }
        const auto* Driver=GetWorld()->GetNetDriver();
        const auto* Connection=Driver?Driver->ServerConnection.Get():nullptr;
        if (GetWorld()->GetNetMode()==NM_ListenServer) { Text+=TEXT("本机房主 · 无远端往返延迟"); Summary+=TEXT("本机房主"); }
        else if (!Connection) { Text+=TEXT("网络：未连接"); Summary+=TEXT("网络：未连接"); }
        else if (Connection->GetLastRecvAckTime()<=0) { Text+=TEXT("网络：等待延迟样本"); Summary+=TEXT("网络：等待样本"); }
        else
        {
            const double Ping=Connection->AvgLag>0 ? Connection->AvgLag : Connection->RawPingInSeconds;
            Summary+=FString::Printf(TEXT("RTT %.0f ms · 丢包 %.1f%%"),Ping*1000,
                100*FMath::Max(Connection->GetInLossPercentage().GetLossPercentage(),Connection->GetOutLossPercentage().GetLossPercentage()));
            Text+=FString::Printf(TEXT("延迟 RTT %.0f ms · 抖动 %.1f ms\n丢包 收 %.1f%% / 发 %.1f%% · 未收包 %.1f 秒"),
                Ping*1000,Connection->GetAverageJitterInMS(),
                100*Connection->GetInLossPercentage().GetLossPercentage(),100*Connection->GetOutLossPercentage().GetLossPercentage(),
                FMath::Max(0.,Driver->GetElapsedTime()-Connection->LastReceiveTime));
        }
        auto* Body=Cast<ALDCharacter>(PC->GetPawn());
        const auto* Movement=Body?Cast<ULDCharacterMovementComponent>(Body->GetCharacterMovement()):nullptr;
        if (Movement && !PC->HasAuthority())
        {
            const bool SameBody=DiagnosticsBody.Get()==Body && DiagnosticsSampleAt>0;
            const double Rate=SameBody ? double(Movement->CorrectionCount-DiagnosticsCorrections)/(Now-DiagnosticsSampleAt) : 0.;
            Text+=FString::Printf(TEXT("\n移动校正 %.1f 次/秒 · 最近 %.2f 米"),Rate,Movement->LastCorrectionCm/100.);
            DiagnosticsBody=Body; DiagnosticsCorrections=Movement->CorrectionCount;
        }
        else { DiagnosticsBody.Reset(); DiagnosticsCorrections=0; }
    }
    // Hidden network rows keep no correction baseline, so showing them again starts a fresh rate window.
    else { DiagnosticsBody.Reset(); DiagnosticsCorrections=0; }
    DiagnosticsSampleAt=Now;
    HudSetText(DiagnosticsText,bCompact?Summary:Text);
}

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarLDHudRebuildCauses(TEXT("ld.HUD.RebuildCauses"),0,
    TEXT("1: count why the HUD read model rebuilds and log LD_HUD_REBUILD_CAUSES every 5 s (dev diagnostics)."));
#endif
// The fields of two values of one struct that differ, down to Depth levels into nested structs and equal-length struct
// arrays (the dev rebuild-cause counters).
static void LDHudDevDiff(const UStruct* Struct,const void* A,const void* B,const FString& Prefix,int32 Depth,TArray<FString>& Out)
{
    for(TFieldIterator<FProperty> It(Struct);It;++It)
    {
        if(It->Identical_InContainer(A,B)){continue;}
        const FString Name=Prefix+It->GetName();
        if(Depth>0)
        {
            if(const FStructProperty* Inner=CastField<FStructProperty>(*It))
            {LDHudDevDiff(Inner->Struct,Inner->ContainerPtrToValuePtr<void>(A),Inner->ContainerPtrToValuePtr<void>(B),Name+TEXT("."),Depth-1,Out);continue;}
            if(const FArrayProperty* Array=CastField<FArrayProperty>(*It);Array&&Array->Inner->IsA<FStructProperty>())
            {
                FScriptArrayHelper First(Array,Array->ContainerPtrToValuePtr<void>(A)),Second(Array,Array->ContainerPtrToValuePtr<void>(B));
                if(First.Num()==Second.Num())
                {
                    const UScriptStruct* Row=CastField<FStructProperty>(Array->Inner)->Struct;
                    for(int32 Index=0;Index<First.Num();++Index){LDHudDevDiff(Row,First.GetRawPtr(Index),Second.GetRawPtr(Index),Name+TEXT("[]."),Depth-1,Out);}
                    continue;
                }
            }
        }
        Out.AddUnique(Name);
    }
}
bool ULDHUD::DevCausesOn() const
{
#if !UE_BUILD_SHIPPING
    return CVarLDHudRebuildCauses.GetValueOnGameThread()!=0;
#else
    return false;
#endif
}
void ULDHUD::DevNoteCause(const FString& Cause)
{
    ++DevRebuildCauses.FindOrAdd(Cause);
}
bool ULDHUD::DevLive(int32 Line,bool bLive)
{
    if(bLive&&DevCausesOn()){DevNoteCause(FString::Printf(TEXT("live@LDHUD.cpp:%d"),Line));}
    return bLive;
}
void ULDHUD::DevNoteRebuild(const LDHUD::FReadModelKey& Key,bool bSlotPassOnly)
{
    const double Now=FPlatformTime::Seconds();
    if(DevCausesSince<0.){DevCausesSince=Now;}
    ++(bSlotPassOnly?DevSlotPasses:DevFullBuilds);
    const TCHAR* const Kind=bSlotPassOnly?TEXT("slot"):TEXT("full");
    const LDHUD::FReadModelKey& Last=ReadModelGate.LastKey();
    if(!ReadModelGate.HasLast()){DevNoteCause(FString::Printf(TEXT("%s:gate.first"),Kind));}
    else
    {
        if(ReadModelGate.WasLive()){DevNoteCause(FString::Printf(TEXT("%s:gate.live"),Kind));}
        if(ReadModelGate.OwesSettle()){DevNoteCause(FString::Printf(TEXT("%s:gate.settle"),Kind));}
        if(Key.Clock!=Last.Clock){DevNoteCause(FString::Printf(TEXT("%s:gate.clock"),Kind));}
        const auto Input=[this,Kind](bool bSame,const TCHAR* Name){if(!bSame){DevNoteCause(FString::Printf(TEXT("%s:key.%s"),Kind,Name));}};
        Input(Key.Views==Last.Views,TEXT("Views"));Input(Key.Local==Last.Local,TEXT("Local"));
        Input(Key.CombatReceipts==Last.CombatReceipts,TEXT("CombatReceipts"));Input(Key.Feedback==Last.Feedback,TEXT("Feedback"));
        Input(Key.Frame==Last.Frame,TEXT("Frame"));Input(Key.Interaction==Last.Interaction,TEXT("Interaction"));
        Input(Key.Pointer==Last.Pointer,TEXT("Pointer"));Input(Key.Viewport==Last.Viewport,TEXT("Viewport"));
        Input(Key.TextScale==Last.TextScale,TEXT("TextScale"));
        if(Key.Flags!=Last.Flags){DevNoteCause(FString::Printf(TEXT("%s:key.Flags^%llx"),Kind,Key.Flags^Last.Flags));}
    }
    if(Now-DevCausesSince<5.){return;}
    DevRebuildCauses.ValueSort([](int32 A,int32 B){return A>B;});
    FString Line;
    for(const TPair<FString,int32>& Cause:DevRebuildCauses){Line+=FString::Printf(TEXT(" %s=%d"),*Cause.Key,Cause.Value);}
    UE_LOG(LogLDUI,Display,TEXT("LD_HUD_REBUILD_CAUSES seconds=%.1f samples=%d full=%d slot=%d%s"),Now-DevCausesSince,DevSamples,DevFullBuilds,DevSlotPasses,*Line);
    DevRebuildCauses.Reset();DevSamples=DevFullBuilds=DevSlotPasses=0;DevCausesSince=Now;
}

void ULDHUD::SampleReadModel()
{
    UWorld* World=GetWorld();
    auto* GI=World?World->GetGameInstance<ULDGameInstance>():nullptr;
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const auto* GS=World?World->GetGameState<ALDGameState>():nullptr;
    if(bFrozenForTeardown||!World||World->bIsTearingDown||(GI&&GI->IsLeavingWorld(World))||!PC||!GS||!Band){return;}
    if(GI){GI->NoteCrashMatchState(GS->PublicMatch.Generation,uint8(GS->PublicMatch.Phase),uint8(GS->PublicMatch.Timeline.Step));}
    // Cues follow every sample, including while a menu covers the HUD or the result is shown.
    ObserveAudio(*PC,*GS);
    LDHUD::FReadModelKey Key;
    {TRACE_CPUPROFILER_EVENT_SCOPE(LDHUDReadModelKey);Key=ReadModelKey(*PC,*GS);}
    const bool bDevCauses=DevCausesOn();
    DevSamples+=bDevCauses?1:0;
    if(!ReadModelGate.ShouldRebuild(Key)){return;}
    const bool bSlotPassOnly=ReadModelGate.OnlyLive(Key)&&bReadModelSlotsLive&&!bReadModelOtherLive&&!bReadModelSlotHovered;
    if(bDevCauses){DevNoteRebuild(Key,bSlotPassOnly);}
    // Nothing read changed and only the slot pass moved with time in the last full build (no other part live, no slot's
    // popup open): the slot pass alone. The rest of the build has nothing time-driven to redraw before its next clock bucket
    // or input change, which builds it in full again.
    if(bSlotPassOnly)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUDSlotPass);
        FSlotPassOut Out;
        bReadModelLive=false;
        PresentActionSlots(*PC,SlotPassScopeOf(*PC,*GS,false),Out);
        // A slot come under a still pointer: the next sample builds in full and opens its popup.
        bReadModelSlotHovered=Out.DetailIndex!=INDEX_NONE;
        bReadModelLive=bReadModelSlotsLive||bReadModelSlotHovered;
        ApplyMenuCover(*PC);
        ReadModelGate.Rebuilt(Key,bReadModelLive);
        return;
    }
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUDRebuildReadModel);
    bReadModelClocked=Key.Clock>=0;
    RebuildReadModel(*PC,*GS);
    ApplyMenuCover(*PC);
    ReadModelGate.Rebuilt(Key,bReadModelLive);
}
void ULDHUD::RefreshReadModel()
{
    UWorld* World=GetWorld();
    const auto* GI=World?World->GetGameInstance<ULDGameInstance>():nullptr;
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const auto* GS=World?World->GetGameState<ALDGameState>():nullptr;
    if(bFrozenForTeardown||!World||World->bIsTearingDown||(GI&&GI->IsLeavingWorld(World))||!PC||!GS||!Band){return;}
    ObserveAudio(*PC,*GS);
    bReadModelClocked=false;
    RebuildReadModel(*PC,*GS);
    ApplyMenuCover(*PC);
}
void ULDHUD::ApplyMenuCover(const ALDPlayerController& PC)
{
    // UI-01 (mock B3): the in-match menu is a card at the top centre and the match runs on around it. The build above left
    // the play corners up; the centre layers (target card, rest and vote stacks, scoreboard, death column, hover popup and
    // the painted centre moments) step aside until the card closes, as they do under a full cover.
    const LDHUD::FMenuCover Cover=LDHUD::MenuCover(PC.ControlsUI&&PC.ControlsUI->IsOpen(),PC.RootUI&&PC.RootUI->IsMenuOpen(),PC.RootUI&&PC.RootUI->IsBumperShown());
    bMenuCardCover=Cover.bPlayHud&&!Cover.bCentreLayers&&Band&&Band->IsVisible();
    if(!bMenuCardCover){return;}
    for(UWidget* Hidden:{static_cast<UWidget*>(TargetCard.Get()),static_cast<UWidget*>(RestActionsPanel.Get()),
        static_cast<UWidget*>(UndoPanel.Get()),DailyVoteStage.Get(),DailyResultStrip.Get(),
        static_cast<UWidget*>(ArenaLinePanel.Get()),static_cast<UWidget*>(DeathBanner.Get()),ActionDetailSlot?ActionDetailSlot->Content.Get():nullptr}){HudSetShown(Hidden,false,ESlateVisibility::Visible);}
    // The scoreboard and its blur shade go together (the shade alone would blur the play under the card).
    LDMotion::Snap(ScorePanel,false,ESlateVisibility::HitTestInvisible);
    LDMotion::Snap(ScoreShade,false,ESlateVisibility::HitTestInvisible);
    ExplainBox=FBox2D(ForceInit);ScoreHold=LDHUD::EScoreboardHold::None;bBoardPinned=false;bScoreboardSounded=false;
    bDailyVoteKeys=bDeathViewShown=false;
}
LDHUD::FReadModelKey ULDHUD::ReadModelKey(ALDPlayerController& PC,const ALDGameState& GS)
{
    LDHUD::FReadModelKey Key;
    {
        bool bChanged=false;
        const bool bDev=DevCausesOn();
        const auto Compared=[this,bDev,&bChanged](const TCHAR* Name,auto& Kept,const auto& Now)
        {
            const UScriptStruct* Struct=std::decay_t<decltype(Now)>::StaticStruct();
            if(Struct->CompareScriptStruct(&Kept,&Now,PPF_None)){return;}
            if(bDev)
            {
                TArray<FString> Fields;
                LDHudDevDiff(Struct,&Kept,&Now,FString::Printf(TEXT("seen.%s."),Name),2,Fields);
                for(const FString& Field:Fields){DevNoteCause(Field);}
            }
            Kept=Now;bChanged=true;
        };
        const auto Same=[this,bDev,&bChanged](const TCHAR* Name,auto& Kept,const auto& Now)
        {if(!(Kept==Now)){if(bDev){DevNoteCause(FString::Printf(TEXT("seen.%s"),Name));}Kept=Now;bChanged=true;}};
        FReadModelSeen& Seen=ReadModelSeen;
        Compared(TEXT("Owner"),Seen.Owner,PC.OwnerState);
        // The public match and the lobby advance their revision with every publication (PublishPublicMatch, PublishLobby).
        Same(TEXT("PublicGeneration"),Seen.PublicGeneration,GS.PublicMatch.Generation);Same(TEXT("PublicRevision"),Seen.PublicRevision,GS.PublicMatch.PublicRevision);
        Same(TEXT("LobbyRevision"),Seen.LobbyRevision,GS.DemoLobby.PublicRevision);Same(TEXT("RosterRevision"),Seen.RosterRevision,GS.DemoLobby.RosterRevision);
        Compared(TEXT("Kills"),Seen.Kills,GS.KillFeed);Compared(TEXT("Result"),Seen.Result,GS.MatchResult);Compared(TEXT("Recap"),Seen.Recap,PC.DeathRecap);
        Compared(TEXT("Summary"),Seen.Summary,PC.DamageSummary);
        // Each accepted reaction-assist prompt advances the controller's serial (ClientReactionAssist).
        Same(TEXT("ReactionAssistSerial"),Seen.ReactionAssistSerial,PC.ReactionAssistSerial);
        // Combat replaces its owner view only with a new revision, generation, life or body (ALDCombatDirector::PublishOwnerViews).
        Same(TEXT("CombatGeneration"),Seen.CombatGeneration,PC.CombatView.Generation);Same(TEXT("CombatLife"),Seen.CombatLife,PC.CombatView.Life);
        if(bDev&&Seen.CombatRevision!=PC.CombatView.Revision)
        {
            // What the new owner view carries that the last one did not.
            static TMap<const ULDHUD*,FLDCombatOwnerView> DevCombatSeen;
            FLDCombatOwnerView& Kept=DevCombatSeen.FindOrAdd(this);
            TArray<FString> Fields;
            LDHudDevDiff(FLDCombatOwnerView::StaticStruct(),&Kept,&PC.CombatView,TEXT("combat."),2,Fields);
            for(const FString& Field:Fields){DevNoteCause(Field);}
            Kept=PC.CombatView;
        }
        Same(TEXT("CombatRevision"),Seen.CombatRevision,PC.CombatView.Revision);Same(TEXT("CombatBody"),Seen.bCombatBody,PC.CombatView.bHasBody);
        const auto* Body=Cast<ALDCharacter>(PC.GetPawn());
        Same(TEXT("Body"),Seen.Body,TWeakObjectPtr<const AActor>(Body));Same(TEXT("Presentation"),Seen.Presentation,Body?int32(Body->PresentationKey):-1);
        Same(TEXT("Content"),Seen.Content,static_cast<const void*>(DisplayContent.Get()));
        if(bChanged){++ReadModelViews;}
    }
    Key.Views=ReadModelViews;Key.Local=HashCombineFast(GetTypeHash(ReadModelLocal),PC.GetNoTargetSerial());
    Key.CombatReceipts=PC.CombatReceipts.Serial();Key.Feedback=PC.FeedbackSerial();
    {
        // The target card follows the inspected unit in each new observed frame.
        FLDObservedUnitView Subject;
        if(PC.ReadInspected(Subject))
        {
            const ALDWorldViewRelay* Relay=PC.LocalView();
            Key.Frame=HashCombineFast(GetTypeHash(Subject.Handle),Subject.ObservationEpoch)|(uint64(Relay?Relay->ReadObservedFrame().LocalSerial:0)+1)<<32;
        }
    }
    // Hover and popups change only with the pointer over the HUD or an own status mark over the own bars; moving it over
    // the world is not an input.
    const bool bSlate=FSlateApplication::IsInitialized();
    const FVector2D At=bSlate?FSlateApplication::Get().GetCursorPos():FVector2D(-1,-1);
    if(bSlate&&(PointerOverUI()||OwnStatusHitRects.ContainsByPredicate([&At](const FSlateRect& Mark){return Mark.ContainsPoint(At);})
        ||BarStatusHits.ContainsByPredicate([&At](const TPair<FSlateRect,int32>& Hit){return Hit.Key.ContainsPoint(At);})))
    {
        Key.Interaction=FSlateApplication::Get().GetLastUserInteractionTime();Key.Pointer=At;
    }
    else{Key.Pointer=FVector2D(-1,-1);}
    Key.Viewport=GetCachedGeometry().GetLocalSize();
    Key.TextScale=PC.Controls?PC.Controls->TextScale:1.f;
    {
        uint64 Flags=0;int32 Shift=0;
        const auto Put=[&Flags,&Shift](uint64 Value,int32 Bits){Flags|=(Value&((uint64(1)<<Bits)-1))<<Shift;Shift+=Bits;};
        Put(PC.ControlsUI&&PC.ControlsUI->IsOpen(),1);Put(PC.RootUI&&PC.RootUI->IsMenuOpen(),1);
        Put(PC.RootUI?uint64(PC.RootUI->ActiveMainPanel()):0,8);
        Put(PC.IsWorldInputSuppressed(),1);Put(PC.IsWorldInputCaptured(),1);
        const auto Held=[&PC](const TCHAR* Action){const FKey Bound=PC.BindingKey(Action);return Bound.IsValid()&&PC.IsInputKeyDown(Bound);};
        const bool bAltKey=PC.IsInputKeyDown(EKeys::LeftAlt)||PC.IsInputKeyDown(EKeys::RightAlt);
        Put(Held(TEXT("Details")),1);Put(Held(TEXT("Scoreboard")),1);Put(bAltKey,1);
        ELDCombatEntry Armed=ELDCombatEntry::None;Put(PC.ReadArmedCombatEntry(Armed),1);Put(uint64(Armed),8);
        for(const ELDCombatEntry Entry:PC.SkillAtKey){Put(uint64(Entry),8);}
        Put(PC.BuildBlueprints&&PC.BuildBlueprints->IsViewerOpen(),1);
        Put(ChoicesPanel&&ChoicesPanel->IsPanelOpen(),1);Put(ChoicesPanel&&ChoicesPanel->IsTrayOpen(),1);
        Put(Workshop&&Workshop->IsOpen(),1);Put(bDragging,1);
        Put(PC.Controls&&PC.Controls->bColorblindMode,1);
        int64 NowMs=0;Put(PC.ReadDemoAuthorityTimeMs(NowMs),1);
        // Owner statistics that arrive by RPC (the low bits of their serials are enough to notice a new one).
        Put(PC.BuildStats.Serial,3);
        check(Shift<=64);
        Key.Flags=Flags;
    }
    {
        // Clock texts show while the HUD is up in play; other covered states hold no countdown.
        const FLDPublicMatchView& Public=GS.PublicMatch;
        const bool bPlaying=Public.Generation!=0&&Public.Generation==PC.OwnerState.Match
            &&(Public.Phase==ELDMatchPhase::Rest||Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen);
        const bool bCovered=!LDHUD::MenuCover(PC.ControlsUI&&PC.ControlsUI->IsOpen(),PC.RootUI&&PC.RootUI->IsMenuOpen(),PC.RootUI&&PC.RootUI->IsBumperShown()).bPlayHud;
        Key.Clock=LDHUD::ReadModelClock(GetWorld()->GetRealTimeSeconds(),
            bPlaying&&(!bCovered||(DevTestPanel&&DevTestPanel->IsPanelOpen())));
    }
    return Key;
}
void ULDHUD::RebuildReadModel(ALDPlayerController& PlayerController,const ALDGameState& GameState)
{
    // The slot pass keeps its live mark apart (PresentActionSlots): the build's mark is both, the split decides whether a
    // later sample may run the slot pass alone (SampleReadModel).
    bReadModelSlotsLive=false;bReadModelSlotHovered=false;
    RebuildReadModelSections(PlayerController,GameState);
    bReadModelOtherLive=bReadModelLive;
    bReadModelLive|=bReadModelSlotsLive;
}
void ULDHUD::RebuildReadModelSections(ALDPlayerController& PlayerController,const ALDGameState& GameState)
{
    ALDPlayerController* PC=&PlayerController;const ALDGameState* GS=&GameState;
    bReadModelLive=false;
    const FLDOwnerState& O=PC->OwnerState;const FLDLobbyView& Lobby=GS->DemoLobby;const FLDPublicMatchView& Public=GS->PublicMatch;
    // PublicMatch is the single public phase source; a projection from another generation is never this match.
    const bool bOwnMatch=Public.Generation!=0&&Public.Generation==O.Match;
    const bool Playing=bOwnMatch&&(Public.Phase==ELDMatchPhase::Rest||Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen);
    const bool bResults=bOwnMatch&&Public.Phase==ELDMatchPhase::Results;
    int64 NowMs=0;const bool bClock=PC->ReadDemoAuthorityTimeMs(NowMs);
    const bool bAlive=O.LifePhase==ELDLifePhase::Alive;
    // Local presentation time for fades, flashes and pulses; it is never compared with an authority deadline.
    const double UiNow=GetWorld()->GetRealTimeSeconds();
    {
        // 通知 ②: while the own body is in combat (momentum's measure) gains wait; when the fight is over they are told.
        const FLDDemoContentDefinitions* LaneContent=DisplayDefinitions();
        const bool bOwnCombatView=bOwnMatch&&bAlive&&O.Life!=0&&PC->CombatView.Generation==O.Match&&PC->CombatView.Life==O.Life;
        bLaneInCombat=bClock&&LaneContent&&LDHUD::LaneInCombat(bOwnCombatView?&PC->CombatView:nullptr,LaneContent->Parameters.BuildSafeWindowMs,
            LaneContent->Parameters.Momentum.IdleDelayMs,NowMs);
        if(!bLaneInCombat&&!CalmNotices.IsEmpty()){ReleaseCalmNotices();}
        bReadModelLive|=DevLive(__LINE__,bLaneInCombat&&!CalmNotices.IsEmpty());
    }
    if(bOwnMatch&&bAlive&&O.Life!=0&&bClock&&(LifeSeenMatch!=O.Match||LifeSeenLife!=O.Life)){LifeSeenMatch=O.Match;LifeSeenLife=O.Life;LifeSeenAliveMs=NowMs;}
    // Settings draws its scrim and page above this widget; like the in-match menu card it keeps the play corners
    // (ApplyMenuCover clears the centre after this build) and only the result screen gives way.
    const LDHUD::FMenuCover Cover=LDHUD::MenuCover(PC->ControlsUI&&PC->ControlsUI->IsOpen(),PC->RootUI&&PC->RootUI->IsMenuOpen(),PC->RootUI&&PC->RootUI->IsBumperShown());
    const bool Overlay=!Cover.bResult;
    const bool bShow=Playing&&Cover.bPlayHud;
    if(!Playing)
    {
        // The result replaces gameplay UI: no main panel outlives play (VISION_AND_UI navigation); closing never undoes submitted work.
        for(ULDPanel* Open:MainPanels()){if(Open->IsPanelOpen()){Open->ClosePanel();}}
    }
    if(bOwnMatch&&PC->SlotOrderMatch!=O.Match){PC->ResetSlotOrder(O.Match);}
    // The workshop is the open 构筑 tray's full view; it hides the band (the skill keys still work) and, full screen, the
    // corners it covers. Full screen in a rest's build, payout and return steps and in the own death wait.
    const LDHUD::FDeathView Death=LDHUD::Death(O,bClock,NowMs,Public.Showdown.bStarted&&O.RespawnAtMs<=0,&PC->CombatView);
    const bool bDeathWait=bOwnMatch&&Death.bWaiting;
    const bool bRestPhase=bOwnMatch&&Public.Phase==ELDMatchPhase::Rest;
    const bool bAutoWorkshopPhase=LDWorkshop::FullScreen(bRestPhase,Public.Timeline.Step,bDeathWait);
    LDProgression::EMatchStage BuildStage=bOwnMatch?LDProgression::StageForPublic(Public.Phase,Public.Timeline):LDProgression::EMatchStage::Closed;
    if(BuildStage==LDProgression::EMatchStage::Live && ALDVFXTestGameMode::IsTestWorld(GetWorld()))
    {
        BuildStage=LDProgression::EMatchStage::VFXTestField;
    }
    bBuildPageOpenable=Playing||BuildStage==LDProgression::EMatchStage::VFXTestField;
    // 淫人王 paints its own top bar (LDBrawlHud): the classic score bug and the minimap stand aside there.
    const bool bBrawlWorld=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
    if(const ALDBrawlBoard* Board=bBrawlWorld&&BuildStage!=LDProgression::EMatchStage::Closed?ALDBrawlBoard::Find(GetWorld()):nullptr)
    {
        BuildStage=LDProgression::StageForBrawl(Board->GetView().Stage);
    }
    const bool bWorkshopOpen=bShow&&ChoicesPanel&&ChoicesPanel->IsTrayOpen();
    const bool bFightLinks=bShow&&!bWorkshopOpen&&!bDeathWait&&!bRestPhase;
    HudSetShown(MatchLinks,bFightLinks,ESlateVisibility::SelfHitTestInvisible);
    if(!bFightLinks){bBoardPinned=false;}
    else{HudSetText(Cast<UTextBlock>(ScoreToggle->GetContent()),PC->BindingLabel(TEXT("Scoreboard"))+
        (bBrawlWorld?TEXT("  战绩"):Public.Showdown.bStarted?TEXT("  比分"):TEXT("  战况")));}
    // The build ring grows around the character: the strip, the minimap and the score bug stay in play while it is open.
    // Someone else is on screen: the own body, down until its next ball, has no strip to show.
    HudSetShown(Band,bShow&&!(bBrawlWorld&&PC->IsWatching()),ESlateVisibility::Visible);
    HudSetShown(PromptFrame,bShow&&!bWorkshopOpen,ESlateVisibility::Visible);HudSetShown(MapColumn,bShow&&!bBrawlWorld,ESlateVisibility::Visible);
    HudSetShown(PhaseBanner,bShow&&!bDeathWait&&!bBrawlWorld,ESlateVisibility::SelfHitTestInvisible);
    HudSetShown(ResultPanel,bResults&&!Overlay,ESlateVisibility::Visible);
    if(bResults&&!Overlay){RefreshResult(*PC,*GS);}
    // The rings are world presentation: they follow the match even while a menu covers the HUD.
    SyncGateRings(Public,bOwnMatch);
    SyncBoostRings(Public,bOwnMatch);
    SyncObjectiveRing(Public,bOwnMatch);
    SyncCampDecor(*PC,Public,bOwnMatch);
    SyncRestDummyRing(Public,bOwnMatch?&O.Pacing.RestDummy:nullptr);
    {
        // 画地: the circles the own zone contests read in the own seat ink, on this machine only.
        const int32 OwnSeat=bOwnMatch?LDHUD::SeatOf(Lobby,O.ContenderId):INDEX_NONE;
        const FLinearColor ZoneInk=OwnSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(OwnSeat)):LDBroadcast::Orange;
        const uint8 ZoneMask=bOwnMatch?O.Pacing.ZoneContestMask:0;
        GS->ShowViewerZoneContests(ZoneMask,ZoneInk);
        for(int32 Index=0;Index<ObjectiveRings.Num();++Index)
        {
            ALDShowdownRingMarker* Ring=ObjectiveRings[Index].Get();
            if(!Ring||!Public.Objectives.IsValidIndex(Index)||Public.Objectives[Index].Kind!=ELDObjectiveKind::MiniFlag){continue;}
            const uint8 Bit=FLDOwnerPacingView::ZoneObjectiveBitOf(Public.Objectives[Index].Slot);
            Ring->ShowSafeTint((ZoneMask&Bit)!=0?ZoneInk:ALDShowdownRingMarker::PreviewColor());
        }
    }
    // 首局引导: the first Results phase this client sees ends the guide for good; a new match starts its hints afresh.
    if(bResults&&GuideFinishedMatch!=Public.Generation){GuideFinishedMatch=Public.Generation;LDFirstMatchGuide::MarkMatchFinished();}
    if(bOwnMatch&&GuideMatch!=O.Match)
    {
        GuideMatch=O.Match;GuideActsTold=0;bGuideDeathTold=false;StageHints={};DeathGuide.Reset();
        PersonalNotices.RemoveAll([](const FPersonalNotice& Item){return Item.Tone==ENoticeTone::Stage||Item.Tone==ENoticeTone::Guide;});
        CalmNotices.RemoveAll([](const FCalmNotice& Item){return Item.Tone==ENoticeTone::Guide;});
    }
    if(!bShow)
    {
        if(Workshop){Workshop->Present(ULDWorkshop::FInput());}
        TurfDefense={};
        ReadingEmblem=0;
        if(Storage){Storage->Present(nullptr,O.Match,LDProgression::EMatchStage::Closed,O.LifePhase,nullptr,false);}
        for(UWidget* Hidden:{static_cast<UWidget*>(TargetCard.Get()),static_cast<UWidget*>(PersonalLaneBox.Get()),
            static_cast<UWidget*>(EventFeedPanel.Get()),static_cast<UWidget*>(RestActionsPanel.Get()),static_cast<UWidget*>(UndoPanel.Get()),
            DailyVoteStage.Get(),DailyResultStrip.Get(),static_cast<UWidget*>(ArenaLinePanel.Get()),
            static_cast<UWidget*>(DeathBanner.Get()),ActionDetailSlot?ActionDetailSlot->Content.Get():nullptr}){HudSetShown(Hidden,false,ESlateVisibility::Visible);}
        ExplainBox=FBox2D(ForceInit);
        LeaveCombatPresentation();
        bDailyVoteKeys=bDeathViewShown=false;
        // The winner moment, the result's entrance and the return countdown, and the showdown ring shrinking move with time.
        bReadModelLive=(bResults&&!Overlay&&(ResultShownAt>=0.||bResultTicking))||!GateRings.IsEmpty();
        return;
    }

    const float TextScale=PC->Controls?PC->Controls->TextScale:1;
    if(AppliedScale!=TextScale)
    {
        const float Previous=AppliedScale>0?AppliedScale:1;AppliedScale=TextScale;TArray<UWidget*> All;WidgetTree->GetAllWidgets(All);
        for(auto* W:All){if(auto* Label=Cast<UTextBlock>(W)){auto Font=Label->GetFont();Font.Size=FMath::RoundToInt(Font.Size*TextScale/Previous);Label->SetFont(Font);}}
        // The formula panel is rich text: its styles follow the same scale. The hover popup grows with the text, so its lines
        // keep their length.
        BuildFormulaStyles(TextScale);
        ApplyRichScale(TextScale);
        if(USizeBox* PopupWidth=ActionDetailSlot?Cast<USizeBox>(ActionDetailSlot->Content):nullptr){PopupWidth->SetWidthOverride(HudDetailWidth*TextScale);}
        for(UTextBlock* Line:{ActionDetailName.Get(),ActionDetailSummary.Get(),ActionDetailBody.Get(),ActionDetailFooter.Get()})
        {if(Line){Line->SetWrapTextAt(HudDetailWidth*TextScale-28.f);}}
    }
    // The docked panels own separate widget trees and follow the same preference themselves.
    for(ULDPanel* Docked:MainPanels()){Docked->ApplyTextScale(TextScale);}
    if(Workshop){Workshop->ApplyTextScale(TextScale);}
    const FLDDemoContentDefinitions* Content=DisplayDefinitions();

    // The top-left phase line; while the final field runs, the turf's guidance strip (TurfBar) takes its place.
    const LDHUD::FCircleView Circle=LDHUD::Circle(Public,bClock,NowMs);
    // The rest services panel replaces the rest's top lines; the 构筑 tray in the corner does not.
    const bool bChoicesRestOpen=Public.Phase==ELDMatchPhase::Rest&&ChoicesPanel&&ChoicesPanel->IsPanelOpen()&&!ChoicesPanel->IsTrayOpen();
    const bool bFieldPhase=Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen;
    const FLDCombatOwnerView* OwnCombat=bOwnMatch&&O.Life!=0&&PC->CombatView.Generation==O.Match&&PC->CombatView.Life==O.Life?&PC->CombatView:nullptr;
    LDWorldFeedback::FSample OwnSample;OwnSample.Match=O.Match;OwnSample.Life=O.Life;OwnSample.LifePhase=O.LifePhase;OwnSample.Self=O.ContenderId;OwnSample.OwnCombat=OwnCombat;
    // The same tracker tells the own kills and level-ups for the on-air moments (PaintMoments).
    OwnSample.Progression=PC->ReadOwnProgression();OwnSample.KillFeed=&GS->KillFeed;OwnSample.PublicGeneration=Public.Generation;
    OwnSample.bClock=bClock;OwnSample.NowMs=NowMs;OwnSample.Parameters=Content?&Content->Parameters:nullptr;
    TArray<LDWorldFeedback::FEvent> BodyEvents;OwnHitWatch.Observe(OwnSample,BodyEvents);
    // 12: an own assist is a new public notice naming the own contender among its assisters (server-confirmed); the own growth
    // seen with it is what it really paid (a level-up's own points left out). Its plate waits in the centre queue with the
    // K.O.s, and its motes carry that growth home, so the camp motes and the chip's own flight stay out for it.
    AssistWatch.SampleXP=0;AssistWatch.SamplePoints=0;
    AssistPlainPoints=Content?Content->Parameters.AssistPoints:0;
    if(bOwnMatch)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_AssistWatch);
        const double AssistNow=FPlatformTime::Seconds();
        TArray<FGuid,TInlineAllocator<2>> AssistTrending;
        if(Public.Leader.Leader.IsValid()){AssistTrending.Add(Public.Leader.Leader);}
        if(Public.Leader.RunnerUp.IsValid()){AssistTrending.Add(Public.Leader.RunnerUp);}
        for(const uint64 AssistSerial:AssistWatch.Observe(GS->KillFeed.Generation,GS->KillFeed.Notices,O.ContenderId,AssistTrending,AssistNow))
        {
            const FLDKillNotice* AssistNotice=GS->KillFeed.Notices.FindByPredicate([AssistSerial](const FLDKillNotice& Each){return Each.Serial==AssistSerial;});
            if(!AssistNotice||PendingKillSeats.Num()>=PersonalLaneRows){AssistWatch.Drop(AssistSerial);continue;}
            PendingKillSeats.Add(LDHUD::SeatOf(Lobby,AssistNotice->Victim));
            PendingKillNames.Add(LDHUD::RosterName(Lobby,AssistNotice->Victim));
            FKillShow& AssistShow=PendingKillShows.AddDefaulted_GetRef();
            AssistShow.bAssist=true;AssistShow.AssistSerial=AssistSerial;
        }
        if(const FLDProgressionView* AssistGrowth=OwnSample.Progression;AssistGrowth&&AssistGrowth->bValid)
        {
            int64 AssistLevelPoints=0;
            bool bAssistLevelUp=false;
            for(const LDWorldFeedback::FEvent& Event:BodyEvents)
            {if(Event.Kind==LDWorldFeedback::EKind::LevelUp){AssistLevelPoints+=Event.Amount;bAssistLevelUp=true;}}
            if(LDHudBeats::FAssistWatch::FPay* AssistPaid=AssistWatch.ObserveGrowth(O.Match,AssistGrowth->CumulativeXP,LDWorldFeedback::PointsEarned(*AssistGrowth),
                AssistLevelPoints,bAssistLevelUp,AssistNow))
            {AssistPaid->BarFrom=LevelFraction;}
        }
    }
    // 03: experience without an own kill in the same sample is a camp's (or another field reward's) pay: its motes fly from
    // the camp member that fell in this sample (nearest the own feet; the own body without one) into the level bar, and a
    // level it crosses plays the level-up when the last mote lands.
    const LDWorldFeedback::FEvent* CampPay=BodyEvents.FindByPredicate([](const LDWorldFeedback::FEvent& Event){return Event.Kind==LDWorldFeedback::EKind::Experience;});
    if(CampPay&&BodyEvents.ContainsByPredicate([](const LDWorldFeedback::FEvent& Event){return Event.Kind==LDWorldFeedback::EKind::Kill;})){CampPay=nullptr;}
    // 12: an own assist's pay flies from its plate, not as a camp's.
    if(CampPay&&AssistWatch.SampleXP>0){CampPay=nullptr;}
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_CampReward);
        TMap<FGuid,TPair<FVector,int64>> CampMembers;
        const ALDWorldViewRelay* CampRelay=O.LifePhase==ELDLifePhase::Alive?PC->LocalView():nullptr;
        if(const FLDWorldView* CampFrame=CampRelay?LDMinimapRaster::AuthorizedFrame(true,O.Match,O.Life,CampRelay->ReadObservedFrame()):nullptr)
        {
            for(const FLDObservedUnitView& Unit:CampFrame->Units)
            {if(Unit.Kind==ELDObservedUnitKind::CampMember){CampMembers.Add(Unit.Handle,TPair<FVector,int64>(FVector(Unit.FeetCm),Unit.Health.CurrentP2));}}
        }
        if(CampPay)
        {
            const APawn* CampBody=PC->GetPawn();
            const FVector CampFeet=CampBody?CampBody->GetActorLocation():FVector::ZeroVector;
            double CampBest=TNumericLimits<double>::Max();
            CampRewardFromCm=CampFeet+FVector(0.,0.,120.);
            for(const TPair<FGuid,TPair<FVector,int64>>& Was:CampMembersSeen)
            {
                const TPair<FVector,int64>* Still=CampMembers.Find(Was.Key);
                if(Still&&Still->Value>0){continue;}
                const double Far=FVector::DistSquared2D(Was.Value.Key,CampFeet);
                if(Far<CampBest){CampBest=Far;CampRewardFromCm=Was.Value.Key+FVector(0.,0.,80.);}
            }
            CampRewardAt=FPlatformTime::Seconds();
            CampRewardMotes=LDHudBeats::MotesFor(CampPay->Amount,CampPay->Amount>=LDHudBeats::BigCampXP);
            CampRewardFromFraction=LevelFraction;
            bCampRewardMomentum=OwnFx.GainAt>=CampRewardAt-.25;
            bCampRewardPopped=false;bCampRewardLevelUp=false;
        }
        CampMembersSeen=MoveTemp(CampMembers);
    }
    const bool bCampLevel=CampPay&&CampRewardMotes>0;
    for(const LDWorldFeedback::FEvent& Event:BodyEvents)
    {
        // 淫人王 stages its own knockout (ULDBrawlStage, LDBrawlHud): no K.O. plate, kill sound or kill points beside it.
        if(Event.Kind==LDWorldFeedback::EKind::Kill&&bBrawlWorld)
        {
            // The knockout clears the lane of the fight's refusals.
            PersonalNotices.RemoveAll([](const FPersonalNotice& Shown){return Shown.Tone==ENoticeTone::Reject;});
            continue;
        }
        if(Event.Kind==LDWorldFeedback::EKind::Kill)
        {
            // Layer ①: the K.O. waits its turn for the centre (PendingKillSeats, pumped after the stage card below). The
            // victim's seat comes from the newest public notice naming the own kill.
            const FLDKillNotice* Newest=nullptr;
            for(const FLDKillNotice& Notice:GS->KillFeed.Notices){if(Notice.Killer==O.ContenderId&&(!Newest||Notice.Serial>Newest->Serial)){Newest=&Notice;}}
            // The own kill's own sound, a step higher for each one in a row.
            const int32 Streak=KillStreak.Kill(O.Match,O.Life,FPlatformTime::Seconds());
            {
                UGameInstance* Instance=GetGameInstance();
                if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){Audio->Play(ELDAudioCue::SelfKill,1.f,LDHudNext::StreakPitch(Streak));}
                // 死亡音效: the own kill lands with a crunch under its own sound.
                LDAudioFeel::OwnKill(*this);
            }
            if(PendingKillSeats.Num()<PersonalLaneRows)
            {
                PendingKillSeats.Add(Newest?LDHUD::SeatOf(Lobby,Newest->Victim):INDEX_NONE);
                PendingKillNames.Add(Newest?LDHUD::RosterName(Lobby,Newest->Victim):FString());
                FKillShow& Show=PendingKillShows.AddDefaulted_GetRef();
                Show.Streak=Streak;
                if(Content&&(Public.Timeline.Stage==ELDMatchStage::FinalField||Public.Showdown.bStarted)){
                    const FLDProgressionView* Grown=PC->ReadOwnProgression();
                    Show.Pay=LDHudNext::FinalKillPay(Content->Parameters,Grown&&Grown->bValid&&Grown->Level>=Grown->MaxLevel);
                }
            }
            // FL-10: the segment's last point-paying kill says the rest pay only XP, once per segment. Counted from the own
            // kills this screen saw, so a rejoin may stay silent but never tells it early.
            const uint64 SegmentKey=(uint64(O.Match)<<8)|uint64(uint8(Public.Timeline.FieldSegment));
            if(SegmentKey!=OwnKillSegmentKey){OwnKillSegmentKey=SegmentKey;OwnKillsInSegment=0;}
            const int64 PerSegment=Content?Content->Parameters.KillPointsPerSegment:0;
            // The final field pays no per-segment kill points (its kills pay SHOWDOWN.KillPoints, LDGrowthDirector), so it never
            // says the cap was reached.
            const bool bFinalField=Public.Timeline.Stage==ELDMatchStage::FinalField||Public.Showdown.bStarted;
            if(++OwnKillsInSegment<=PerSegment&&!bFinalField)
            {
                PushNotice(OwnKillsInSegment==PerSegment?LDTerms::KillPointsCapped(PerSegment):LDTerms::KillPointsLeft(PerSegment-OwnKillsInSegment),ENoticeTone::Gain);
            }
        }
        else if(Event.Kind==LDWorldFeedback::EKind::LevelUp)
        {
            LevelFlipAt=FPlatformTime::Seconds();LevelFlipLevel=Event.Level;LevelFlipPoints=Event.Amount;
            // A camp reward's level-up waits for its last mote (the level badge knocks then, AnimateCombatFx).
            if(bCampLevel){LevelFlipAt=CampRewardAt+LDHudBeats::MoteLandAt(CampRewardMotes-1);bCampRewardLevelUp=true;}
            else{LDMotion::Pop(LevelBadgeText,1.7f,.34);}
            // Layer ②: one line with what the level brought; the "+N 点" still flies into the points badge.
            const FString Gains=LDTerms::LevelUpGains(Event.Amount,Event.CardOffers);
            PushNotice(LDTerms::LevelUp(Event.Level)+(Gains.IsEmpty()?FString():TEXT(" · ")+Gains),ENoticeTone::Gain);
        }
    }
    if(BodyEvents.ContainsByPredicate([](const LDWorldFeedback::FEvent& Event){return Event.Kind==LDWorldFeedback::EKind::Experience;}))
    {ExperienceAt=FPlatformTime::Seconds();}
    // 09: a stat point earned at the maximum level (no level-up in the sample).
    if(const FLDProgressionView* OverGrowth=OwnSample.Progression;OverGrowth&&OverGrowth->bValid)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_OverflowWatch);
        const bool bLevelUp=BodyEvents.ContainsByPredicate([](const LDWorldFeedback::FEvent& Event){return Event.Kind==LDWorldFeedback::EKind::LevelUp;});
        Overflow.Observe(O.Match,OverGrowth->Level,OverGrowth->MaxLevel,LDWorldFeedback::PointsEarned(*OverGrowth),bLevelUp,FPlatformTime::Seconds());
    }
    bReadModelLive|=CampRewardAt>=0.&&FPlatformTime::Seconds()-CampRewardAt<LDHudBeats::CampRewardSeconds(CampRewardMotes);
    const bool bOwnHit=BodyEvents.ContainsByPredicate([](const LDWorldFeedback::FEvent& Event)
    {return Event.bOwn&&(Event.Kind==LDWorldFeedback::EKind::DamageTaken||Event.Kind==LDWorldFeedback::EKind::ShieldAbsorbed);});
    const bool bRestPlanning=Public.Phase==ELDMatchPhase::Rest&&Public.Timeline.Step==ELDRestStep::Build;
    HudSetText(PhaseText,Circle.Head);
    // While the final field is open its state moves to the top-centre bar (PaintMoments); the top-left keeps the closure line only.
    {
        // The own feet measure the way to the gate while carrying.
        const APawn* OwnPawn=PC->GetPawn();
        const FVector OwnFeet=OwnPawn?OwnPawn->GetActorLocation():FVector::ZeroVector;
        TurfBarView=bOwnMatch?LDHUD::TurfBar(Public,O.ContenderId,[&Lobby](const FGuid& Id){return LDHUD::SeatOf(Lobby,Id);},bClock,NowMs,
            OwnPawn?&OwnFeet:nullptr):LDHUD::FTurfBarView();
        const TCHAR* Defense=TurfDefense.Observe(Public,O,bClock&&OwnPawn?&OwnFeet:nullptr,NowMs);
        if(*Defense){TurfBarView.Head=Defense;TurfBarView.bGateFeedback=true;}
        else if(TurfBarView.Goal==LDHUD::ETurfGoal::Spray&&bClock&&OwnPawn&&LDHUD::OwnProtected(O,true,NowMs)
            &&FVector::DistSquared2D(OwnFeet,Public.TurfCentreCm)<=FMath::Square(double(Public.TurfRadiusCm)))
        {TurfBarView.Head=LDTerms::SiteProtected;}
        RefreshFieldGuide(*PC,Public,bOwnMatch,bClock,NowMs);
        if(DeliveryJump.Observe(TurfBarView.Goal==LDHUD::ETurfGoal::Deliver&&TurfBarView.bOwnChannel&&bClock?TurfBarView.OwnProgress:-1.f,
            Public.Showdown.DeliverMs,Content?Content->Parameters.TurfDeliverKillAdvanceMs:0,NowMs,FPlatformTime::Seconds()))
        {DeliveryJumpText=LDTerms::DeliveryAdvance(Content->Parameters.TurfDeliverKillAdvanceMs);}
        // A1: the own delivery's last second ticks every quarter, each a step higher.
        {
            const bool bOwnDeliver=TurfBarView.Goal==LDHUD::ETurfGoal::Deliver&&TurfBarView.bOwnChannel&&TurfBarView.bDelivering&&bClock&&TurfBarView.OwnProgress>=0.f;
            const int32 Beat=bOwnDeliver?LDHudNext::DeliverUrgeBeat(TurfBarView.OwnProgress,Public.Showdown.DeliverMs):-1;
            if(Beat>=0&&Beat!=DeliverUrgeBeat)
            {
                UGameInstance* Instance=GetGameInstance();
                if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){Audio->Play(ELDAudioCue::CountdownTick,.8f,LDHudNext::DeliverUrgePitch(Beat));}
                // 07: the bar and its seconds beat with the same ticks (PaintMoments).
                DeliverBeatAt=FPlatformTime::Seconds();
            }
            DeliverUrgeBeat=Beat;ShownDeliverMs=Public.Showdown.DeliverMs;
            // The own delivery landing: the own public score rose.
            const int32 OwnScore=TurfBarView.bShown?TurfBarView.Score:-1;
            if(OwnTurfScoreSeen>=0&&OwnScore>OwnTurfScoreSeen){DeliverDoneAt=FPlatformTime::Seconds();}
            OwnTurfScoreSeen=OwnScore;
        }
        ChannelClock.Reset();
        const bool bCarrying=TurfBarView.bCarrying&&Public.Emblems.Num()==1&&Public.Emblems[0].Carrier==O.ContenderId;
        if(bCarrying&&ReadingEmblem!=0&&ReadingEmblem==Public.Emblems[0].Serial&&!TurfBarView.bDelivering
            &&O.LifePhase==ELDLifePhase::Alive&&bClock&&Public.Emblems[0].ExpireAtMs>NowMs)
        {
            PushNotice(TEXT("交章中断 · 进度清零"),ENoticeTone::Info,LDTerms::GateGlyph);
        }
        ReadingEmblem=bCarrying&&TurfBarView.bDelivering?Public.Emblems[0].Serial:0;
        // Phase 2F: the own carry overheating (8 s without progress) and cooling again are told once each.
        const bool bOwnHot=bCarrying&&TurfBarView.bOwnOverheated;
        if(bOwnHot!=bToldOwnOverheat&&(bOwnHot||bCarrying)){PushNotice(bOwnHot?LDTerms::TurfOwnOverheat:LDTerms::TurfOwnCooled,ENoticeTone::Info,LDTerms::EmblemGlyph);}
        bToldOwnOverheat=bOwnHot;
        // The sonar's footprints: each carried emblem's and the escort box's earlier pulses, fading over one pulse.
        if(SonarMatch!=Public.Generation){SonarEchoes.Reset();SonarMatch=Public.Generation;}
        if(bClock)
        {
            for(const FLDEmblemView& Emblem:Public.Emblems)
            {
                const uint32 WavesBefore=SonarEchoes.Waves;
                SonarEchoes.Observe(Emblem.Serial,Emblem.Carrier.IsValid(),Emblem.PositionCm,Emblem.Ping,NowMs);
                // B2: another carrier's pulse sweeps a wavefront in from its side (the own carry is not told to its carrier).
                if(SonarEchoes.Waves!=WavesBefore&&Emblem.Carrier!=O.ContenderId){SonarWaveFrom=SonarEchoes.WaveAt;SonarWaveAt=FPlatformTime::Seconds();}
            }
            for(const FLDObjectiveView& Goal:Public.Objectives)
            {
                if(Goal.Kind!=ELDObjectiveKind::Escort){continue;}
                const uint32 WavesBefore=SonarEchoes.Waves;
                SonarEchoes.Observe(~uint64(Goal.Serial),Goal.Phase==ELDObjectivePhase::Open&&Goal.Carrier.IsValid(),Goal.BoxCm,Goal.Ping,NowMs);
                if(SonarEchoes.Waves!=WavesBefore&&Goal.Carrier!=O.ContenderId){SonarWaveFrom=SonarEchoes.WaveAt;SonarWaveAt=FPlatformTime::Seconds();}
            }
            bReadModelLive|=DevLive(__LINE__,!SonarEchoes.Echoes.IsEmpty());
        }
        if(TurfBarView.bOwnChannel&&TurfBarView.OwnProgress>=0.f)
        {
            const bool bDelivery=TurfBarView.Goal==LDHUD::ETurfGoal::Deliver;
            const int64 Total=bDelivery?Public.Showdown.DeliverMs:Public.Showdown.SprayMs;
            if(bDelivery&&!TurfBarView.bOwnFrozen&&!TurfBarView.bGateFeedback){TurfBarView.Head=TEXT("正在交章");}
            if(Total>0){ChannelClock=FString::Printf(TEXT("%.1f / %.1f 秒"),TurfBarView.OwnProgress*Total/1000.,Total/1000.);}
        }
        else if(TurfBarView.bGateFeedback&&Public.Emblems.Num()==1&&Public.Emblems[0].bDeliverHeld)
        {
            ChannelClock=FString::Printf(TEXT("%.1f / %.1f 秒"),Public.Emblems[0].DeliverKeptMs/1000.,Public.Showdown.DeliverMs/1000.);
        }
    }
    {
        // The own channel's hold shield breaking (盾在人在 lost) sounds once as it turns from held to broken.
        const LDHUD::EChannelShield Was=TurfChannelShield;
        TurfChannelShield=TurfBarView.bOwnChannel?LDHUD::ChannelShield(OwnCombat):LDHUD::EChannelShield::None;
        if(Was==LDHUD::EChannelShield::Held&&TurfChannelShield==LDHUD::EChannelShield::Broken){LDWidgets::PlayCue(this,ELDAudioCue::MilestoneShieldBreak);}
        // The own spray's can hisses while it runs; another contender's 画地 zone holding it chokes it (TurfPaused).
        const bool bOwnSpray=TurfBarView.Goal==LDHUD::ETurfGoal::Spray&&TurfBarView.bOwnChannel&&!TurfBarView.bOwnFrozen;
        const bool bOwnFrozen=TurfBarView.Goal==LDHUD::ETurfGoal::Spray&&TurfBarView.bOwnChannel&&TurfBarView.bOwnFrozen;
        UAudioComponent* Spraying=SprayLoop.Get();
        if(bOwnSpray&&!Spraying)
        {
            UGameInstance* Instance=GetWorld()?GetWorld()->GetGameInstance():nullptr;
            if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){SprayLoop=Audio->Start(ELDAudioCue::TurfSprayLoop,false,FVector::ZeroVector);}
        }
        else if(!bOwnSpray&&Spraying)
        {
            Spraying->FadeOut(.12f,0.f);
            SprayLoop.Reset();
            if(bOwnFrozen){LDWidgets::PlayCue(this,ELDAudioCue::TurfPaused);}
        }
    }
    {
        // P1-C 圈界预警: the own carrier's delivery circle (a final gate, the F3 dock), from the public facts and his own feet.
        const APawn* RimPawn=PC->GetPawn();
        const bool bRimLive=bOwnMatch&&bClock&&RimPawn&&O.LifePhase==ELDLifePhase::Alive;
        const ACharacter* RimBody=Cast<ACharacter>(RimPawn);
        const FVector RimFeet=RimBody?RimBody->GetActorLocation()-FVector(0,0,RimBody->GetCapsuleComponent()->GetScaledCapsuleHalfHeight())
            :(RimPawn?RimPawn->GetActorLocation():FVector::ZeroVector);
        RimView=bRimLive?LDHUD::RimTether(Public,O.ContenderId,RimFeet,HudRimWarnCm):LDHUD::FRimTether();
        const LDHUD::FRimTether WasShown=RimWatch.Last;
        if(!bRimLive){RimWatch.Reset();}
        else if(RimWatch.Observe(RimView,Public,O.ContenderId,RimFeet))
        {
            // Stepped out: the line snaps where it last ran and the pressure drops.
            RimSnapAt=FPlatformTime::Seconds();
            RimSnapFeet=RimFeet;
            RimSnapCentre=WasShown.CentreCm;
            UGameInstance* Instance=GetWorld()?GetWorld()->GetGameInstance():nullptr;
            if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){Audio->Play(ELDAudioCue::TurfPaused,1.f,HudRimSnapPitch);}
        }
        if(RimSnapAt>=0.&&FPlatformTime::Seconds()-RimSnapAt>HudRimSnapSeconds){RimSnapAt=-1.;}
        // Near the edge the spray can's hiss rises in pitch as the warning (its own take, beside the spray's).
        UAudioComponent* RimHiss=RimLoop.Get();
        if(RimView.bWarn&&!RimHiss)
        {
            UGameInstance* Instance=GetWorld()?GetWorld()->GetGameInstance():nullptr;
            if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr)
            {
                if(UAudioComponent* Started=Audio->Start(ELDAudioCue::TurfSprayLoop,false,FVector::ZeroVector)){Started->SetPitchMultiplier(HudRimWarnPitch);RimLoop=Started;}
            }
        }
        else if(!RimView.bWarn&&RimHiss)
        {
            RimHiss->FadeOut(.08f,0.f);
            RimLoop.Reset();
        }
        bReadModelLive|=DevLive(__LINE__,RimView.bShown||RimSnapAt>=0.);
    }
    bReadModelLive|=DevLive(__LINE__,TurfBarView.bShown);
    const bool bPhaseLine=!TurfBarView.bShown&&!bChoicesRestOpen&&(Public.Phase!=ELDMatchPhase::Development||Public.Showdown.bStarted)&&Public.Phase!=ELDMatchPhase::Rest;
    HudSetShown(PhaseText,bPhaseLine,ESlateVisibility::HitTestInvisible);
    HudSetText(PhaseOwnerText,Circle.Owner);HudSetText(PhaseAsideText,Circle.Aside);
    HudSetShown(PhaseOwnerText,!Circle.Owner.IsEmpty(),ESlateVisibility::HitTestInvisible);HudSetShown(PhaseAsideText,!Circle.Aside.IsEmpty(),ESlateVisibility::HitTestInvisible);
    HudSetShown(PhaseFootRow,bPhaseLine&&!(Circle.Owner.IsEmpty()&&Circle.Aside.IsEmpty()),ESlateVisibility::HitTestInvisible);
    {
        const FLDCommissionView& OwnCommission=O.Pacing.Commission;
        const bool bCommission=bOwnMatch&&bClock&&OwnCommission.IsOpen();
        const LDHUD::FCommissionStrip StripNow=bCommission
            ?LDHUD::CommissionStrip(OwnCommission,OwnCommission.EndsAtT-LDMatchTimeline::FieldNowFromView(Public.Timeline,NowMs)):LDHUD::FCommissionStrip();
        HudSetText(CommissionClockText,StripNow.Clock);HudSetText(CommissionProgressText,StripNow.Progress);
        HudSetShown(CommissionBar,StripNow.IsShown(),ESlateVisibility::Visible);
        if(CommissionBar&&StripNow.Tip!=ShownCommissionTip){ShownCommissionTip=StripNow.Tip;LDWidgets::SetTip(CommissionBar,StripNow.Tip);}
    }
    CircleFraction=Circle.Progress;
    HudSetText(DevMarkerText,!Lobby.DevTestSession&&!Lobby.DevContentReload?FString()
        :FString(Lobby.DevTestSession?TEXT("测试模式"):TEXT("开发房间"))+(Lobby.DevContentReload?TEXT(" · 内容热重载"):TEXT("")));
    HudSetShown(DevMarkerText,Lobby.DevTestSession||Lobby.DevContentReload,ESlateVisibility::HitTestInvisible);
    HudSetShown(CircleSpot,Circle.bProgress&&!TurfBarView.bShown,ESlateVisibility::HitTestInvisible);
    {
        const LDHUD::FTimelineView Timeline=LDHUD::TimelineBanner(Public,O.ContenderId,bClock,NowMs);
        // The score bug carries the beat and its clock; under it only the rest's step (or the closed final field) remains.
        ShownBug=LDHUD::ScoreBug(Public,bClock,NowMs);
        HudSetText(ScoreLabelText,ShownBug.bKnown?ShownBug.Label:FString(TEXT("同步中")));
        HudSetText(ScoreClockText,ShownBug.Clock.IsEmpty()?FString(TEXT("—")):ShownBug.Clock);
        // 07: in its last ten seconds the slab paints the clock itself as flipping figures (LDHudBeats::PaintFlip).
        const int32 ClockLeft=ShownBug.bPaused?-1:LDHudBeats::SecondsOf(ShownBug.Clock);
        const bool bClockFlips=ClockLeft>=0&&ClockLeft<=LDHudBeats::FlipFrom;
        HudSetColor(ScoreClockText,(ShownBug.bUrgent?LDAstra::Bad:FLinearColor::White).CopyWithNewOpacity(bClockFlips?0.f:1.f));
        bReadModelLive|=bClockFlips;
        HudSetShown(ScoreBeatSpot,ShownBug.bKnown,ESlateVisibility::HitTestInvisible);
        // HUD motion batch 3 (PO 2026-12-19): the seat strip is back under the bug in the final field only (the field keeps the
        // 12-15 de-noised bug); each plate carries its public 章数 and the seats stand in that order (LDHudBeats::FScoreRace).
        const bool bTags=(Public.Timeline.Stage==ELDMatchStage::FinalField||Public.Showdown.bStarted)&&!Public.Scores.IsEmpty();
        HudSetShown(ScorePlateSpot,ShownBug.bKnown&&bTags,ESlateVisibility::Visible);
        ShownPlates=LDHUD::SeatPlates(Lobby,Public,GS->KillFeed,O.ContenderId,bClock,NowMs,ALDVFXTestGameMode::IsTestWorld(GetWorld()));
        {
            TArray<LDHudBeats::FSeatScore> Seats;
            for(const LDHUD::FSeatPlateView& Plate:ShownPlates)
            {
                const FLDTurfScoreView* Row=Public.Scores.FindByPredicate([&Plate](const FLDTurfScoreView& Score){return Score.Contender==Plate.ContenderId;});
                Seats.Add({Plate.Seat,Row?Row->Score:0});
            }
            TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_ScoreRace);
            ShownScores=LDHudBeats::RankSeats(Seats);
            if(bTags){ScoreRace.Observe(O.Match,ShownScores,FPlatformTime::Seconds());}else{ScoreRace.Reset();}
            if(bTags!=bScoreTags)
            {
                bScoreTags=bTags;
                if(USizeBox* PlateBox=Cast<USizeBox>(ScorePlateSpot.Get())){PlateBox->SetHeightOverride(bTags?HudBugTaggedH:HudBugPlateH);}
            }
            // 02: the emblem changing hands, from the public emblem only.
            const FLDEmblemView* Emblem=Public.Emblems.Num()==1?&Public.Emblems[0]:nullptr;
            const LDHudBeats::EEmblemChange Change=EmblemWatch.Observe(O.Match,Emblem?Emblem->Serial:0,Emblem?Emblem->Carrier:FGuid(),O.ContenderId,FPlatformTime::Seconds());
            if(Change!=LDHudBeats::EEmblemChange::None)
            {
                HandoffFromSeat=EmblemWatch.From.IsValid()?LDHUD::SeatOf(Lobby,EmblemWatch.From):INDEX_NONE;
                HandoffToSeat=EmblemWatch.To.IsValid()?LDHUD::SeatOf(Lobby,EmblemWatch.To):INDEX_NONE;
                // The spine's plate of the old carrier breaks where it stood.
                HandoffBreakBox=SpinePlateSeat!=INDEX_NONE&&SpinePlateSeat==HandoffFromSeat?SpinePlateBox:FBox2D(ForceInit);
            }
            bReadModelLive|=EmblemWatch.IsPending(FPlatformTime::Seconds())||(EmblemWatch.At>=0.&&FPlatformTime::Seconds()-EmblemWatch.At<LDHudBeats::HandoffSeconds);
        }
        // A downed seat's seconds move with time.
        bReadModelLive|=DevLive(__LINE__,ShownPlates.ContainsByPredicate([](const LDHUD::FSeatPlateView& Plate){return !Plate.RespawnSeconds.IsEmpty();}));
        bReadModelLive|=DevLive(__LINE__,ShownPlates.ContainsByPredicate([](const LDHUD::FSeatPlateView& Seat){return Seat.bRecentKO;}));
        const FString StepLine=Public.Timeline.Stage==ELDMatchStage::Rest
            ?LDHUD::RestStepText(Public.Timeline.Step)+(Public.Timeline.bCountdownPaused?TEXT(" · 计时已暂停"):TEXT(""))
            :Public.Timeline.Stage==ELDMatchStage::FinalField&&!Public.Showdown.bStarted?Timeline.Headline:FString();
        // The open build page owns the top-left column (its title sits where these lines would): the page itself says the step.
        const bool bPageOpen=Workshop&&Workshop->IsOpen();
        HudSetText(TimelineText,StepLine);HudSetShown(TimelineText,!StepLine.IsEmpty()&&!bPageOpen,ESlateVisibility::HitTestInvisible);
        HudSetText(TimelineDetailText,Timeline.Detail);
        HudSetShown(TimelineDetailText,!bPageOpen&&LDHUD::TimelineDetailVisible(Public,Timeline,bChoicesRestOpen),ESlateVisibility::HitTestInvisible);
        // The rest actions exist only in a rest's build step; leaving it drops a wait the server will still answer.
        const bool bRestActions=bRestPlanning;
        if(!bRestActions){bRestReadyInFlight=false;}
        HudPresent(RestActionsPanel,bRestActions,ESlateVisibility::Visible,LDMotion::EFrom::Above,18.f);
        {
            FString UndoLabel;
            const bool bUndo=ChoicesPanel&&bPageOpen&&ChoicesPanel->UndoOffered(UndoLabel)!=ELDBuildCommandKind::None;
            HudPresent(UndoPanel,bUndo,ESlateVisibility::Visible,LDMotion::EFrom::Above,14.f);
            if(bUndo&&UndoButton){HudSetText(Cast<UTextBlock>(UndoButton->GetContent()),UndoLabel);UndoButton->SetIsEnabled(!ChoicesPanel->HasPendingRequest());}
        }
        const FString ReadyLabel=bRestReadyInFlight?TEXT("提交中…"):O.bRestReady?FString(LDTerms::RestReadyCancel):FString(LDTerms::RestReadyCommit);
        if(bRestActions)
        {
            HudSetText(RestReadyCaption,ReadyLabel);
            RestReadyButton->SetIsEnabled(O.bCanRestReady&&!bRestReadyInFlight);
            HudSetShown(RestReadyButton,bRestPlanning,ESlateVisibility::Visible);
            const bool bThisRest=RestAnswerMatch==Public.Generation&&RestAnswerRest==Public.Timeline.RestIndex;
            HudSetText(RestAnswerText,bThisRest?RestAnswer:FString());
            HudSetShown(RestAnswerText,bThisRest&&!RestAnswer.IsEmpty(),ESlateVisibility::HitTestInvisible);
        }
    }
    {
        // APP_SPEC §2.1 hotspots: the vote stage, the closed vote's result strip, the field badge and its warnings.
        const FLDDailyView& Daily=Public.Daily;
        const auto Rule=[Content](ELDDailyModifier Modifier){return Content?LDHUD::DailyDescription(Modifier,Content->Parameters):FString();};
        const bool bRest=Public.Phase==ELDMatchPhase::Rest;
        const bool bVote=bRest&&Daily.bVoteOpen&&!Daily.Candidates.IsEmpty()&&!WinnerMomentActive();
        DailyVoteShown=LDHUD::DailyVote(Daily,Lobby,O.ContenderId,bClock,NowMs,Content?Content->Parameters.Daily.VoteMs:0);
        bRestReadyPrimary=DailyVoteShown.ReadyIsPrimary(O.bRestReady,bVote);
        HudSetColor(RestReadyCaption,bRestReadyPrimary?LDBroadcast::Ink:LDBroadcast::White);
        DailyVoteLines.Reset();
        for(const LDHUD::FDailyCandidateView& Candidate:DailyVoteShown.Candidates){DailyVoteLines.Add(Rule(Candidate.Modifier));}
        // A ballot on its way ends once the own ballot shows, a refusal comes back or the vote closes.
        if(!bVote||DailyVoteShown.Mine==PendingBallot){bDailyBallotPending=false;PendingBallot=INDEX_NONE;}
        // The vote and the build page never show together: the band while the page is closed, over the open page only the
        // chip by the score clock (the Workshop key swaps them while the vote is open).
        // 05: the vote closed with a result while its band was up: the band holds LDHudBeats::RevealSeconds while the winner is
        // stamped and the other cards are cut and fall (PaintMoments, AnimateCombatFx); the result strip comes after it.
        const double RevealNow=FPlatformTime::Seconds();
        if(!bVote&&bDailyOpenShown&&bDailyBandShown&&bRest&&Daily.Result!=ELDDailyModifier::None)
        {
            DailyRevealAt=RevealNow;
            DailyRevealWinner=DailyVoteShown.Candidates.IndexOfByPredicate([&Daily](const LDHUD::FDailyCandidateView& Candidate){return Candidate.Modifier==Daily.Result;});
        }
        bDailyRevealing=DailyRevealAt>=0.&&RevealNow-DailyRevealAt<LDHudBeats::RevealSeconds&&bRest&&!bWorkshopOpen&&DailyRevealWinner!=INDEX_NONE;
        bReadModelLive|=bDailyRevealing;
        const bool bVoteBand=(bVote||bDailyRevealing)&&!bWorkshopOpen;
        bDailyOpenShown=bVote;bDailyBandShown=bVoteBand;
        bDailyHoldsPage=bVote&&DailyVoteShown.bCanVote&&DailyVoteShown.Mine==INDEX_NONE;
        bDailyVoteKeys=DailyVoteShown.KeysVote(bVoteBand&&bVote,bDailyBallotPending);
        const bool bVoteDealt=bVoteBand&&!LDMotion::IsShown(DailyVoteStage);
        if(bVoteDealt){DailyVoteSeen.Reset();DailyVoterLanded.Reset();}
        HudPresent(DailyVoteStage,bVoteBand,ESlateVisibility::SelfHitTestInvisible,LDMotion::EFrom::Above,16.f);
        const bool bVoteChip=bVote&&bWorkshopOpen;
        HudSetShown(DailyVoteChip,bVoteChip,ESlateVisibility::Visible);
        if(bVoteChip){HudSetText(DailyVoteChipText,(DailyVoteShown.Mine==INDEX_NONE?FString(TEXT("投票  ")):FString(TEXT("已投 · 改票  ")))+DailyVoteShown.Countdown);}
        if(bVoteBand)
        {
            HudSetText(DailyVoteSegment,DailyVoteShown.Mine==INDEX_NONE?DailyVoteShown.Subtitle:TEXT("已投票 · 还可以改"));
            HudSetText(DailyVoteClock,DailyVoteShown.Countdown);
            // Under the score bug and under the top-centre block (the rest's ready button).
            float Top=HudVoteTop;
            if(const UWidget* Block=TopCentreSlot?TopCentreSlot->Content.Get():nullptr;Block&&Block->IsVisible())
            {
                const FGeometry& Over=Block->GetCachedGeometry();
                const float Bottom=float(GetCachedGeometry().AbsoluteToLocal(Over.LocalToAbsolute(FVector2D(Over.GetLocalSize()))).Y);
                if(Over.GetLocalSize().Y>1.f){Top=FMath::Max(Top,Bottom+12.f);}
            }
            if(UCanvasPanelSlot* VoteSlot=Cast<UCanvasPanelSlot>(DailyVoteWidth->Slot);VoteSlot&&!VoteSlot->GetPosition().Equals(FVector2D(0.f,Top),.5f))
            {VoteSlot->SetPosition(FVector2D(0.f,FMath::RoundToFloat(Top)));}
        }
        for(int32 Index=0;Index<DailyVoteCards.Num();++Index)
        {
            ULDCommandButton* Ballot=DailyVoteCards[Index];
            const bool bCard=bVoteBand&&DailyVoteShown.Candidates.IsValidIndex(Index);
            HudSetShown(Ballot,bCard,ESlateVisibility::Visible);
            if(!bCard){continue;}
            const bool bEnabled=bVote&&DailyVoteShown.bCanVote&&!bDailyBallotPending;
            if(Ballot->GetIsEnabled()!=bEnabled){Ballot->SetIsEnabled(bEnabled);}
            const LDHUD::FDailyCandidateView& Candidate=DailyVoteShown.Candidates[Index];
            HudSetText(DailyVoteGlyphs[Index],LDTerms::DailyGlyph(Candidate.Modifier));
            {
                const bool bIcon=DailyVoteIcons.IsValidIndex(Index)&&LDUIIcons::Apply(DailyVoteIcons[Index],LDUIIcons::DailyIcon(Candidate.Modifier),6.f,FLinearColor::White,FVector2D(40.,40.));
                if(DailyVoteGlyphChips.IsValidIndex(Index)){HudSetShown(DailyVoteGlyphChips[Index],!bIcon,ESlateVisibility::HitTestInvisible);}
            }
            HudSetText(DailyVoteNames[Index],LDTerms::DailyName(Candidate.Modifier));
            HudSetRich(DailyVoteRules[Index],LDPopup::NumberMarkup(DailyVoteLines.IsValidIndex(Index)?DailyVoteLines[Index]:FString()));
            HudSetText(DailyVoteCounts[Index],FString::FromInt(Candidate.VoterSeats.Num()));
            while(DailyVoteSeen.Num()<=Index){DailyVoteSeen.Add(INDEX_NONE);}
            if(DailyVoteSeen[Index]!=Candidate.VoterSeats.Num())
            {
                if(DailyVoteSeen[Index]!=INDEX_NONE&&DailyVoteSeen[Index]<Candidate.VoterSeats.Num())
                {LDMotion::Pop(DailyVoteCounts[Index]->GetParent(),1.7f,.26);LDWidgets::PlayCue(this,ELDAudioCue::UIPickup);}
                DailyVoteSeen[Index]=Candidate.VoterSeats.Num();
            }
            HudSetColor(DailyVoteCounts[Index],bDailyRevealing&&Index==DailyRevealWinner?LDBroadcast::Gold:Candidate.bLead?LDPopup::Accent:LDPopup::Sub);
            // The keys name the pick keys as bound while they cast the ballot; after it they pick offers again.
            const bool bKey=bDailyVoteKeys&&PC->Controls&&LDControlActions::Picks().IsValidIndex(Index);
            HudSetShown(DailyVoteKeys[Index],bKey,ESlateVisibility::HitTestInvisible);
            if(bKey){HudSetText(HudKeyCaption(DailyVoteKeys[Index]),PC->Controls->Label(LDControlActions::Picks()[Index]));}
        }
        if(bVoteDealt)
        {
            // Dealt one after another, as a card pack is.
            TArray<UWidget*> Deal;
            for(ULDCommandButton* Ballot:DailyVoteCards){if(LDMotion::IsShown(Ballot)){Deal.Add(Ballot);}}
            LDMotion::FPresence How;How.From=LDMotion::EFrom::Below;How.Travel=70.f;How.In=.26;How.Delay=.06;How.Shown=ESlateVisibility::Visible;
            LDMotion::Stagger(Deal,.09,How);
            if(!Deal.IsEmpty()){LDWidgets::PlayCue(this,ELDAudioCue::UIOfferDeal);}
        }
        bReadModelLive|=DevLive(__LINE__,bVote);
        // The result: centred under the rest actions for a moment after the vote closes, then (or at once with the build open)
        // folded into the score bug's badge until the field starts (LDHUD::DailyResultPlace).
        DailyResultShown=FDailyStrip();
        const bool bResult=bRest&&!Daily.bVoteOpen&&Daily.Result!=ELDDailyModifier::None;
        if(!bResult){DailyResultSeenAtS=-1.;DailyResultSeenSegment=INDEX_NONE;DailyResultSeenModifier=ELDDailyModifier::None;}
        else if(DailyResultSeenSegment!=int32(Daily.Segment)||DailyResultSeenModifier!=Daily.Result)
        {
            DailyResultSeenSegment=int32(Daily.Segment);DailyResultSeenModifier=Daily.Result;
            // The centre's moment starts once the reveal's stamp is over.
            DailyResultSeenAtS=(GetWorld()?GetWorld()->GetRealTimeSeconds():0.)+(bDailyRevealing?LDHudBeats::RevealSeconds-(RevealNow-DailyRevealAt):0.);
        }
        // Not before the reveal's stamp is over (its moment starts then).
        const double ResultShownFor=bResult&&GetWorld()?FMath::Max(0.,GetWorld()->GetRealTimeSeconds()-DailyResultSeenAtS):0.;
        const LDHUD::EDailyResultPlace ResultPlace=LDHUD::DailyResultPlace(bRest,Daily.bVoteOpen,Daily.Result,ResultShownFor,bWorkshopOpen);
        // A build opened during the moment ends it: the result does not come back to the centre when the build closes.
        if(ResultPlace==LDHUD::EDailyResultPlace::Badge){DailyResultSeenAtS=-LDHUD::DailyResultCentreSec-1.;}
        FString ResultTally;
        if(bResult)
        {
            DailyResultShown.Modifier=Daily.Result;
            DailyResultShown.Head=LDHUD::DailySegmentLabel(Daily.Segment)+TEXT(" 的热点");
            DailyResultShown.Line=Rule(Daily.Result);
            DailyResultShown.Tally=DailyVoteShown.Tally;
            for(const LDHUD::FDailyCandidateView& Candidate:DailyVoteShown.Candidates)
            {if(Candidate.Modifier==Daily.Result){DailyResultShown.Seats=Candidate.VoterSeats;break;}}
            ResultTally=DailyResultShown.Tally;
        }
        // Folding from the centre, the card flies to its badge (PaintMoments); a page opened over it just takes its place.
        const bool bCentreStrip=ResultPlace==LDHUD::EDailyResultPlace::Centre&&!bDailyRevealing;
        if(bDailyStripShown&&!bCentreStrip&&ResultPlace==LDHUD::EDailyResultPlace::Badge&&!bWorkshopOpen)
        {DailyFlyAt=FPlatformTime::Seconds();DailyFlyModifier=Daily.Result;}
        if(bCentreStrip){HudPresent(DailyResultStrip,true,ESlateVisibility::HitTestInvisible,LDMotion::EFrom::Below,40.f,.24);}
        else{HudSetShown(DailyResultStrip,false,ESlateVisibility::HitTestInvisible);}
        bDailyStripShown=bCentreStrip;
        // The badge beside the clock: the field's live hotspot, or in a rest the folded result of the closed vote; the name
        // and rule (and in a rest the segment it rules and the tally) are its tooltip. The field shows the countdown to a
        // periodic hotspot's next trigger.
        const bool bFolded=ResultPlace==LDHUD::EDailyResultPlace::Badge;
        const ELDDailyModifier Active=bFieldPhase?Daily.Active:ELDDailyModifier::None;
        const ELDDailyModifier Badged=Active!=ELDDailyModifier::None?Active:bFolded?Daily.Result:ELDDailyModifier::None;
        HudSetShown(DailyBadge,Badged!=ELDDailyModifier::None,ESlateVisibility::Visible);
        const FString BadgeTip=Badged==ELDDailyModifier::None?FString()
            :(Active==ELDDailyModifier::None?DailyResultShown.Head+TEXT("\n"):FString())+LDTerms::DailyName(Badged)+TEXT("\n")+Rule(Badged)
                +(Active==ELDDailyModifier::None&&!ResultTally.IsEmpty()?TEXT("\n票数 ")+ResultTally:FString());
        if(Badged!=ShownDailyBadge||BadgeTip!=ShownDailyBadgeTip)
        {
            ShownDailyBadge=Badged;ShownDailyBadgeTip=BadgeTip;
            // The full name (combat HUD review §5): in a fight the pointer is in the world, so a one-character glyph would
            // need a hover nobody makes.
            HudSetText(DailyBadgeGlyph,LDTerms::DailyName(Badged));
            LDUIIcons::Apply(DailyBadgeIcon,LDUIIcons::DailyIcon(Badged),6.f,FLinearColor::White,FVector2D(30.,30.));
            // The square box follows its icon: no empty gap before the name while the texture is missing.
            if(UWidget* IconBox=DailyBadgeIcon->GetParent()){IconBox->SetVisibility(DailyBadgeIcon->GetVisibility()==ESlateVisibility::Collapsed
                ?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);}
            if(DailyBadge){LDWidgets::SetTip(DailyBadge,BadgeTip);}
        }
        {
            // 终局狂潮: the final's second hotspot on its own slab beside the first; it pops with the reveal cue as it joins
            // (not when a screen that joins later first sees it).
            const ELDDailyModifier SecondHot=bFieldPhase?Daily.SecondaryActive:ELDDailyModifier::None;
            HudSetShown(SecondaryDailyBadge,SecondHot!=ELDDailyModifier::None,ESlateVisibility::Visible);
            if(SecondHot!=ShownSecondaryDailyBadge)
            {
                const bool bJoined=SecondHot!=ELDDailyModifier::None&&bClock&&Daily.SecondaryAtMs>0&&NowMs-Daily.SecondaryAtMs<5000;
                ShownSecondaryDailyBadge=SecondHot;
                HudSetText(SecondaryDailyBadgeGlyph,LDTerms::DailyName(SecondHot));
                LDUIIcons::Apply(SecondaryDailyBadgeIcon,LDUIIcons::DailyIcon(SecondHot),6.f,FLinearColor::White,FVector2D(30.,30.));
                if(UWidget* SecondIconBox=SecondaryDailyBadgeIcon?SecondaryDailyBadgeIcon->GetParent():nullptr)
                {SecondIconBox->SetVisibility(SecondaryDailyBadgeIcon->GetVisibility()==ESlateVisibility::Collapsed?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);}
                if(SecondaryDailyBadge)
                {
                    LDWidgets::SetTip(SecondaryDailyBadge,SecondHot==ELDDailyModifier::None?FString()
                        :LDTerms::OvertimeDailyLine(SecondHot)+TEXT("\n")+Rule(SecondHot));
                }
                if(bJoined){LDMotion::Pop(SecondaryDailyBadge,1.3f,.28);LDWidgets::PlayCue(this,ELDAudioCue::DailyReveal);}
            }
        }
        {
            // The open arena's own line (owner-only figures) while the own foot stands in its open F2 circle; never in the final
            // field (Phase 4 A1); the build page covers it.
            const FString Arena=LDHUD::ArenaLine(Public,O.Pacing);
            HudSetText(ArenaLineText,Arena);
            HudSetShown(ArenaLinePanel,!Arena.IsEmpty()&&!bWorkshopOpen,ESlateVisibility::HitTestInvisible);
        }
        // MAX_int64 is a paused field (no due time): no clock then.
        const bool bTrigger=Active!=ELDDailyModifier::None&&bClock&&Daily.NextTriggerAtMs>NowMs&&Daily.NextTriggerAtMs<MAX_int64;
        HudSetText(DailyBadgeClock,bTrigger?LDHUD::Clock(Daily.NextTriggerAtMs-NowMs):FString());
        HudSetShown(DailyBadgeClock,bTrigger,ESlateVisibility::HitTestInvisible);
        // P3-A: the final's broadcast spine repeats the live hotspot's small clock at its right end.
        SpineHotClock=bTrigger?FString::Printf(TEXT("%s %s"),LDTerms::DailyName(Active),*LDHUD::Clock(Daily.NextTriggerAtMs-NowMs)):FString();
        // The warnings, from WarnAtMs until the trigger: the typhoon's wind (public); the own swap partner.
        DailyWarning=FDailyWarning();
        const bool bWarn=bTrigger&&Daily.WarnAtMs>0&&NowMs>=Daily.WarnAtMs;
        const int64 WarnSpan=FMath::Max<int64>(1,Daily.NextTriggerAtMs-Daily.WarnAtMs);
        if(bWarn&&Active==ELDDailyModifier::Typhoon&&!Daily.Wind.IsNearlyZero())
        {
            DailyWarning.bTyphoon=true;DailyWarning.Wind=Daily.Wind.GetSafeNormal();
            DailyWarning.Left=float(double(Daily.NextTriggerAtMs-NowMs)/double(WarnSpan));
        }
        const FGuid Partner=bWarn&&Active==ELDDailyModifier::Swap&&bAlive?LDHUD::SwapPartner(Daily,O.ContenderId):FGuid();
        if(Partner.IsValid())
        {
            DailyWarning.bSwap=true;
            DailyWarning.PartnerSeat=LDHUD::SeatOf(Lobby,Partner);
            DailyWarning.PartnerName=LDHUD::RosterName(Lobby,Partner);
            DailyWarning.Left=float(double(Daily.NextTriggerAtMs-NowMs)/double(WarnSpan));
            DailyWarning.Seconds=FString::Printf(TEXT("%lld"),FMath::Max<int64>(1,(Daily.NextTriggerAtMs-NowMs+999)/1000));
            // Where he is: his body while it is in sight, else where he stood at the public warning.
            if(const ALDWorldViewRelay* Relay=PC->LocalView())
            {
                const FLDObservedFrameRead Read=Relay->ReadObservedFrame();
                if(const FLDWorldView* Frame=LDMinimapRaster::AuthorizedFrame(bAlive,O.Match,O.Life,Read))
                {
                    for(const FLDObservedUnitView& Unit:Frame->Units)
                    {
                        if(Unit.Kind!=ELDObservedUnitKind::Contender||Unit.ContenderId!=Partner){continue;}
                        FVector Presented=FVector::ZeroVector;
                        DailyWarning.PartnerAt=Relay->ReadPresentedLocation(Unit.Handle,Unit.ObservationEpoch,Presented)?Presented:FVector(Unit.FeetCm);
                        DailyWarning.bPartnerAt=true;break;
                    }
                }
            }
            if(!DailyWarning.bPartnerAt)
            {
                const int32 At=Daily.SwapPairs.IndexOfByKey(Partner);
                if(Daily.SwapAtCm.IsValidIndex(At)){DailyWarning.PartnerAt=Daily.SwapAtCm[At];DailyWarning.bPartnerAt=true;}
            }
            // 通知 ②: one personal line per swap.
            if(SwapToldAtMs!=Daily.NextTriggerAtMs)
            {
                SwapToldAtMs=Daily.NextTriggerAtMs;
                PushNotice(LDHUD::SwapWarning(DailyWarning.PartnerName,Daily.NextTriggerAtMs-NowMs),ENoticeTone::Milestone,LDTerms::DailyGlyph(Active));
            }
        }
        bReadModelLive|=DevLive(__LINE__,DailyWarning.bTyphoon||DailyWarning.bSwap);
    }
    {TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_Scoreboard);RefreshScoreboard(*GS,O);}
    {TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_EventFeed);RefreshEventFeed(*GS,O,Content,bClock,NowMs);}
    // Stage changes (field <-> rest, the final field), for PaintMoments: the last five seconds before a scheduled change
    // count down under the score strip, two leaning panels wipe the screen shut over the last 350 ms and travel on once
    // the authority's change has arrived (so the cut itself is never seen), leaving the new stage's bumper band across
    // the middle of the screen for a moment before it wipes out the same way.
    {
        const FLDTimelineView& Timeline=Public.Timeline;
        const ELDMatchStage Stage=Playing&&Timeline.Generation==Public.Generation?Timeline.Stage:ELDMatchStage::None;
        const auto Title=[](ELDMatchStage Of,int32 Rest,int32 Segment)
        {
            return Of==ELDMatchStage::Rest?LDTerms::RestLabel(Rest):Of==ELDMatchStage::FinalField||Segment>=FLDTimelineParameters::TimedSegments
                ?FString(LDTerms::FinalField):FString::Printf(TEXT("野外 %d/%d"),Segment+1,int32(FLDTimelineParameters::TimedSegments));
        };
        if(Stage!=SeenStage||Public.Generation!=SeenStageMatch)
        {
            if(Stage!=ELDMatchStage::None&&SeenStage!=ELDMatchStage::None&&Public.Generation==SeenStageMatch)
            {
                StageWipeAt=FPlatformTime::Seconds();StageWipeTitle=Title(Stage,Timeline.RestIndex,Timeline.FieldSegment);
                StageWipeSub=Stage==ELDMatchStage::Rest?FString():FString(LDTerms::CountdownGo);
                StageWipeBeat=Stage==ELDMatchStage::Rest?2*int32(Timeline.RestIndex):Stage==ELDMatchStage::FinalField?7:FMath::Min(2*int32(Timeline.FieldSegment)+1,7);
            }
            SeenStage=Stage;SeenStageMatch=Public.Generation;
        }
        StageCount.Reset();StageNextTitle.Reset();StageBeat=0.f;StagePreCover=0.f;
        const bool bScheduled=Stage==ELDMatchStage::Field||(Stage==ELDMatchStage::Rest&&Timeline.Step==ELDRestStep::Return);
        // The rest's return step counts all the way (LDHUD::RestReturnCountdown holds "1" until the field has begun).
        if(Stage==ELDMatchStage::Rest&&Timeline.Step==ELDRestStep::Return)
        {
            StageCount=LDHUD::RestReturnCountdown(Public,bClock,NowMs);
            StageNextTitle=Title(ELDMatchStage::Field,0,Timeline.FieldSegment);
        }
        if(bScheduled&&bClock&&!Timeline.bCountdownPaused&&Timeline.StepEndsAtMs>NowMs&&Timeline.StepEndsAtMs-NowMs<=5000)
        {
            const int64 Left=Timeline.StepEndsAtMs-NowMs;
            StageCount=FString::Printf(TEXT("%lld"),(Left+999)/1000);
            StageBeat=float((Left-1)%1000+1)/1000.f;
            StagePreCover=Left<=350?1.f-float(Left)/350.f:0.f;
            StageNextTitle=Stage==ELDMatchStage::Field?Title(ELDMatchStage::Rest,Timeline.RestIndex+1,0):Title(ELDMatchStage::Field,0,Timeline.FieldSegment);
        }
        // A field's title card carries the hotspot that rules it (APP_SPEC §2.1) and who voted for it.
        StageHot=FDailyStrip();
        if((Stage==ELDMatchStage::Field||Stage==ELDMatchStage::FinalField)&&Public.Daily.Active!=ELDDailyModifier::None)
        {
            StageHot.Modifier=Public.Daily.Active;
            StageHot.Line=Content?LDHUD::DailyDescription(Public.Daily.Active,Content->Parameters):FString();
            for(const LDHUD::FDailyCandidateView& Candidate:DailyVoteShown.Candidates)
            {if(Candidate.Modifier==Public.Daily.Active){StageHot.Seats=Candidate.VoterSeats;break;}}
            // The hotspot's plate appearing for this segment is its reveal.
            const uint64 Told=(uint64(Public.Generation)<<8)|uint64(uint8(Timeline.FieldSegment));
            if(DailyToldKey!=Told){DailyToldKey=Told;LDWidgets::PlayCue(this,ELDAudioCue::DailyReveal);}
        }
    }
    {
        // Layer ①: one centre event at a time. A stage title card takes the centre at once (it covers the cut); a K.O. it
        // interrupts plays again after it, and K.O.s wait for the card and for each other.
        const double MomentNow=FPlatformTime::Seconds();
        const bool bCardOn=StageWipeAt>=0.&&MomentNow-StageWipeAt<StageCardSeconds;
        const bool bKillOn=KillMomentAt>=0.&&MomentNow-KillMomentAt<KillMomentSeconds;
        // 12: an own assist plate shares the queue (never played with a K.O.) and gives way to a card like one.
        const bool bAssistOn=AssistMomentAt>=0.&&MomentNow-AssistMomentAt<LDHudBeats::AssistSeconds;
        if(bCardOn&&bKillOn)
        {
            PendingKillSeats.Insert(KillMomentVictimSeat,0);PendingKillNames.Insert(KillMomentVictimName,0);
            PendingKillShows.Insert(KillMomentShow,0);KillMomentAt=-1.;
        }
        else if(bCardOn&&bAssistOn)
        {
            FKillShow Again;Again.bAssist=true;Again.AssistSerial=AssistMomentSerial;
            PendingKillSeats.Insert(AssistMomentVictimSeat,0);PendingKillNames.Insert(AssistMomentVictimName,0);
            PendingKillShows.Insert(Again,0);AssistMomentAt=-1.;
        }
        else if(!bCardOn&&!bKillOn&&!bAssistOn&&!PendingKillSeats.IsEmpty()&&!WinnerMomentActive())
        {
            const int32 NextSeat=PendingKillSeats[0];PendingKillSeats.RemoveAt(0);
            const FString NextName=PendingKillNames.IsEmpty()?FString():PendingKillNames[0];
            if(!PendingKillNames.IsEmpty()){PendingKillNames.RemoveAt(0);}
            const FKillShow NextShow=PendingKillShows.IsEmpty()?FKillShow():PendingKillShows[0];
            if(!PendingKillShows.IsEmpty()){PendingKillShows.RemoveAt(0);}
            if(NextShow.bAssist)
            {
                AssistMomentAt=MomentNow;AssistMomentVictimSeat=NextSeat;AssistMomentVictimName=NextName;
                AssistMomentSerial=NextShow.AssistSerial;AssistPointsKnocked=0;
            }
            else
            {
                KillMomentAt=MomentNow;KillMomentVictimSeat=NextSeat;KillMomentVictimName=NextName;KillMomentShow=NextShow;
                KillMomentKillerName=LDHUD::RosterName(Lobby,O.ContenderId);
            }
        }
        bReadModelLive|=DevLive(__LINE__,!PendingKillSeats.IsEmpty());
        bReadModelLive|=AssistMomentAt>=0.&&MomentNow-AssistMomentAt<LDHudBeats::AssistTailSeconds(AssistPaidAge());
    }
    HudSetText(MatchTimerText,LDHUD::MatchTimer(Public,bClock,NowMs));
    HudSetShown(MatchTimerText,!MatchTimerText->GetText().IsEmpty(),ESlateVisibility::HitTestInvisible);
    // The death panel stands aside for the winner moment like the three notice layers. 淫人王 has no timed return: a knocked
    // body comes back with the next ball or round, which its own callout and countdown say (LDBrawlHud), so the panel stays out.
    const bool bDeathPanel=Death.bVisible&&!WinnerMomentActive()&&LDRuleset::OfWorld(GetWorld())!=ELDRuleset::Brawl;
    HudPresent(DeathBanner,bDeathPanel,ESlateVisibility::SelfHitTestInvisible,LDMotion::EFrom::Below,44.f,.28);
    {
        // The wait's last three seconds beat.
        const int32 Seconds=bDeathPanel&&bClock&&O.RespawnAtMs>NowMs?int32((O.RespawnAtMs-NowMs+999)/1000):INDEX_NONE;
        if(Seconds!=DeathBeat)
        {
            if(Seconds>0&&Seconds<=3){LDMotion::Pop(DeathCountdown,1.45f,.3);LDWidgets::PlayCue(this,ELDAudioCue::CountdownTick);}
            DeathBeat=Seconds;
        }
        if(!bDeathPanel){DeathTimelineAt=-1.;}
    }
    // Moving with time: the gate rings, the flagpole bar and the death countdown with its ring.
    bReadModelLive|=DevLive(__LINE__,!GateRings.IsEmpty()||Circle.bProgress||Death.bVisible);
    bDeathViewShown=bDeathPanel&&!bWorkshopOpen;
    {
        // The death panel's spawn choice (own owner projection only). Each row names its key (Shift+N, the numbers alone
        // take cards), the place and where it lies from the view's centre: a screen arrow and the distance in metres.
        const LDHUD::FSpawnChoiceView Choice=bDeathPanel&&bOwnMatch?LDHUD::SpawnChoice(O,bClock,NowMs):LDHUD::FSpawnChoiceView();
        if(!Choice.bVisible){bSpawnChoiceInFlight=false;}
        if(Choice.SealedMask!=SpawnSealed)
        {
            // A gate came under threat: its respawn is struck out in front of the player's eyes and the choice glides on.
            if(Choice.bVisible&&(Choice.SealedMask&~SpawnSealed)!=0){SpawnSealedAt=FPlatformTime::Seconds();LDWidgets::PlayCue(this,ELDAudioCue::UIReject);}
            SpawnSealed=Choice.SealedMask;
        }
        HudSetShown(SpawnChoicePanel,Choice.bVisible||Choice.bLocked,ESlateVisibility::SelfHitTestInvisible);
        HudSetText(SpawnChoiceTitle,Choice.Title);
        SpawnMark=Choice.bLocked?Choice.Locked:Choice.bVisible?Choice.Chosen:INDEX_NONE;
        if(SpawnMark==INDEX_NONE){SpawnRule=LDTween::FTrack();}
        if(Choice.bLocked&&!bSpawnLocked){SpawnLockedAt=FPlatformTime::Seconds();LDWidgets::PlayCue(this,ELDAudioCue::UIInstall);}
        bSpawnLocked=Choice.bLocked;
        FVector ViewFocus=FVector::ZeroVector;float ViewYaw=0.f;bool bViewFocus=false;
        if(Choice.bVisible&&PC->PlayerCameraManager)
        {
            const FVector Eye=PC->PlayerCameraManager->GetCameraLocation();
            const FRotator Look=PC->PlayerCameraManager->GetCameraRotation();
            const FVector Ahead=Look.Vector();
            const double GroundZ=O.Pacing.SpawnCandidateCm.IsEmpty()?0.:O.Pacing.SpawnCandidateCm[0].Z;
            if(Ahead.Z<-.05){ViewFocus=Eye+Ahead*((GroundZ-Eye.Z)/Ahead.Z);bViewFocus=true;}
            ViewYaw=Look.Yaw;
        }
        HoveredSpawn=INDEX_NONE;
        for(int32 Index=0;Index<SpawnChoiceButtons.Num();++Index)
        {
            ULDCommandButton* Button=SpawnChoiceButtons[Index];
            // Settled: only the place it returns to, read-only.
            const bool bShown=(Choice.bVisible&&Index<Choice.Count)||(Choice.bLocked&&Index==Choice.Locked);
            HudSetShown(Button,bShown,ESlateVisibility::Visible);
            if(!bShown){continue;}
            if(Button->IsHovered()){HoveredSpawn=Index;}
            // A sealed place keeps its row but not its way: the tag over its right end says why (PaintSpawnRule).
            const bool bSealed=Choice.bVisible&&Choice.IsSealed(Index);
            FString Where;
            if(!bSealed&&bViewFocus&&O.Pacing.SpawnCandidateCm.IsValidIndex(Index))
            {
                const FVector Delta=O.Pacing.SpawnCandidateCm[Index]-ViewFocus;
                const FVector Forward=FRotator(0.f,ViewYaw,0.f).Vector(),Right=FRotator(0.f,ViewYaw+90.f,0.f).Vector();
                const float Degrees=FMath::RadiansToDegrees(FMath::Atan2(float(FVector::DotProduct(Delta,Right)),float(FVector::DotProduct(Delta,Forward))));
                static const TCHAR* const Arrows[8]={TEXT("↑"),TEXT("↗"),TEXT("→"),TEXT("↘"),TEXT("↓"),TEXT("↙"),TEXT("←"),TEXT("↖")};
                const int32 Sector=(FMath::RoundToInt(Degrees/45.f)%8+8)%8;
                Where=FString::Printf(TEXT(" %s %d 米"),Arrows[Sector],FMath::RoundToInt(float(Delta.Size2D())/100.f));
            }
            // The candidate is called after the nearest named place of the level (ALDLayoutPoint::PlaceName), else by number.
            const FString Place=O.Pacing.SpawnCandidateCm.IsValidIndex(Index)?HudPlaceName(GetWorld(),O.Pacing.SpawnCandidateCm[Index]):FString();
            HudSetText(Cast<UTextBlock>(Button->GetContent()),
                FString::Printf(TEXT("[%s] %s%s"),PC->Controls&&LDControlActions::Spawns().IsValidIndex(Index)
                    ?*PC->Controls->Label(LDControlActions::Spawns()[Index]):*FString::Printf(TEXT("Shift+%d"),Index+1),Place.IsEmpty()?*LDTerms::SpawnCandidate(Index):*Place,*Where));
            LDTween::SetOpacity(Button->GetContent(),bSealed?.45f:1.f);
            const FLinearColor Tint=!bSealed&&(Index==Choice.Chosen||Index==Choice.Locked)?HudPromptFill:FLinearColor::White;
            if(Button->GetBackgroundColor()!=Tint){Button->SetBackgroundColor(Tint);}
            const bool bEnabled=!bSpawnChoiceInFlight&&!Choice.bLocked&&!bSealed;
            if(Button->GetIsEnabled()!=bEnabled){Button->SetIsEnabled(bEnabled);}
        }
        bReadModelLive|=DevLive(__LINE__,Choice.bVisible||Choice.bLocked);
    }
    DeathRingFraction=Death.bProgressKnown?Death.Progress:-1.f;
    if(bDeathPanel)
    {
        HudSetText(DeathTitle,Death.Title);
        HudSetText(DeathCountdown,Death.Countdown);
        // With the build page open the panel is a compact plate (cause, countdown and spawn choice) under the top-centre
        // block, clear of the page's wings.
        HudSetShown(DeathTitle,!bWorkshopOpen,ESlateVisibility::HitTestInvisible);
        FString Low,High,Elite,Dean;HudCampNames(Content,Low,High,Elite,Dean);
        const int64 NotBeforeMs=LifeSeenMatch==O.Match&&LifeSeenLife==O.Life?LifeSeenAliveMs:0;
        const FString Cause=LDHUD::DeathCause(GS->KillFeed,Public.Generation,O.ContenderId,NotBeforeMs,Lobby,Low,High,Elite,Dean,Content,&DeathKillerSeat);
        HudSetText(DeathCauseText,Cause);HudSetShown(DeathCauseText,!Cause.IsEmpty(),ESlateVisibility::HitTestInvisible);
        HudSetShown(DeathKillerPlate,!Cause.IsEmpty()&&DeathKillerSeat!=INDEX_NONE,ESlateVisibility::HitTestInvisible);
        // Until the recap of exactly this life arrives there is no recap section at all.
        const LDHUD::FDamageListView Recap=LDHUD::DeathRecap(PC->DeathRecap,O,Lobby,Content);
        const bool bRecapShown=Recap.bAvailable&&!bWorkshopOpen;
        HudSetText(DeathRecapHeading,Recap.Heading);HudSetShown(DeathRecapHeading,bRecapShown,ESlateVisibility::HitTestInvisible);
        DeathTimelineShown=LDHUD::DeathTimeline(PC->DeathRecap,O,Lobby,Content);
        HudSetShown(DeathTimelineChart,DeathTimelineShown.bAvailable&&!bWorkshopOpen,ESlateVisibility::HitTestInvisible);
        if(DeathTimelineShown.bAvailable&&!bWorkshopOpen&&DeathTimelineAt<0.){DeathTimelineAt=FPlatformTime::Seconds();}
        // The painted list and block grow with the text scale (their text never shrinks to fit the column).
        const float Scale=AppliedScale>0?AppliedScale:1.f;
        DeathAttackersShown=bRecapShown?Recap.Attackers:TArray<LDHUD::FDeathAttackerRow>();
        HudSetShown(DeathRecapContainer,bRecapShown&&!DeathAttackersShown.IsEmpty(),ESlateVisibility::HitTestInvisible);
        HudSetShown(DeathControlBox,bRecapShown&&!DeathTimelineShown.Sources.IsEmpty(),ESlateVisibility::HitTestInvisible);
        const float AttackersH=LDRecapChain::AttackersHeight(DeathAttackersShown.Num(),Scale);
        if(DeathAttackersBox&&DeathAttackersH!=AttackersH){DeathAttackersH=AttackersH;DeathAttackersBox->SetHeightOverride(AttackersH);}
        const float ControlH=LDRecapChain::ControlSourcesHeight(DeathTimelineShown.Sources.Num(),Scale);
        if(DeathControlBox&&DeathControlH!=ControlH){DeathControlH=ControlH;DeathControlBox->SetHeightOverride(ControlH);}
        if(DeathWorkshopButton)
        {
            const bool bCanOpenBuild=bDeathWait&&!bRestPhase&&!bWorkshopOpen;
            HudSetShown(DeathWorkshopButton,bCanOpenBuild,ESlateVisibility::Visible);
            if(bCanOpenBuild)
            {
                // The card packs waiting to be claimed ride on the button.
                const FLDProgressionView* Batches=PC->ReadOwnProgression();
                const int32 Pending=Batches?(Batches->bHasCardOffer?1:0)+Batches->BankedOffers.Num():0;
                HudSetText(Cast<UTextBlock>(DeathWorkshopButton->GetContent()),FString::Printf(TEXT("构筑 [%s]"),*PC->BindingLabel(TEXT("Workshop")))+(Pending>0?FString::Printf(TEXT(" · 牌包 ×%d"),Pending):FString()));
            }
        }
    }
    if(UCanvasPanelSlot* DeathSlot=DeathBanner?Cast<UCanvasPanelSlot>(DeathBanner->Slot):nullptr)
    {
        const bool bPlate=Workshop&&Workshop->IsOpen();
        float Top=HudTopCentreY;
        if(const UWidget* Block=TopCentreSlot?TopCentreSlot->Content.Get():nullptr;bPlate&&Block&&Block->IsVisible())
        {
            const FGeometry& Over=Block->GetCachedGeometry();
            const float Bottom=float(GetCachedGeometry().AbsoluteToLocal(Over.LocalToAbsolute(FVector2D(Over.GetLocalSize()))).Y);
            if(Over.GetLocalSize().Y>1.f){Top=FMath::Max(Top,Bottom+8.f);}
        }
        const FAnchors DeathAnchor=bPlate?FAnchors(.5f,0.f):FAnchors(0.f,.5f);
        const FVector2D DeathAlign=bPlate?FVector2D(.5f,0.f):FVector2D(0.f,.5f);
        const FVector2D DeathPos=bPlate?FVector2D(0.f,FMath::RoundToFloat(Top)):FVector2D(HudMapSize+16.f+SafeInset,HudDeathCentreY);
        if(!(DeathSlot->GetAnchors()==DeathAnchor)){DeathSlot->SetAnchors(DeathAnchor);}
        if(!DeathSlot->GetAlignment().Equals(DeathAlign)){DeathSlot->SetAlignment(DeathAlign);}
        if(!DeathSlot->GetPosition().Equals(DeathPos,.5f)){DeathSlot->SetPosition(DeathPos);}
    }

    StripPaint.Seat=LDHUD::SeatOf(Lobby,O.ContenderId);
    if(const auto* Body=Cast<ALDCharacter>(PC->GetPawn()))
    {
        const FLinearColor Identity=LDHUD::PaletteColor(Body->PresentationKey);
        if(Portrait->GetBrushColor()!=Identity){Portrait->SetBrushColor(Identity);}
        if(StripPaint.Seat==INDEX_NONE){StripPaint.Seat=Body->PresentationKey;}
    }
    // Plain alive needs no line; protection, death and the other phases keep theirs.
    // 淫人王 protects both sides before every ball: its countdown already says so.
    const bool bPlainAlive=bAlive&&(bBrawlWorld||O.ProtectedUntilMs<=0||(bClock&&O.ProtectedUntilMs<=NowMs));
    HudSetText(LifeText,LDHUD::LifeStatus(O,bClock,NowMs));HudSetShown(LifeText,!bPlainAlive&&!Death.bVisible,ESlateVisibility::HitTestInvisible);
    // The protection countdown shows tenths.
    bReadModelLive|=DevLive(__LINE__,!bPlainAlive);
    HudSetColor(LifeText,bAlive?LDBroadcast::White:O.LifePhase==ELDLifePhase::Dead?LDBroadcast::LiveRed:LDBroadcast::Grey);
    // Owner projections of this match and life only; anything older reads as syncing, never as zero.
    const FLDProgressionView* Progression=PC->ReadOwnProgression();
    LDHUD::FResourceView Health,Momentum;double ShieldPoints=0;
    if(OwnCombat&&OwnCombat->bHasBody)
    {
        Health=LDHUD::ResourceP2(LDTerms::Health,OwnCombat->HPP2,OwnCombat->MaxHPP2,true);
        Momentum=LDHUD::ResourceP2(LDTerms::Momentum,OwnCombat->MomentumP2,OwnCombat->MaxMomentumP2,false);
        ShieldPoints=double(OwnCombat->ShieldP2)/100.;
    }
    else
    {
        Health=LDHUD::Resource(LDTerms::Health,O.Hp,O.MaxHp,true);
        Momentum=LDHUD::ResourceP2(LDTerms::Momentum,0,0,false);
        ShieldPoints=O.Barrier;
    }
    const bool bColorblind=PC->Controls&&PC->Controls->bColorblindMode;
    {
        // The health figure leads the strip; its bar is the own green, live red (colour blind: sky blue, gold when low) once
        // low, with LoL-style ticks whose step widens with the pool (LDHUDStyle::HealthTicks). A shield runs on after the fill
        // in cyan and is named after the regen.
        const int64 MaxP2=OwnCombat&&OwnCombat->bHasBody?OwnCombat->MaxHPP2:int64(FMath::RoundToDouble(O.MaxHp*100.));
        StripPaint.bHealth=Health.bKnown;StripPaint.Health=Health.Fraction;
        StripPaint.Shield=Health.bKnown&&MaxP2>0?float(FMath::Clamp(ShieldPoints*100./double(MaxP2),0.,1.)):0.f;
        StripPaint.Reclaim=Health.bKnown&&MaxP2>0&&OwnCombat&&OwnCombat->bHasBody&&(!bClock||OwnCombat->ReclaimUntilMs>NowMs)
            ?float(FMath::Clamp(double(OwnCombat->ReclaimP2)/double(MaxP2),0.,1.)):0.f;
        const bool bLow=Health.bKnown&&Health.Fraction<=.3f;
        StripPaint.HealthInk=LDHUDStyle::OwnHealthFill(bLow,bColorblind);
        bOwnLowHealth=bLow&&bAlive&&Health.Fraction>0.f;OwnLowHealthInk=StripPaint.HealthInk;
        const LDHUDStyle::FHealthTicks Ticks=LDHUDStyle::HealthTicks(double(MaxP2)/100.,HudHealthW);
        StripPaint.HealthSegment=MaxP2>0?float(FMath::Min(1.,double(Ticks.Step)*100./double(MaxP2))):0.f;
        StripPaint.HealthHeavy=MaxP2>0?float(FMath::Min(1.,double(Ticks.Heavy)*100./double(MaxP2))):0.f;
        if(Health.bKnown){HealthFigure.Set(OwnCombat&&OwnCombat->bHasBody?double(OwnCombat->HPP2)/100.:O.Hp,Health.Now);}
        else{HealthFigure.Unknown(TEXT("—"));}
        RollFigure(HealthText,HealthFigure,FPlatformTime::Seconds());
        HudSetText(HealthMaxText,Health.bKnown?TEXT("/")+Health.Max:FString(TEXT("同步中")));
        HudSetColor(HealthText,bLow?LDHUDStyle::OwnHealthFill(true,bColorblind):LDBroadcast::White);
    }
    // The momentum bar has no rate text (momentum is no steady regeneration). Under the auto-empower experiment it carries
    // the EMPOWER.Threshold notch, glows gold while it holds it and its label names the host the empowered action takes.
    const bool bEmpower=OwnCombat&&OwnCombat->bEmpowerEnabled;
    const int64 ThresholdP2=bEmpower?OwnCombat->EmpowerThresholdP2:0;
    const bool bFullBar=Momentum.bKnown&&bEmpower&&(OwnCombat->bUnlimitedSkills || OwnCombat->MomentumP2>=ThresholdP2);
    StripPaint.bMomentum=Momentum.bKnown;StripPaint.Momentum=Momentum.Fraction;StripPaint.bEmpowerReady=bFullBar;
    StripPaint.Notch=OwnCombat&&OwnCombat->MaxMomentumP2>0&&ThresholdP2>0
        ?float(FMath::Clamp(double(ThresholdP2)/double(OwnCombat->MaxMomentumP2),0.,1.)):-1.f;
    // A threshold line at each installed Q/W/E skill's momentum cost (one line per distinct cost).
    StripPaint.Thresholds.Reset();
    if(OwnCombat&&OwnCombat->MaxMomentumP2>0)
    {
        for(const FLDCombatEntryView& Entry:OwnCombat->Entries)
        {
            if(Entry.Entry==ELDCombatEntry::Dash||Entry.DefinitionId.IsNone()||Entry.MomentumCostP2<=0){continue;}
            const float At=float(FMath::Clamp(double(Entry.MomentumCostP2)/double(OwnCombat->MaxMomentumP2),0.,1.));
            if(!StripPaint.Thresholds.ContainsByPredicate([At](float Other){return FMath::IsNearlyEqual(Other,At,.002f);})){StripPaint.Thresholds.Add(At);}
        }
    }
    if(Momentum.bKnown){MomentumCount.Set(OwnCombat?double(OwnCombat->MomentumP2)/100.:0.,Momentum.Now);}
    else{MomentumCount.Unknown(TEXT("—"));}
    RollFigure(MomentumText,MomentumCount,FPlatformTime::Seconds());
    HudSetColor(MomentumText,bFullBar?LDBroadcast::Gold:LDHUDStyle::Momentum);
    const FString HostName=bEmpower?LDHUD::EmpowerHostName(OwnCombat->EmpowerHost):FString();
    HudSetText(MomentumLabel,bEmpower?FString(LDTerms::Momentum)+TEXT("·")+HostName:FString(LDTerms::Momentum));
    HudSetColor(MomentumLabel,bEmpower&&bFullBar?LDBroadcast::Gold:LDHUDStyle::Momentum);
    {
        // Only the empower rule; the figure is on the bar.
        const FString MomentumTip=!bEmpower?FString()
            :bFullBar?FString::Printf(TEXT("强化就绪：下一次%s自动强化（消耗 %lld）"),*HostName,OwnCombat->EmpowerCostP2/100)
            :FString::Printf(TEXT("劲 ≥ %lld 时下一次%s自动强化"),ThresholdP2/100,*HostName);
        if(MomentumText->GetToolTipText().ToString()!=MomentumTip){LDWidgets::SetTip(MomentumText,MomentumTip);}
    }
    {
        FString Aside=LDHUD::RegenText(O,OwnCombat,true);
        if(!Aside.IsEmpty()){Aside=TEXT("回血 ")+Aside;}
        if(Health.bKnown&&ShieldPoints>0)
        {
            Aside=LDHUD::ShieldAside(ShieldPoints,OwnCombat&&OwnCombat->bHasBody?OwnCombat:nullptr)+(Aside.IsEmpty()?FString():TEXT("  ")+Aside);
        }
        HudSetText(HealthRegenText,Aside);
    }
    LDHUD::FLevelView Level;
    if(Progression)
    {
        Level=LDHUD::Level(Progression->Level,Progression->MaxLevel,Progression->CumulativeXP,Progression->LevelThresholdXP,Progression->bHasNextThreshold,
            Progression->NextThresholdXP,Content?Content->Parameters.MaxLevelPointsXP:0,Content?int32(Content->Parameters.MaxLevelPoints):0,
            Content?Content->Parameters.MaxLevelPointsXPStep:0);
    }
    else{Level.Level=TEXT("等级 —");Level.Experience=TEXT("成长数据同步中");}
    LevelFraction=Level.Fraction;
    if(LevelRoll.LastAt<0.){LevelBar->SetPercent(LevelFraction);}
    {const FString Tip=Level.Level+TEXT(" · ")+Level.Experience;if(LevelTip!=Tip){LevelTip=Tip;LDWidgets::SetTip(LevelBar,Tip);}}
    const bool bLevelKnown=Progression&&Progression->Level>=1&&Progression->Level<=Progression->MaxLevel;
    HudSetText(LevelBadgeText,bLevelKnown?FString::FromInt(Progression->Level):FString(TEXT("—")));
    {
        // A missing projection still reads as syncing, never as "no status".
        const LDHUD::FSelfIconsView Icons=LDHUD::SelfIcons(OwnCombat,bClock,NowMs,Content,&Lobby);
        SelfIconViews=Icons.Items;
        // The own statuses are painted over the own overhead bars (ULDWorldLabels); the HUD keeps their textures alive and
        // their remaining-time spans. Hidden with the band while the workshop covers it.
        OwnStatusMarks.Reset();
        OwnStatusTextures.SetNum(Icons.Items.Num());
        OwnStatusBrushes.SetNum(Icons.Items.Num());
        TArray<FName> LiveRings;
        for(int32 Index=0;Index<Icons.Items.Num();++Index)
        {
            const LDHUD::FSelfIconView& Icon=Icons.Items[Index];
            UTexture2D* Picture=Icon.IconId.IsEmpty()?nullptr:LDUIIcons::Find(Icon.IconId);
            if(OwnStatusTextures[Index]!=Picture)
            {
                OwnStatusTextures[Index]=Picture;
                FSlateBrush& Brush=OwnStatusBrushes[Index];Brush=FSlateBrush();
                if(Picture){Brush.SetResourceObject(Picture);Brush.ImageSize=FVector2D(64,64);Brush.DrawAs=ESlateBrushDrawType::Image;}
            }
            FLDOwnStatusMark& Mark=OwnStatusMarks.AddDefaulted_GetRef();
            Mark.Glyph=Icon.Glyph;Mark.bPositive=Icon.bPositive;Mark.Stacks=Icon.Stacks;Mark.ViewIndex=Index;Mark.StatusId=Icon.StatusId;
            // The remaining-time bar needs the matching authority clock; without it the mark shows no remaining time.
            if(Icon.ExpiresAtMs>0&&bClock){Mark.Remaining=SelfIconRings.Fraction(Icon.Key,Icon.ExpiresAtMs,NowMs);LiveRings.Add(Icon.Key);}
        }
        SelfIconRings.Retain(LiveRings);
        // The world row's order (LDWorldLabels' language): control, hurts, helps; the hover rects follow this order.
        OwnStatusMarks.StableSort([](const FLDOwnStatusMark& A,const FLDOwnStatusMark& B)
        {
            const auto Rank=[](const FLDOwnStatusMark& Mark)
            {return uint8(Mark.StatusId!=0?LDWorldLabels::StatusTone(Mark.StatusId):Mark.bPositive?LDWorldLabels::EStatusTone::Helps:LDWorldLabels::EStatusTone::Hurts);};
            return Rank(A)<Rank(B);
        });
        bReadModelLive|=DevLive(__LINE__,!LiveRings.IsEmpty());
        const bool bShown=Band&&Band->IsVisible();
        if(!bShown){OwnStatusMarks.Reset();}
        OwnStatusNotice=LDHUD::SelfIconsNotice(Icons,bShown);
        // The action bar's status row: the same statuses plus the permanent stacking passives, laid out harmful to helpful
        // and wrapping upward; each timed icon's used share and its seconds.
        BarStatusItems=Icons.Items;
        BarStatusItems.Append(LDHUD::PassiveStackIcons(OwnCombat,Content));
        if(!bShown||!bAlive){BarStatusItems.Reset();BarStatusMotion.Reset();}
        BarStatusAsOfMs=bClock?NowMs:0;BarStatusAsOf=FPlatformTime::Seconds();
        BarStatusRows=LDHUD::StatusRowLayout(BarStatusItems,HudStatusPerRow);
        BarStatusLeft.SetNum(BarStatusItems.Num());BarStatusSecs.SetNum(BarStatusItems.Num());BarStatusTextures.SetNum(BarStatusItems.Num());
        for(int32 Index=0;Index<BarStatusItems.Num();++Index)
        {
            const LDHUD::FSelfIconView& Icon=BarStatusItems[Index];
            const bool bTimed=Icon.ExpiresAtMs>0&&bClock;
            BarStatusLeft[Index]=bTimed?SelfIconRings.Fraction(Icon.Key,Icon.ExpiresAtMs,NowMs):-1.f;
            BarStatusSecs[Index]=bTimed?LDHUD::StatusSeconds(Icon.ExpiresAtMs,NowMs):FString();
            BarStatusTextures[Index]=Icon.IconId.IsEmpty()?nullptr:LDUIIcons::Find(Icon.IconId);
        }
        if(BarStatusSpot)
        {
            const int32 Rows=BarStatusRows.Num();
            const float Height=Rows>0?float(Rows)*(HudStatusSecH+HudStatusSide)+float(Rows-1)*4.f:0.f;
            if(!FMath::IsNearlyEqual(BarStatusSpot->GetHeightOverride(),Height)){BarStatusSpot->SetHeightOverride(Height);}
            // It stays a moment longer than its last icon, which shrinks away in it.
            HudSetShown(BarStatusSpot,Rows>0||!BarStatusMotion.IsEmpty(),ESlateVisibility::HitTestInvisible);
            bReadModelLive|=DevLive(__LINE__,Rows==0&&!BarStatusMotion.IsEmpty());
        }
        if(BarStatusItems.IsEmpty()){BarStatusHits.Reset();}
    }

    // Spec §6.5: every chain end of the own view reaches the local codex once (silently: a long chain's name would cover the
    // screen as a lane line).
    if(OwnCombat&&!OwnCombat->Chains.IsEmpty())
    {
        if(ChainMatch!=O.Match){ChainMatch=O.Match;ChainSerial=0;}
        TArray<FLDChainCodexEntry> Codex;
        bool bLoaded=false,bChanged=false;
        for(const FLDChainEndView& End:OwnCombat->Chains)
        {
            if(End.Serial<=ChainSerial){continue;}
            ChainSerial=End.Serial;
            if(!bLoaded){Codex=LDChainCodex::Load();bLoaded=true;}
            bChanged=true;
            const FString Key=LDChain::Text(End.Key,TEXT(">"));
            const FLDChainCodexEntry* Known=Codex.FindByPredicate([&Key](const FLDChainCodexEntry& Entry){return Entry.Key==Key;});
            const int32 Longest=Known?Known->LongestSteps:0;
            const bool bNew=LDChainCodex::Record(Codex,Key,End.Steps,FDateTime::UtcNow().ToUnixTimestamp());
            // S4: a chain of four steps or more shows its badge, rising a semitone a step; a new key or a longer run stamps it.
            if(ChainBadge.Observe(End.Steps,bNew||End.Steps>Longest,FPlatformTime::Seconds()))
            {
                ChainBadge.Element=LDHudNext::ChainEndElement(End.Key);
                UGameInstance* Instance=GetGameInstance();
                if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){Audio->Play(ELDAudioCue::UIRecipe,.7f,LDHudNext::ChainPitch(End.Steps));}
            }
        }
        if(bChanged&&!LDChainCodex::Save(Codex)){UE_LOG(LogLDUI,Warning,TEXT("LD_UI_CHAIN_CODEX_SAVE_FAILED entries=%d"),Codex.Num());}
    }

    // New world commands follow Combat's input half (menu/Settings, child confirmation or text edit, held keys);
    // Combat itself refuses and cancels any armed preview while input is captured.
    const bool bInputSuppressed=PC->IsWorldInputSuppressed();
    const FKey DetailsKey=PC->BindingKey(TEXT("Details"));
    const bool bDetailsHeld=bOwnMatch&&Playing&&DetailsKey.IsValid()&&PC->IsInputKeyDown(DetailsKey)&&!PC->IsWorldInputCaptured();

    if(ChoicesPanel)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_ChoicesPresent);
        // #147: the cards show this level's numbers; while no projection is published (dead) the last stats stay in use.
        if(OwnCombat&&!OwnCombat->Attributes.IsEmpty()){ChoiceStats=LDHUD::CardStatsOf(Progression?Progression->Level:1,OwnCombat->Attributes,Content?&Content->Parameters:nullptr);}
        else if(Progression){ChoiceStats.Level=FMath::Max<uint8>(Progression->Level,1);}
        ChoiceStats.CurrentShieldP2=OwnCombat&&OwnCombat->bHasBody?TOptional<int64>(OwnCombat->ShieldP2):TOptional<int64>();
        if(Progression&&Progression->bValid&&Content){LDHUD::SetStatPoints(ChoiceStats,*Progression,*Content);}
        // Holding Alt spells out the scaling on every card face, the workshop's as well as the skill bar's.
        ChoiceStats.bShowScalingFormula=FSlateApplication::IsInitialized()&&FSlateApplication::Get().GetModifierKeys().IsAltDown();
        // The 构筑 panel draws nothing (the build ring shows its decisions); its command guards follow the view every frame.
        ChoicesPanel->Present(Progression?*Progression:FLDProgressionView(),O.Match,O.Life,O.LifePhase,BuildStage,
            Content,HudSlotKeys(*PC));
    }
    if(StatBar)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_StatBarPresent);
        StatBar->Present(Progression,O.Match,O.Life,BuildStage,O.LifePhase,Content,OwnCombat?OwnCombat->Attributes:TArray<FLDCombatAttributeRowView>(),
            bOwnMatch&&Progression!=nullptr,DisplayContent.Get(),OwnCombat);
    }
    // Stat milestones: one line the first time a tier opens (never a popup).
    if(bOwnMatch&&Progression&&Progression->bValid&&Content)
    {
        const FLDMilestoneTiers Tiers=LDMilestones::TiersOf(Content->Parameters.Milestone,LDHUD::OwnMilestonePoints(*Progression,*Content));
        if(ToldMilestoneMatch==O.Match)
        {
            for(const FString& Line:LDHUD::MilestoneUnlockNotices(Content->Parameters,ToldMilestones,Tiers)){PushNotice(Line,ENoticeTone::Milestone);}
            // A tier lost (a refund, an uninstall, a delivery change) is told in words, not only by its cue.
            for(const FString& Line:LDHUD::MilestoneLossNotices(ToldMilestones,Tiers)){PushNotice(Line,ENoticeTone::Milestone);}
            LDWidgets::PlayCue(this,LDHUD::MilestoneCue(ToldMilestones,Tiers));
            // A6: the newest stat whose tier rose glows at the chest; its cell settles and bursts.
            const uint8 Risen=LDHudNext::RisenTiers(MakeArrayView(ToldMilestones.Tiers),MakeArrayView(Tiers.Tiers));
            for(int32 Stat=0;Stat<5;++Stat)
            {
                if((Risen&(1u<<Stat))==0){continue;}
                TierRiseStat=Stat;
                TierRiseAt=FPlatformTime::Seconds();
                if(StatBar){if(UWidget* Cell=StatBar->MilestoneCell(Stat)){LDMotion::Pop(Cell,1.4f,.32f);}}
            }
        }
        ToldMilestoneMatch=O.Match;
        ToldMilestones=Tiers;
    }
    // The milestones' one-line notices (游斗, 接盘, 掏兜): each new count of this match tells its line once.
    if(bOwnMatch)
    {
        LDHUD::FMilestoneNoticeCounts Counts;
        Counts.Takeovers=O.Pacing.TakeoverCount;
        if(OwnCombat)
        {
            Counts.LeashHeld=OwnCombat->LeashHeldCount;Counts.Knocked=OwnCombat->KnockedCount;Counts.KnockedOff=OwnCombat->KnockedOffCount;
            Counts.ZoneChannelHolds=OwnCombat->ZoneChannelHoldCount;Counts.HeavyCarryCuts=OwnCombat->HeavyCarryCount;Counts.Boosts=OwnCombat->BoostCount;
        }
        else if(ToldNoticeMatch==O.Match)
        {
            Counts.LeashHeld=ToldNotices.LeashHeld;Counts.Knocked=ToldNotices.Knocked;Counts.KnockedOff=ToldNotices.KnockedOff;
            Counts.ZoneChannelHolds=ToldNotices.ZoneChannelHolds;Counts.HeavyCarryCuts=ToldNotices.HeavyCarryCuts;Counts.Boosts=ToldNotices.Boosts;
        }
        if(ToldNoticeMatch==O.Match)
        {
            for(const FString& Line:LDHUD::MilestoneNotices(ToldNotices,Counts)){PushNotice(Line,ENoticeTone::Milestone);}
            LDWidgets::PlayCue(this,LDHUD::MilestoneNoticeCue(ToldNotices,Counts));
        }
        ToldNoticeMatch=O.Match;
        ToldNotices=Counts;
    }
    if(Storage){TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_StoragePresent);Storage->Present(Progression,O.Match,BuildStage,O.LifePhase,Content,bOwnMatch&&Progression!=nullptr);}
    if(Workshop)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_WorkshopPresent);
        // The build page: open while the 构筑 tray is open (a rest or the death wait); otherwise the field chip by the band.
        ULDWorkshop::FInput In;
        In.Mode=bWorkshopOpen?ULDWorkshop::EMode::Open:ULDWorkshop::EMode::Closed;
        In.bShown=bOwnMatch&&Progression!=nullptr;
        In.Progression=Progression;In.Match=O.Match;In.Content=Content;In.Combat=OwnCombat;
        In.Snapshot=DisplayContent.Get();In.NowMs=bClock?NowMs:-1;
        In.Stage=BuildStage;In.Keys=HudSlotKeys(*PC);
        const bool bBoardVeil=ScoreHold==LDHUD::EScoreboardHold::Board;
        // The pick page stands in for this one: the model stays alive behind it.
        In.bVeiled=bBoardVeil||IsBrawlPickShown();
        // P3-F: a closed or veiled pick page keeps the shield of its last refresh (FLDWorkshopStatsGate), so shield ticks never
        // rebuild its invisible batches' CraftPreview; it refreshes on opening when the shield moved meanwhile.
        In.Stats=WorkshopStatsGate.Gate(ChoiceStats,bWorkshopOpen&&In.bShown&&!bBoardVeil);
        In.DashKey=PC->BindingLabel(TEXT("Dash"));In.StatKey=PC->BindingLabel(TEXT("Details"));In.BuildKey=PC->BindingLabel(TEXT("Workshop"));
        In.Attributes=OwnCombat?OwnCombat->Attributes:TArray<FLDCombatAttributeRowView>();
        In.RestIndex=bRestPhase?int32(Public.Timeline.RestIndex):INDEX_NONE;
        In.bReadOnly=BuildStage==LDProgression::EMatchStage::Closed;
        // Holding the ring key shows the stat ring; arriving points fly from the own character.
        In.bStatRing=bDetailsHeld;
        if(const APawn* Own=PC->GetPawn())
        {
            FVector2D Screen;
            if(PC->ProjectWorldLocationToScreen(Own->GetActorLocation(),Screen,true)){In.OwnScreen=Screen;}
        }
        // 12: the points an own assist paid in this sample fly from its plate (PaintAssistMoment), not from the character.
        In.QuietPoints=AssistWatch.SamplePoints;
        In.Band=Band&&Band->IsVisible()?Band->GetCachedGeometry().GetLayoutBoundingRect():FSlateRect();
        // The ring opens clear of the HUD's standing blocks (VISION_AND_UI.md 界面分区与共存).
        for(const UWidget* Other:{static_cast<const UWidget*>(BandStackBox.Get()),static_cast<const UWidget*>(TargetCard.Get()),
            static_cast<const UWidget*>(MapColumn.Get()),static_cast<const UWidget*>(EventFeedPanel.Get()),static_cast<const UWidget*>(PromptFrame.Get()),
            static_cast<const UWidget*>(PhaseBanner.Get()),static_cast<const UWidget*>(DeathBanner.Get()),
            static_cast<const UWidget*>(DiagnosticsPanel.Get()),static_cast<const UWidget*>(NetSpikePanel.Get()),static_cast<const UWidget*>(ArtPerformancePanel.Get())})
        {if(Other&&Other->IsVisible()){In.Avoid.Add(Other->GetCachedGeometry().GetLayoutBoundingRect());}}
        if(SpineView().bShown&&TurfBarAbsolute.bIsValid)
        {In.Avoid.Add(FSlateRect(TurfBarAbsolute.Min.X,TurfBarAbsolute.Min.Y,TurfBarAbsolute.Max.X,TurfBarAbsolute.Max.Y));}
        Workshop->Present(In,&GetCachedGeometry());
    }
    if(ChoicesPanel&&PC->RootUI&&bOwnMatch)
    {
        // Death prioritises the spawn choice. Respawning folds a build page used during the wait.
        const bool bFieldDead=bDeathWait&&!bRestPhase;
        if(bFieldDead&&!bWorkshopSeenDead){AutoOpenSince=-1.;}
        if(bFieldDead&&ChoicesPanel->IsTrayOpen()){bWorkshopOpenedDuringDeath=true;}
        if(!ChoicesPanel->IsTrayOpen()){bWorkshopAutoOpened=false;bWorkshopOpenedDuringDeath=false;}
        const bool bRespawnedFromDeath=bWorkshopSeenDead&&!bFieldDead;
        if((bRespawnedFromDeath&&(bWorkshopAutoOpened||bWorkshopOpenedDuringDeath))
            ||(bWasAutoWorkshopPhase&&!bAutoWorkshopPhase&&bWorkshopAutoOpened))
        {
            if(ChoicesPanel->IsTrayOpen())
            {
                PC->RootUI->ToggleMainPanel(ELDUIMainPanel::Choices);
                bWorkshopAutoOpened=false;
                bWorkshopOpenedDuringDeath=false;
            }
        }
        if(bRestPlanning&&!bWorkshopSeenRestBuild&&!ChoicesPanel->IsPanelOpen())
        {
            AutoOpenSince=GetWorld()->GetRealTimeSeconds();
        }
        // The rest opens on the hotspot vote alone: the page waits for the own ballot (an opening that came just before the
        // vote is folded again), then opens once the ballot lands or the shown vote ends.
        if(bRestPlanning&&bDailyHoldsPage&&!bDailyHeldSeen&&bWorkshopAutoOpened&&ChoicesPanel->IsTrayOpen())
        {PC->RootUI->ToggleMainPanel(ELDUIMainPanel::Choices);bWorkshopAutoOpened=false;}
        if(bRestPlanning&&!ChoicesPanel->IsPanelOpen()&&((bDailyHeldSeen&&!bDailyHoldsPage)||(bDailyBandSeen&&!bDailyOpenShown)))
        {AutoOpenSince=GetWorld()->GetRealTimeSeconds();}
        bDailyHeldSeen=bDailyHoldsPage;bDailyBandSeen=bDailyBandShown;
        bWorkshopSeenDead=bFieldDead;
        bWorkshopSeenRestBuild=bRestPlanning;
        bWasAutoWorkshopPhase=bAutoWorkshopPhase;
    }
    // D10/APP_SPEC §4.2: the growth panel opens by itself only for the match's opening offer, and only when nothing else is
    // open; later offers and new points light the 构筑 entry instead. It never opens over the player's own UI
    // or armed preview, and nothing is chosen for the player. The root may still be leaving the lobby on the match's first
    // frames, so a refused open is retried for a short while; the player's own panel or captured input ends the chance at once.
    if(ChoicesPanel&&PC->RootUI&&Progression)
    {
        const bool bNewAutoOpen=GrowthAutoOpen.Observe(*Progression,O.Match);
        if(bNewAutoOpen&&!bFieldPhase){AutoOpenSince=GetWorld()->GetRealTimeSeconds();}
    }
    {
        // #198 G: field rewards are personal gains (通知 ②). The drop, the Boss and the camp markers are public events the
        // feed already tells this machine as its own claim (通知 ③), so they are not told twice.
        for(const FLDFieldRewardView& Reward:FieldRewardWatch.Observe(Progression,O.Match))
        {
            if(LDFieldRewardEvent::InFeed(Reward.Event)){continue;}
            PushNotice(LDHUD::FieldRewardNotice(Reward,Content),ENoticeTone::Gain);
        }
    }
    if(ChoicesPanel&&PC->RootUI&&AutoOpenSince>=0)
    {
        if((bFieldPhase&&!bDeathWait)||bDailyHoldsPage){AutoOpenSince=-1;}
        else
        {
            const bool bPlayerUI=PC->RootUI->ActiveMainPanel()!=ELDUIMainPanel::None||PC->IsWorldInputCaptured();
            const double UiTime=GetWorld()->GetRealTimeSeconds();
            if(ChoicesPanel->IsPanelOpen()||bPlayerUI){AutoOpenSince=-1;}
            else if(PC->RootUI->ShowMainPanel(ELDUIMainPanel::Choices))
            {
                // Only a field opening folds by itself; the full workshop stays until its moment ends or the player closes it.
                AutoOpenSince=-1;bWorkshopAutoOpened=true;if(!bAutoWorkshopPhase){ChoicesPanel->MarkOpenedAutomatically();}
            }
            else if(UiTime-AutoOpenSince>5.)
            {
                AutoOpenSince=-1;
                UE_LOG(LogLDUI,Warning,TEXT("LD_HUD_GROWTH_AUTO_OPEN_FAILED The growth panel could not open within 5 s."));
            }
        }
    }
    if(ChoicesPanel)
    {
        // #222: only an automatic opening folds on an own hit; a panel the player opened stays through combat.
        ChoicesPanel->UpdateFold(bOwnHit);
    }
    // The workspace entry stays above the band's left block; workspace layout is viewport-bounded.
    const float BandTop=HudSafeBottom+float(Band->GetDesiredSize().Y);
    if(TopCentreSlot)
    {
        // The rest actions stand under the banner at the top centre, between the build page's wings; in the final they move
        // down with the target card, under the broadcast spine (LDHUD::TopStack).
        const FAnchors Anchor(.5f,0);const FVector2D Align(.5f,0);
        const float Shift=SpineView().bShown?LDHUD::TopStack(true,HudSafeTop).CardTop-HudSafeTop:0.f;
        const FVector2D Where(0,HudTopCentreY+Shift);
        if(!(TopCentreSlot->GetAnchors()==Anchor)){TopCentreSlot->SetAnchors(Anchor);}
        if(!TopCentreSlot->GetAlignment().Equals(Align)){TopCentreSlot->SetAlignment(Align);}
        if(!TopCentreSlot->GetPosition().Equals(Where,.5f)){TopCentreSlot->SetPosition(Where);}
    }
    if(bWorkshopOpen)
    {
        // Covered by the workshop: the corner widgets it replaces.
        HudSetShown(EventFeedPanel,false,ESlateVisibility::HitTestInvisible);HudSetShown(TargetCard,false,ESlateVisibility::Visible);
    }
    if(DevTestPanel)
    {
        // Only a DEV test room offers the panel; the Host alone sees the match-wide actions, which the server checks again.
        if(!Lobby.DevTestSession&&DevTestPanel->IsPanelOpen()){DevTestPanel->ClosePanel();}
        if(Lobby.DevTestSession)
        {
            DevTestPanel->Present(Progression,OwnCombat,Content,O.bLobbyHost);
        }
    }
    if(ULDCommandButton* Dev=Commands.FindRef(TEXT("DevTest"))){HudSetShown(Dev,Lobby.DevTestSession,ESlateVisibility::Visible);}

    FSlotPassOut SlotOut;
    {
        FSlotPassScope Scope;
        Scope.Owner=&O;Scope.OwnCombat=OwnCombat;Scope.Progression=Progression;Scope.Content=Content;
        Scope.bOwnMatch=bOwnMatch;Scope.bPlaying=Playing;Scope.bAlive=bAlive;Scope.bClock=bClock;Scope.bInputSuppressed=bInputSuppressed;
        Scope.bDetailsHeld=bDetailsHeld;Scope.bOwnHit=bOwnHit;Scope.NowMs=NowMs;Scope.UiNow=UiNow;
        PresentActionSlots(*PC,Scope,SlotOut);
    }
    const FVector2D Pointer=SlotOut.Pointer;const bool bExpandFormula=SlotOut.bExpandFormula;
    int32 DetailIndex=SlotOut.DetailIndex;LDHUD::FActionDetailView DetailView=MoveTemp(SlotOut.DetailView);
    const LDHUD::FLiveSkillTooltip& LiveSkillDetail=SlotOut.LiveSkillDetail;const bool bHasLiveSkillDetail=SlotOut.bHasLiveSkillDetail;
    bReadModelSlotHovered=DetailIndex!=INDEX_NONE;
    // Without a slot under the pointer, a hovered own status mark over the own bars (LDHUD::SelfIconDetail) or stat icon uses
    // the same popup. The world layer reports the marks' last painted rects.
    const UWidget* DetailOver=DetailIndex!=INDEX_NONE?ActionSlots[DetailIndex].Box.Get():nullptr;
    TOptional<FSlateRect> DetailMark;
    if(!DetailOver)
    {
        // The action bar's status row first (LoL's buff bar): the icon's full popup.
        for(const TPair<FSlateRect,int32>& Hit:BarStatusHits)
        {
            if(BarStatusItems.IsValidIndex(Hit.Value)&&Hit.Key.ContainsPoint(Pointer))
            {DetailMark=Hit.Key;DetailView=LDHUD::SelfIconDetail(BarStatusItems[Hit.Value],Content);break;}
        }
    }
    if(!DetailOver&&!DetailMark)
    {
        for(int32 Index=0;Index<FMath::Min(OwnStatusHitRects.Num(),OwnStatusMarks.Num());++Index)
        {
            const int32 View=OwnStatusMarks[Index].ViewIndex;
            if(SelfIconViews.IsValidIndex(View)&&OwnStatusHitRects[Index].ContainsPoint(Pointer))
            {DetailMark=OwnStatusHitRects[Index];DetailView=LDHUD::SelfIconDetail(SelfIconViews[View],Content);break;}
        }
    }
    // The open workshop owns its own hover details.
    if(Workshop&&Workshop->IsOpen()){DetailIndex=INDEX_NONE;DetailOver=nullptr;DetailMark.Reset();}
    // A hovered stat icon: its name, points and per-point text, above its "+".
    else if(!DetailOver&&!DetailMark&&StatBar){DetailOver=StatBar->Hovered(DetailView);}
    const bool bTrayOpen=ChoicesPanel&&ChoicesPanel->IsTrayOpen();
    if((PC->RootUI&&PC->RootUI->ActiveMainPanel()!=ELDUIMainPanel::None&&!(bTrayOpen&&PC->RootUI->ActiveMainPanel()==ELDUIMainPanel::Choices))
        ||(PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen())||ScoreHold==LDHUD::EScoreboardHold::Board){DetailOver=nullptr;DetailMark.Reset();}
    if(UWidget* Popup=ActionDetailSlot?ActionDetailSlot->Content:nullptr)
    {
        // An empty slot (no name, nothing to say) shows no popup at all.
        const bool bDetail=(DetailOver!=nullptr||DetailMark.IsSet())&&!(DetailView.Name.IsEmpty()&&DetailView.Body.IsEmpty());
        HudSetShown(Popup,bDetail,ESlateVisibility::HitTestInvisible);
        // A mark's popup follows the own body, which moves every frame.
        bReadModelLive|=DevLive(__LINE__,DetailMark.IsSet());
        if(bDetail)
        {
            // The summary and body lines break between their " · " parts first (LDHUD::WrapFormulaLine), so a figure keeps its
            // unit and a card name stays whole.
            const auto Wrapped=[](const FString& Text,const UTextBlock* Block,float Width)
            {
                if(!Block||Text.IsEmpty()){return Text;}
                TSharedRef<FSlateFontMeasure> Measure=FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
                const FSlateFontInfo Font=Block->GetFont();
                TArray<FString> Out,Lines;
                Text.ParseIntoArray(Lines,TEXT("\n"),false);
                for(const FString& Line:Lines)
                {Out.Append(LDHUD::WrapFormulaLine(Line,Width,[&Measure,&Font](const FString& Piece){return float(Measure->Measure(Piece,Font).X);}));}
                return FString::Join(Out,TEXT("\n"));
            };
            HudSetText(ActionDetailName,DetailView.Name);HudSetText(ActionDetailSummary,Wrapped(DetailView.Summary,ActionDetailSummary,(HudDetailWidth*(AppliedScale>0.f?AppliedScale:1.f)-28.f)*.95f));HudSetShown(ActionDetailSummary,!DetailView.Summary.IsEmpty(),ESlateVisibility::HitTestInvisible);
            HudSetText(ActionDetailBody,Wrapped(DetailView.Body,ActionDetailBody,(HudDetailWidth*(AppliedScale>0.f?AppliedScale:1.f)-28.f)*.95f));HudSetShown(ActionDetailBody,!DetailView.Body.IsEmpty(),ESlateVisibility::HitTestInvisible);
            const bool bSkillPopup=DetailIndex!=INDEX_NONE&&bHasLiveSkillDetail;
            {
                const FString Fold=bSkillPopup?LiveSkillDetail.FoldCorner:FString();
                HudSetText(ActionDetailFold,Fold);HudSetShown(ActionDetailFoldChip,!Fold.IsEmpty(),ESlateVisibility::HitTestInvisible);
            }
            if(ActionDetailBody)
            {
                const FLinearColor BodyTint=!bSkillPopup?LDBroadcast::White
                    :LiveSkillDetail.PrimaryTone==1?LDInk::ToneOrange
                    :LiveSkillDetail.PrimaryTone==2?LDInk::ToneBlue
                    :LiveSkillDetail.PrimaryTone==4?LDInk::ToneGreen:LDBroadcast::White;
                ActionDetailBody->SetColorAndOpacity(BodyTint);
            }
            if(ActionFormulaPanel&&ActionFormulaText)
            {
                const bool bShowFormula=bSkillPopup&&bExpandFormula&&!LiveSkillDetail.FormulaLines.IsEmpty();
                HudSetShown(ActionFormulaPanel,bShowFormula,ESlateVisibility::HitTestInvisible);
                if(bShowFormula)
                {
                    // Each line broken only between terms at the panel's width (LDHUD::WrapFormulaLine), then marked up in its
                    // kind's ink with each attribute in its own.
                    TSharedRef<FSlateFontMeasure> Measure=FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
                    const float PopupScale=AppliedScale>0.f?AppliedScale:1.f;
                    const auto Width=[&Measure,this](const FString& Piece){return float(Measure->Measure(Piece,FormulaFont).X);};
                    TArray<FString> Marked;
                    for(int32 Index=0;Index<LiveSkillDetail.FormulaLines.Num();++Index)
                    {
                        const TCHAR* Tag=LDHUD::FormulaKindTag(LiveSkillDetail.FormulaKinds.IsValidIndex(Index)?LiveSkillDetail.FormulaKinds[Index]:LDHUD::EFormulaKind::Plain);
                        for(const FString& Piece:LDHUD::WrapFormulaLine(LiveSkillDetail.FormulaLines[Index],HudDetailWidth*PopupScale-LDHUDStyle::FormulaDockInset,Width))
                        {Marked.Add(LDHUD::FormulaMarkup(Piece,Tag));}
                    }
                    const FText Shown=FText::FromString(FString::Join(Marked,TEXT("\n")));
                    if(!ActionFormulaText->GetText().EqualTo(Shown)){ActionFormulaText->SetText(Shown);}
                }
            }
            if(ActionDetailFooter)
            {
                HudSetShown(ActionDetailFooter,bSkillPopup&&!LiveSkillDetail.FooterHint.IsEmpty(),ESlateVisibility::HitTestInvisible);
                if(bSkillPopup){HudSetText(ActionDetailFooter,LiveSkillDetail.FooterHint);}
            }
            // One explanation zone (VISION_AND_UI.md 界面分区与共存): next to the slot, icon or mark when that covers no other
            // HUD block, else the fixed dock right of the middle. Read from last frame's layout and the popup's own measured
            // size; neither depends on where it is placed, so this never feeds back.
            const FGeometry& Area=GetCachedGeometry();
            FVector2D OverTopLeft,OverBottomRight;
            if(DetailOver){const FGeometry& Over=DetailOver->GetCachedGeometry();OverTopLeft=FVector2D(Over.GetAbsolutePosition());OverBottomRight=OverTopLeft+FVector2D(Over.GetAbsoluteSize());}
            else{OverTopLeft=FVector2D(DetailMark->Left,DetailMark->Top);OverBottomRight=FVector2D(DetailMark->Right,DetailMark->Bottom);}
            const FBox2D Over(Area.AbsoluteToLocal(OverTopLeft),Area.AbsoluteToLocal(OverBottomRight));
            Popup->ForceLayoutPrepass();
            const FVector2D Screen=Area.GetLocalSize();
            // A popup taller than the screen (the expanded formulas of a long build) shrinks to fit rather than run off it.
            const double FitRoom=Screen.Y-2.*HudSafeTop,FullH=Popup->GetDesiredSize().Y;
            const float Fit=FullH>FitRoom&&FullH>0.?FMath::Max(.65f,float(FitRoom/FullH)):1.f;
            if(!FMath::IsNearlyEqual(Popup->GetRenderTransform().Scale.X,Fit)){Popup->SetRenderTransformPivot(FVector2D::ZeroVector);Popup->SetRenderScale(FVector2D(Fit,Fit));}
            const FVector2D PopupSize=Popup->GetDesiredSize()*Fit;
            const auto LocalBox=[&Area](const UWidget* Other)
            {
                if(!Other||!Other->IsVisible()){return FBox2D(ForceInit);}
                const FGeometry& G=Other->GetCachedGeometry();
                const FVector2D A=Area.AbsoluteToLocal(G.LocalToAbsolute(FVector2D::ZeroVector)),B=Area.AbsoluteToLocal(G.LocalToAbsolute(G.GetLocalSize()));
                return B.X-A.X>1.f&&B.Y-A.Y>1.f?FBox2D(A,B):FBox2D(ForceInit);
            };
            // A source on the action bar's stack (a slot, a stat icon) is read from the whole stack: the explanation stands
            // above the stat bar and life line, never over them.
            FBox2D Source=Over;
            const FBox2D Stack=LocalBox(BandStackBox);
            const bool bOnStack=Stack.bIsValid&&Stack.Intersect(Over);
            if(bOnStack){Source.Min.Y=FMath::Min(Source.Min.Y,Stack.Min.Y);}
            TArray<FBox2D,TInlineAllocator<14>> Avoid;
            for(const UWidget* Other:{static_cast<const UWidget*>(TargetCard.Get()),static_cast<const UWidget*>(MapColumn.Get()),
                static_cast<const UWidget*>(EventFeedPanel.Get()),static_cast<const UWidget*>(PromptFrame.Get()),
                static_cast<const UWidget*>(DeathBanner.Get()),static_cast<const UWidget*>(RestActionsPanel.Get()),
                static_cast<const UWidget*>(PhaseBanner.Get()),static_cast<const UWidget*>(NetSpikePanel.Get()),static_cast<const UWidget*>(DiagnosticsPanel.Get()),
                static_cast<const UWidget*>(ArtPerformancePanel.Get())})
            {const FBox2D Box=LocalBox(Other);if(Box.bIsValid){Avoid.Add(Box);}}
            // The whole stack stays blocked even for a source on it: a side placement must not cover a neighbouring slot.
            if(Stack.bIsValid){Avoid.Add(Stack);}
            if(SpineView().bShown&&TurfBarAbsolute.bIsValid)
            {Avoid.Add(FBox2D(Area.AbsoluteToLocal(TurfBarAbsolute.Min),Area.AbsoluteToLocal(TurfBarAbsolute.Max)));}
            // An open stat ring (and its callout) is a block too: the explanation takes a free side or the dock, never its wedges.
            if(const FBox2D Ring=Workshop?Workshop->RingAbsoluteBounds():FBox2D(ForceInit);Ring.bIsValid)
            {Avoid.Add(FBox2D(Area.AbsoluteToLocal(Ring.Min),Area.AbsoluteToLocal(Ring.Max)));}
            const FVector2D Dock(Screen.X-HudSafeSide-PopupSize.X,FMath::RoundToFloat(float(Screen.Y)*HudExplainDockTop));
            const LDHUD::FExplainPlace Placed=LDHUD::PlaceExplanation(Source,PopupSize,Screen,Avoid,8.f,HudSafeSide*.5f,Dock);
            const FVector2D Place(FMath::RoundToFloat(float(Placed.TopLeft.X)),FMath::RoundToFloat(float(Placed.TopLeft.Y)));
            if(!ActionDetailSlot->GetPosition().Equals(Place,.5f)){ActionDetailSlot->SetPosition(Place);}
            ExplainBox=FBox2D(Place,Place+PopupSize);
        }
        else{ExplainBox=FBox2D(ForceInit);}
    }

    const ALDWorldViewRelay* Relay=PC->LocalView();
    const FLDObservedFrameRead Frame=Relay?Relay->ReadObservedFrame():FLDObservedFrameRead();

    // Update authorized tactical sighting ledger for the hold-Tab scoreboard (#328 §4.4).
    if(ScoreSightingsMatch!=O.Match)
    {
        ScoreSightingsMatch=O.Match;
        ScoreSightings.Reset();
        ScoreRows.Reset();
    }
    if(Frame.Frame&&Frame.Status==ELDObservedViewStatus::Current&&Frame.Frame->MatchGeneration==O.Match)
    {
        for(const FLDObservedUnitView& SeenUnit:Frame.Frame->Units)
        {
            if(SeenUnit.Kind!=ELDObservedUnitKind::Contender||!SeenUnit.ContenderId.IsValid()){continue;}
            LDHUD::FTacticalSighting& Entry=ScoreSightings.FindOrAdd(SeenUnit.ContenderId);
            Entry.Presentation=SeenUnit.Presentation;
            if(SeenUnit.Level>0){Entry.LastSeenLevel=SeenUnit.Level;}
            if((SeenUnit.AuthorizedFieldMask&LDObservation::Actives)!=0)
            {
                for(int32 S=0;S<3;++S)
                {
                    if(SeenUnit.Actives.Abilities[S]!=0){Entry.RevealedActives[S]=SeenUnit.Actives.Abilities[S];}
                }
            }
        }
    }

    // #328 §4.3: TargetCard live view + 2.5s 55%-alpha lost-vision snapshot + seamless re-sight resume.
    if(LastTargetMatch!=O.Match)
    {
        LastTargetMatch=O.Match;
        bHasTargetSnapshot=false;
        LastTargetHandle.Invalidate();
        LastTargetContenderId.Invalidate();
    }
    FLDObservedUnitView Subject;bool bSelected=PC->ReadInspected(Subject);
    if(!bSelected&&bHasTargetSnapshot&&LastTargetContenderId.IsValid()&&(UiNow-LastTargetSeenAtSec)<2.5
        &&Frame.Frame&&Frame.Status==ELDObservedViewStatus::Current&&Frame.Frame->MatchGeneration==O.Match)
    {
        for(const FLDObservedUnitView& Candidate:Frame.Frame->Units)
        {
            if(Candidate.Kind==ELDObservedUnitKind::Contender&&Candidate.ContenderId==LastTargetContenderId)
            {
                PC->Inspect(Candidate.Handle,Candidate.ObservationEpoch);
                bSelected=PC->ReadInspected(Subject);
                break;
            }
        }
    }
    if(bSelected)
    {
        const FString SubjectName=Subject.Kind==ELDObservedUnitKind::Contender?LDHUD::ObservedContenderName(Lobby,Subject.ContenderId):FString();
        LastTargetCard=LDHUD::ObservedCard(Subject,SubjectName,Content,Frame.Frame?Frame.Frame->SampledAtServerSec:0.);
        // 连体婴: the rope's chip names the other end (the tie is public).
        if(const FGuid TiedTo=Subject.Kind==ELDObservedUnitKind::Contender?Public.Daily.TetherPartner(Subject.ContenderId):FGuid();TiedTo.IsValid())
        {
            for(LDHUD::FObservedCard::FStatusChip& Chip:LastTargetCard.StatusChips)
            {if(Chip.StatusId==uint8(ELDDemoStatusId::Tethered)){Chip.Tip+=TEXT("\n和 ")+LDHUD::RosterName(Lobby,TiedTo)+TEXT(" 拴在一起");}}
        }
        LastTargetHandle=Subject.Handle;
        LastTargetContenderId=Subject.Kind==ELDObservedUnitKind::Contender?Subject.ContenderId:FGuid();
        LastTargetCreatureId=Subject.CreatureId;
        LastTargetPresentation=Subject.Presentation;
        bLastTargetContender=Subject.Kind==ELDObservedUnitKind::Contender;
        LastTargetSeenAtSec=UiNow;
        bHasTargetSnapshot=true;
    }
    const bool bLostVisionGhost=!bSelected&&bHasTargetSnapshot&&(UiNow-LastTargetSeenAtSec)<2.5;
    if(!bSelected&&!bLostVisionGhost){bHasTargetSnapshot=false;}
    const bool bShowTarget=(bSelected||bLostVisionGhost)&&!bWorkshopOpen;
    const bool bCardComes=bShowTarget&&!LDMotion::IsShown(TargetCard);
    HudPresent(TargetCard,bShowTarget,ESlateVisibility::Visible,LDMotion::EFrom::Above,26.f);
    bReadModelLive|=DevLive(__LINE__,bLostVisionGhost);
    if(TargetCardSlot)
    {
        // The final's broadcast spine keeps the first top-centre row; the card stands under it, never over it (LDHUD::TopStack).
        const float Top=LDHUD::TopStack(SpineView().bShown,HudSafeTop).CardTop;
        const FVector2D Where(0.f,Top);
        if(!TargetCardSlot->GetPosition().Equals(Where,.5f)){TargetCardSlot->SetPosition(Where);}
    }
    if(bShowTarget)
    {
        if(UWidget* CardFace=TargetCard->GetContent()){LDTween::SetOpacity(CardFace,bLostVisionGhost?.55f:1.f);}
        const LDHUD::FObservedCard& Card=LastTargetCard;
        const TArray<LDHUD::FObservedCard::FStatusChip> Chips=LDHUD::KeyStatusChips(Card,HudTargetKeyMax);
        // The name (with the lost-vision mark), the public level and the health figure; the plate, bar and momentum are
        // painted from TargetPaint.
        FString NameLine=Card.Name;
        if(bLostVisionGhost){NameLine+=TEXT(" · 视野丢失");}
        HudSetText(TargetTitle,NameLine);
        HudSetText(TargetLevelText,bLastTargetContender&&Card.Level>0?FString::Printf(TEXT("LV%d"),Card.Level):FString());
        HudSetShown(TargetLevelText,bLastTargetContender&&Card.Level>0,ESlateVisibility::HitTestInvisible);
        HudSetText(TargetGlyph,bLastTargetContender?FString():Card.Name.Left(1));
        const bool bNewTarget=bCardComes||TargetTrailHandle!=LastTargetHandle;
        if(bNewTarget)
        {
            TargetTrailHandle=LastTargetHandle;TargetTrail.Reset();TargetFigure.Roll.Reset();
            TargetAt=FPlatformTime::Seconds();TargetHitAt=-1.;TargetSeenHealth=-1.f;
        }
        TargetPaint.bContender=bLastTargetContender;
        TargetPaint.Seat=bLastTargetContender?LDHUD::SeatOf(Lobby,LastTargetContenderId):INDEX_NONE;
        if(bLastTargetContender&&TargetPaint.Seat==INDEX_NONE){TargetPaint.Seat=LastTargetPresentation;}
        TargetPaint.CreatureInk=ULDHumanoidVisualComponent::MonsterTint(LastTargetCreatureId);
        // Own: the own green (combat HUD review colour roles); another contender: live red (colour blind: the enemy orange); a
        // camp: the camp health ink.
        const bool bSelfTarget=bLastTargetContender&&LastTargetContenderId==O.ContenderId;
        TargetPaint.HealthInk=!bLastTargetContender?LDHUDStyle::CampHealth:bSelfTarget?LDHUDStyle::OwnHealthFill(false,bColorblind)
            :bColorblind?LDHUDStyle::EnemyHealthColorblind:LDBroadcast::LiveRed;
        TargetPaint.bHealth=Card.Health.bKnown;TargetPaint.Health=Card.Health.Fraction;TargetPaint.Shield=Card.Shield;
        if(TargetPaint.bHealth)
        {
            if(TargetSeenHealth>=0.f&&TargetPaint.Health<TargetSeenHealth-.002f){TargetHitAt=FPlatformTime::Seconds();LDMotion::Pop(TargetHealth,1.2f,.2);}
            TargetSeenHealth=TargetPaint.Health;
        }
        if(Card.Health.bKnown){TargetFigure.Set(bSelected?double(Subject.Health.CurrentP2)/100.:TargetFigure.Value,Card.Health.Now);}
        else{TargetFigure.Unknown(TEXT("—"));}
        RollFigure(TargetHealth,TargetFigure,FPlatformTime::Seconds());
        HudSetColor(TargetHealth,TargetPaint.HealthInk);
        if(TargetHealth->GetToolTipText().ToString()!=Card.Health.Text){LDWidgets::SetTip(TargetHealth,Card.Health.Text);}
        TargetPaint.bMomentum=Card.bMomentum;TargetPaint.Momentum=Card.Momentum.Fraction;
        if(Card.bMomentum&&TargetBarSpot->GetToolTipText().ToString()!=Card.Momentum.Text){LDWidgets::SetTip(TargetBarSpot,Card.Momentum.Text);}
        // The status squares: grown on demand, the unused ones collapsed.
        while(TargetStatusTiles.Num()<Chips.Num())
        {
            UTextBlock* Glyph=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeSmall);Glyph->SetAutoWrapText(false);HudFace(Glyph,true,0);Glyph->SetJustification(ETextJustify::Center);
            auto* Rim=WidgetTree->ConstructWidget<UBorder>();Rim->SetBrush(HudRound(0.f,LDHUDStyle::Rim,LDBroadcast::RuleWidth));
            Rim->SetPadding(FMargin(0));Rim->SetHorizontalAlignment(HAlign_Center);Rim->SetVerticalAlignment(VAlign_Center);Rim->SetContent(Glyph);
            UImage* Icon=WidgetTree->ConstructWidget<UImage>();Icon->SetVisibility(ESlateVisibility::Collapsed);
            UTextBlock* Stack=LDWidgets::Text(WidgetTree,TEXT(""),LDHUDStyle::TypeTiny);Stack->SetAutoWrapText(false);HudFace(Stack,true,0);
            auto* Face=WidgetTree->ConstructWidget<UOverlay>();
            for(UWidget* Layer:{static_cast<UWidget*>(Rim),static_cast<UWidget*>(Icon)})
            {auto* LayerSlot=Face->AddChildToOverlay(Layer);LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);}
            {
                // The status row's ring (combat HUD review §8 目标卡): the time used as a dark wedge, the seconds above the square.
                auto* TileRing=WidgetTree->ConstructWidget<ULDPaintLayer>();TileRing->SetVisibility(ESlateVisibility::HitTestInvisible);
                TileRing->Painter=[this,TileIndex=TargetStatusTiles.Num()](const LDUIPaint::FContext& P)
                {
                    if(!TargetStatusLeft.IsValidIndex(TileIndex)){return;}
                    const FBox2D TileBox(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));
                    const FBox2D TileInner(TileBox.Min+FVector2D(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth),TileBox.Max-FVector2D(LDBroadcast::RuleWidth,LDBroadcast::RuleWidth));
                    if(TargetStatusLeft[TileIndex]>=0.f)
                    {HudPaintWedge(P,P.Layer,TileInner,360.f*(1.f-FMath::Clamp(TargetStatusLeft[TileIndex],0.f,1.f)),LDInk::CooldownShade.CopyWithNewOpacity(.78f));}
                    if(TargetStatusSecs.IsValidIndex(TileIndex)&&!TargetStatusSecs[TileIndex].IsEmpty())
                    {
                        const FSlateFontInfo TileSecFont=LDBroadcastPaint::FigureFont(15.f,AppliedScale>0.f?AppliedScale:1.f);
                        const FVector2D TileAt(TileBox.GetCenter().X,TileBox.Min.Y-1.);
                        for(const FVector2D& TileOff:{FVector2D(-1.,0.),FVector2D(1.,0.),FVector2D(0.,-1.),FVector2D(0.,1.)})
                        {LDBroadcastPaint::Text(P,P.Layer+1,TargetStatusSecs[TileIndex],TileSecFont,TileAt+TileOff,LDHUDStyle::Rim,FVector2D(.5,1.));}
                        LDBroadcastPaint::Text(P,P.Layer+2,TargetStatusSecs[TileIndex],TileSecFont,TileAt,LDBroadcast::White,FVector2D(.5,1.));
                    }
                };
                auto* TileRingSlot=Face->AddChildToOverlay(TileRing);TileRingSlot->SetHorizontalAlignment(HAlign_Fill);TileRingSlot->SetVerticalAlignment(VAlign_Fill);
            }
            {auto* StackSlot=Face->AddChildToOverlay(Stack);StackSlot->SetHorizontalAlignment(HAlign_Right);StackSlot->SetVerticalAlignment(VAlign_Bottom);}
            auto* Side=WidgetTree->ConstructWidget<USizeBox>();Side->SetWidthOverride(HudTargetStatusSide);Side->SetHeightOverride(HudTargetStatusSide);Side->SetContent(Face);
            Side->SetVisibility(ESlateVisibility::Visible);
            TargetStatusRow->AddChildToWrapBox(Side);
            TargetStatusTiles.Add(Side);TargetStatusRims.Add(Rim);TargetStatusIcons.Add(Icon);TargetStatusGlyphs.Add(Glyph);TargetStatusStacks.Add(Stack);
        }
        HudSetShown(TargetStatusRow,!Chips.IsEmpty(),ESlateVisibility::SelfHitTestInvisible);
        {
            // Each timed square's remaining share (FStatusRings over the sample's remainder) and its whole seconds.
            TargetStatusLeft.Init(-1.f,TargetStatusTiles.Num());TargetStatusSecs.Init(FString(),TargetStatusTiles.Num());
            TArray<FName> LiveTargetRings;
            const int64 SampleMs=int64(FMath::RoundToDouble(Frame.Frame?Frame.Frame->SampledAtServerSec*1000.:0.));
            for(int32 Index=0;Index<Chips.Num()&&Index<TargetStatusTiles.Num();++Index)
            {
                const LDHUD::FObservedCard::FStatusChip& TimedChip=Chips[Index];
                if(TimedChip.bFolded||TimedChip.RemainingMs<0){continue;}
                const FName RingKey(*FString::Printf(TEXT("Target.%d"),int32(TimedChip.StatusId)));
                TargetStatusLeft[Index]=TargetStatusRings.Fraction(RingKey,SampleMs+TimedChip.RemainingMs,SampleMs);
                TargetStatusSecs[Index]=TimedChip.RemainingMs>0?FString::Printf(TEXT("%lld"),(TimedChip.RemainingMs+999)/1000):FString();
                LiveTargetRings.Add(RingKey);
            }
            TargetStatusRings.Retain(LiveTargetRings);
        }
        for(int32 Index=0;Index<TargetStatusTiles.Num();++Index)
        {
            const bool bUsed=Chips.IsValidIndex(Index);
            HudSetShown(TargetStatusTiles[Index],bUsed,ESlateVisibility::Visible);
            if(!bUsed){continue;}
            const LDHUD::FObservedCard::FStatusChip& Chip=Chips[Index];
            if(!TargetStatusTiles[Index]->GetToolTipText().ToString().Equals(Chip.Tip,ESearchCase::CaseSensitive))
            {LDWidgets::SetTip(TargetStatusTiles[Index],Chip.Tip);}
            const FLinearColor Edge=Chip.bPositive?(bColorblind?LDInk::HelpsColorblind:LDHUDStyle::StatusPositive)
                :(bColorblind?LDInk::HurtsColorblind:LDHUDStyle::StatusNegative);
            if(TargetStatusRims[Index]->Background.OutlineSettings.Color!=FSlateColor(Edge))
            {TargetStatusRims[Index]->SetBrush(HudRound(0.f,Edge,LDBroadcast::RuleWidth));TargetStatusRims[Index]->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(.9f));}
            const bool bPicture=!Chip.bFolded&&LDUIIcons::Apply(TargetStatusIcons[Index],Chip.IconId,0.f);
            if(Chip.bFolded){TargetStatusIcons[Index]->SetVisibility(ESlateVisibility::Collapsed);}
            HudSetText(TargetStatusGlyphs[Index],bPicture?FString():Chip.Glyph);
            TargetStatusGlyphs[Index]->SetColorAndOpacity(FSlateColor(Edge));
            HudSetText(TargetStatusStacks[Index],Chip.Stacks>1?FString::FromInt(Chip.Stacks):FString());
        }
        {
            // SC-06: only the public milestone top tiers; past HudTargetMilestoneMax the last pill reads "+N" and names the rest.
            const TArray<FString>& Tops=Card.TopMilestones;
            const bool bFoldTops=Tops.Num()>HudTargetMilestoneMax;
            const int32 PillsShown=bFoldTops?HudTargetMilestoneMax+1:Tops.Num();
            HudSetShown(TargetMilestoneRow,bLastTargetContender&&PillsShown>0,ESlateVisibility::SelfHitTestInvisible);
            for(int32 Index=0;Index<TargetMilestonePills.Num();++Index)
            {
                const bool bPill=bLastTargetContender&&Index<PillsShown;
                HudSetShown(TargetMilestonePills[Index],bPill,ESlateVisibility::Visible);
                if(!bPill){continue;}
                const bool bFoldPill=bFoldTops&&Index==HudTargetMilestoneMax;
                HudSetText(TargetMilestoneNames[Index],bFoldPill?FString::Printf(TEXT("+%d"),Tops.Num()-HudTargetMilestoneMax):TEXT("★")+Tops[Index]);
                FString PillTip=FString(TEXT("三档里程碑 · "))+(bFoldPill?FString():Tops[Index]);
                if(bFoldPill)
                {
                    PillTip=FString(TEXT("三档里程碑"));
                    for(int32 Rest=HudTargetMilestoneMax;Rest<Tops.Num();++Rest){PillTip+=TEXT("\n")+Tops[Rest];}
                }
                if(!TargetMilestonePills[Index]->GetToolTipText().ToString().Equals(PillTip,ESearchCase::CaseSensitive))
                {LDWidgets::SetTip(TargetMilestonePills[Index],PillTip);}
            }
        }
        HudSetShown(TargetActivesRow,Card.bActives,ESlateVisibility::SelfHitTestInvisible);
        for(int32 Index=0;Card.bActives&&Index<TargetActiveTiles.Num();++Index)
        {
            const LDHUD::FObservedCard::FActiveChip& Chip=Card.Actives[Index];
            const FString Tip=Chip.bEmpty?FString():Chip.Key+TEXT(" · ")+Chip.Name+(Chip.Elements.IsEmpty()?FString():TEXT(" · ")+Chip.Elements);
            UWidget* Tile=TargetActiveTiles[Index]->GetParent()?TargetActiveTiles[Index]->GetParent()->GetParent():nullptr;
            if(Tile&&!Tile->GetToolTipText().ToString().Equals(Tip,ESearchCase::CaseSensitive)){LDWidgets::SetTip(Tile,Tip);}
            const bool bPicture=LDUIIcons::Apply(TargetActiveIcons[Index],Chip.IconId,0.f);
            HudSetText(TargetActiveNames[Index],Chip.bEmpty||bPicture?FString():Chip.Name.Left(1));
            TargetActiveTiles[Index]->SetBrushColor(LDBroadcast::Ink.CopyWithNewOpacity(Chip.bEmpty?.45f:.9f));
            const FLinearColor Inks[6]={LDBroadcast::White,LDBroadcast::Fire,LDBroadcast::Water,LDBroadcast::Shock,LDBroadcast::Chill,LDBroadcast::Rot};
            const bool bElement=Chip.Element>0&&Chip.Element<6;
            HudSetShown(TargetActiveElements[Index],bElement,ESlateVisibility::HitTestInvisible);
            if(bElement)
            {
                HudSetText(TargetActiveElementGlyphs[Index],LDHUD::ElementGlyph(Chip.Element));
                if(TargetActiveElements[Index]->GetBrushColor()!=Inks[Chip.Element]){TargetActiveElements[Index]->SetBrushColor(Inks[Chip.Element]);}
            }
        }
        if(bNewTarget)
        {
            // The new target's squares land one after another once its bar has drawn in.
            TArray<UWidget*> Landing;
            for(UWidget* Square:TargetStatusTiles){if(LDMotion::IsShown(Square)){Landing.Add(Square);}}
            for(UBorder* Square:TargetMilestonePills){if(LDMotion::IsShown(Square)){Landing.Add(Square);}}
            if(Card.bActives){for(UBorder* Square:TargetActiveTiles){if(UWidget* Side=Square&&Square->GetParent()?Square->GetParent()->GetParent():nullptr){Landing.Add(Side);}}}
            LDMotion::FPresence How;How.From=LDMotion::EFrom::Below;How.Travel=18.f;How.In=.2;How.Delay=.14;
            LDMotion::Stagger(Landing,.05,How,.35);
        }
    }

    // Controller intent notices go to the personal lane: target, pointer and order refusals as refusals, the rest plain.
    if(SeenIntent!=PC->IntentFeedback||SeenFeedback!=PC->FeedbackSerial())
    {
        SeenIntent=PC->IntentFeedback;SeenFeedback=PC->FeedbackSerial();
        const bool bRefused=PC->IntentFeedback.Contains(TEXT("施法"))||PC->IntentFeedback.Contains(TEXT("指针"))||PC->IntentFeedback.Contains(TEXT("无法到达"))
            ||PC->IntentFeedback.Contains(TEXT("不能下达"))||PC->IntentFeedback.Contains(TEXT("不能移动"))||PC->IntentFeedback.Contains(TEXT("目标"));
        // A test-mode receipt line (LDPlayerDevTest) never reaches the lane outside a test session.
        if(!PC->IntentFeedback.StartsWith(TEXT("测试模式"))||Lobby.DevTestSession){PushNotice(PC->IntentFeedback,bRefused?ENoticeTone::Reject:ENoticeTone::Info);}
    }
    // 首局引导: use the current bindings, not the keyboard defaults.
    if(bOwnMatch&&LDFirstMatchGuide::IsActive())
    {
        const FString BuildKey=PC->BindingLabel(TEXT("Workshop"));
        // The page open (or about to open by itself): no key to press, so no keycap lead either.
        const bool bPageUp=AutoOpenSince>=0||(ChoicesPanel&&ChoicesPanel->IsPanelOpen());
        const FString BuildLead=bPageUp?FString():BuildKey;
        const bool bGuideFree=!Public.Daily.bVoteOpen&&!PersonalNotices.ContainsByPredicate(
            [](const FPersonalNotice& Item){return Item.Tone==ENoticeTone::Guide;});
        // P3-D 首局三幕 (LDFirstMatchGuide::NextAct): R0 after the vote, F1 out of combat with points, the final's opening lock.
        LDFirstMatchGuide::FActState Act;
        LDFirstMatchGuide::BeatsOf(Public,Act);
        Act.bLaneFree=bGuideFree;Act.bPageOpen=bPageUp;Act.bAlive=bAlive;Act.bInCombat=bLaneInCombat;
        Act.UnspentPoints=Progression?Progression->UnspentPoints:0;
        switch(LDFirstMatchGuide::NextAct(Act,GuideActsTold))
        {
        case LDFirstMatchGuide::EAct::PickCard:
            PushNotice(LDFirstMatchGuide::PickCardLine(BuildKey,HudSlotKeys(*PC).Of(0),bPageUp),ENoticeTone::Guide,BuildLead);FocusGuide(EGuideFocus::Build);break;
        case LDFirstMatchGuide::EAct::Points:
        {
            const FString StatKey=PC->BindingLabel(TEXT("Details"));
            PushNotice(LDFirstMatchGuide::PointsLine(StatKey),ENoticeTone::Guide,StatKey);FocusGuide(EGuideFocus::Build);break;
        }
        case LDFirstMatchGuide::EAct::FinalTurf:
            PushNotice(LDFirstMatchGuide::FinalTurfLine(Public.Showdown.WinScore>0?Public.Showdown.WinScore
                :(Content?int32(Content->Parameters.TurfWinScore):0)),ENoticeTone::Guide,LDTerms::TurfGlyph);FocusGuide(EGuideFocus::Turf);break;
        default: break;
        }
        const bool bCanGuideSpawn=bDeathWait&&!bPageUp&&bClock&&PC->Controls&&LDHUD::SpawnChoice(O,true,NowMs).bVisible;
        if(!bCanGuideSpawn&&!DeathGuide.IsEmpty())
        {
            const auto IsDeathGuide=[this](const auto& Item){return Item.Tone==ENoticeTone::Guide&&Item.Text==DeathGuide;};
            PersonalNotices.RemoveAll(IsDeathGuide);
            CalmNotices.RemoveAll(IsDeathGuide);
            DeathGuide.Reset();
        }
        if(!bGuideDeathTold&&bCanGuideSpawn)
        {
            const FString Keys=PC->Controls->SlotsLabel(LDControlActions::Spawns().Left(O.Pacing.SpawnCandidates.Num()));
            bGuideDeathTold=true;
            DeathGuide=Public.Showdown.bStarted?LDTerms::GuideFinalDeath(BuildKey,false,Keys):LDTerms::GuideFieldDeath(BuildKey,false,Keys);
            PushNotice(DeathGuide,ENoticeTone::Guide,BuildLead);FocusGuide(EGuideFocus::Spawn);
        }
        // Unlike a gain, an objective hint must never be replayed from the calm queue after its opening.
        if(bClock)
        {
            const auto Previous=StageHints.Pending;
            const bool bWasCarrier=StageHints.bCarrier;
            const bool bSafe=bAlive&&!bPageUp&&!Overlay&&!bLaneInCombat&&!DailyWarning.bSwap&&!DailyWarning.bTyphoon
                &&!TurfBarView.bOwnFrozen&&!TurfBarView.bGateFeedback&&ScoreHold==LDHUD::EScoreboardHold::None
                &&!WinnerMomentActive();
            const auto Hint=StageHints.Observe(Public,O.ContenderId,NowMs,bSafe);
            if(Previous!=StageHints.Pending||bWasCarrier!=StageHints.bCarrier||!bSafe)
            {PersonalNotices.RemoveAll([](const FPersonalNotice& Item){return Item.Tone==ENoticeTone::Stage;});}
            switch(Hint)
            {
            case LDHUD::EStageHint::Flag: PushNotice(StageHints.bMultiFlag?LDTerms::GuideFlags:LDTerms::GuideFlag,ENoticeTone::Stage,LDTerms::FlagGlyph);break;
            case LDHUD::EStageHint::Arena: PushNotice(LDTerms::GuideArena,ENoticeTone::Stage,LDTerms::ArenaGlyph);break;
            case LDHUD::EStageHint::Escort: PushNotice(StageHints.bCarrier?LDTerms::GuideEscort:LDTerms::GuideEscortIntercept,ENoticeTone::Stage,LDTerms::EscortGlyph);break;
            case LDHUD::EStageHint::Turf: PushNotice(LDTerms::GuideTurf,ENoticeTone::Stage,LDTerms::TurfGlyph);break;
            case LDHUD::EStageHint::Gate: PushNotice(StageHints.bCarrier?LDTerms::GuideGate:LDTerms::GuideIntercept,ENoticeTone::Stage,LDTerms::GateGlyph);break;
            default: break;
            }
        }
    }
    PresentPersonalLane(UiNow,!WinnerMomentActive());
    bReadModelLive|=DevLive(__LINE__,AutoOpenSince>=0||(Workshop&&(Workshop->IsOpening()||Workshop->ShowsCountdown()||(Workshop->IsOpen()&&bRestPhase
        &&LDHUD::ReadModelRingMoves(Public.Timeline.StepStartedAtMs,Public.Timeline.StepEndsAtMs)))));
}

ULDHUD::FSlotPassScope ULDHUD::SlotPassScopeOf(ALDPlayerController& PC,const ALDGameState& GS,bool bOwnHit) const
{
    // The same values RebuildReadModelSections reads for the pass, from the same sources.
    FSlotPassScope Scope;
    const FLDOwnerState& O=PC.OwnerState;const FLDPublicMatchView& Public=GS.PublicMatch;
    Scope.Owner=&O;
    Scope.bOwnMatch=Public.Generation!=0&&Public.Generation==O.Match;
    Scope.bPlaying=Scope.bOwnMatch&&(Public.Phase==ELDMatchPhase::Rest||Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen);
    Scope.bClock=PC.ReadDemoAuthorityTimeMs(Scope.NowMs);
    Scope.bAlive=O.LifePhase==ELDLifePhase::Alive;
    Scope.UiNow=GetWorld()->GetRealTimeSeconds();
    Scope.OwnCombat=Scope.bOwnMatch&&O.Life!=0&&PC.CombatView.Generation==O.Match&&PC.CombatView.Life==O.Life?&PC.CombatView:nullptr;
    Scope.Progression=PC.ReadOwnProgression();
    // The catalog the last full build displayed (a changed one is a new read model key).
    Scope.Content=DisplayContent?&DisplayContent->Get():nullptr;
    Scope.bInputSuppressed=PC.IsWorldInputSuppressed();
    const FKey DetailsKey=PC.BindingKey(TEXT("Details"));
    Scope.bDetailsHeld=Scope.bOwnMatch&&Scope.bPlaying&&DetailsKey.IsValid()&&PC.IsInputKeyDown(DetailsKey)&&!PC.IsWorldInputCaptured();
    Scope.bOwnHit=bOwnHit;
    return Scope;
}
void ULDHUD::PresentActionSlots(ALDPlayerController& PlayerController,const FSlotPassScope& Scope,FSlotPassOut& Out)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_ActionSlots);
    ALDPlayerController* PC=&PlayerController;
    const FLDOwnerState& O=*Scope.Owner;const FLDCombatOwnerView* OwnCombat=Scope.OwnCombat;
    const FLDProgressionView* Progression=Scope.Progression;const FLDDemoContentDefinitions* Content=Scope.Content;
    const bool bOwnMatch=Scope.bOwnMatch,Playing=Scope.bPlaying,bAlive=Scope.bAlive,bClock=Scope.bClock;
    const bool bInputSuppressed=Scope.bInputSuppressed,bDetailsHeld=Scope.bDetailsHeld,bOwnHit=Scope.bOwnHit;
    const int64 NowMs=Scope.NowMs;const double UiNow=Scope.UiNow;
    // The pass's own live mark, kept apart from the rest of the build's.
    const bool bOuterLive=bReadModelLive;bReadModelLive=false;
    ELDCombatEntry ArmedEntry=ELDCombatEntry::None;const bool bArmed=PC->ReadArmedCombatEntry(ArmedEntry);
    // An armed aim cancelled since the last sample flashes its slot once.
    const ELDCombatEntry CancelledEntry=PC->GetArmedCancelSerial()!=SeenArmedCancel?PC->GetArmedCancelEntry():ELDCombatEntry::None;
    SeenArmedCancel=PC->GetArmedCancelSerial();
    // A quick cast that found no target near the pointer: its slot shakes and one refusal sound plays.
    const bool bNoTarget=PC->GetNoTargetSerial()!=SeenNoTarget;
    SeenNoTarget=PC->GetNoTargetSerial();
    if(bNoTarget&&CancelledEntry!=ELDCombatEntry::None){LDWidgets::PlayCue(this,ELDAudioCue::UIReject);}
    if(PC->CombatReceipts.Serial()!=SeenCombatReceipt)
    {
        TArray<FLDCombatActionReceipt> Arrived;
        if(const uint32 Lost=PC->CombatReceipts.ReadSince(SeenCombatReceipt,Arrived)){UE_LOG(LogLDUI,Warning,TEXT("LD_HUD_COMBAT_RECEIPTS_MISSED %u"),Lost);}
        for(const FLDCombatActionReceipt& Receipt:Arrived)
        {
            if(Receipt.Generation!=O.Match||Receipt.Life!=O.Life){continue;}
            int32 MatchedSlot=INDEX_NONE;
            for(int32 Pressed=0;Pressed<ActionSlots.Num();++Pressed)
            {
                if((Pressed<3?PC->SkillAtKey[Pressed]:HudActionEntries[Pressed])==Receipt.Entry){MatchedSlot=Pressed;}
            }
            if(ActionSlots.IsValidIndex(MatchedSlot)&&Receipt.Phase==ELDCombatPhase::Rejected)
            {
                ShowSkillRefusal(Receipt,MatchedSlot,PC->BindingLabel(HudActionBindings[MatchedSlot]),
                    OwnCombat?MakeArrayView(OwnCombat->Statuses):TConstArrayView<FLDCombatStatusView>(),UiNow);
            }
            // P1-B 预输入上膛: a press the server chambered turns its slot's gold run and clicks once, very lightly.
            if(ActionSlots.IsValidIndex(MatchedSlot)&&LDHUD::StepSlotPrime(ActionSlots[MatchedSlot].Prime,Receipt,UiNow))
            {LDAudioFeel::PreInputPrimed(*this);}
            if(Receipt.bProtectionRemoved&&ToldProtectionLifeRevision!=Receipt.LifeRevision)
            {
                ToldProtectionLifeRevision=Receipt.LifeRevision;
                PushNotice(LDTerms::ProtectionRemoved());
            }
        }
    }
    uint8 ControlBits=0;
    if(OwnCombat){for(const FLDCombatStatusView& Status:OwnCombat->Statuses){ControlBits|=Status.ControlBlocks;}}
    const bool bAltHeld=PC->IsInputKeyDown(EKeys::LeftAlt)||PC->IsInputKeyDown(EKeys::RightAlt);
    const bool bExpandFormula=(bAltHeld||bDetailsHeld)&&!PC->IsWorldInputCaptured();
    // The slot under the pointer (by its laid-out box, so a disabled slot explains itself as well) gets the description.
    FVector2D Pointer=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetCursorPos():FVector2D(-1,-1);
#if WITH_DEV_AUTOMATION_TESTS
    // A probe's hover point stands in for the cursor for the hover cards only; unset, nothing changes.
    if(const UWidget* Over=ProbeHoverOver.Get())
    {
        // The widget's own centre in this frame's layout, so the point follows a resized window.
        Pointer=FVector2D(Over->GetCachedGeometry().GetAbsolutePositionAtCoordinates(FVector2D(.5,.5)));
        bReadModelLive=DevLive(__LINE__,true);
    }
#endif
    int32 DetailIndex=INDEX_NONE;LDHUD::FActionDetailView DetailView;
    LDHUD::FLiveSkillTooltip LiveSkillDetail;bool bHasLiveSkillDetail=false;
    // A build card that triggered for the own life rides the personal lane by name (×N while it repeats); a punch's free cast
    // (card_fist_skill) also flashes its skill's slot gold. Phase 2E: an encore's repeat flashes no slot (it read as the slot's
    // cooldown being over); its name still rides the lane.
    FName EncoreHost;
    if(OwnCombat&&bClock)
    {
        // A new match's director numbers its receipts from the start again.
        if(CardTriggerToldMatch!=OwnCombat->Generation){CardTriggerToldMatch=OwnCombat->Generation;CardTriggerTold=0;}
        for(const FLDCardTriggerCue& Cue:LDHUD::FreshCardTriggers(OwnCombat->Cues.CardTriggers,CardTriggerTold,NowMs,1500))
        {
            FString Glyph;
            const FString CardName=LDHUD::CardTriggerLine(Content,Cue.Card,Glyph);
            if(!CardName.IsEmpty()){PushNotice(CardName,ENoticeTone::Card,Glyph);}
            if(LDHUD::CardTriggerFlashesSlot(Cue)){EncoreHost=Cue.Host;}
        }
    }
    // The slots' card stats are one value for the whole pass (the level, attributes and spent points of this view).
    LDHUD::FCardStats SlotCard=OwnCombat?LDHUD::CardStatsOf(Progression?Progression->Level:1,OwnCombat->Attributes,Content?&Content->Parameters:nullptr)
        :LDHUD::CardStatsOf(Progression?Progression->Level:1,TArray<FLDCombatAttributeRowView>(),Content?&Content->Parameters:nullptr);
    if(Progression&&Progression->bValid&&Content){LDHUD::SetStatPoints(SlotCard,*Progression,*Content);}
    // Holding Alt spells out each number's scaling (base + AD/AP/HP shares) instead of its current total.
    SlotCard.bShowScalingFormula=FSlateApplication::IsInitialized()&&FSlateApplication::Get().GetModifierKeys().IsAltDown();
    for(int32 Index=0;Index<ActionSlots.Num();++Index)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_ActionSlot);
        const LDHUD::EActionSlot SlotKind=static_cast<LDHUD::EActionSlot>(Index);
        // Q/W/E positions show the entries the local slot order puts there (#97 drag to swap).
        const ELDCombatEntry Wanted=Index<3?PC->SkillAtKey[Index]:HudActionEntries[Index];
        LDHUD::FActionInput Input;Input.Slot=SlotKind;
        if(const FLDCombatEntryView* Source=OwnCombat?OwnCombat->Entries.FindByPredicate([Wanted](const FLDCombatEntryView& Candidate){return Candidate.Entry==Wanted;}):nullptr)
        {
            Input=LDHUD::ActionInput(*Source,SlotKind,Content);
            uint8 SlotControlMask=HudActionControl[Index];
            if(Index<3&&Content&&!Input.DefinitionId.IsNone())
            {
                if(const FLDDemoAbilityDefinition* Ability=Content->FindAbility(Input.DefinitionId.ToString()))
                {
                    if(Ability->Values.Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Eff){return Eff.GetOp()==ELDDemoEffectOp::Dash;}))
                    {
                        SlotControlMask|=uint8(ELDCombatControlBlock::Displacement);
                    }
                }
            }
            ActionSlots[Index].ControlMask=SlotControlMask;
            Input.bControlled=(ControlBits&SlotControlMask)!=0;
            if(Input.bControlled&&OwnCombat)
            {
                Input.ControlLabel=LDHUD::ControlStatusBadge(OwnCombat->Statuses,SlotControlMask);
                if(Input.ControlLabel.IsEmpty()&&(SlotControlMask&uint8(ELDCombatControlBlock::Displacement))&&OwnCombat->bRooted)
                {
                    Input.ControlLabel=TEXT("定身");
                }
            }
        }
        LDHUD::FActionContext Context;Context.KeyLabel=PC->BindingLabel(HudActionBindings[Index]);Context.BuildKey=PC->BindingLabel(TEXT("Workshop"));
        Context.bOwnContext=bOwnMatch&&O.Life!=0;
        Context.bPlaying=Playing;Context.bAlive=bAlive;Context.bClock=bClock;Context.NowMs=NowMs;
        Context.bInputCaptured=bInputSuppressed;
        Context.bMomentumKnown=OwnCombat&&OwnCombat->bHasBody&&OwnCombat->MaxMomentumP2>0;Context.MomentumP2=OwnCombat?OwnCombat->MomentumP2:0;
        Context.Card=SlotCard;
        const LDHUD::FActionView View=LDHUD::Action(Input,Context);
        FLDHUDActionSlot& Entry=ActionSlots[Index];
        const LDHUD::EActionLook Look=LDHUD::ActionLook(View,bArmed&&ArmedEntry==Wanted);
        const bool bCooling=View.CooldownRemainingMs>0;
        // A cooldown that runs out on a usable slot within the same life flashes that slot once.
        if(Entry.bCooling&&!bCooling&&Entry.CoolingMatch==O.Match&&Entry.CoolingLife==O.Life&&Look==LDHUD::EActionLook::Ready)
        {Entry.FlashAt=UiNow;Entry.ReadyAt=UiNow;Entry.bFlashGold=false;LDWidgets::PlayCue(this,ELDAudioCue::UISlotReady);LDMotion::Pop(Entry.KeyBand,1.35f,.26);}
        {
            const bool bSameLife=Entry.CoolingMatch==O.Match&&Entry.CoolingLife==O.Life;
            const bool bShortNow=Look==LDHUD::EActionLook::MomentumShort;
            if(bSameLife&&!Entry.bCooling&&bCooling){Entry.CastAt=UiNow;}
            if(bSameLife&&Entry.bShort&&!bShortNow&&!bCooling&&Look==LDHUD::EActionLook::Ready){Entry.AffordAt=UiNow;LDMotion::Pop(Entry.CostChip,1.5f);}
            Entry.bShort=bShortNow;
        }
        Entry.bCooling=bCooling;Entry.CoolingMatch=O.Match;Entry.CoolingLife=O.Life;
        if(Index<3&&!EncoreHost.IsNone()&&Input.DefinitionId==EncoreHost){Entry.FlashAt=UiNow;Entry.bFlashGold=true;}
        if(CancelledEntry!=ELDCombatEntry::None&&CancelledEntry==Wanted)
        {
            Entry.CancelledAt=UiNow;
            if(bNoTarget)
            {
                Entry.ShakeAt=UiNow;Entry.ShakeSeconds=.35;
                PushNotice(TEXT("没有目标"),ENoticeTone::Reject,Context.KeyLabel);
            }
        }
        const FHudLookStyle Style=HudLookStyle(Look);
        const EHudIconKind IconKind=(View.ExecutionBlocks&LDHUD::ActionEmpty)?EHudIconKind::Empty
            :SlotKind==LDHUD::EActionSlot::Dash?EHudIconKind::Dash:EHudIconKind::Active;
        const bool bHover=Entry.Button->IsHovered();
        const bool bRejected=Entry.RejectedAt>=0&&UiNow-Entry.RejectedAt<LDHUDStyle::NoticeSeconds;
        // The cooldown mask and its tenths, the ready flash and the red ring move with time.
        bReadModelLive|=DevLive(__LINE__,bCooling||bRejected||Entry.FlashAt>=0||Entry.CancelledAt>=0);
        bReadModelLive|=DevLive(__LINE__,LDHUD::SlotPrimed(Entry.Prime,UiNow));
        Entry.bHasSource=Index<3&&Input.bHasSource;
        const int32 LookKey=((int32(Look)*4+int32(IconKind))*2+(bHover?1:0))*2+(bRejected?1:0);
        if(Entry.AppliedLook!=LookKey)
        {
            // Hovering brightens the edge and a refused press turns the ring red; the fill and the icon keep naming the state.
            Entry.AppliedLook=LookKey;
            const FLinearColor Edge=bRejected?LDBroadcast::LiveRed:bHover?Style.Edge+(FLinearColor::White-Style.Edge)*.4f:Style.Edge;
            const float EdgeWidth=bRejected?3.f:bHover?FMath::Max(Style.EdgeWidth,2.f):Style.EdgeWidth;
            Entry.Frame->SetBrush(HudRound(0.f,Edge,EdgeWidth));Entry.Frame->SetBrushColor(Style.Fill);
            HudSetColor(Entry.Glyph,Look==LDHUD::EActionLook::Blocked||Look==LDHUD::EActionLook::Empty?LDBroadcast::Grey:LDBroadcast::White);
            Entry.KeyBand->SetBrushColor(bRejected?LDBroadcast::LiveRed:Style.Band);
            HudSetColor(Entry.Key,bRejected?LDBroadcast::White:Style.KeyInk);
        }
        HudSetText(Entry.Key,View.Key);HudSetText(Entry.Glyph,View.Glyph);
        // The skill's composed icon: its base (a recipe's or the delivery's), its main card's emblem, its element's badge.
        const LDHUD::FComposedIcon Composed=Index<3&&Input.bHasSource
            ?LDHUD::ComposedIcon(Content,Progression,Input.DefinitionId):LDHUD::FComposedIcon();
        const FString& BaseIcon=Composed.BaseIconId.IsEmpty()?View.IconId:Composed.BaseIconId;
        {
            // The same artwork in every state, square and filling the face (no rounded corner showing the backing).
            const int32 Tint=int32(HudIconTintOf(Look));
            if(Entry.AppliedIcon!=BaseIcon||Entry.AppliedTint!=Tint)
            {
                Entry.AppliedIcon=BaseIcon;Entry.AppliedTint=Tint;
                const bool bPicture=LDUIIcons::Apply(Entry.Picture,BaseIcon,0.f,HudIconTint(EHudIconTint(Tint)));
                HudSetShown(Entry.Glyph,!bPicture,ESlateVisibility::HitTestInvisible);
            }
        }
        {
            // The element the bound active applies (a crafted skill's first installed one), in its element ink.
            const uint8 Element=Composed.Element;
            Entry.FaceElement=Element<6?Element:uint8(0);Entry.bFaceRecipe=Composed.bRecipe;
            if(Entry.AppliedEmblem!=Composed.EmblemIconId)
            {
                Entry.AppliedEmblem=Composed.EmblemIconId;
                // The card icon's own outline (circle, plug square, shield) tells its type; P3-A: no black square behind it.
                // Without its imported texture the corner stays empty: a bare character over the main icon reads as noise.
                LDUIIcons::Apply(Entry.EmblemPicture,Composed.EmblemIconId,0.f,FLinearColor::White,FVector2D(LDHUD::SlotEmblemIconPx,LDHUD::SlotEmblemIconPx));
                HudSetText(Entry.EmblemGlyph,FString());
                Entry.EmblemChip->SetBrushColor(FLinearColor::Transparent);
            }
            HudSetShown(Entry.EmblemChip,!Composed.EmblemIconId.IsEmpty()&&Entry.EmblemPicture->GetVisibility()!=ESlateVisibility::Collapsed,
                ESlateVisibility::HitTestInvisible);
            const FLinearColor Inks[6]={LDBroadcast::White,LDBroadcast::Fire,LDBroadcast::Water,LDBroadcast::Shock,LDBroadcast::Chill,LDBroadcast::Rot};
            Entry.FxInk=Inks[Element<6?Element:0];
            HudSetShown(Entry.ElementChip,Element>0&&Element<6,ESlateVisibility::HitTestInvisible);
            if(Element>0&&Element<6)
            {
                if(Entry.AppliedElement!=Element)
                {
                    Entry.AppliedElement=Element;
                    const bool bBadge=LDUIIcons::Apply(Entry.ElementPicture,LDUIIcons::ElementIcon(Element),0.f,FLinearColor::White,
                        LDHUD::SlotFaceLayout(HudSlotSide-2.f*LDBroadcast::RuleWidth,LDBroadcast::RuleWidth).Element.GetSize());
                    HudSetText(Entry.ElementGlyph,bBadge?FString():LDHUD::ElementGlyph(Element));
                    Entry.ElementChip->SetPadding(bBadge?FMargin(0):FMargin(4,0));
                    Entry.ElementChip->SetBrushColor(bBadge?FLinearColor::Transparent:Inks[Element]);
                }
            }
            else if(Entry.AppliedElement!=0)
            {
                Entry.AppliedElement=0;
                LDUIIcons::Apply(Entry.ElementPicture,FString(),0.f);
                HudSetText(Entry.ElementGlyph,FString());
            }
        }
        // HUD motion 11: the ready charges stand on the segmented lip over the face (PaintChargeLip) instead of the figure chip.
        // Its spend and return come only from the server's track (View.Charges is LDCombatSourceRules::ChargesReady of the
        // sent ReadyAtMs, the cost check's own formula), never from the key press.
        HudSetShown(Entry.ChargeChip,false,ESlateVisibility::HitTestInvisible);
        Entry.LipCharges=View.Charges.IsEmpty()?0:FMath::Max(Input.Charges,1);
        Entry.LipReadyAtMs=Input.ReadyAtMs;Entry.LipChargeMs=Input.CooldownMs;
        if(Entry.LipCharges>1){TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_ChargeWatch);Entry.ChargeWatch.Observe(O.Match,O.Life,Entry.LipCharges,Input.ReadyAtMs,Input.CooldownMs,NowMs,UiNow);}
        else{Entry.ChargeWatch.Reset();}
        {
            const float Dip=Entry.ChargeWatch.SpentAt>=0.&&!ReducedFx()?LDHudBeats::SpendDip(UiNow-Entry.ChargeWatch.SpentAt):0.f;
            LDTween::SetTranslation(Entry.Picture,FVector2D(0.f,Dip));LDTween::SetTranslation(Entry.Glyph,FVector2D(0.f,Dip));
        }
        // The ready charge count changes with time alone: keep the read model live while a charge is recovering.
        bReadModelLive|=DevLive(__LINE__,!View.Charges.IsEmpty()&&Input.ReadyAtMs>NowMs);
        bReadModelLive|=Entry.ChargeWatch.IsMoving(UiNow);
        Entry.CooldownFraction=bCooling?View.CooldownFraction:0.f;
        Entry.InstallmentFraction=bCooling?View.InstallmentFraction:0.f;
        Entry.CooldownLeftMs=bCooling?View.CooldownRemainingMs:0;
        Entry.bQuickWitArc=View.bQuickWitArc;
        // The arcs end with the window on the clock alone: keep the read model live while they show.
        bReadModelLive|=DevLive(__LINE__,View.bQuickWitArc);
        // A Q/W/E slot not open yet names the rest that opens it (R1 W, R2 E) where its countdown would be.
        FString LockedRest;
        {
            const int32 ServerSlot=Wanted==ELDCombatEntry::Q?0:Wanted==ELDCombatEntry::W?1:Wanted==ELDCombatEntry::E?2:INDEX_NONE;
            // Every open slot holds a delivery (LDProgression::OpenSlots): an empty one is not open yet.
            if(ServerSlot!=INDEX_NONE&&(View.ExecutionBlocks&LDHUD::ActionEmpty)&&Progression&&LDHUD::ActiveInSlot(*Progression,uint8(ServerSlot)).IsNone())
            {LockedRest=FString::Printf(TEXT("R%d"),ServerSlot);}
        }
        {
            // P3-A 一区一职 (LDHUD::SlotFace): the centre's one thing (control tag > cooldown seconds > unopened rest), the seconds
            // beside a control tag on the centre's row, the cost corner (grey when short; the missing momentum only while a
            // refused short press shakes) and the whole slot dimmed while short.
            const double GapShakeAge=Entry.GapShakeAt>=0.?UiNow-Entry.GapShakeAt:-1.;
            if(GapShakeAge>=LDHUD::SlotRefusalShakeSeconds){Entry.GapShakeAt=-1.;}
            bReadModelLive|=DevLive(__LINE__,Entry.GapShakeAt>=0.);
            const LDHUD::FSlotFace FaceView=LDHUD::SlotFace(View,LockedRest,GapShakeAge);
            const bool bCentreControl=FaceView.Centre==LDHUD::ESlotCentre::Control;
            const bool bCentreCooldown=FaceView.Centre==LDHUD::ESlotCentre::Cooldown;
            const bool bCentreRest=FaceView.Centre==LDHUD::ESlotCentre::Unopened;
            HudSetText(Entry.ControlBadge,bCentreControl?FaceView.CentreText:FString());HudSetShown(Entry.ControlChip,bCentreControl,ESlateVisibility::HitTestInvisible);
            HudSetText(Entry.Countdown,bCentreCooldown?FaceView.CentreText:FString());HudSetShown(Entry.Countdown,bCentreCooldown,ESlateVisibility::HitTestInvisible);
            // The last second beats three times.
            const double WaitLeft=double(View.CooldownRemainingMs)/1000.;
            LDTween::SetScale(Entry.Countdown,bCentreCooldown&&WaitLeft>0.&&WaitLeft<1.?1.f+.2f*float(FMath::Abs(FMath::Sin(WaitLeft*UE_DOUBLE_PI*3.))):1.f);
            HudSetText(Entry.EdgeCountdown,FaceView.EdgeSeconds);HudSetShown(Entry.EdgeCountdown,!FaceView.EdgeSeconds.IsEmpty(),ESlateVisibility::HitTestInvisible);
            HudSetText(Entry.LockLabel,bCentreRest?FaceView.CentreText:FString());HudSetShown(Entry.LockLabel,bCentreRest,ESlateVisibility::HitTestInvisible);
            HudSetText(Entry.Cost,FaceView.CornerText);HudSetShown(Entry.CostChip,FaceView.Corner!=LDHUD::ESlotCorner::None,ESlateVisibility::HitTestInvisible);
            if(Entry.AppliedCorner!=uint8(FaceView.Corner))
            {
                Entry.AppliedCorner=uint8(FaceView.Corner);
                const bool bGapCorner=FaceView.Corner==LDHUD::ESlotCorner::Gap;
                Entry.CostChip->SetBrushColor(bGapCorner?LDHUDStyle::Momentum:LDBroadcast::Ink.CopyWithNewOpacity(.9f));
                HudSetColor(Entry.Cost,bGapCorner?LDBroadcast::Ink:FaceView.Corner==LDHUD::ESlotCorner::CostShort?LDHUDStyle::SlotCostShort:LDHUDStyle::Momentum);
            }
            const float FaceDim=FaceView.bDimmed?LDHUDStyle::SlotShortDim:1.f;
            if(Entry.AppliedDim!=FaceDim)
            {
                Entry.AppliedDim=FaceDim;
                for(UWidget* Badge:{static_cast<UWidget*>(Entry.ElementChip.Get()),static_cast<UWidget*>(Entry.EmblemChip.Get()),static_cast<UWidget*>(Entry.ChargeChip.Get())})
                {if(Badge){Badge->SetRenderOpacity(FaceDim);}}
            }
        }
        // An empty slot fades as a whole; the ready flash pops the slot and fades out.
        const float Opacity=Look==LDHUD::EActionLook::Empty?.75f:1.f;
        if(Entry.AppliedOpacity!=Opacity){Entry.AppliedOpacity=Opacity;Entry.Box->SetRenderOpacity(Opacity);}
        const double FlashAge=Entry.FlashAt>=0?UiNow-Entry.FlashAt:LDHUDStyle::ReadyFlashSeconds;
        const bool bFlash=FlashAge<LDHUDStyle::ReadyFlashSeconds;
        if(!bFlash){Entry.FlashAt=-1;Entry.bFlashGold=false;}
        // A cancelled aim flashes red and wins over the ready flash.
        const double CancelAge=Entry.CancelledAt>=0?UiNow-Entry.CancelledAt:LDHUDStyle::ReadyFlashSeconds;
        const bool bCancelFlash=CancelAge<LDHUDStyle::ReadyFlashSeconds;
        if(!bCancelFlash){Entry.CancelledAt=-1;}
        // Auto-empower: the host slot keeps a thin gold edge; ready (the bar holds the threshold and the slot is usable) it
        // breathes gold.
        const bool bEmpowerHost=OwnCombat&&OwnCombat->bEmpowerEnabled&&OwnCombat->EmpowerHost==Wanted;
        const bool bEmpowerReady=bEmpowerHost&&OwnCombat->MomentumP2>=OwnCombat->EmpowerThresholdP2&&!bCooling
            &&Look!=LDHUD::EActionLook::Blocked&&Look!=LDHUD::EActionLook::Empty&&Look!=LDHUD::EActionLook::Controlled;
        const bool bEmpowerGlow=!bFlash&&!bCancelFlash&&bEmpowerHost;
        HudSetShown(Entry.Flash,bFlash||bCancelFlash||bEmpowerGlow,ESlateVisibility::HitTestInvisible);
        if(bCancelFlash||bFlash)
        {
            const FLinearColor Tint=bCancelFlash?LDHUDStyle::EnemyHealth:Entry.bFlashGold?LDBroadcast::Gold:LDHUDStyle::SlotReadyFlash;
            const float Fade=1.f-LDTween::Progress(bCancelFlash?CancelAge:FlashAge,LDHUDStyle::ReadyFlashSeconds,LDTween::ECurve::EaseOut);
            Entry.Flash->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,0.f,Tint.CopyWithNewOpacity(Fade),3.f));
            Entry.Flash->SetBrushColor(Tint.CopyWithNewOpacity(.35f*Fade));
        }
        else if(bEmpowerGlow)
        {
            const float Wave=bEmpowerReady?.45f+.55f*LDTween::PingPong(UiNow,1.):.4f;
            Entry.Flash->SetBrush(FSlateRoundedBoxBrush(FLinearColor::White,0.f,LDBroadcast::Gold.CopyWithNewOpacity(Wave),bEmpowerReady?3.f:1.5f));
            Entry.Flash->SetBrushColor(LDBroadcast::Gold.CopyWithNewOpacity(bEmpowerReady?.14f*Wave:0.f));
            bReadModelLive|=DevLive(__LINE__,bEmpowerReady);
        }
        const float Pop=bFlash?1.f+(LDHUDStyle::ReadyPopScale-1.f)*LDTween::PingPong(FlashAge,LDHUDStyle::ReadyFlashSeconds):1.f;
        // A cast presses the slot in for a moment.
        const double CastAge=Entry.CastAt>=0.?UiNow-Entry.CastAt:1.;
        bReadModelLive|=DevLive(__LINE__,CastAge<.16);
        LDTween::SetScale(Entry.Box,Pop*LDHudFx::Settle(CastAge,.9f,.16));
        {
            // Quick side-to-side swings over ShakeSeconds (0.35 s for a missing target, 0.5 s for a refused short press), easing out.
            const double ShakeSpan=FMath::Max(Entry.ShakeSeconds,.05);
            const double ShakeAge=Entry.ShakeAt>=0.?UiNow-Entry.ShakeAt:ShakeSpan+1.;
            const float Shake=ShakeAge<ShakeSpan?float(FMath::Sin(ShakeAge*UE_DOUBLE_PI*2./.1167)*6.*(1.-ShakeAge/ShakeSpan)):0.f;
            if(ShakeAge>=ShakeSpan){Entry.ShakeAt=-1.;}else{bReadModelLive=DevLive(__LINE__,true);}
            if(!FMath::IsNearlyEqual(float(Entry.Box->GetRenderTransform().Translation.X),Shake)){Entry.Box->SetRenderTranslation(FVector2D(Shake,0.f));}
        }
        Entry.Button->SetIsEnabled(View.bCanSubmitIntent);
        if(DetailIndex==INDEX_NONE&&Entry.Box->GetCachedGeometry().IsUnderLocation(Pointer))
        {
            DetailIndex=Index;
            int32 PracticeStacks=0;
            if(PC->BuildStats.Match==O.Match&&Progression)
            {
                for(const FLDCardInstanceView& C:Progression->Cards)
                {
                    if(C.IsInstalled()&&C.DefinitionId==TEXT("card_practice")
                        &&(C.Target.Kind==ELDCardTargetKind::Body||(C.Target.Kind==ELDCardTargetKind::Skill&&C.Target.Active==Input.DefinitionId)))
                    {
                        for(const FLDCardTriggerRow& Tr:PC->BuildStats.Triggers)
                        {
                            if(LDHUD::CardDefinition(Tr.Card)==TEXT("card_practice")){PracticeStacks=FMath::Max(PracticeStacks,Tr.Count);}
                        }
                    }
                }
            }
            LiveSkillDetail=LDHUD::EvaluateLiveSkillTooltip(View,Input,Context,Progression,OwnCombat,Content,bExpandFormula,PracticeStacks,
                DisplayContent.Get(),bClock?NowMs:-1);
            DetailView=LiveSkillDetail.Detail;
            bHasLiveSkillDetail=LiveSkillDetail.bHasFormula;
        }
    }
    // The basic attack's combo pips: the current step lit (the third gold) until COMBO.ResetSec after its start.
    {
        int32 Step=0;
        if(OwnCombat&&Content&&bClock&&OwnCombat->ComboStep>0&&NowMs-OwnCombat->ComboStartMs<=Content->Parameters.Combo.ResetMs)
        {Step=OwnCombat->ComboStep;bReadModelLive=DevLive(__LINE__,true);}
        StripPaint.Combo=Step;
    }
    {
        // What just happened to the own body, for the band's painted answers; the knocks of its widgets start here.
        LDHudFx::FOwnSample Sample;Sample.Match=O.Match;Sample.Life=O.Life;Sample.bAlive=bAlive;Sample.bStruck=bOwnHit;Sample.Combo=StripPaint.Combo;
        Sample.Health=StripPaint.bHealth?StripPaint.Health:-1.f;Sample.Shield=StripPaint.Shield;Sample.Momentum=StripPaint.bMomentum?StripPaint.Momentum:-1.f;
        const LDHudFx::FOwnAnswer Answer=OwnFx.Observe(Sample,FPlatformTime::Seconds());
        if(Answer.bHit&&!(PC->Controls&&PC->Controls->bReduceCombatEffects)){LDMotion::Pop(HealthText,1.14f,.2);LDMotion::Shake(HealthBarSpot,4.f,.16);}
        if(Answer.bSpent){LDMotion::Pop(MomentumText,1.3f,.2);}
        // 10: back from death (the confirmed respawn): the portrait knocks and the health figure rolls up with its cells.
        if(Answer.bRespawned)
        {
            LDMotion::Pop(Portrait,LDHudBeats::PortraitPop,.3);
            HealthFigure.Roll.Shown=0.;HealthFigure.Roll.LastAt=FPlatformTime::Seconds();
        }
    }
    Out.Pointer=Pointer;Out.bExpandFormula=bExpandFormula;Out.DetailIndex=DetailIndex;Out.DetailView=MoveTemp(DetailView);
    Out.LiveSkillDetail=MoveTemp(LiveSkillDetail);Out.bHasLiveSkillDetail=bHasLiveSkillDetail;
    bReadModelSlotsLive=bReadModelLive;bReadModelLive=bOuterLive;
}
bool ULDHUD::WinnerMomentActive() const
{
    // The match-end presentation's moment (ALDPlayerController::ActiveWinnerMoment). It runs in the Results phase, where the
    // in-match layers are already hidden; asking here keeps them down should it ever start earlier.
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    return PC&&PC->ActiveWinnerMoment()!=nullptr;
}

void ULDHUD::ShowSkillRefusal(const FLDCombatActionReceipt& Receipt,int32 Index,const FString& Key,
    TConstArrayView<FLDCombatStatusView> Statuses,double Now)
{
    auto& Action=ActionSlots[Index];
    const FString Reason=LDHUD::CombatReceiptSlotNotice(Receipt,Statuses,Action.ControlMask);
    if(Reason.IsEmpty()){return;}
    Action.RejectedAt=Now;
    if(LDHUD::ShouldShakeSlotOnRefusal(Receipt.Reject)){Action.ShakeAt=Now;Action.ShakeSeconds=LDHUD::SlotRefusalShakeSeconds;}
    if(Receipt.Reject==ELDCombatReject::MomentumShort){Action.GapShakeAt=Now;}
    if(LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl)
    {
        // 淫人王 shows one refusal at a time; short momentum is told by the bar alone.
        PersonalNotices.RemoveAll([](const FPersonalNotice& Shown){return Shown.Tone==ENoticeTone::Reject;});
        if(Receipt.Reject==ELDCombatReject::MomentumShort){return;}
    }
    PushNotice(Reason,ENoticeTone::Reject,Key);
}

void ULDHUD::PushNotice(const FString& Text,ENoticeTone Tone,const FString& Lead)
{
    MarkReadModelDirty();
    if(Text.IsEmpty()){return;}
#if WITH_DEV_AUTOMATION_TESTS
    if(bDevQuietLane){PersonalNotices.Reset();CalmNotices.Reset();return;}
#endif
    // In combat only refusals, milestones and what concerns the fight show; the rest waits for the calm.
    if(bLaneInCombat&&LDHUD::NoticeWaitsForCalm(uint8(Tone))){CalmNotices.Add({Text,Lead,Tone});return;}
    const double Now=GetWorld()?GetWorld()->GetRealTimeSeconds():0.;
    // A line already in the lane counts up (×N), starts its time again and moves to the newest row; it never takes a second row.
    if(const int32 SameRow=PersonalNotices.IndexOfByPredicate([&Text,&Lead,Tone](const FPersonalNotice& Shown){return Shown.Tone==Tone&&Shown.Text==Text&&Shown.Lead==Lead;});SameRow!=INDEX_NONE)
    {
        FPersonalNotice Same=MoveTemp(PersonalNotices[SameRow]);
        PersonalNotices.RemoveAt(SameRow);
        ++Same.Count;Same.At=Now;
        PersonalNotices.Add(MoveTemp(Same));
        return;
    }
    // A card trigger takes at most PersonalLaneCardRows rows and only ever displaces an older card line: with a full lane and
    // no card line to replace it is not told.
    if(Tone==ENoticeTone::Card)
    {
        int32 Cards=0;for(const FPersonalNotice& Shown:PersonalNotices){Cards+=Shown.Tone==ENoticeTone::Card?1:0;}
        const auto DropOldestCard=[this,&Cards]()
        {
            const int32 Row=PersonalNotices.IndexOfByPredicate([](const FPersonalNotice& Shown){return Shown.Tone==ENoticeTone::Card;});
            if(Row!=INDEX_NONE){PersonalNotices.RemoveAt(Row);--Cards;}
        };
        while(Cards>=PersonalLaneCardRows){DropOldestCard();}
        if(PersonalNotices.Num()>=PersonalLaneRows&&Cards>0){DropOldestCard();}
        if(PersonalNotices.Num()>=PersonalLaneRows){return;}
    }
    // A full lane gives way by keep rank (LDHUD::LaneEvictIndex): refusals and first-match hints outlast gains and plain lines.
    while(PersonalNotices.Num()>=PersonalLaneRows)
    {
        TArray<uint8,TInlineAllocator<PersonalLaneRows>> Tones;
        for(const FPersonalNotice& Shown:PersonalNotices){Tones.Add(uint8(Shown.Tone));}
        const int32 Leaving=LDHUD::LaneEvictIndex(Tones,uint8(Tone));
        if(Leaving==INDEX_NONE){return;}
        PersonalNotices.RemoveAt(Leaving);
    }
    FPersonalNotice& Added=PersonalNotices.AddDefaulted_GetRef();
    Added.Text=Text;Added.Lead=Lead;Added.Tone=Tone;Added.BornAt=Now;Added.At=Now;
}

void ULDHUD::ReleaseCalmNotices()
{
    // The gains as one line (×N for a repeat), each first-match hint on its own, in the order they came.
    TArray<FCalmNotice> Waiting=MoveTemp(CalmNotices);
    CalmNotices.Reset();
    TArray<FString> Gains;
    for(const FCalmNotice& Item:Waiting){if(Item.Tone==ENoticeTone::Gain){Gains.Add(Item.Text);}}
    if(!Gains.IsEmpty()){PushNotice(LDHUD::MergeCalmNotices(Gains),ENoticeTone::Gain);}
    for(const FCalmNotice& Item:Waiting){if(Item.Tone!=ENoticeTone::Gain){PushNotice(Item.Text,Item.Tone,Item.Lead);}}
}

void ULDHUD::PushBuildNotice(const FString& Text)
{
    PushNotice(Text,LDHUD::NoticeIsRefusal(Text)?ENoticeTone::Reject:ENoticeTone::Info);
}

void ULDHUD::AnimateLane(double UiNow)
{
    for(int32 Row=0;Row<PersonalLaneLines.Num()&&Row<PersonalNotices.Num();++Row)
    {
        UWidget* Line=PersonalLaneLines[Row];
        if(!Line||!Line->IsVisible()){continue;}
        const FPersonalNotice& Item=PersonalNotices[Row];
        const double Left=HudNoticeSeconds(uint8(Item.Tone))-(UiNow-Item.At);
        LDTween::SetOpacity(Line,FMath::Clamp(float(Left/HudNoticeFade),0.f,1.f)*FMath::Max(.15f,LDTween::Progress(UiNow-Item.BornAt,.14,LDTween::ECurve::EaseOut)));
        float Y=26.f*(1.f-LDTween::Progress(UiNow-Item.BornAt,LDBroadcast::SlideIn,LDTween::ECurve::EaseOut));
        if(Item.MovedAt>=0.)
        {
            const float RowH=FMath::Max(30.f,float(Line->GetCachedGeometry().GetLocalSize().Y))+2.f;
            Y+=Item.From*RowH*(1.f-LDTween::Progress(UiNow-Item.MovedAt,.2,LDTween::ECurve::EaseOut));
        }
        // A refusal also swings sideways, so it never reads as news.
        const float X=Item.Tone==ENoticeTone::Reject?LDMotion::ShakeOffset(UiNow-Item.At,.34,8.f):0.f;
        LDTween::SetTranslation(Line,FVector2D(X,Y));
    }
}
void ULDHUD::PresentPersonalLane(double UiNow,bool bShown)
{
    PersonalNotices.RemoveAll([UiNow](const FPersonalNotice& Item){return UiNow-Item.At>=HudNoticeSeconds(uint8(Item.Tone));});
    // The brawl's pick page says itself what was put on; only a refusal still speaks over its cards.
    if(IsBrawlPickShown()){PersonalNotices.RemoveAll([](const FPersonalNotice& Item){return Item.Tone!=ENoticeTone::Reject;});}
    const bool bLane=bShown&&!PersonalNotices.IsEmpty();
    HudSetShown(PersonalLaneBox,bLane,ESlateVisibility::HitTestInvisible);
    // Each row's rise, glide, fade and knock are animated every frame (AnimateLane from AnimateCombatFx); the build only has to
    // remove a row on time. With the clock's rebuilds at least every 1/ReadModelClockHz, the full rate starts half a second
    // before the oldest row leaves (as the event feed does); without the clock every sample builds.
    bReadModelLive|=DevLive(__LINE__,bLane&&(!bReadModelClocked||PersonalNotices.ContainsByPredicate([UiNow](const FPersonalNotice& Item)
        {return UiNow-Item.At>=HudNoticeSeconds(uint8(Item.Tone))-.5;})));
    // Oldest at the top, the newest right above the bar; each row rises in over LDBroadcast::SlideIn and fades at its end.
    for(int32 Row=0;Row<PersonalLaneLines.Num();++Row)
    {
        const bool bRow=bLane&&PersonalNotices.IsValidIndex(Row);
        HudSetShown(PersonalLaneLines[Row],bRow,ESlateVisibility::HitTestInvisible);
        if(!bRow){continue;}
        FPersonalNotice& Item=PersonalNotices[Row];
        // The lane is anchored at its foot: a line pushed up a row glides there, a repeat drops to the foot and knocks.
        const int32 Place=PersonalNotices.Num()-1-Row;
        if(Item.Place!=INDEX_NONE&&Item.Place!=Place){Item.From=float(Place-Item.Place);Item.MovedAt=UiNow;}
        Item.Place=Place;
        if(Item.Count!=Item.Knocked){Item.Knocked=Item.Count;LDMotion::Pop(PersonalLaneTexts[Row],1.25f,.26);}
        const FLinearColor Ink=HudNoticeInk(uint8(Item.Tone));
        if(PersonalLaneLeads[Row]->GetBrushColor()!=Ink){PersonalLaneLeads[Row]->SetBrushColor(Ink);}
        HudSetText(PersonalLaneLeadTexts[Row],Item.Lead);
        HudSetShown(PersonalLaneLeadTexts[Row],!Item.Lead.IsEmpty(),ESlateVisibility::HitTestInvisible);
        HudSetText(PersonalLaneTexts[Row],Item.Count>1?Item.Text+TEXT(" ")+LDTerms::CopiesBadge(Item.Count):Item.Text);
    }
    AnimateLane(UiNow);
    // The lane stands on the action bar's stack (stat bar, life line, band), whatever it shows; over an explanation that
    // reaches into its column it yields upward to stand on the explanation instead.
    if(PersonalLaneSlot&&BandStackBox)
    {
        const float StackH=float(BandStackBox->GetDesiredSize().Y);
        float Lift=HudSafeBottom+(StackH>1.f?StackH:HudStripH)+HudLaneActionGap;
        if(bLane&&ExplainBox.bIsValid)
        {
            const FVector2D Screen=GetCachedGeometry().GetLocalSize();
            const FVector2D Lane=PersonalLaneBox->GetDesiredSize();
            const float LaneBottom=float(Screen.Y)-Lift;
            const FBox2D LaneBox(FVector2D(Screen.X*.5-Lane.X*.5,LaneBottom-Lane.Y),FVector2D(Screen.X*.5+Lane.X*.5,LaneBottom));
            if(LaneBox.Intersect(ExplainBox)){Lift=float(Screen.Y-ExplainBox.Min.Y)+HudLaneGap;}
        }
        const FVector2D Where(0.f,-FMath::RoundToFloat(Lift));
        if(!PersonalLaneSlot->GetPosition().Equals(Where,.5f)){PersonalLaneSlot->SetPosition(Where);}
    }
}

void ULDHUD::HandleGrowthSubmit(const FLDSubmitResult& Result)
{
    MarkReadModelDirty();
    if(Result.Family!=ELDGrowthFamily::Build){return;}
    if(ChoicesPanel){ChoicesPanel->HandleSubmit(Result);}
    if(Storage){Storage->HandleSubmit(Result);}
    if(StatBar){StatBar->HandleSubmit(Result);}
}
void ULDHUD::HandleBuildReceipt(const FLDBuildReceiptQueryResult& Result)
{
    MarkReadModelDirty();
    if(ChoicesPanel){ChoicesPanel->HandleReceipt(Result);}
    if(Storage){Storage->HandleReceipt(Result);}
    if(StatBar){StatBar->HandleReceipt(Result);}
}
bool ULDHUD::CancelStorage(){MarkReadModelDirty();return Workshop&&Workshop->CancelInteraction();}
void ULDHUD::SubmitRestReady()
{
    MarkReadModelDirty();
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||bRestReadyInFlight){return;}
    if(!PC->OwnerState.bCanRestReady)
    {ShowRestAnswer(TEXT("现在不能准备"));return;}
    bRestReadyInFlight=true;
    PC->SubmitRestReady(!PC->OwnerState.bRestReady);
}
void ULDHUD::HandleRestReady(ELDRestReadyResult Result)
{
    MarkReadModelDirty();
    bRestReadyInFlight=false;
    if(Result==ELDRestReadyResult::Accepted){RestReadyAt=FPlatformTime::Seconds();}
    if(Result==ELDRestReadyResult::Accepted||Result==ELDRestReadyResult::Withdrawn){LDWidgets::PlayCue(this,ELDAudioCue::UIReady);}
    else{LDWidgets::PlayCue(this,ELDAudioCue::UIReject);}
    ShowRestAnswer(LDHUD::RestReadyText(Result));
}
void ULDHUD::ShowRestAnswer(const FString& Text)
{
    MarkReadModelDirty();
    const auto* GS=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
    RestAnswer=Text;
    RestAnswerMatch=GS?GS->PublicMatch.Generation:0;
    RestAnswerRest=GS?GS->PublicMatch.Timeline.RestIndex:0;
}
bool ULDHUD::SelectSpawnCandidate(int32 Index)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const auto* GS=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
    if(!PC||!GS||GS->PublicMatch.Generation==0||GS->PublicMatch.Generation!=PC->OwnerState.Match){return false;}
    int64 NowMs=0;const bool bClock=PC->ReadDemoAuthorityTimeMs(NowMs);
    const LDHUD::FSpawnChoiceView Choice=LDHUD::SpawnChoice(PC->OwnerState,bClock,NowMs);
    if(!Choice.bVisible||Index<0||Index>=Choice.Count||!PC->OwnerState.Pacing.SpawnCandidates.IsValidIndex(Index)){return false;}
    if(Choice.IsSealed(Index)){PushNotice(LDTerms::SpawnSealed,ENoticeTone::Reject);return false;}
    SubmitSpawnChoice(Index);
    if(PC->Navigation&&PC->OwnerState.Pacing.SpawnCandidateCm.IsValidIndex(Index))
    {
        PC->Navigation->PanTo(PC->OwnerState.Pacing.SpawnCandidateCm[Index]);
    }
    return true;
}

bool ULDHUD::HandleContextualKeyPress(const FKey& Key,bool bAlt,bool bCtrl,bool bShift)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!IsVisible()){return false;}
    if(PC->ControlsUI&&PC->ControlsUI->IsOpen()){return false;}
    if(PC->RootUI&&PC->RootUI->IsMenuOpen()){return false;}

    // The keys as bound (ULDControlSettings: Pick*, QuickPick*, Spawn*; defaults 1/2/3, Alt+1/2/3, Shift+1..5).
    const ULDControlSettings* Bound=PC->Controls.Get();
    const auto SlotOf=[Bound,&Key](TConstArrayView<FName> Actions){return Bound?Bound->SlotOf(Actions,Key):INDEX_NONE;};
    // 1) Alt + quick pick: collect without installing from the first open batch.
    if(bAlt&&!bCtrl&&Workshop&&Workshop->HandleKey(SlotOf(LDControlActions::QuickPicks()),true))
    {
        MarkReadModelDirty();
        return true;
    }

    // 2) Active SpawnChoice during a death wait: the spawn keys (Shift + digit) select a spawn candidate and pan the camera
    //    there, with the build page open or not.
    if(!bAlt&&!bCtrl&&bShift)
    {
        const int32 SpawnIdx=SlotOf(LDControlActions::Spawns());
        if(SpawnIdx!=INDEX_NONE&&SelectSpawnCandidate(SpawnIdx))
        {
            return true;
        }
    }
    if(!bAlt&&!bCtrl&&!bShift)
    {
        // 3) The vote band while this player has no ballot: the pick keys cast it (FDailyVoteView::KeysVote); after it they
        //    pick build offers again.
        if(bDailyBallotPending&&SlotOf(LDControlActions::Picks())!=INDEX_NONE){return true;}
        if(bDailyVoteKeys)
        {
            const int32 VoteIdx=SlotOf(LDControlActions::Picks());
            if(VoteIdx!=INDEX_NONE&&DailyVoteShown.Candidates.IsValidIndex(VoteIdx))
            {
                SubmitDailyVote(VoteIdx);
                return true;
            }
        }
        // 4) The full death view (build page closed): the pick keys choose the spawn point of their row, and past them the
        //    spawn keys' own digits (the final route's fourth and fifth). The press is taken even when refused, so nothing
        //    else answers a number in this view.
        if(bDeathViewShown)
        {
            int32 SpawnIdx=SlotOf(LDControlActions::Picks());
            if(SpawnIdx==INDEX_NONE)
            {
                const int32 Extra=SlotOf(LDControlActions::Spawns());
                if(Extra>=LDControlActions::Picks().Num()){SpawnIdx=Extra;}
            }
            if(SpawnIdx!=INDEX_NONE){SelectSpawnCandidate(SpawnIdx);return true;}
        }
    }
    // 5) The open build page (or the brawl's pick page over it): the pick keys take an option of the first open batch.
    if(!bAlt&&!bCtrl&&!bShift&&BrawlPick&&BrawlPick->HandleKey(SlotOf(LDControlActions::Picks())))
    {
        MarkReadModelDirty();
        return true;
    }
    if(!bAlt&&!bCtrl&&!bShift&&Workshop&&Workshop->HandleKey(SlotOf(LDControlActions::Picks()),false))
    {
        MarkReadModelDirty();
        return true;
    }
    return false;
}

void ULDHUD::SubmitSpawnChoice(int32 Index)
{
    MarkReadModelDirty();
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||bSpawnChoiceInFlight||!PC->OwnerState.Pacing.SpawnCandidates.IsValidIndex(Index)){return;}
    bSpawnChoiceInFlight=true;
    PC->SubmitSpawnChoice(uint8(Index));
}
void ULDHUD::SubmitDailyVote(int32 Index)
{
    MarkReadModelDirty();
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    // Read-only viewers never send; the own ballot already on this card is not sent again.
    if(!PC||bDailyBallotPending||!DailyVoteShown.bCanVote||!DailyVoteShown.Candidates.IsValidIndex(Index)||DailyVoteShown.Mine==Index){return;}
    // A listen host may receive the refusal synchronously. Block repeat input before sending.
    bDailyBallotPending=true;PendingBallot=Index;bDailyVoteKeys=false;
    PC->SubmitDailyVote(uint8(Index));
}
void ULDHUD::HandleDailyVote(ELDDailyVoteResult Result)
{
    MarkReadModelDirty();
    UE_LOG(LogLDUI,Log,TEXT("LD_HUD_DAILY_VOTE_RESULT %d"),int32(Result));
    if(Result!=ELDDailyVoteResult::Accepted){bDailyBallotPending=false;PendingBallot=INDEX_NONE;PushNotice(LDHUD::DailyVoteText(Result),ENoticeTone::Reject);}
}
void ULDHUD::HandleSpawnChoice(ELDSpawnChoiceResult Result)
{
    MarkReadModelDirty();
    bSpawnChoiceInFlight=false;
    UE_LOG(LogLDUI,Log,TEXT("LD_HUD_SPAWN_CHOICE_RESULT %d"),int32(Result));
    if(Result!=ELDSpawnChoiceResult::Chosen){PushNotice(LDHUD::SpawnChoiceText(Result),ENoticeTone::Reject);}
    else{LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);}
}
void ULDHUD::PaintSpawnRule(const LDUIPaint::FContext& P) const
{
    for(int32 Index=0;!bSpawnLocked&&Index<SpawnChoiceButtons.Num();++Index)
    {
        // A sealed respawn keeps its row: grey words struck through and why, on a red tag at its right end; the row jolts once.
        const FBox2D Sealed=(SpawnSealed&(1u<<Index))!=0?BoxOn(P,SpawnChoiceButtons[Index]):FBox2D(ForceInit);
        if(!Sealed.bIsValid){continue;}
        const double SealAge=SpawnSealedAt>=0.?FPlatformTime::Seconds()-SpawnSealedAt:99.;
        const double Jolt=SealAge<.26?FMath::Sin(SealAge*UE_DOUBLE_PI*2./.065)*6.*(1.-SealAge/.26):0.;
        const float Scale=AppliedScale>0.f?AppliedScale:1.f;
        const FSlateFontInfo TagFont=LDBroadcastPaint::LabelFont(16.f,true,Scale);
        const FVector2D TagSize(LDBroadcastPaint::Measure(LDTerms::SpawnSealed,TagFont).X+18.,24.*Scale);
        const double SealMid=Sealed.GetCenter().Y,TagRight=Sealed.Max.X-6.+Jolt;
        LDBroadcastPaint::Block(P,P.Layer+2,Sealed,LDBroadcast::Ink.CopyWithNewOpacity(.35f));
        const double Struck=LDTween::Progress(SealAge,.22,LDTween::ECurve::EaseOut);
        const FVector2D From(Sealed.Min.X+14.+Jolt,SealMid),To(TagRight-TagSize.X-8.,SealMid);
        if(To.X>From.X){P.Line(P.Layer+3,From,FMath::Lerp(From,To,Struck),LDHUDStyle::SpawnSealed,2.f);}
        const FBox2D Tag(FVector2D(TagRight-TagSize.X,SealMid-TagSize.Y*.5),FVector2D(TagRight,SealMid+TagSize.Y*.5));
        LDBroadcastPaint::FillSlab(P,P.Layer+4,Tag,LDBroadcast::LiveRed);
        LDBroadcastPaint::Text(P,P.Layer+5,LDTerms::SpawnSealed,TagFont,Tag.GetCenter(),LDBroadcast::White,FVector2D(.5,.5));
    }
    const FBox2D Row=SpawnChoiceButtons.IsValidIndex(SpawnMark)?BoxOn(P,SpawnChoiceButtons[SpawnMark]):FBox2D(ForceInit);
    if(!Row.bIsValid){return;}
    const double Now=FPlatformTime::Seconds();
    if(SpawnRule.StartedAt<0.&&SpawnRule.To==0.f){SpawnRule.From=SpawnRule.To=float(Row.Min.Y);}
    SpawnRule.Retarget(float(Row.Min.Y),Now,.26,LDTween::ECurve::EaseOut);
    const double Top=SpawnRule.Value(Now,.26,LDTween::ECurve::EaseOut);
    const FBox2D At(FVector2D(Row.Min.X,Top),FVector2D(Row.Max.X,Top+Row.GetSize().Y));
    LDBroadcastPaint::Block(P,P.Layer+1,FBox2D(At.Min,FVector2D(At.Min.X+5.,At.Max.Y)),LDBroadcast::White);
    LDFx::FrameProgress(P,P.Layer+1,At,bSpawnLocked&&SpawnLockedAt>=0.?LDTween::Progress(Now-SpawnLockedAt,.36,LDTween::ECurve::EaseOut):0.f,LDBroadcast::White,3.f);
}
void ULDHUD::ApplyRichScale(float Scale)
{
    if(FMath::IsNearlyEqual(RichStylesScale,Scale)){return;}
    RichStylesScale=Scale;
    DailyVoteStyles=LDPopup::NumberStyles(this,18.f,LDPopup::Soft,Scale);
    for(URichTextBlock* Rule:DailyVoteRules){if(Rule){Rule->SetTextStyleSet(DailyVoteStyles);}}
}
bool ULDHUD::KeepRing(TWeakObjectPtr<ALDShowdownRingMarker>& Weak,bool bShow,const FLDPublicMatchView& Public,uint32 Key,const FVector& Centre,const FLinearColor& Tint)
{
    UWorld* World=GetWorld();
    ALDShowdownRingMarker* Ring=Weak.Get();
    if(Ring&&(!bShow||Ring->GetGeneration()!=Public.Generation||Ring->GetKey()!=Key||!Ring->GetCentre().Equals(Centre,1.)))
    {
        Ring->Destroy();
        Weak.Reset();
        Ring=nullptr;
    }
    if(!bShow||!World){return false;}
    if(Ring){return true;}
    // A failed build is reported once per ring, never retried every frame.
    if(RingFailedMatch==Public.Generation&&RingFailedKey==Key){return false;}
    FString Error;
    FActorSpawnParameters Spawn;
    Spawn.ObjectFlags|=RF_Transient;
    Ring=World->SpawnActor<ALDShowdownRingMarker>(Spawn);
    if(!Ring||!Ring->Build(Centre,Public.Generation,Key,Tint,Error))
    {
        if(Ring){Ring->Destroy();}
        if(Error.IsEmpty()){Error=TEXT("The ring marker actor could not be spawned.");}
        RingFailedMatch=Public.Generation;RingFailedKey=Key;
        UE_LOG(LogLDUI,Error,TEXT("LD_RING_MARKER_UNAVAILABLE generation=%u key=%u %s"),Public.Generation,Key,*Error);
        return false;
    }
    Weak=Ring;
    return true;
}
void ULDHUD::SyncGateRings(const FLDPublicMatchView& Public,bool bOwnMatch)
{
    UWorld* World=GetWorld();
    // Demo world presentation of the own match's delivery gates; fixture worlds draw none.
    const bool bShow=bOwnMatch&&World&&!World->bIsTearingDown&&Public.Showdown.bStarted
        &&(Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen)
        &&LDDemoEntry::IsWorldMap(World);
    const int32 Count=bShow?Public.Gates.Num():0;
    for(int32 Index=GateRings.Num()-1;Index>=Count;--Index)
    {
        if(ALDShowdownRingMarker* Ring=GateRings[Index].Get()){Ring->Destroy();}
        GateRings.RemoveAt(Index);
    }
    GateRings.SetNum(Count);
    for(int32 Index=0;Index<Count;++Index)
    {
        const FLDDeliveryGateView& Gate=Public.Gates[Index];
        if(!KeepRing(GateRings[Index],true,Public,MAX_uint32-uint32(Index),Gate.CentreCm,ALDShowdownRingMarker::SafeColor())){continue;}
        GateRings[Index]->Show(Gate.RadiusCm,false,0.);
    }
}
void ULDHUD::SyncBoostRings(const FLDPublicMatchView& Public,bool bOwnMatch)
{
    UWorld* World=GetWorld();
    // Review1-B 加速带: the final's pads as green rings of the pad radius on the ground, while the gates are shown.
    const bool bShow=bOwnMatch&&World&&!World->bIsTearingDown&&Public.Showdown.bStarted&&Public.Showdown.BoostRadiusCm>0.f
        &&(Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen)
        &&LDDemoEntry::IsWorldMap(World);
    const int32 Count=bShow?Public.Showdown.BoostPadsCm.Num():0;
    for(int32 Index=BoostRings.Num()-1;Index>=Count;--Index)
    {
        if(ALDShowdownRingMarker* Ring=BoostRings[Index].Get()){Ring->Destroy();}
        BoostRings.RemoveAt(Index);
    }
    BoostRings.SetNum(Count);
    for(int32 Index=0;Index<Count;++Index)
    {
        if(!KeepRing(BoostRings[Index],true,Public,0xB0000000u|uint32(Index),Public.Showdown.BoostPadsCm[Index],LDBroadcast::DockGreen)){continue;}
        BoostRings[Index]->Show(Public.Showdown.BoostRadiusCm,false,0.);
    }
}
void ULDHUD::SyncObjectiveRing(const FLDPublicMatchView& Public,bool bOwnMatch)
{
    UWorld* World=GetWorld();
    // Phase 2B: one ring per live objective row (F1's two flags, the arena, the F3 dock lit green).
    const bool bPhase=bOwnMatch&&World&&!World->bIsTearingDown&&(Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen)
        &&LDDemoEntry::IsWorldMap(World);
    const int32 Count=bPhase?Public.Objectives.Num():0;
    for(int32 Index=ObjectiveRings.Num()-1;Index>=Count;--Index)
    {
        if(ALDShowdownRingMarker* Ring=ObjectiveRings[Index].Get()){Ring->Destroy();}
        ObjectiveRings.RemoveAt(Index);
    }
    ObjectiveRings.SetNum(Count);
    for(int32 Index=0;Index<Count;++Index)
    {
        const FLDObjectiveView& Objective=Public.Objectives[Index];
        const bool bShow=Objective.IsLive()&&Objective.RadiusCm>0.f;
        const bool bEscort=Objective.Kind==ELDObjectiveKind::Escort;
        const FLinearColor Tint=bEscort&&Objective.Phase==ELDObjectivePhase::Open?LDBroadcast::DockGreen:ALDShowdownRingMarker::PreviewColor();
        if(!KeepRing(ObjectiveRings[Index],bShow,Public,uint32(Objective.Serial)<<8|uint32(Objective.Slot)|(bEscort?uint32(Objective.Phase)<<16:0u),
            Objective.CentreCm,Tint)){continue;}
        // Announced: only the preview of the circle; open: the circle itself.
        const bool bOpen=Objective.Phase==ELDObjectivePhase::Open;
        ObjectiveRings[Index]->Show(bOpen?Objective.RadiusCm:0.,!bOpen,Objective.RadiusCm);
    }
}
void ULDHUD::SyncCampDecor(ALDPlayerController& PC,const FLDPublicMatchView& Public,bool bOwnMatch)
{
    UWorld* World=GetWorld();
    const bool bShow=bOwnMatch&&World&&!World->bIsTearingDown&&(Public.Phase==ELDMatchPhase::Development||Public.Phase==ELDMatchPhase::CaptureOpen)
        &&LDDemoEntry::IsWorldMap(World);
    ALDCampDecorMarker* Decor=CampDecor.Get();
    if(!bShow)
    {
        if(Decor){Decor->Destroy();}
        CampDecor.Reset();
        CampAffixSeen=LDCampDecor::FAffixMemory();
        return;
    }
    const FLDOwnerState& O=PC.OwnerState;
    // The affix reads only from members the own sight shows now; their camp is the nearest camp anchor.
    TArray<TPair<FName,FVector>> Centres;
    if(const ULDMapRegistry* Registry=World->GetSubsystem<ULDMapRegistry>())
    {
        if(const FLDDemoWorldGeometry* Geometry=Registry->Enabled()?Registry->GetGeometry():nullptr)
        {
            for(const FLDDemoWorldAnchor& Anchor:Geometry->Anchors)
            {
                if(Anchor.Kind!=ELDDemoWorldAnchorKind::Camp){continue;}
                const FName Id(*Anchor.Id);
                if(const FLDMapBinding* Binding=Registry->Resolve(Id,Registry->Generation)){Centres.Emplace(Id,Binding->Position);}
            }
        }
    }
    TArray<TPair<FVector,ELDCampAffix>> Seen;
    const bool bAlive=O.LifePhase==ELDLifePhase::Alive;
    if(const ALDWorldViewRelay* Relay=PC.LocalView())
    {
        const FLDObservedFrameRead Read=Relay->ReadObservedFrame();
        if(const FLDWorldView* Frame=LDMinimapRaster::AuthorizedFrame(bAlive,O.Match,O.Life,Read))
        {
            for(const FLDObservedUnitView& Unit:Frame->Units)
            {
                if(Unit.Kind==ELDObservedUnitKind::CampMember&&LDCampDecor::HasProp(ELDCampAffix(Unit.CampAffix)))
                {Seen.Emplace(FVector(Unit.FeetCm),ELDCampAffix(Unit.CampAffix));}
            }
        }
    }
    const APawn* Own=PC.GetPawn();
    const FVector OwnAt=bAlive&&Own?Own->GetActorLocation():FVector(TNumericLimits<double>::Max());
    CampAffixSeen.Observe(Public.Generation,uint8(Public.Timeline.FieldSegment),Centres,Seen,OwnAt);
    TArray<FLDCampDecorPiece> Pieces;
    LDCampDecor::Collect(CampAffixSeen.Camps,Public.Markers,&O.Pacing.Commission,LDHUD::MarkerColor(),LDHUD::CommissionColor(),Pieces);
    if(!Decor)
    {
        if(Pieces.IsEmpty()){return;}
        FActorSpawnParameters Spawn;
        Spawn.ObjectFlags|=RF_Transient;
        Decor=World->SpawnActor<ALDCampDecorMarker>(Spawn);
        if(!Decor){return;}
        CampDecor=Decor;
    }
    Decor->Sync(Pieces);
}
void ULDHUD::SyncRestDummyRing(const FLDPublicMatchView& Public,const FLDRestDummyView* Dummy)
{
    // Phase 2B 弹簧假人: the delivery-gate ring around the own sandbag's home while a push is judged: dashed while it flies or
    // fell short, solid green with a 叮 once it left the ring.
    const bool bLit=Dummy&&(Dummy->Phase==ELDRestDummyPhase::Ring||Dummy->Phase==ELDRestDummyPhase::PushedOut||Dummy->Phase==ELDRestDummyPhase::Short)
        &&Dummy->RingRadiusCm>0.f&&Public.Phase==ELDMatchPhase::Rest;
    const bool bOut=bLit&&Dummy->Phase==ELDRestDummyPhase::PushedOut;
    if(Dummy&&Dummy->Phase==ELDRestDummyPhase::Standing){RestDummyToldSerial=0;}
    if(bOut&&Dummy->Serial!=RestDummyToldSerial)
    {
        RestDummyToldSerial=Dummy->Serial;LDWidgets::PlayCue(this,ELDAudioCue::UIGain);
        PushNotice(LDTerms::RestDummyOut,ENoticeTone::Gain,LDTerms::RestDummy);
    }
    else if(bLit&&Dummy->Phase==ELDRestDummyPhase::Short&&Dummy->Serial!=RestDummyToldSerial)
    {
        // Short of the ring: how far it went, against the ring.
        RestDummyToldSerial=Dummy->Serial;
        PushNotice(LDTerms::RestDummyShort(Dummy->DistanceCm,Dummy->RingRadiusCm),ENoticeTone::Info,LDTerms::RestDummy);
    }
    if(!KeepRing(RestDummyRing,bLit,Public,0xD0000000u|(Dummy?Dummy->Serial:0u),bLit?Dummy->HomeCm:FVector::ZeroVector,
        ALDShowdownRingMarker::PreviewColor())){return;}
    if(bOut){RestDummyRing->Show(Dummy->RingRadiusCm,false,0.);RestDummyRing->ShowSafeTint(LDBroadcast::DockGreen);}
    else{RestDummyRing->Show(0.,true,Dummy->RingRadiusCm);}
}
void ULDHUD::NativeDestruct()
{
    SetHeart(false);
    if(ALDShowdownRingMarker* Ring=RestDummyRing.Get()){Ring->Destroy();}
    RestDummyRing.Reset();
    if(ALDCampDecorMarker* Decor=CampDecor.Get()){Decor->Destroy();}
    CampDecor.Reset();
    if(UAudioComponent* Spraying=SprayLoop.Get()){Spraying->Stop();}
    SprayLoop.Reset();
    if(UAudioComponent* RimHiss=RimLoop.Get()){RimHiss->Stop();}
    RimLoop.Reset();
    for(TWeakObjectPtr<ALDShowdownRingMarker>& Gate:GateRings){if(ALDShowdownRingMarker* Ring=Gate.Get()){Ring->Destroy();}}
    GateRings.Reset();
    for(TWeakObjectPtr<ALDShowdownRingMarker>& Pad:BoostRings){if(ALDShowdownRingMarker* Ring=Pad.Get()){Ring->Destroy();}}
    BoostRings.Reset();
    for(TWeakObjectPtr<ALDShowdownRingMarker>& Weak:ObjectiveRings)
    {
        if(ALDShowdownRingMarker* Ring=Weak.Get()){Ring->Destroy();}
    }
    ObjectiveRings.Reset();
    ReleaseAimDecals();
    Super::NativeDestruct();
}
void ULDHUD::ReleaseAimDecals()
{
    if(ALDAimDecalsActor* Carrier=AimDecals.Get()){Carrier->HideAll();Carrier->Bind(nullptr);Carrier->Destroy();}
    AimDecals.Reset();
}
void ULDHUD::CollectAimMarks(TArray<LDAimDecal::FMark>& Out) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_CollectAimMarks);
#if WITH_DEV_AUTOMATION_TESTS
    if(bDevAimMarksOnly){Out.Append(DevAimMarks);return;}
#endif
    // The dev warning preview shows the own cast as the other players see it: they never see its aim.
    if(!LDWorldLabels::bDevOwnAsThreat){WorldPreviews(nullptr,nullptr,0,&Out);}
    // The own windup's ground warning and the own landings in flight keep the same art after the key is released.
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&!bFrozenForTeardown){LDWorldLabels::CollectOwnGroundMarks(*PC,DisplayContent?&DisplayContent->Get():nullptr,Out);}
#if WITH_DEV_AUTOMATION_TESTS
    Out.Append(DevAimMarks);
#endif
}
uint8 ULDHUD::OwnEntryElement(ELDCombatEntry Entry) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const FLDCombatEntryView* View=PC?PC->CombatView.Entries.FindByPredicate([Entry](const FLDCombatEntryView& Each){return Each.Entry==Entry;}):nullptr;
    const FLDProgressionView* Growth=PC&&PC->OwnerState.Growth.Progression.bValid?&PC->OwnerState.Growth.Progression:nullptr;
    return View?LDHUD::OwnSkillElement(DisplayContent?&DisplayContent->Get():nullptr,Growth,View->DefinitionId):0;
}
uint8 ULDHUD::RecentOwnCastElement() const
{
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&PC->CombatView.ActionEntry!=ELDCombatEntry::None)
    {LastOwnCastElement=OwnEntryElement(PC->CombatView.ActionEntry);}
    return LastOwnCastElement;
}
bool ULDHUD::AimDecalsLive() const
{
    return AimDecals.IsValid()&&AimDecals->IsLive();
}
bool ULDHUD::ShowsOwnLockOn(const FGuid& Handle) const
{
    return Handle.IsValid()&&Handle==OwnLockHandle&&OwnLockFrame+1>=GFrameCounter&&AimDecalsLive();
}
void ULDHUD::LeaveCombatPresentation()
{
    // The scoreboard and its full-screen blur are two widgets: both snap away (a fade would linger over the lobby).
    LDMotion::Snap(ScorePanel,false,ESlateVisibility::HitTestInvisible);
    LDMotion::Snap(ScoreShade,false,ESlateVisibility::HitTestInvisible);
    ScoreHold=LDHUD::EScoreboardHold::None;
    bBoardPinned=false;
    bScoreboardSounded=false;
    // The band's siblings (the status row over it, the life line and the stat bar) hide with it, and what they paint goes.
    for(UWidget* Hidden:{static_cast<UWidget*>(BarStatusSpot.Get()),static_cast<UWidget*>(LifeText.Get()),static_cast<UWidget*>(StatBar.Get())})
    {HudSetShown(Hidden,false,ESlateVisibility::HitTestInvisible);}
    BarStatusRows.Reset();BarStatusItems.Reset();BarStatusMotion.Reset();BarStatusLeft.Reset();BarStatusSecs.Reset();
    BarStatusTextures.Reset();BarStatusHits.Reset();
    OwnStatusMarks.Reset();OwnStatusHitRects.Reset();
}
#if WITH_DEV_AUTOMATION_TESTS
void ULDHUD::DevPinScoreboard(bool bPinned)
{
    bBoardPinned=bPinned;
    MarkReadModelDirty();
}
bool ULDHUD::DevCombatPresentationClear(FString& Why) const
{
    TArray<FString> Left;
    const auto Shown=[](const UWidget* W){return W&&W->GetVisibility()!=ESlateVisibility::Collapsed&&W->GetVisibility()!=ESlateVisibility::Hidden;};
    if(Shown(ScoreShade)){Left.Add(TEXT("the scoreboard's blur shade"));}
    if(Shown(ScorePanel)){Left.Add(TEXT("the scoreboard"));}
    if(Shown(BarStatusSpot)){Left.Add(TEXT("the status row over the band"));}
    if(!BarStatusItems.IsEmpty()){Left.Add(FString::Printf(TEXT("%d status icons"),BarStatusItems.Num()));}
    if(!OwnStatusMarks.IsEmpty()){Left.Add(FString::Printf(TEXT("%d own status marks"),OwnStatusMarks.Num()));}
    if(bBoardPinned){Left.Add(TEXT("a pinned board"));}
    Why=FString::Join(Left,TEXT(", "));
    return Left.IsEmpty();
}
#endif
void ULDHUD::ObserveAudio(ALDPlayerController& PC,const ALDGameState& Public)
{
    // Only room-public DTOs and the player's own projection/receipts: no observed unit, actor or other owner state.
    const FLDOwnerState& O=PC.OwnerState;
    FLDAudioFrame Frame;
    Frame.Public=&Public.PublicMatch;Frame.KillFeed=&Public.KillFeed;Frame.Result=&Public.MatchResult;
    Frame.Self=O.ContenderId;Frame.OwnMatch=O.Match;Frame.OwnLife=O.Life;Frame.OwnLifePhase=O.LifePhase;
    Frame.OwnCombat=&PC.CombatView;Frame.OwnProgression=PC.ReadOwnProgression();
    Frame.bClock=PC.ReadDemoAuthorityTimeMs(Frame.NowMs);Frame.LocalSeconds=GetWorld()->GetRealTimeSeconds();
    Frame.bBrawl=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
    TArray<ELDAudioCue> Cues;
    TArray<ELDAudioCue> Refusals;
    AudioCues.Observe(Frame,Cues);
    // A receipt that arrived before this HUD existed is not replayed.
    if(!bAudioPrimed){bAudioPrimed=true;AudioCombatReceipt=PC.CombatReceipts.Serial();}
    // Every receipt since the last frame is observed, not only the newest: an earlier request's release still sounds.
    if(PC.CombatReceipts.Serial()!=AudioCombatReceipt)
    {
        TArray<FLDCombatActionReceipt> Arrived;
        if(const uint32 Lost=PC.CombatReceipts.ReadSince(AudioCombatReceipt,Arrived)){UE_LOG(LogLDUI,Warning,TEXT("LD_AUDIO_COMBAT_RECEIPTS_MISSED %u"),Lost);}
        for(const FLDCombatActionReceipt& Receipt:Arrived)
        {
            AudioCues.ObserveCombatReceipt(Receipt,O.Match,O.Life,Cues);
            // FB-05 / P1-B: a refused slot press sounds the muffled thud as well as flashing (throttled).
            AudioCues.ObserveCombatRefusal(Receipt,O.Match,O.Life,Frame.LocalSeconds,Refusals);
        }
    }
    PlayAudioCues(Cues);
    if(!Refusals.IsEmpty()&&(!Frame.bBrawl||Frame.LocalSeconds-BrawlThudAt>=BrawlThudGapSeconds)){BrawlThudAt=Frame.LocalSeconds;LDAudioFeel::RefusalThud(*this);}
    ObserveNext(PC);
}
void ULDHUD::PlayAudioCues(const TArray<ELDAudioCue>& Cues)
{
    if(Cues.IsEmpty()){return;}
    UGameInstance* Instance=GetGameInstance();ULDAudioSubsystem* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr;
    if(!Audio){UE_LOG(LogLDUI,Warning,TEXT("LD_AUDIO_SUBSYSTEM_UNAVAILABLE %d cue(s) not played."),Cues.Num());return;}
    for(const ELDAudioCue Cue:Cues){Audio->Play(Cue);}
}
void ULDHUD::RefreshScoreboard(const ALDGameState& Public,const FLDOwnerState& Own)
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    const FKey Key=PC->BindingKey(TEXT("Scoreboard"));
    // The board replaces the build page while held; over an open stat ring it waits for the ring to close.
    ScoreHold=LDHUD::ScoreboardHold(bBoardPinned||(Key.IsValid()&&PC->IsInputKeyDown(Key)),PC->IsWorldInputCaptured(),Workshop&&Workshop->IsRingActive());
    const bool bHeld=ScoreHold==LDHUD::EScoreboardHold::Board;
    // 淫人王: the held key opens the brawl's own standings (ULDUIRoot, LDBrawlHud), not this board.
    const bool bBrawl=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
    if(WorkshopGround){HudSetShown(WorkshopGround,!bHeld,ESlateVisibility::HitTestInvisible);}
    HudPresent(ScorePanel,bHeld&&!bBrawl,ESlateVisibility::HitTestInvisible,LDMotion::EFrom::Above,20.f,.14);
    HudPresent(ScoreShade,bHeld&&!bBrawl,ESlateVisibility::HitTestInvisible,LDMotion::EFrom::Nowhere,0.f,.15);
    if(bHeld&&!bScoreboardSounded){LDWidgets::PlayCue(this,ELDAudioCue::UIScoreboard);ScoreOpenAt=FPlatformTime::Seconds();}
    bScoreboardSounded=bHeld;
    if(!bHeld||bBrawl){return;}
    int64 NowMs=0;
    const bool bClock=PC->ReadDemoAuthorityTimeMs(NowMs);
    bScoreFinal=Public.PublicMatch.Showdown.bStarted;
    ScoreBoard=LDHUD::BuildTacticalScoreboard(Public.PublicMatch,Public.KillFeed,
        Public.DemoLobby,Own.ContenderId,ScoreSightings,PC->ReadOwnProgression(),DisplayDefinitions(),bClock,NowMs,
        ALDVFXTestGameMode::IsTestWorld(GetWorld()));
    // A running spray on the final turf fills its row's bar.
    bReadModelLive|=DevLive(__LINE__,Public.PublicMatch.Showdown.bStarted&&Public.PublicMatch.Sprays.ContainsByPredicate([](const FLDSprayView& Spray){return Spray.bRunning;}));
    const float Scale=AppliedScale>0.f?AppliedScale:1.f;
    const float Height=HudScoreHeadH*Scale+float(FMath::Max(1,ScoreBoard.Num()))*(HudScoreRowH*Scale+HudScoreGap);
    if(ScoreSpot&&!FMath::IsNearlyEqual(ScoreSpot->GetHeightOverride(),Height)){ScoreSpot->SetHeightOverride(Height);}
    // A larger interface leaves less room: the board narrows so its last rows stay beside the minimap, never under it.
    const float Room=float(GetCachedGeometry().GetLocalSize().X)-2.f*(HudMapSize+16.f);
    const float BoardWidth=Room>0.f?FMath::Min(HudScoreWidth,Room):HudScoreWidth;
    if(ScoreSpot&&!FMath::IsNearlyEqual(ScoreSpot->GetWidthOverride(),BoardWidth,.5f)){ScoreSpot->SetWidthOverride(BoardWidth);}
}

void ULDHUD::PaintScoreboard(const LDUIPaint::FContext& Board) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintScoreboard);
    const float Scale=AppliedScale>0.f?AppliedScale:1.f;
    const float Width=float(Board.Geometry.GetLocalSize().X);
    const float HeadH=HudScoreHeadH*Scale,RowH=HudScoreRowH*Scale;
    const FSlateFontInfo Small=LDBroadcastPaint::LabelFont(18.f,false,Scale);
    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(22.f,true,Scale);
    const FSlateFontInfo Fig=LDBroadcastPaint::FigureFont(29.f,Scale);
    const FSlateFontInfo FigSmall=LDBroadcastPaint::FigureFont(LDBroadcast::TypeSmall,Scale);
    // Column anchors as fractions of the board (they hold at every width): name, level, spray, K, D, A, actives, final mod.
    const float XName=.083f,XLevel=bScoreFinal?.325f:.39f,XSpray=.395f,XFinal=.905f;
    const float XKills=bScoreFinal?.53f:.49f,XDeaths=XKills+.075f,XAssists=XDeaths+.075f,XActives=bScoreFinal?.741f:.775f;
    const auto At=[Width](float Fraction){return Width*Fraction;};
    LDAstra::GlassPanel(Board,Board.Layer,{{0,0},{Width,HeadH-HudScoreGap}},0.f,1.18f);
    const float HeadMid=(HeadH-HudScoreGap)*.5f;
    LDBroadcastPaint::Text(Board,Board.Layer+2,bScoreFinal?TEXT("终局比分"):TEXT("野外战况"),LDBroadcastPaint::LabelFont(29.f,true,Scale),{22,HeadMid},LDAstra::Linen,{0,.5});
    const TCHAR* Labels[]={TEXT("等级"),TEXT("喷漆"),TEXT("击杀"),TEXT("阵亡"),TEXT("助攻"),TEXT("已见技能"),TEXT("交章")};
    const float LabelX[]={XLevel,XSpray,XKills,XDeaths,XAssists,XActives,XFinal};
    for(int32 Index=0;Index<7;++Index)
    {
        // 喷漆 and 徽章 have content only in the final field: before it their columns do not draw.
        if(!bScoreFinal&&(Index==1||Index==6)){continue;}
        LDBroadcastPaint::Text(Board,Board.Layer+2,Labels[Index],Small,FVector2D(At(LabelX[Index]),HeadMid),HudGlassMist,FVector2D(Index==1||Index>=5?0.:.5,.5));
    }
    const double Now=FPlatformTime::Seconds();
    if(ScoreBoard.IsEmpty())
    {
        LDBroadcastPaint::FillSlab(Board,Board.Layer,FBox2D(FVector2D(0.,HeadH),FVector2D(Width,HeadH+RowH)),LDBroadcast::Ink.CopyWithNewOpacity(.84f));
        LDFx::Waiting(Board,Board.Layer,FBox2D(FVector2D(At(XLevel),HeadH+RowH*.3f),FVector2D(Width-24.,HeadH+RowH*.7f)),Now);
        LDBroadcastPaint::Text(Board,Board.Layer+1,TEXT("战术数据同步中…"),Small,FVector2D(At(XName),HeadH+RowH*.5f),LDBroadcast::Grey,FVector2D(0.,.5));
        return;
    }
    // One row; its context carries the row's own entrance (from the left, in rank order).
    const double Settled=ScoreOpenAt>=0.?ScoreOpenAt+.3:Now;
    const auto PaintRow=[&](const LDUIPaint::FContext& P,int32 Row,float Place,int32 Moved,double MovedAge,FScoreRowMotion& Motion)
    {
        const LDHUD::FTacticalScoreRow& R=ScoreBoard[Row];
        const float Top=HeadH+Place*(RowH+HudScoreGap);
        const float Mid=Top+RowH*.5f;
        const FBox2D Line(FVector2D(0.,Top),FVector2D(Width,Top+RowH));
        LDAstra::GlassPanel(P,P.Layer+1,Line,R.bSelf?.75f:.08f,1.18f);
        if(R.bSelf){P.Frame(P.Layer+2,LDUIPaint::EShape::Rounded,Line,HudGlassEmber,2.f,8.f);}
        const float PlateH=RowH-12.f*Scale,PlateW=PlateH*1.1f;
        LDBroadcastPaint::SeatPlate(P,P.Layer+2,FBox2D(FVector2D(18.f,Mid-PlateH*.5f),FVector2D(18.f+PlateW,Mid+PlateH*.5f)),R.Presentation);
        // The name, then the leader's gold chip after it.
        const FString ShownName=R.bSelf?R.Name+TEXT("（你）"):R.Name;
        const FVector2D NameSize=LDBroadcastPaint::Measure(ShownName,NameFont);
        const float NameRoom=At(XLevel)-At(XName)-36.f-(R.bLeaderCrown?72.f*Scale:0.f);
        FSlateFontInfo Fit=NameFont;
        if(NameSize.X>NameRoom&&NameSize.X>0.){Fit.Size=FMath::Max(8.f,FMath::FloorToFloat(float(Fit.Size)*NameRoom/float(NameSize.X)));}
        const FBox2D NameBox=LDBroadcastPaint::Text(P,P.Layer+3,ShownName,Fit,FVector2D(At(XName),Mid),R.bSelf?HudGlassEmber:LDBroadcast::White,FVector2D(0.,.5));
        if(R.bLeaderCrown)
        {
            const FSlateFontInfo Chip=LDBroadcastPaint::LabelFont(LDBroadcast::TypeSmall-2.f,true,Scale);
            const FVector2D ChipSize=LDBroadcastPaint::Measure(TEXT("热搜"),Chip);
            const float X=FMath::Min(float(NameBox.Max.X)+10.f,At(XLevel)-float(ChipSize.X)-20.f);
            LDBroadcastPaint::FillSlab(P,P.Layer+2,FBox2D(FVector2D(X,Mid-ChipSize.Y*.5f-2.f),FVector2D(X+ChipSize.X+14.f,Mid+ChipSize.Y*.5f+2.f)),LDBroadcast::Gold);
            LDBroadcastPaint::Text(P,P.Layer+3,TEXT("热搜"),Chip,FVector2D(X+7.f,Mid),LDBroadcast::Ink,FVector2D(0.,.5));
        }
        LDBroadcastPaint::Text(P,P.Layer+2,R.LevelText,Fig,FVector2D(At(XLevel),Mid),R.bSelf?HudGlassEmber:LDBroadcast::White,FVector2D(.5,.5));
        // The final turf's spray: the fill in white, the seconds in grey over it (the column draws only in the final field).
        if(bScoreFinal)
        {
            const FBox2D SprayBox(FVector2D(At(XSpray),Mid+2.f*Scale),FVector2D(At(XKills)-28.f,Mid+10.f*Scale));
            LDBroadcastPaint::FBar Bar;Bar.Fraction=FMath::Clamp(R.SprayFraction,0.f,1.f);Bar.Fill=R.SprayFraction>0.f?LDBroadcast::White:LDBroadcast::Mute;
            LDBroadcastPaint::Bar(P,P.Layer+2,SprayBox,Bar);
            LDBroadcastPaint::Text(P,P.Layer+2,R.SprayText,FigSmall,FVector2D(At(XSpray),Mid-2.f*Scale),LDBroadcast::Grey,FVector2D(0.,1.));
        }
        const uint64 Counts[]={R.Kills,R.Deaths,R.Assists};
        const float CountX[]={XKills,XDeaths,XAssists};
        for(int32 Index=0;Index<3;++Index)
        {
            // A count that moved since the board was last looked at rolls over, lit while it does.
            LDHudFx::FRollingText& Count=Motion.Figures[Index];
            Count.Show(FString::Printf(TEXT("%llu"),Counts[Index]),Now,Settled);
            const float Lit=Count.At<0.?0.f:1.f-LDTween::Progress(Now-Count.At,1.2,LDTween::ECurve::EaseIn);
            LDHudFx::PaintRolling(P,P.Layer+2,Count,Fig,FVector2D(At(CountX[Index]),Mid),
                FMath::Lerp(Counts[Index]>0?LDBroadcast::White:HudGlassMist,LDBroadcast::Orange,Lit),FVector2D(.5,.5),Now);
        }
        // Actives seen in public: the icon on a square, an unknown one a blank dim square.
        const float Icon=RowH-16.f*Scale;
        for(int32 Index=0;Index<3;++Index)
        {
            const FBox2D Cell(FVector2D(At(XActives)+float(Index)*(Icon+6.f),Mid-Icon*.5f),FVector2D(At(XActives)+float(Index)*(Icon+6.f)+Icon,Mid+Icon*.5f));
            UTexture2D* Texture=R.ActiveIcons[Index].IsEmpty()?nullptr:LDUIIcons::Find(R.ActiveIcons[Index]);
            P.Shape(P.Layer+2,LDUIPaint::EShape::Rounded,Cell,5.f,LDUIPaint::FFill::Solid(LDInk::Shade(.4f)));
            P.Frame(P.Layer+2,LDUIPaint::EShape::Rounded,Cell,HudGlassMist.CopyWithNewOpacity(.35f),1.f,5.f);
            if(Texture){LDUIPaint::Picture(P.Elements,P.Layer+3,P.Geometry,LDUIPaint::EShape::Rounded,Cell,5.f,Texture,FLinearColor::White.CopyWithNewOpacity(P.Opacity));continue;}
            const bool bKnown=!R.ActiveNames[Index].IsEmpty();
            LDBroadcastPaint::Text(P,P.Layer+3,bKnown?R.ActiveNames[Index].Left(1):FString(TEXT("—")),Small,Cell.GetCenter(),bKnown?LDBroadcast::White:HudGlassMist,FVector2D(.5,.5));
        }
        if(Moved!=0&&MovedAge>=0.&&MovedAge<3.)
        {
            // A row that just changed place says which way: orange up, grey down.
            const float Way=Moved>0?-1.f:1.f,Seen=1.f-LDTween::Progress(MovedAge-2.6,.4,LDTween::ECurve::EaseIn);
            const FVector2D C(9.,Mid+Way*3.f*LDTween::PingPong(MovedAge,.6));
            P.Polygon(P.Layer+4,{C+FVector2D(0.,Way*8.),C+FVector2D(6.,-Way*5.),C+FVector2D(-6.,-Way*5.)},
                LDUIPaint::FFill::Solid((Moved>0?LDBroadcast::Orange:LDBroadcast::Grey).CopyWithNewOpacity(Seen)));
        }
        if(!bScoreFinal){return;}
        const FString Final=R.ScoreText.IsEmpty()?FString(TEXT("—")):R.ScoreText;
        FSlateFontInfo FinalFont=Small;
        const float FinalRoom=Width-At(XFinal)-16.f;
        const FVector2D FinalSize=LDBroadcastPaint::Measure(Final,FinalFont);
        if(FinalSize.X>FinalRoom&&FinalSize.X>0.){FinalFont.Size=FMath::Max(8.f,FMath::FloorToFloat(float(FinalFont.Size)*FinalRoom/float(FinalSize.X)));}
        Motion.Figures[3].Show(Final,Now,Settled);
        LDHudFx::PaintRolling(P,P.Layer+2,Motion.Figures[3],FinalFont,FVector2D(At(XFinal),Mid),R.ScoreText.IsEmpty()?LDBroadcast::Mute:LDBroadcast::Gold,FVector2D(0.,.5),Now);
    };
    const double OpenAge=ScoreOpenAt>=0.?Now-ScoreOpenAt:1.;
    for(int32 Row=0;Row<ScoreBoard.Num();++Row)
    {
        // A change of rank since the board was last looked at glides the row to its new place once the rows stand.
        FScoreRowMotion& Motion=ScoreRows.FindOrAdd(int32(ScoreBoard[Row].Presentation));
        if(Motion.Rank==INDEX_NONE){Motion.Place.From=Motion.Place.To=float(Row);}
        else if(Motion.Rank!=Row){Motion.Moved=Motion.Rank-Row;Motion.MovedAt=FMath::Max(Now,Settled);Motion.Place.Retarget(float(Row),Motion.MovedAt,.34,LDTween::ECurve::EaseOut);}
        Motion.Rank=Row;
        const float In=LDTween::Progress(OpenAge-.06-double(Row)*.022,.18,LDTween::ECurve::EaseOut);
        if(In<=0.f){continue;}
        const FGeometry Shifted=Board.Geometry.MakeChild(FVector2f(Board.Geometry.GetLocalSize()),FSlateLayoutTransform(FVector2f(-46.f*(1.f-In),0.f)));
        PaintRow(LDUIPaint::FContext(Board.Elements,Board.Layer,Shifted,Board.Opacity*In),Row,Motion.Place.Value(Now,.34,LDTween::ECurve::EaseOut),
            Motion.Moved,Motion.MovedAt>=0.?Now-Motion.MovedAt:99.,Motion);
    }
}
#if WITH_DEV_AUTOMATION_TESTS
TConstArrayView<LDHUD::FEventLine> ULDHUD::VisibleEventFeed() const
{
    if(!EventFeedPanel||!EventFeedPanel->IsVisible()){return {};}
    return ScoreHold==LDHUD::EScoreboardHold::Board?MakeArrayView(EventFeed.Lines()):MakeArrayView(LiveAlerts);
}
#endif

void ULDHUD::RefreshEventFeed(const ALDGameState& Public,const FLDOwnerState& Own,const FLDDemoContentDefinitions* Content,bool bClock,int64 NowMs)
{
    LDHUD::FEventFeedInput Input;
    Input.Public=&Public.PublicMatch;Input.Kills=&Public.KillFeed;Input.Lobby=&Public.DemoLobby;Input.Self=Own.ContenderId;
    // The own claim only counts within this match; a previous match's serial never names this drop.
    Input.OwnAirdropClaimSerial=Own.Match==Public.PublicMatch.Generation?Own.Growth.AirdropClaimedSerial:0;
    Input.OwnFieldRewards=Own.Match==Public.PublicMatch.Generation?&Own.Growth.Progression.FieldRewards:nullptr;
    Input.OwnCommission=Own.Match==Public.PublicMatch.Generation?&Own.Pacing.Commission:nullptr;
    ALDPlayerController* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    if(Owner){Input.OwnReactionAssists=&Owner->ReactionAssists;Input.SeatDepartures=&Owner->PendingSeatDepartures;}
    Input.OwnLife=Own.Match==Public.PublicMatch.Generation?Own.Life:0;
    Input.Content=Content;
    Input.bClock=bClock;Input.NowMs=NowMs;Input.LocalSeconds=GetWorld()->GetRealTimeSeconds();
    HudCampNames(Content,Input.LowCampName,Input.HighCampName,Input.EliteCampName,Input.BossName);
    EventFeed.Observe(Input);
    {
        const int32 OwnSeat=LDHUD::SeatOf(Public.DemoLobby,Own.ContenderId);
        FeedSelfName=Public.DemoLobby.Members.IsValidIndex(OwnSeat)?Public.DemoLobby.Members[OwnSeat].Name:FString();
    }
    if(Owner)
    {
        Owner->PendingSeatDepartures.RemoveAll([&Public](const FLDSeatDepartureNotice& Notice)
        {return Notice.Generation<=Public.PublicMatch.Generation;});
    }
    // A reaction assist is the player's own event: the personal lane tells it, never the public feed.
    for(const FString& Prompt:EventFeed.AssistPrompts()){PushNotice(Prompt,ENoticeTone::Gain);}
    LiveAlerts.Reset();
    if(ScoreHold!=LDHUD::EScoreboardHold::Board)
    {
        for(const auto& Line:EventFeed.Lines())
        {
            // Another contender's kill stays LiveKillSeconds; the board keeps it as long as every line.
            if(LDHUD::ShowsInLiveFeed(Line)&&(!LDHUD::IsKillRow(Line)||Input.LocalSeconds-Line.At<LDHUD::LiveKillSeconds)){LiveAlerts.Add(Line);}
        }
    }
    {
        // 事件播报: each public contest event is called out once under the top bar, with the compass word and metres from the
        // own feet to its nearest public site, re-read every rebuild while it shows.
        const double CalloutNow=GetWorld()->GetRealTimeSeconds();
        EventCallouts.Observe(EventFeed.Lines(),Public.PublicMatch.Generation,CalloutNow);
        const LDHUD::FEventLine* Callout=EventCallouts.Current();
        FVector Feet=FVector::ZeroVector;
        const APawn* OwnPawn=Owner?Owner->GetPawn():nullptr;
        if(const ALDCharacter* OwnCharacter=Cast<ALDCharacter>(OwnPawn)){Feet=OwnCharacter->PresentedLocation();}
        else if(OwnPawn){Feet=OwnPawn->GetActorLocation();}
        CalloutWords=Callout?LDHUD::CalloutText(*Callout,OwnPawn?&Feet:nullptr):FString();
        CalloutKind=Callout?Callout->PublicEvent:LDHUD::EPublicEvent::None;
        bReadModelLive|=DevLive(__LINE__,EventCallouts.IsBusy());
    }
    const auto& Lines=ScoreHold==LDHUD::EScoreboardHold::Board?EventFeed.Lines():LiveAlerts;
    // The rows are painted (PaintFeed); the spot's height follows the shown lines so the world labels keep clear of them.
    const float TextScale=AppliedScale>0.f?AppliedScale:1.f;
    const bool bLiveFeed=ScoreHold!=LDHUD::EScoreboardHold::Board;
    float Height=0.f;
    for(const LDHUD::FEventLine& Line:Lines){Height+=(bLiveFeed&&LDHUD::IsKillRow(Line)?HudFeedKillH:HudFeedRowH)*TextScale+HudFeedGap;}
    if(EventFeedSpot&&!FMath::IsNearlyEqual(EventFeedSpot->GetHeightOverride(),Height)){EventFeedSpot->SetHeightOverride(Height);}
    HudSetShown(EventFeedPanel,!Lines.IsEmpty()&&!WinnerMomentActive(),ESlateVisibility::HitTestInvisible);
    {
        // The K.O. holds the eye: the feed and the personal lane step back while it shows.
        const bool bKillMoment=KillMomentAt>=0.&&FPlatformTime::Seconds()-KillMomentAt<KillMomentSeconds;
        for(UWidget* Back:{static_cast<UWidget*>(EventFeedPanel.Get()),static_cast<UWidget*>(PersonalLaneBox.Get())})
        {if(Back&&!FMath::IsNearlyEqual(Back->GetRenderOpacity(),bKillMoment?.7f:1.f)){Back->SetRenderOpacity(bKillMoment?.7f:1.f);}}
        bReadModelLive|=DevLive(__LINE__,bKillMoment);
    }
    // Each line fades in and out as it is painted (PaintFeed reads its age); the build only has to remove it on time. With
    // the clock's rebuilds at least every 1/ReadModelClockHz, the full rate starts half a second before the oldest line leaves.
    const double FeedNow=GetWorld()->GetRealTimeSeconds();
    bReadModelLive|=DevLive(__LINE__,Lines.ContainsByPredicate([this,FeedNow,bLiveFeed](const LDHUD::FEventLine& Line)
        {return !bReadModelClocked||FeedNow-Line.At>=(bLiveFeed&&LDHUD::IsKillRow(Line)?LDHUD::LiveKillSeconds:LDHUD::FEventFeed::LineSeconds)-.5;}));
}
void ULDHUD::SelectResultContender(const FGuid& ContenderId)
{
    if(ResultReport){ResultReport->Compare(ContenderId);}
}
FGuid ULDHUD::GetInspectedResultContender() const
{
    return ResultReport?ResultReport->Compared():FGuid();
}
void ULDHUD::RefreshResult(ALDPlayerController& PC,const ALDGameState& Public)
{
    const FLDResultView& Result=Public.MatchResult;
    const FLDLobbyView& Room=Public.DemoLobby;
    const bool bReady=Result.Generation==Public.PublicMatch.Generation&&Result.ResultId.IsValid()&&Result.ResultId==Public.PublicMatch.ResultId;
    const bool bHost=PC.OwnerState.bLobbyHost;
    ReturnButton->SetVisibility(bHost?ESlateVisibility::Visible:ESlateVisibility::Collapsed);ReturnButton->SetIsEnabled(bReady);
    const bool bCloseArmed=bHost&&GetWorld()&&GetWorld()->GetRealTimeSeconds()<=CloseRoomArmedUntil;
    HudSetText(Cast<UTextBlock>(LeaveRoomButton->GetContent()),!bHost?TEXT("离开房间"):bCloseArmed?TEXT("再点一次：所有人回主菜单"):TEXT("关闭房间"));
    // Without the frozen result there is nothing to show yet: no zero-filled page.
    HudSetShown(ResultSyncText,!bReady,ESlateVisibility::HitTestInvisible);
    HudSetShown(ResultSyncPage,!bReady,ESlateVisibility::HitTestInvisible);
    // 淫人王 paints its own crown and results over the ring (LDBrawlHud): only this page's buttons stay.
    const bool bBrawl=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
    HudSetShown(ResultReport,bReady&&!bBrawl,ESlateVisibility::Visible);
    bResultTicking=false;
    const double Now=GetWorld()?GetWorld()->GetRealTimeSeconds():0.;
    // The winner moment shows the world under its banner; the page's own ink returns when it ends (or Esc skips it).
    const bool bMoment=bReady&&PC.ActiveWinnerMoment()!=nullptr;
    if(bMoment!=bMomentShown)
    {
        bMomentShown=bMoment;
        ResultPanel->SetBrushColor(bMoment||bBrawl?FLinearColor::Transparent:LDBroadcast::Ink);
        if(bReady){ResultShownAt=Now;}
    }
    if(bBrawl){ResultPanel->SetBrushColor(FLinearColor::Transparent);}
    HudSetShown(ResultActionsBox,bReady&&!bMoment,ESlateVisibility::Visible);
    if(!bReady){ShownResultId.Invalidate();ShownResultSerial=0;ResultShownAt=-1.;if(ResultReport){ResultReport->SetMoment(-1.f);}return;}
    if(ShownResultId!=Result.ResultId||ShownResultSerial!=Result.ResultSerial)
    {
        ShownResultId=Result.ResultId;ShownResultSerial=Result.ResultSerial;
        ResultShownAt=Now;
    }
    // The own damage summary arrives on the owner channel apart from the public result; the report rebuilds only on a change.
    if(ResultReport&&!bBrawl){ResultReport->Present(Result,PC.OwnerState.ContenderId,PC.DamageSummary,DisplayDefinitions(),DisplayContent.Get());}
    if(bMoment)
    {
        if(ResultReport){ResultReport->SetMoment(float(FMath::Max(0.,Now-ResultShownAt)));}
        bResultTicking=true;
        return;
    }
    if(ResultReport){ResultReport->SetMoment(-1.f);}
    // 再来一局: the present humans' votes from the public room of this result. P4-B 柔性回房: once half of them voted, the
    // server's automatic return counts down here for everyone; a player who has not voted may ask 等我十秒 once.
    const bool bRoomOfResult=Room.Generation==Result.Generation&&Room.Phase==ELDMatchPhase::Results;
    const int32 Votes=bRoomOfResult?Room.RematchVotes.Num():0;
    const bool bVoted=bRoomOfResult&&Room.RematchVotes.Contains(PC.OwnerState.ContenderId);
    const double ReturnLeft=bRoomOfResult&&Room.RematchReturnAt>0.?Room.RematchReturnAt-Public.GetServerWorldTimeSeconds():-1.;
    {
        TArray<int32> Seats;
        if(bRoomOfResult){for(const FGuid& Voter:Room.RematchVotes){Seats.Add(LDHUD::SeatOf(Room,Voter));}}
        // A withdrawn seat may land again; a new one sounds, unless it was already there when the page opened.
        for(auto It=RematchLanded.CreateIterator();It;++It){if(!Seats.Contains(It.Key())){It.RemoveCurrent();}}
        if(RematchRoom>0&&Seats.Num()>RematchSeats.Num()){LDWidgets::PlayCue(this,ELDAudioCue::UIReady);}
        RematchSeats=MoveTemp(Seats);
        RematchRoom=bRoomOfResult?FMath::Max(int32(Room.RematchHumans),RematchSeats.Num()):0;
        if(RematchPlates){RematchPlates->SetWidthOverride(RematchRoom>0?float(RematchRoom)*46.f-6.f:0.f);}
        if(ReturnLeft>=0.&&(RematchLeft<0.||ReturnLeft>RematchSpan)){RematchSpan=ReturnLeft;}
        RematchLeft=ReturnLeft;
        const int32 Beat=ReturnLeft>=0.?FMath::CeilToInt(ReturnLeft):INDEX_NONE;
        if(Beat!=RematchBeat)
        {
            if(Beat>0&&Beat<=5){LDMotion::Pop(RematchLine,1.14f,.26);LDWidgets::PlayCue(this,ELDAudioCue::CountdownTick);}
            RematchBeat=Beat;
        }
    }
    FString Line=FString::Printf(TEXT("%d/%d 想再来"),Votes,bRoomOfResult?int32(Room.RematchHumans):0);
    if(ReturnLeft>=0.){Line+=FString::Printf(TEXT(" · %d 秒后回房间"),int32(FMath::Max(0,FMath::CeilToInt(ReturnLeft))));}
    HudSetText(RematchLine,Line);
    HudSetText(Cast<UTextBlock>(RematchButton->GetContent()),bVoted?TEXT("撤回再来"):TEXT("再来一局"));
    RematchButton->SetIsEnabled(bRoomOfResult);
    if(RematchWaitButton)
    {
        const bool bCanWait=ReturnLeft>=0.&&!bVoted&&PC.OwnerState.ContenderId.IsValid()&&!PC.bBenchSpectator
            &&!Room.RematchExtended.Contains(PC.OwnerState.ContenderId);
        HudSetShown(RematchWaitButton,bCanWait,ESlateVisibility::Visible);
    }
    // The countdown line ticks every second while it runs.
    bResultTicking|=ReturnLeft>=0.;
    AnimateResult();
}
void ULDHUD::AnimateResult()
{
    // On air: the page fades in over 250 ms, then the actions rise in.
    if(ResultShownAt<0.||!GetWorld()){if(ResultReport){ResultReport->SetAge(-1.f);}return;}
    const double Age=GetWorld()->GetRealTimeSeconds()-ResultShownAt;
    if(ResultReport){ResultReport->SetAge(float(Age));}
    const float Actions=LDTween::Progress(Age-.25,LDHUDStyle::MotionInstallLand+.08,LDTween::ECurve::EaseOut);
    LDTween::SetOpacity(ResultActionsBox,Actions);LDTween::SetTranslation(ResultActionsBox,FVector2D(0.f,(1.f-Actions)*16.f));
    // The page keeps its clock until the slot panel has rolled up and its leader's sweep has run (B6).
    if(Age>FMath::Max(.25+LDHUDStyle::MotionInstallLand+.08,double(ULDResultReport::SkillRollSeconds)+.45)){ResultShownAt=-1.;if(ResultReport){ResultReport->SetAge(-1.f);}}
}
void ULDHUD::RollFigure(UTextBlock* Text,LDHudFx::FFigure& Figure,double Now)
{
    if(!Text){return;}
    // Never painted yet (a headless run, a HUD built this frame): the exact figure at once.
    if(Text->GetCachedGeometry().GetLocalSize().X<=0.f){Figure.Roll.Reset();}
    HudSetText(Text,Figure.Advance(Now));
}
void ULDHUD::AnimateCombatFx(double Now,bool bReduced)
{
    const double Delta=FxTickAt>=0.?FMath::Clamp(Now-FxTickAt,0.,.1):0.;
    FxTickAt=Now;
    if(DailyFlyAt>=0.&&Now-DailyFlyAt>=DailyFlySeconds)
    {
        DailyFlyAt=-1.;DailyLandAt=Now;
        LDMotion::Pop(DailyBadge,1.3f,.28);LDWidgets::PlayCue(this,ELDAudioCue::UIInstall);
    }
    if(const UWorld* World=GetWorld()){AnimateLane(World->GetRealTimeSeconds());}
    // 07: the clock block knocks on each flip, harder with a rebound in the last three seconds.
    if(ScoreClockSlab)
    {
        const float Knock=ClockFlipLeft>=0&&ClockFlip.At>=0.?LDHudBeats::ClockKnock(ClockFlipLeft,Now-ClockFlip.At):1.f;
        if(!FMath::IsNearlyEqual(ScoreClockSlab->GetRenderTransform().Scale.X,Knock,.001f)){ScoreClockSlab->SetRenderScale(FVector2D(Knock,Knock));}
    }
    // 05: the reveal: the winner is stamped (a heavy settle with a rebound), the others drop away tilted and grey.
    for(int32 Index=0;Index<DailyVoteCards.Num();++Index)
    {
        ULDCommandButton* Card=DailyVoteCards[Index];
        if(!Card){continue;}
        const double Age=bDailyRevealing?Now-DailyRevealAt:-1.;
        FWidgetTransform Look;
        float Alpha=1.f;
        if(Age>=0.&&Index==DailyRevealWinner){const float Stamp=LDHudBeats::StampScale(Age);Look.Scale=FVector2D(Stamp,Stamp);}
        else if(Age>=0.)
        {
            const float Fall=LDHudBeats::LoserDrop(Age)/LDHudBeats::LoserDropPx;
            Look.Translation=FVector2D(0.f,LDHudBeats::LoserDrop(Age));
            Look.Angle=(Index<DailyRevealWinner?-1.f:1.f)*LDHudBeats::LoserTilt*Fall;
            Alpha=FMath::Lerp(1.f,LDHudBeats::LoserFade,LDTween::Progress(Age-LDHudBeats::LoserCutSeconds,.2,LDTween::ECurve::EaseOut));
        }
        if(Age>=0.||!Card->GetRenderTransform().Translation.IsNearlyZero()||Card->GetRenderTransform().Angle!=0.f||Card->GetRenderTransform().Scale!=FVector2D::UnitVector)
        {Card->SetRenderTransform(Look);}
        if(Age>=0.||Card->GetRenderOpacity()<1.f){if(!LDMotion::IsLeaving(Card)){Card->SetRenderOpacity(Alpha);}}
    }
    // 03: the level badge knocks as the camp reward's last mote lands (a level-up it brought flips then, PaintMoments).
    if(CampRewardAt>=0.&&!bCampRewardPopped&&CampRewardMotes>0&&Now>=CampRewardAt+LDHudBeats::MoteLandAt(CampRewardMotes-1))
    {
        bCampRewardPopped=true;
        if(bCampRewardLevelUp){LDMotion::Pop(LevelBadgeText,1.7f,.34);}else{LDMotion::Pop(LevelBadgeText,1.22f,.26);}
    }
    // 12: each orange mote of an own assist knocks the points chip harder as it lands.
    if(const LDHudBeats::FAssistWatch::FPay* AssistPay=AssistMomentPay();AssistPay&&AssistMomentAt>=0.&&AssistPay->IsPaid()&&!AssistPay->bEarly&&Workshop&&!Workshop->IsOpen())
    {
        const double AssistAge=Now-AssistMomentAt,PaidAge=AssistPaidAge();
        const int32 Motes=LDHudBeats::AssistPointMotes(AssistPay->Points);
        while(AssistPointsKnocked<Motes&&AssistAge>=LDHudBeats::AssistPointMoteLeave(AssistPointsKnocked,PaidAge)+LDHudBeats::AssistPointMoteFly)
        {++AssistPointsKnocked;Workshop->KnockFieldChip(LDHudBeats::AssistBadgeFrom);}
    }
    if(!Band||!Band->IsVisible()){return;}
    const auto Roll=[this,Now](UTextBlock* Text,LDHudFx::FFigure& Figure){if(Figure.bKnown&&Figure.Roll.IsMoving(Figure.Value)){RollFigure(Text,Figure,Now);}};
    Roll(HealthText,HealthFigure);Roll(MomentumText,MomentumCount);
    if(LDMotion::IsShown(TargetCard)){Roll(TargetHealth,TargetFigure);}
    // 03: while a camp reward's motes fly the bar grows by the share each one carries.
    float LevelTarget=LevelFraction;
    if(CampRewardAt>=0.&&CampRewardMotes>0&&!bCampRewardPopped)
    {
        int32 Landed=0;
        while(Landed<CampRewardMotes&&Now>=CampRewardAt+LDHudBeats::MoteLandAt(Landed)){++Landed;}
        const float End=bCampRewardLevelUp?1.f:FMath::Max(LevelFraction,CampRewardFromFraction);
        LevelTarget=FMath::Lerp(CampRewardFromFraction,End,float(Landed)/float(CampRewardMotes));
    }
    // 12: so does an own assist's pay with its lilac motes (when it came with the plate, not before it was queued).
    if(const LDHudBeats::FAssistWatch::FPay* AssistPay=AssistMomentPay();AssistPay&&AssistMomentAt>=0.&&AssistPay->IsPaid()&&!AssistPay->bEarly
        &&AssistPay->XP>0&&!AssistPay->bLevelUp&&AssistPay->BarFrom>=0.f&&AssistPaidAge()>-.05)
    {
        const double AssistAge=Now-AssistMomentAt,PaidAge=AssistPaidAge();
        int32 Landed=0;
        while(Landed<LDHudBeats::AssistXPMotes&&AssistAge>=LDHudBeats::AssistXPMoteLeave(Landed,PaidAge)+LDHudBeats::AssistXPMoteFly){++Landed;}
        if(Landed<LDHudBeats::AssistXPMotes){LevelTarget=FMath::Lerp(AssistPay->BarFrom,FMath::Max(LevelFraction,AssistPay->BarFrom),float(Landed)/float(LDHudBeats::AssistXPMotes));}
    }
    LevelBar->SetPercent(float(LevelRoll.Advance(LevelTarget,Now,8.,true)));
    // The band gives under a hit, and slides back up from the screen's edge at a respawn.
    float Sink=0.f;
    if(!bReduced&&OwnFx.HitAt>=0.&&Now-OwnFx.HitAt<.22){Sink=6.f*(1.f-LDTween::Progress(Now-OwnFx.HitAt,.22,LDTween::ECurve::EaseOut));}
    if(OwnFx.RespawnAt>=0.&&Now-OwnFx.RespawnAt<.36){Sink+=110.f*(1.f-LDTween::Progress(Now-OwnFx.RespawnAt,.36,LDTween::ECurve::EaseOut));}
    LDTween::SetTranslation(Band,FVector2D(0.f,Sink));
    // In a fight what cannot be used now steps back: the level and the build page's chip.
    QuietMix=FMath::FInterpConstantTo(QuietMix,bLaneInCombat?1.f:0.f,float(Delta),bLaneInCombat?5.f:3.3f);
    LDTween::SetOpacity(LevelColumn,FMath::Lerp(1.f,.55f,QuietMix));
    if(Workshop){Workshop->SetFieldChipQuiet(bLaneInCombat);}
}
void ULDHUD::ApplySafeInset()
{
    const FVector2D Screen(GetCachedGeometry().GetLocalSize());
    if(Screen.X<=1.||Screen.Y<=1.){return;}
    const float Inset=HudSafeInset(Screen);
    if(FMath::IsNearlyEqual(Inset,SafeInset,.5f)){return;}
    SafeInset=Inset;
    for(int32 Index=0;Index<SideSlots.Num()&&Index<SideRest.Num();++Index)
    {
        UCanvasPanelSlot* Side=SideSlots[Index];
        if(!Side){continue;}
        const float Way=Side->GetAnchors().Minimum.X<.5?1.f:-1.f;
        Side->SetPosition(FVector2D(SideRest[Index]+Way*Inset,Side->GetPosition().Y));
    }
    MarkReadModelDirty();
}
void ULDHUD::FocusGuide(EGuideFocus On){GuideFocus=On;GuideFocusAt=FPlatformTime::Seconds();}
void ULDHUD::PaintStrip(const LDUIPaint::FContext& P) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintStrip);
    // The dark strip behind the columns and slots, then the seat block leaning over its left end with the own avatar
    // and the basic attack's combo ticks over its foot (the current step white, the third gold).
    const FVector2D Size(P.Geometry.GetLocalSize());
    const double Divide=Size.X-HudStripPadR-HudActionCount*HudSlotSide-2*HudSlotGap-HudGroupGap-HudColGap*.5;
    LDAstra::GlassPanel(P,P.Layer,{{0,HudStripPanelTop},{Divide-4,HudStripPanelBottom}});
    LDAstra::GlassPanel(P,P.Layer,{{Divide+4,0},{Size.X,HudStripH}});
    // A hit lands on the portrait: it flinches and flashes red.
    const double Now=FPlatformTime::Seconds(),HitAge=OwnFx.HitAt>=0.?Now-OwnFx.HitAt:-1.;
    const double Flinch=LDMotion::ShakeOffset(HitAge,.18,5.f);
    const FBox2D SeatBox(FVector2D(Flinch,0.),FVector2D(HudSeatW+Flinch,HudStripPanelBottom));
    LDBroadcastPaint::SeatPlate(P,P.Layer+1,SeatBox,StripPaint.Seat);
    if(HitAge>=0.&&HitAge<.26)
    {LDBroadcastPaint::FillSlab(P,P.Layer+5,SeatBox,LDBroadcast::LiveRed.CopyWithNewOpacity(.8f*(1.f-LDTween::Progress(HitAge,.26,LDTween::ECurve::EaseOut))));}
    constexpr float TickW=13.f,TickH=6.f,TickGap=4.f;
    const float Left=HudSeatW*.5f-(3.f*TickW+2.f*TickGap)*.5f;
    LDBroadcastPaint::FillSlab(P,P.Layer+3,FBox2D(FVector2D(Left-8.f,HudStripPanelBottom-22.f),FVector2D(Left+3.f*TickW+2.f*TickGap+8.f,HudStripPanelBottom-6.f)),
        LDBroadcast::Ink.CopyWithNewOpacity(.6f));
    for(int32 Tick=0;Tick<3;++Tick)
    {
        const bool bLit=StripPaint.Combo==Tick+1;
        const FLinearColor TickInk=!bLit?LDBroadcast::White.CopyWithNewOpacity(.3f):Tick==2?LDBroadcast::Gold:LDBroadcast::White;
        const float X=Left+float(Tick)*(TickW+TickGap);
        // The step just landed knocks; the finisher harder.
        const float Knock=bLit&&OwnFx.ComboAt>=0.?LDHudFx::Settle(Now-OwnFx.ComboAt,Tick==2?2.4f:1.8f,.24):1.f;
        LDBroadcastPaint::FillSlab(P,P.Layer+4,LDHudFx::Scaled(FBox2D(FVector2D(X,HudStripPanelBottom-16.f),FVector2D(X+TickW,HudStripPanelBottom-16.f+TickH)),Knock),TickInk);
    }
}
void ULDHUD::PaintBarStatus(const LDUIPaint::FContext& P) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintBarStatus);
    // Rows from the bottom up (the first row sits on the band), icons from the left; each icon's absolute box is kept for hover.
    BarStatusHits.Reset();
    const float Scale=AppliedScale>0.f?AppliedScale:1.f;
    const float Height=float(P.Geometry.GetLocalSize().Y);
    const double Now=FPlatformTime::Seconds();
    // Icons no longer listed shrink away where they stood, under the ones that take their place.
    for(auto It=BarStatusMotion.CreateIterator();It;++It)
    {
        LDHudFx::FStatusTile& Tile=It.Value();
        if(BarStatusItems.ContainsByPredicate([&It](const LDHUD::FSelfIconView& Shown){return Shown.Key==It.Key();})){Tile.GoneAt=-1.;continue;}
        if(Tile.GoneAt<0.){Tile.GoneAt=Now;}
        const float Left=1.f-LDTween::Progress(Now-Tile.GoneAt,LDHudFx::StatusLeaveSeconds,LDTween::ECurve::EaseIn);
        if(Left<=0.f||!Tile.Box.bIsValid){It.RemoveCurrent();continue;}
        HudPaintStatusTile(P.WithOpacity(Left),P.Layer,LDHudFx::Scaled(Tile.Box.ShiftBy(FVector2D(0.,Height)),FMath::Max(.1f,Left)),Tile.Picture.Get(),Tile.Glyph,Tile.Rim,-1.f,1,FString(),Scale);
    }
    for(int32 Row=0;Row<BarStatusRows.Num();++Row)
    {
        const float Bottom=Height-float(Row)*(HudStatusSecH+HudStatusSide+4.f);
        // 连体婴: the partner's name stands at the end of the row that holds the tie's icon.
        FString TiedTo;
        for(int32 Column=0;Column<BarStatusRows[Row].Num();++Column)
        {
            const int32 Index=BarStatusRows[Row][Column];
            if(!BarStatusItems.IsValidIndex(Index)){continue;}
            const LDHUD::FSelfIconView& Icon=BarStatusItems[Index];
            if(Icon.StatusId==uint8(ELDDemoStatusId::Tethered)&&!Icon.SourceName.IsEmpty()){TiedTo=Icon.SourceName;}
            const float X=float(Column)*(HudStatusSide+HudStatusGap);
            const FBox2D Box(FVector2D(X,Bottom-HudStatusSide),FVector2D(X+HudStatusSide,Bottom));
            const FLinearColor Rim=Icon.Kind==LDHUD::ESelfIconKind::Control?LDBroadcast::White
                :Icon.bPositive?LDHUDStyle::StatusPositive:LDHUDStyle::StatusNegative;
            UTexture2D* Picture=BarStatusTextures.IsValidIndex(Index)?BarStatusTextures[Index].Get():nullptr;
            LDHudFx::FStatusTile* Tile=BarStatusMotion.Find(Icon.Key);
            if(!Tile){Tile=&BarStatusMotion.Add(Icon.Key);Tile->BornAt=Now;Tile->Stacks=Icon.Stacks;}
            if(Icon.Stacks>Tile->Stacks){Tile->KnockAt=Now;}
            Tile->Stacks=Icon.Stacks;Tile->Box=Box.ShiftBy(FVector2D(0.,-Height));Tile->Picture=Picture;Tile->Glyph=Icon.Glyph;Tile->Rim=Rim;
            const FString Seconds=BarStatusSecs.IsValidIndex(Index)?BarStatusSecs[Index]:FString();
            const double SecondsLeft=Icon.ExpiresAtMs>0&&BarStatusAsOfMs>0?double(Icon.ExpiresAtMs-BarStatusAsOfMs)/1000.-(Now-BarStatusAsOf):-1.;
            const float Size=LDHudFx::Arrive(Now-Tile->BornAt)*(Tile->KnockAt>=0.?LDHudFx::Settle(Now-Tile->KnockAt,1.35f,.24):1.f);
            HudPaintStatusTile(P.WithOpacity(LDHudFx::LastCall(SecondsLeft)),P.Layer,LDHudFx::Scaled(Box,FMath::Max(.1f,Size)),Picture,Icon.Glyph,Rim,
                BarStatusLeft.IsValidIndex(Index)?BarStatusLeft[Index]:-1.f,Icon.Stacks,Seconds,Scale);
            const FVector2D A=P.Geometry.LocalToAbsolute(Box.Min),B=P.Geometry.LocalToAbsolute(Box.Max);
            BarStatusHits.Emplace(FSlateRect(A.X,A.Y,B.X,B.Y),Index);
        }
        if(!TiedTo.IsEmpty())
        {
            const FVector2D At(float(BarStatusRows[Row].Num())*(HudStatusSide+HudStatusGap)+2.f,Bottom-HudStatusSide*.5f);
            const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(LDBroadcast::TypeBody-2.f,true,Scale);
            for(const FVector2D& Off:{FVector2D(-1.,0.),FVector2D(1.,0.),FVector2D(0.,-1.),FVector2D(0.,1.)})
            {LDBroadcastPaint::Text(P,P.Layer+4,TiedTo,Font,At+Off,LDHUDStyle::Rim,FVector2D(0.,.5));}
            LDBroadcastPaint::Text(P,P.Layer+5,TiedTo,Font,At,LDBroadcast::White,FVector2D(0.,.5));
        }
    }
}
void ULDHUD::PaintFeed(const LDUIPaint::FContext& P) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintFeed);
    // Each line is a lower third right-aligned in the corner: a kill as killer plate + name · cause · victim plate + name, any
    // other line as one slab; a line about the player leads with an orange block. Rows wipe in from the right and fade out
    // over their last half second (local real time; nothing here decides what is told).
    const UWorld* World=GetWorld();
    if(!World){return;}
    const double Now=World->GetRealTimeSeconds();
    const float Scale=AppliedScale>0.f?AppliedScale:1.f;
    const float RowH=HudFeedRowH*Scale;
    const float Width=float(P.Geometry.GetLocalSize().X);
    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(LDBroadcast::TypeBody-2.f,false,Scale);
    const bool bBoard=ScoreHold==LDHUD::EScoreboardHold::Board;
    const auto& Lines=bBoard?EventFeed.Lines():LiveAlerts;
    float NextTop=0.f;
    for(int32 Row=0;Row<Lines.Num();++Row)
    {
        const LDHUD::FEventLine& Line=Lines[Row];
        const double Age=Now-Line.At;
        const float Top=NextTop;
        if(!bBoard&&LDHUD::IsKillRow(Line))
        {
            // Who beat whom, in pictures only: the killer's plate, a wedge, the victim's plate dark and struck out.
            NextTop+=HudFeedKillH*Scale+HudFeedGap;
            const float KillIn=LDTween::Progress(Age,.18,LDTween::ECurve::EaseOut);
            const float KillOut=1.f-LDTween::Progress(Age-(LDHUD::LiveKillSeconds-.4),.4,LDTween::ECurve::EaseIn);
            const LDUIPaint::FContext K=P.WithOpacity(FMath::Clamp(KillOut,0.f,1.f)*KillIn);
            const double KillRight=Width-6.f+(1.f-KillIn)*60.f,High=HudFeedKillH*Scale,Wide=HudFeedKillW*Scale;
            const FBox2D Back(FVector2D(KillRight-Wide,Top),FVector2D(KillRight,Top+High));
            LDBroadcastPaint::FillSlab(K,K.Layer,Back,LDBroadcast::Ink.CopyWithNewOpacity(.88f));
            const double FaceH=34.*Scale,FaceW=44.*Scale,Inset=14.*Scale,KillMid=Back.GetCenter().Y;
            const FBox2D Killer(FVector2D(Back.Min.X+Inset,KillMid-FaceH*.5),FVector2D(Back.Min.X+Inset+FaceW,KillMid+FaceH*.5));
            const FBox2D Beaten(FVector2D(Back.Max.X-Inset-FaceW,KillMid-FaceH*.5),FVector2D(Back.Max.X-Inset,KillMid+FaceH*.5));
            LDBroadcastPaint::SeatPlate(K,K.Layer+1,Killer,Line.KillerSeat);
            const FVector2D Wedge=Back.GetCenter();
            K.Polygon(K.Layer+1,{Wedge+FVector2D(-6.,-9.)*Scale,Wedge+FVector2D(8.,0.)*Scale,Wedge+FVector2D(-6.,9.)*Scale},LDUIPaint::FFill::Solid(LDBroadcast::Orange));
            LDBroadcastPaint::SeatPlate(K,K.Layer+1,Beaten,Line.VictimSeat);
            LDBroadcastPaint::FillSlab(K,K.Layer+5,Beaten,LDBroadcast::Ink.CopyWithNewOpacity(.55f));
            LDBroadcastPaint::Rule(K,K.Layer+6,FVector2D(Beaten.Min.X-2.,Beaten.Max.Y+1.),FVector2D(Beaten.Max.X+2.,Beaten.Min.Y-1.),LDBroadcast::LiveRed,4.f);
            continue;
        }
        NextTop+=RowH+HudFeedGap;
        const float In=LDTween::Progress(Age,LDBroadcast::SlideIn,LDTween::ECurve::EaseOut);
        const float Out=1.f-LDTween::Progress(Age-(LDHUD::FEventFeed::LineSeconds-LDHUDStyle::FeedFadeSeconds),LDHUDStyle::FeedFadeSeconds,LDTween::ECurve::EaseIn);
        const LDUIPaint::FContext R=P.WithOpacity(FMath::Clamp(Out,0.f,1.f)*(.2f+.8f*In));
        const float Shift=(1.f-In)*60.f;
        const float Right=Width-6.f+Shift;
        const float Mid=Top+RowH*.5f;
        const float Pad=12.f*Scale,PlateW=RowH*.95f,PlateH=RowH-8.f*Scale;
        if(Line.bKill)
        {
            const bool bContender=Line.KillerSeat!=INDEX_NONE||Line.Cause==ELDKillCause::Contender;
            const FString Assists=Line.Assists>0?FString::Printf(TEXT(" +%d"),Line.Assists):FString();
            const FString KillerName=Line.KillerName+Assists;
            const FVector2D KillerSize=LDBroadcastPaint::Measure(KillerName,NameFont);
            const FVector2D VictimSize=LDBroadcastPaint::Measure(Line.VictimName,NameFont);
            const float CauseW=RowH*1.1f;
            const bool bKiller=!Line.KillerName.IsEmpty();
            const float KillerW=bKiller?(bContender?PlateW+6.f:0.f)+float(KillerSize.X)+Pad:0.f;
            const float VictimW=PlateW+6.f+float(VictimSize.X)+Pad;
            const FString ReactionName=LDTerms::ReactionTerm(Line.Reaction);
            const FVector2D ReactionSize=ReactionName.IsEmpty()?FVector2D::ZeroVector:LDBroadcastPaint::Measure(ReactionName,NameFont);
            const float ReactionW=ReactionName.IsEmpty()?0.f:float(ReactionSize.X)+Pad*.5f;
            // The row reads as a sentence, "A [cause] verb B".
            const FString Verb=LDTerms::KillVerb;
            const float VerbW=float(LDBroadcastPaint::Measure(Verb,NameFont).X)+Pad*.5f;
            const float Total=Pad+KillerW+CauseW+Pad*.5f+ReactionW+VerbW+VictimW;
            float X=Right-Total;
            LDBroadcastPaint::FillSlab(R,R.Layer,FBox2D(FVector2D(X,Top),FVector2D(Right,Top+RowH)),LDBroadcast::Ink.CopyWithNewOpacity(.88f));
            if(Line.bSelf){LDBroadcastPaint::FillSlab(R,R.Layer+1,FBox2D(FVector2D(X,Top),FVector2D(X+7.f,Top+RowH)),LDBroadcast::Orange);}
            X+=Pad;
            if(bKiller)
            {
                if(bContender)
                {
                    LDBroadcastPaint::SeatPlate(R,R.Layer+1,FBox2D(FVector2D(X,Mid-PlateH*.5f),FVector2D(X+PlateW,Mid+PlateH*.5f)),Line.KillerSeat);
                    X+=PlateW+6.f;
                }
                // A row about the player writes the own name in orange too (combat HUD review §4).
                const bool bOwnKiller=Line.bSelf&&!FeedSelfName.IsEmpty()&&Line.KillerName==FeedSelfName;
                LDBroadcastPaint::Text(R,R.Layer+2,KillerName,NameFont,FVector2D(X,Mid),bOwnKiller?LDBroadcast::Orange:LDBroadcast::White,FVector2D(0.,.5));
                X+=float(KillerSize.X)+Pad;
            }
            // The cause cell: a contender's kill in orange, a camp's or an unowned death in grey. It shows the killer's fatal
            // skill icon when the notice names one, otherwise a right-pointing wedge; a reaction's name follows in gold.
            const FBox2D Cause(FVector2D(X,Top+3.f),FVector2D(X+CauseW,Top+RowH-3.f));
            LDBroadcastPaint::FillSlab(R,R.Layer+1,Cause,bContender?LDBroadcast::Orange:LDBroadcast::Mute);
            UTexture2D* SourcePicture=Line.SourceIcon.IsEmpty()?nullptr:LDUIIcons::Find(Line.SourceIcon);
            if(SourcePicture)
            {
                const float Side=float(Cause.GetSize().Y)-6.f;
                const FVector2D Min=Cause.GetCenter()-FVector2D(Side*.5f,Side*.5f);
                const FBox2D Art(Min,Min+FVector2D(Side,Side));
                R.PicturePolygon(R.Layer+2,{Art.Min,FVector2D(Art.Max.X,Art.Min.Y),Art.Max,FVector2D(Art.Min.X,Art.Max.Y)},Art,SourcePicture);
            }
            else
            {
                const FVector2D C=Cause.GetCenter();const float A=float(Cause.GetSize().Y)*.26f;
                R.Polygon(R.Layer+2,{C+FVector2D(-A*.7f,-A),C+FVector2D(A*.9f,0.),C+FVector2D(-A*.7f,A)},LDUIPaint::FFill::Solid(bContender?LDBroadcast::Ink:LDBroadcast::White));
            }
            X+=CauseW+Pad*.5f;
            if(!ReactionName.IsEmpty())
            {
                LDBroadcastPaint::Text(R,R.Layer+2,ReactionName,NameFont,FVector2D(X,Mid),LDBroadcast::Gold,FVector2D(0.,.5));
                X+=ReactionW;
            }
            LDBroadcastPaint::Text(R,R.Layer+2,Verb,NameFont,FVector2D(X,Mid),LDBroadcast::White,FVector2D(0.,.5));
            X+=VerbW;
            const LDUIPaint::FContext Victim=R.WithOpacity(.85f);
            LDBroadcastPaint::SeatPlate(Victim,R.Layer+1,FBox2D(FVector2D(X,Mid-PlateH*.5f),FVector2D(X+PlateW,Mid+PlateH*.5f)),Line.VictimSeat);
            LDBroadcastPaint::Rule(R,R.Layer+4,FVector2D(X+3.f,Mid+PlateH*.5f-3.f),FVector2D(X+PlateW-3.f,Mid-PlateH*.5f+3.f),LDBroadcast::LiveRed,3.f);
            X+=PlateW+6.f;
            const bool bOwnVictim=Line.bSelf&&!FeedSelfName.IsEmpty()&&Line.VictimName==FeedSelfName;
            LDBroadcastPaint::Text(R,R.Layer+2,Line.VictimName,NameFont,FVector2D(X,Mid),bOwnVictim?LDBroadcast::Orange:LDBroadcast::Grey,FVector2D(0.,.5));
            continue;
        }
        if(Line.Emblem!=LDHUD::FEventLine::EEmblem::None)
        {
            // An emblem line: the actor's plate and name, then the event's glyphs (LDHUD::FEventLine::EEmblem).
            using EEmblem=LDHUD::FEventLine::EEmblem;
            const float Cell=RowH-10.f*Scale,CellGap=6.f*Scale,Pip=Cell*.5f;
            const auto Diamond=[&](FVector2D C,float Radius,const FLinearColor& Fill,bool bFilled)
            {
                R.Polygon(R.Layer+1,{C+FVector2D(0.,-Radius),C+FVector2D(Radius,0.),C+FVector2D(0.,Radius),C+FVector2D(-Radius,0.)},
                    LDUIPaint::FFill::Solid(bFilled?LDBroadcast::Ink:Fill.CopyWithNewOpacity(.4f)));
                const float I=Radius-(bFilled?3.f:2.f);
                R.Polygon(R.Layer+2,{C+FVector2D(0.,-I),C+FVector2D(I,0.),C+FVector2D(0.,I),C+FVector2D(-I,0.)},
                    LDUIPaint::FFill::Solid(bFilled?Fill:LDBroadcast::Ink));
            };
            const bool bPlate=Line.EmblemSeat!=INDEX_NONE;
            const FVector2D NameSize=LDBroadcastPaint::Measure(Line.EmblemName,NameFont);
            const int32 Pips=Line.Emblem==EEmblem::Delivered?FMath::Max(Line.EmblemWin,0):0;
            const float GlyphsW=(Line.Emblem==EEmblem::Minted?Cell+CellGap:0.f)+Cell+(Pips>0?CellGap+float(Pips)*(Pip+3.f)-3.f:0.f);
            const float Total=Pad+(bPlate?PlateW+6.f:0.f)+float(NameSize.X)+Pad+GlyphsW+Pad+(Line.bSelf?8.f:0.f);
            float X=Right-Total;
            LDBroadcastPaint::FillSlab(R,R.Layer,FBox2D(FVector2D(X,Top),FVector2D(Right,Top+RowH)),LDBroadcast::Ink.CopyWithNewOpacity(.88f));
            if(Line.bSelf){LDBroadcastPaint::FillSlab(R,R.Layer+1,FBox2D(FVector2D(X,Top),FVector2D(X+7.f,Top+RowH)),LDBroadcast::Orange);X+=8.f;}
            X+=Pad;
            if(bPlate)
            {
                LDBroadcastPaint::SeatPlate(R,R.Layer+1,FBox2D(FVector2D(X,Mid-PlateH*.5f),FVector2D(X+PlateW,Mid+PlateH*.5f)),Line.EmblemSeat);
                X+=PlateW+6.f;
            }
            const bool bOwnActor=Line.bSelf&&!FeedSelfName.IsEmpty()&&Line.EmblemName==FeedSelfName;
            LDBroadcastPaint::Text(R,R.Layer+2,Line.EmblemName,NameFont,FVector2D(X,Mid),bOwnActor?LDBroadcast::Orange:LDBroadcast::White,FVector2D(0.,.5));
            X+=float(NameSize.X)+Pad;
            const FLinearColor ActorInk=bPlate?LDBroadcast::SeatInk(uint8(Line.EmblemSeat)):LDBroadcast::White;
            if(Line.Emblem==EEmblem::Minted)
            {
                // The turf's spray tile in the sprayer's ink, then the emblem it minted.
                const FBox2D Tile(FVector2D(X,Mid-Cell*.5f),FVector2D(X+Cell,Mid+Cell*.5f));
                LDBroadcastPaint::FillSlab(R,R.Layer+1,Tile,ActorInk);
                LDBroadcastPaint::Text(R,R.Layer+2,FString(TEXT("喷")),LDBroadcastPaint::LabelFont(Cell*.7f,true),Tile.GetCenter(),
                    bPlate?LDBroadcast::SeatFigure(uint8(Line.EmblemSeat)):LDBroadcast::Ink,FVector2D(.5,.5));
                X+=Cell+CellGap;
            }
            const FVector2D Centre(X+Cell*.5f,Mid);
            Diamond(Centre,Cell*.5f,LDBroadcast::Gold,Line.Emblem!=EEmblem::Dropped);
            if(Line.Emblem==EEmblem::Dropped)
            {LDBroadcastPaint::Rule(R,R.Layer+3,Centre+FVector2D(-Cell*.4f,Cell*.4f),Centre+FVector2D(Cell*.4f,-Cell*.4f),LDBroadcast::LiveRed,3.f);}
            X+=Cell;
            if(Pips>0)
            {
                X+=CellGap;
                for(int32 Index=0;Index<Pips;++Index)
                {
                    Diamond(FVector2D(X+Pip*.5f,Mid),Pip*.5f+1.f,Line.bSelf?LDBroadcast::Orange:ActorInk,Index<Line.EmblemScore);
                    X+=Pip+3.f;
                }
            }
            continue;
        }
        // Any other line: one slab, shrunk to fit the corner rather than wrapped.
        const float SeatW=Line.DepartureSeat==INDEX_NONE?0.f:PlateW+6.f;
        FSlateFontInfo Font=NameFont;
        FVector2D TextSize=LDBroadcastPaint::Measure(Line.Text,Font);
        const float MaxText=Width-Pad*3.f-12.f-SeatW;
        if(TextSize.X>MaxText&&TextSize.X>0.)
        {
            Font.Size=FMath::Max(10.f,FMath::FloorToFloat(float(Font.Size)*MaxText/float(TextSize.X)));
            TextSize=LDBroadcastPaint::Measure(Line.Text,Font);
        }
        const float Left=Right-float(TextSize.X)-Pad*2.f-(Line.bSelf?8.f:0.f)-SeatW;
        LDBroadcastPaint::FillSlab(R,R.Layer,FBox2D(FVector2D(Left,Top),FVector2D(Right,Top+RowH)),LDBroadcast::Ink.CopyWithNewOpacity(.82f));
        if(Line.bSelf){LDBroadcastPaint::FillSlab(R,R.Layer+1,FBox2D(FVector2D(Left,Top),FVector2D(Left+7.f,Top+RowH)),LDBroadcast::Orange);}
        const float TextX=Left+Pad+(Line.bSelf?8.f:0.f);
        if(SeatW>0.f)
        {
            LDBroadcastPaint::SeatPlate(R,R.Layer+1,FBox2D(FVector2D(TextX,Mid-PlateH*.5f),FVector2D(TextX+PlateW,Mid+PlateH*.5f)),Line.DepartureSeat);
        }
        LDBroadcastPaint::Text(R,R.Layer+2,Line.Text,Font,FVector2D(TextX+SeatW,Mid),LDBroadcast::White,FVector2D(0.,.5));
    }
}
FBox2D ULDHUD::BoxOn(const LDUIPaint::FContext& P,const UWidget* Of) const
{
    if(!Of||!Of->IsVisible()){return FBox2D(ForceInit);}
    const FGeometry& At=Of->GetCachedGeometry();
    const FVector2D Extent(At.GetLocalSize());
    if(Extent.X<=1.||Extent.Y<=1.){return FBox2D(ForceInit);}
    return FBox2D(FVector2D(P.Geometry.AbsoluteToLocal(At.LocalToAbsolute(FVector2D::ZeroVector))),FVector2D(P.Geometry.AbsoluteToLocal(At.LocalToAbsolute(Extent))));
}
bool ULDHUD::OwnFeetOn(const LDUIPaint::FContext& P,const FVector2D& Size,FVector2D& Out) const
{
    const auto* Controller=Cast<ALDPlayerController>(GetOwningPlayer());
    const APawn* Own=Controller?Controller->GetPawn():nullptr;
    int32 ViewW=0,ViewH=0;if(Controller){Controller->GetViewportSize(ViewW,ViewH);}
    FVector2D Feet;
    if(!Own||ViewW<=0||ViewH<=0||!FLDWorldProjector(Controller).Project(Own->GetActorLocation(),Feet)){return false;}
    Out=Feet*Size/FVector2D(ViewW,ViewH);
    return true;
}
void ULDHUD::PlayEntrance(TArray<TPair<int32,FBox2D>> PlatesFrom)
{
    EntranceAt=FPlatformTime::Seconds();
    EntrancePlates=MoveTemp(PlatesFrom);
    // The blocks follow the bands' back edge across the screen: the score bug from the left, the minimap, the action bar from
    // below (40 px) and the right-hand corner last.
    const auto In=[](UWidget* Block,LDMotion::EFrom From,float Travel,double Delay)
    {
        if(!Block||!Block->IsVisible()){return;}
        LDMotion::FPresence How;How.From=From;How.Travel=Travel;How.In=.26;How.Delay=Delay;How.Shown=Block->GetVisibility();
        LDMotion::Enter(Block,How);
    };
    In(PhaseBanner,LDMotion::EFrom::Left,48.f,.04);
    In(MapColumn,LDMotion::EFrom::Left,60.f,.09);
    In(BandBlock,LDMotion::EFrom::Below,40.f,.18);
    In(MatchLinks,LDMotion::EFrom::Right,40.f,.38);
    In(EventFeedPanel,LDMotion::EFrom::Right,40.f,.42);
}
void ULDHUD::PaintBeats(const LDUIPaint::FContext& P,const FVector2D& Size,double Now) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintBeats);
    const auto* Controller=Cast<ALDPlayerController>(GetOwningPlayer());
    int32 ViewW=0,ViewH=0;if(Controller){Controller->GetViewportSize(ViewW,ViewH);}
    const auto Project=[Controller,ViewW,ViewH,&Size](const FVector& At,FVector2D& Out)
    {
        FVector2D Screen;
        if(!Controller||ViewW<=0||ViewH<=0||!FLDWorldProjector(Controller).Project(At,Screen)){return false;}
        Out=Screen*Size/FVector2D(ViewW,ViewH);
        return true;
    };
    const auto Diamond=[&P](int32 Layer,FVector2D C,double Half,const FLinearColor& Ink,double Spin)
    {
        TArray<FVector2D> Points;
        for(int32 Corner=0;Corner<4;++Corner)
        {
            const double Angle=Spin+double(Corner)*UE_DOUBLE_HALF_PI;
            Points.Add(C+FVector2D(FMath::Sin(Angle),-FMath::Cos(Angle))*Half);
        }
        P.Polygon(Layer,Points,LDUIPaint::FFill::Solid(Ink));
    };
    // 02: the own emblem taken: the screen's edges beat live red twice.
    if(EmblemWatch.bOwnLoss&&EmblemWatch.At>=0.&&Now-EmblemWatch.At<LDHudBeats::OwnLossSeconds)
    {LDFx::Vignette(P,P.Layer,Size,LDBroadcast::LiveRed.CopyWithNewOpacity(.5f*LDFx::Heartbeat(Now-EmblemWatch.At,LDHudBeats::OwnLossSeconds)));}
    // 03: a camp reward's motes rise from the camp and fly into the level bar's front with trails; the trough breathes while
    // they fly, each landing bursts small, the last one bursts and sweeps the bar.
    if(CampRewardAt>=0.&&CampRewardMotes>0&&Now-CampRewardAt<LDHudBeats::CampRewardSeconds(CampRewardMotes))
    {
        const double Age=Now-CampRewardAt;
        const FBox2D Bar=BoxOn(P,LevelBar);
        FVector2D From;
        if(Bar.bIsValid&&Project(CampRewardFromCm,From))
        {
            const FLinearColor Light=LDInk::LevelLight;
            const FVector2D To(LDBroadcastPaint::BarX(Bar,float(LevelRoll.Shown)),Bar.GetCenter().Y);
            bool bFlying=false;
            const auto Fly=[&](int32 Count,FVector2D Home,const FLinearColor& Ink,int32 Layer)
            {
                for(int32 Index=0;Index<Count;++Index)
                {
                    FVector2D At;
                    if(!LDHudBeats::MoteAt(Index,Count,Age,From,Home,At)){continue;}
                    bFlying=true;
                    FVector2D Was=At;
                    for(int32 Trail=1;Trail<=LDHudBeats::MoteTrail;++Trail)
                    {
                        FVector2D Back;
                        if(!LDHudBeats::MoteAt(Index,Count,Age-.016*Trail,From,Home,Back)){break;}
                        const float Fade=1.f-float(Trail)/float(LDHudBeats::MoteTrail+1);
                        P.Line(Layer,Was,Back,Ink.CopyWithNewOpacity(.55f*Fade),4.f*Fade);
                        Was=Back;
                    }
                    LDFx::Orb(P,Layer+1,At,Ink,4.6f);
                }
            };
            Fly(CampRewardMotes,To,Light,P.Layer+11);
            if(bFlying){P.Halo(P.Layer+9,LDUIPaint::EShape::Rounded,Bar,0.f,Light.CopyWithNewOpacity(.45f+.3f*(.5f+.5f*float(FMath::Sin(Now*18.)))),10.f);}
            for(int32 Index=0;Index<CampRewardMotes;++Index)
            {
                const double Landed=Age-LDHudBeats::MoteLandAt(Index);
                LDFx::Burst(P,P.Layer+10,LDUIPaint::Grow(Bar,1.f),Light,Landed,1.15f,.2,1.5f);
                LDFx::Cut(P,P.Layer+10,Bar,float(LevelRoll.Shown),Landed,.24);
            }
            const double Last=Age-LDHudBeats::MoteLandAt(CampRewardMotes-1);
            LDFx::Burst(P,P.Layer+10,LDUIPaint::Grow(Bar,1.f),Light,Last,1.25f,.28,3.f);
            LDFx::Sheen(P,P.Layer+10,LDUIPaint::Grow(Bar,3.f),Last,Light.CopyWithNewOpacity(.95f),.36,true);
            // Momentum paid in the same sample: orange motes into the momentum bar, which sweeps orange.
            if(const FBox2D Momentum=bCampRewardMomentum?BoxOn(P,MomentumBarSpot):FBox2D(ForceInit);Momentum.bIsValid)
            {
                Fly(LDHudBeats::MomentumMotes,FVector2D(LDBroadcastPaint::BarX(Momentum,StripPaint.Momentum),Momentum.GetCenter().Y),LDHUDStyle::Momentum,P.Layer+11);
                LDFx::Sheen(P,P.Layer+10,Momentum,Age-LDHudBeats::MoteLandAt(LDHudBeats::MomentumMotes-1),LDHUDStyle::Momentum.CopyWithNewOpacity(.95f),.36,true);
            }
        }
    }
    // 09: a stat point earned at the maximum level, in the points badge's orange and never as a level-up: two rings close in on
    // the feet with six lines, the level bar fills and turns orange, an inverse 「+1 属性点」 tag stands over the level column and
    // a spinning ◆ flies into the points badge.
    if(Overflow.At>=0.&&Now-Overflow.At<LDHudBeats::OverflowSeconds)
    {
        const double Age=Now-Overflow.At;
        FVector2D Feet;
        if(OwnFeetOn(P,Size,Feet))
        {
            for(int32 Ring=0;Ring<2;++Ring)
            {
                const double RingAge=Age-.09*Ring;
                if(RingAge<0.||RingAge>=LDHudBeats::OverflowRingSeconds){continue;}
                const float T=float(RingAge/LDHudBeats::OverflowRingSeconds);
                const float Radius=FMath::Lerp(Ring?120.f:160.f,Ring?18.f:30.f,LDTween::Ease(LDTween::ECurve::EaseIn,T));
                const float Alpha=(T<.15f?T/.15f:1.f)*(1.f-T*T)*.95f;
                P.Arc(P.Layer,Feet,Radius,1.f,(Ring?LDBroadcast::WarmGlow:LDBroadcast::Orange).CopyWithNewOpacity(Alpha),Ring?2.f:3.2f);
            }
            if(const double LineAge=Age-.04;LineAge>=0.&&LineAge<.42)
            {
                const float T=LDTween::Ease(LDTween::ECurve::EaseIn,float(LineAge/.42));
                for(int32 Line=0;Line<6;++Line)
                {
                    const double Angle=double(Line)/6.*UE_DOUBLE_TWO_PI+.3;
                    const FVector2D Way(FMath::Cos(Angle),FMath::Sin(Angle)*.8);
                    const double Near=FMath::Lerp(190.,20.,double(T)),Far=FMath::Lerp(190.,20.,double(FMath::Max(0.f,T-.18f)));
                    P.Line(P.Layer,Feet+Way*Far,Feet+Way*Near,LDBroadcast::Orange.CopyWithNewOpacity(.85f*(1.f-T*.6f)),2.5f);
                }
            }
        }
        if(const FBox2D Bar=BoxOn(P,LevelBar);Bar.bIsValid)
        {
            if(Age>=LDHudBeats::OverflowFull&&Age<LDHudBeats::OverflowLift)
            {
                LDBroadcastPaint::Block(P,P.Layer+9,Bar,LDBroadcast::Orange.CopyWithNewOpacity(.85f));
                LDFx::Sheen(P,P.Layer+10,LDUIPaint::Grow(Bar,2.f),Age-LDHudBeats::OverflowFull,LDInk::Light(.9f),.15,true);
            }
            LDFx::Burst(P,P.Layer+10,LDUIPaint::Grow(Bar,1.f),LDBroadcast::Orange,Age-LDHudBeats::OverflowFull,1.3f,.34,3.f);
            LDFx::Cut(P,P.Layer+10,Bar,LevelFraction,Age-LDHudBeats::OverflowLift-.12,.24);
            // The tag: ink with orange words where the level-up's white chip stands (inverse on purpose).
            if(const double TagAge=Age-LDHudBeats::OverflowFull;TagAge>=0.&&TagAge<LDHudBeats::OverflowTagSeconds)
            {
                const float Open=FMath::Min(TagAge<.2?LDTween::Ease(LDTween::ECurve::Back,float(TagAge/.2)):1.f,
                    1.f-LDTween::Progress(TagAge-(LDHudBeats::OverflowTagSeconds-.12),.12,LDTween::ECurve::EaseIn));
                const FBox2D Column=BoxOn(P,LevelColumn);
                if(Column.bIsValid&&Open>0.f)
                {
                    const FString Gain=FString::Printf(TEXT("+%lld 属性点"),Overflow.Points);
                    const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(LDBroadcast::TypeBody,true);
                    const double TagW=LDBroadcastPaint::Measure(Gain,Font).X+28.,Bottom=Column.Min.Y-6.,TagH=30.*double(Open);
                    const FBox2D Tag(FVector2D(Column.Min.X,Bottom-TagH),FVector2D(Column.Min.X+TagW,Bottom));
                    LDBroadcastPaint::FillSlab(P,P.Layer+11,Tag,LDBroadcast::Ink);
                    LDBroadcastPaint::Block(P,P.Layer+12,FBox2D(FVector2D(Tag.Min.X,Bottom-2.),FVector2D(Tag.Max.X-2.,Bottom)),LDBroadcast::Orange);
                    if(Open>.6f){LDBroadcastPaint::Text(P,P.Layer+12,Gain,Font,FVector2D(Tag.Min.X+14.,Tag.GetCenter().Y),LDBroadcast::Orange,FVector2D(0.,.5));}
                }
            }
            FBox2D Badge(ForceInit);
            if(const FBox2D Chip=Workshop?Workshop->ChipAbsoluteBounds():FBox2D(ForceInit);Chip.bIsValid){Badge=FBox2D(P.Geometry.AbsoluteToLocal(Chip.Min),P.Geometry.AbsoluteToLocal(Chip.Max));}
            if(Badge.bIsValid)
            {
                const FVector2D From(Bar.Max.X,Bar.Min.Y-2.),To=Badge.GetCenter();
                const double Fly=Age-LDHudBeats::OverflowLift;
                const auto At=[&](double Since){const float T=float(Since/LDHudBeats::OverflowFly);return LDFx::Flight(From,To,T*T,170.f,-40.f);};
                if(Fly>=0.&&Fly<LDHudBeats::OverflowFly)
                {
                    for(int32 Trail=7;Trail>=1;--Trail)
                    {
                        const double Was=Fly-.016*Trail;
                        if(Was>=0.){Diamond(P.Layer+12,At(Was),12.*(1.-Trail/9.),LDBroadcast::Orange.CopyWithNewOpacity(.5f*(1.f-Trail/8.f)),Was*9.);}
                    }
                    LDFx::Orb(P,P.Layer+13,At(Fly),LDBroadcast::Orange,7.f);
                    Diamond(P.Layer+13,At(Fly),16.,LDBroadcast::Orange,Fly*9.);
                }
                const double Land=Fly-LDHudBeats::OverflowFly;
                LDFx::Burst(P,P.Layer+12,Badge,LDBroadcast::Orange,Land,1.4f,.36,3.f);
                LDFx::Burst(P,P.Layer+12,Badge,LDBroadcast::White,Land-.06,1.2f,.3,2.f);
                LDFx::Sheen(P,P.Layer+12,Badge,Land-.04,LDInk::Light(.7f),.38,true);
                if(Land>=0.&&Land<.22){Diamond(P.Layer+13,To,FMath::Lerp(20.,10.,double(LDTween::Ease(LDTween::ECurve::EaseOut,float(Land/.22)))),LDBroadcast::OverflowPale.CopyWithNewOpacity(.9f*(1.f-float(Land/.22))),0.);}
            }
        }
    }
    // 05: the reveal: the winner's gold frame draws round, its corner brackets lock in and it bursts twice, its bar filling gold;
    // a bright cut runs across each other card before it falls.
    if(bDailyRevealing&&DailyVoteCards.IsValidIndex(DailyRevealWinner))
    {
        const double Age=Now-DailyRevealAt;
        for(int32 Index=0;Index<DailyVoteCards.Num();++Index)
        {
            const FBox2D Card=BoxOn(P,DailyVoteCards[Index]);
            if(!Card.bIsValid){continue;}
            if(Index!=DailyRevealWinner)
            {
                if(Age<LDHudBeats::LoserCutSeconds)
                {
                    const double Mid=Card.GetCenter().Y,Reach=Card.Min.X+Card.GetSize().X*Age/LDHudBeats::LoserCutSeconds;
                    P.Line(P.Layer+12,FVector2D(Card.Min.X,Mid),FVector2D(Reach,Mid),LDBroadcast::White,3.f);
                }
                continue;
            }
            const float Fade=1.f-LDTween::Progress(Age-(LDHudBeats::RevealSeconds-.25),.25,LDTween::ECurve::EaseIn);
            const LDUIPaint::FContext Lit=P.WithOpacity(Fade);
            LDFx::FrameProgress(Lit,P.Layer+12,Card,LDTween::Progress(Age,.2,LDTween::ECurve::EaseOut),LDBroadcast::Gold,3.f);
            LDFx::Brackets(Lit,P.Layer+12,Card,LDHudBeats::BracketGap(Age),LDBroadcast::Gold,16.f,3.f);
            LDFx::Burst(P,P.Layer+12,Card,LDBroadcast::Gold,Age,1.4f,.42,4.f);
            LDFx::Burst(P,P.Layer+12,Card,LDBroadcast::Gold,Age-.12,1.25f,.4,3.f);
            if(Age<.12){LDBroadcastPaint::Block(P,P.Layer+13,Card,LDBroadcast::White.CopyWithNewOpacity(.45f*(1.f-float(Age/.12))));}
            LDFx::Sheen(P,P.Layer+13,Card,Age-.1,LDBroadcast::Gold.CopyWithNewOpacity(.85f),.4);
            const double Fill=double(LDTween::Progress(Age,.3,LDTween::ECurve::EaseOut));
            LDBroadcastPaint::Block(Lit,P.Layer+13,FBox2D(FVector2D(Card.Min.X,Card.Max.Y-4.),FVector2D(FMath::Lerp(Card.Min.X,Card.Max.X,Fill),Card.Max.Y)),LDBroadcast::Gold);
        }
    }
    // 06: after the bumper each of its seat plates flies on an arc into its place on the score bug's strip (the strip shows it
    // when it lands), and a sweep crosses the top bar once the blocks are in.
    if(EntranceAt>=0.&&Now-EntranceAt<1.2)
    {
        const double Age=Now-EntranceAt;
        // The strip stands only in the final field (PO 2026-12-19): any other reveal skips the flight and keeps the rest.
        const FBox2D Strip=ScorePlateSpot&&ScorePlateSpot->IsVisible()?BoxOn(P,ScorePlateSpot):FBox2D(ForceInit);
        if(Strip.bIsValid)
        {
            const int32 Count=FMath::Max(1,ShownPlates.Num());
            const double W=FMath::Min(double(HudBugPlateW),(Strip.GetSize().X-(Count-1)*HudBugPlateGap)/Count);
            for(const TPair<int32,FBox2D>& Flying:EntrancePlates)
            {
                const int32 Index=ShownPlates.IndexOfByPredicate([&Flying](const LDHUD::FSeatPlateView& Plate){return Plate.Seat==Flying.Key;});
                if(Index==INDEX_NONE){continue;}
                const double Own=Age-.04*double(Index);
                if(Own>=.52){continue;}
                const FBox2D From(P.Geometry.AbsoluteToLocal(Flying.Value.Min),P.Geometry.AbsoluteToLocal(Flying.Value.Max));
                const double X=Strip.Min.X+double(Index)*(W+HudBugPlateGap);
                const FBox2D To(FVector2D(X,Strip.Min.Y),FVector2D(X+W,Strip.Min.Y+HudBugPlateFace));
                const float T=Own<0.?0.f:LDTween::Ease(LDTween::ECurve::EaseOut,float(Own/.52));
                const FVector2D Centre=FMath::Lerp(From.GetCenter(),To.GetCenter(),double(T))-FVector2D(0.,(180.+30.*Index)*.35*FMath::Sin(UE_DOUBLE_PI*T));
                const FVector2D Half=FMath::Lerp(From.GetExtent(),To.GetExtent(),double(T));
                LDBroadcastPaint::SeatPlate(P,P.Layer+12,FBox2D(Centre-Half,Centre+Half),Flying.Key);
            }
        }
        if(const FBox2D Top=BoxOn(P,PhaseBanner);Top.bIsValid){LDFx::Sheen(P,P.Layer+12,Top,Age-.43,LDInk::Light(.6f),.42,true);}
    }
}
bool ULDHUD::ReducedFx() const
{
    const auto* Controller=Cast<ALDPlayerController>(GetOwningPlayer());
    return Controller&&Controller->Controls&&Controller->Controls->bReduceCombatEffects;
}
void ULDHUD::PaintChargeLip(const LDUIPaint::FContext& P,int32 Index,const FBox2D& Capsule,double UiNow) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintChargeLip);
    if(!ActionSlots.IsValidIndex(Index)){return;}
    const FLDHUDActionSlot& Entry=ActionSlots[Index];
    if(Entry.LipCharges<=1){return;}
    const auto* Controller=Cast<ALDPlayerController>(GetOwningPlayer());
    int64 NowMs=0;
    if(!Controller||!Controller->ReadDemoAuthorityTimeMs(NowMs)){return;}
    const FBox2D Box(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));
    const FBox2D Face=LDUIPaint::Grow(Box,-LDBroadcast::RuleWidth);
    const bool bReduced=ReducedFx();
    const LDHudBeats::FChargeWatch& Watch=Entry.ChargeWatch;
    // The face's answers: a spend presses it white for a moment; a charge back sweeps it cyan and sends a cyan frame out.
    if(const double Spent=Watch.SpentAt>=0.?UiNow-Watch.SpentAt:-1.;!bReduced&&Spent>=0.&&Spent<LDHudBeats::SpendPressSeconds)
    {LDBroadcastPaint::Block(P,P.Layer+1,Face,LDBroadcast::White.CopyWithNewOpacity(.28f*(1.f-float(Spent/LDHudBeats::SpendPressSeconds))));}
    if(Watch.BackAt>=0.)
    {
        const double Returned=UiNow-Watch.BackAt;
        LDFx::Sheen(P,P.Layer+1,Face,Returned-LDHudBeats::BackFaceSheenAt,LDInk::QuickWit.CopyWithNewOpacity(.55f),LDHudBeats::BackFaceSheenSeconds);
        LDFx::Burst(P,P.Layer,Box,LDInk::QuickWit,Returned-LDHudBeats::BackFrameAt,LDHudBeats::BackFrameScale,.36,2.5f);
    }
    // The lip stands in the band above the face where D's cancel capsule shows; the capsule wins while it stands.
    const double CapsuleAge=Index==3&&DashCancel.At>=0.?FPlatformTime::Seconds()-DashCancel.At:-1.;
    if(!LDHudBeats::ChargeLipShown(Entry.LipCharges,CapsuleAge,LDHudNext::CancelWordSeconds)){return;}
    const FBox2D Lip(FVector2D(Box.Min.X,Capsule.Min.Y),FVector2D(Box.Max.X,Capsule.Max.Y));
    LDHudBeats::PaintChargeLip(P,P.Layer+2,Lip,LDHudBeats::ChargeStateOf(Entry.LipReadyAtMs,NowMs,Entry.LipCharges,Entry.LipChargeMs),
        Entry.LipCharges,Watch,UiNow,bReduced);
}
double ULDHUD::AssistPaidAge() const
{
    // Not known yet: the latest it can still come (its notice's wait never outlasts AssistPayWaitSeconds from the plate).
    const LDHudBeats::FAssistWatch::FPay* Pay=AssistMomentPay();
    return Pay&&Pay->IsPaid()&&AssistMomentAt>=0.?Pay->PaidAt-AssistMomentAt:LDHudBeats::AssistPayWaitSeconds;
}
void ULDHUD::PaintAssistMoment(const LDUIPaint::FContext& P,const FVector2D& Size,double Age) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintAssistMoment);
    if(Age<0.){return;}
    const LDHudBeats::FAssistWatch::FPay* Pay=AssistMomentPay();
    const bool bPaid=Pay&&Pay->IsPaid();
    const double PaidAge=AssistPaidAge();
    const bool bReduced=ReducedFx();
    // A bounty assist reads gold: the trending victim's bounty share really arrived with it.
    const bool bBounty=bPaid&&LDHudBeats::IsBountyAssist(*Pay,AssistPlainPoints);
    const FLinearColor Word=bBounty?LDBroadcast::Gold:LDBroadcast::Linen;
    const float W=LDHudBeats::AssistPlateW,H=LDHudBeats::AssistPlateH;
    const FVector2D TopLeft(FMath::RoundToDouble(Size.X*.5-double(W)*.5),FMath::RoundToDouble(Size.Y*.185+7.));
    const double LipTop=TopLeft.Y+H,LineTop=LipTop+28.,LineBottom=LineTop+32.;
    const FVector2D XPFrom(TopLeft.X+W*.5-34.,(LineTop+LineBottom)*.5),PointsFrom(TopLeft.X+W*.5+40.,(LineTop+LineBottom)*.5);
    if(Age<LDHudBeats::AssistSeconds)
    {
        const float In=LDTween::Progress(Age,LDHudBeats::AssistOpenSeconds,LDTween::ECurve::EaseOut);
        const float Closed=LDTween::Progress(Age-(LDHudBeats::AssistSeconds-LDHudBeats::AssistExitSeconds),LDHudBeats::AssistExitSeconds,LDTween::ECurve::EaseIn);
        const double Open=double(W)*double(In);
        const FBox2D Plate(TopLeft,TopLeft+FVector2D(W,H));
        // The exit: a cut travelling from the left takes everything behind it.
        LDHudBeats::FClip Clip(P,FBox2D(FVector2D(TopLeft.X-20.+double(W)*1.2*double(Closed),0.),Size));
        LDFx::Burst(P,P.Layer+1,Plate,Word,Age-LDHudBeats::AssistBurstAt,1.12f,LDHudBeats::AssistBurstSeconds,3.f);
        {
            // A hairline only as wide as the plate: the quiet echo of the K.O.'s line across the frame.
            const float Run=LDTween::Progress(Age,LDHudBeats::AssistRuleRun,LDTween::ECurve::EaseOut);
            const float Gone=LDTween::Progress(Age-LDHudBeats::AssistRuleGoneAt,LDHudBeats::AssistRuleGone,LDTween::ECurve::EaseIn);
            const double RuleY=TopLeft.Y+H*.5;
            if(Gone<1.f&&Run>0.f)
            {
                LDBroadcastPaint::Block(P,P.Layer+1,FBox2D(FVector2D(TopLeft.X-30.,RuleY-1.5),FVector2D(TopLeft.X-30.+(double(W)+60.)*double(Run),RuleY+1.5)),
                    Word.CopyWithNewOpacity(.9f*(1.f-Gone)));
            }
        }
        LDBroadcastPaint::FillSlab(P,P.Layer+1,FBox2D(TopLeft,TopLeft+FVector2D(Open,H)),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        LDBroadcastPaint::FillSlab(P,P.Layer+2,FBox2D(TopLeft,TopLeft+FVector2D(FMath::Min(Open,double(LDHudBeats::AssistWordW)),H)),Word);
        // The wipe's front is a white cut.
        if(Age<LDHudBeats::AssistOpenSeconds){LDFx::Cut(P,P.Layer+3,Plate,In,0.,.1);}
        if(In>.7f)
        {
            const FVector2D WordAt(TopLeft.X+LDHudBeats::AssistWordW*.5,TopLeft.Y+H*.5+1.);
            LDBroadcastPaint::Text(P,P.Layer+3,LDTerms::Assist,LDBroadcastPaint::LabelFont(26.f,true),WordAt,LDBroadcast::Ink,FVector2D(.5,.5));
            LDFx::Sheen(P,P.Layer+4,FBox2D(TopLeft,TopLeft+FVector2D(LDHudBeats::AssistWordW,H)),Age-LDHudBeats::AssistSheenAt,
                LDBroadcast::White.CopyWithNewOpacity(.8f),LDHudBeats::AssistSheenSeconds);
            const FVector2D SeatAt(TopLeft.X+LDHudBeats::AssistWordW+LDHudBeats::AssistPad,TopLeft.Y+(H-LDHudBeats::AssistSeatH)*.5);
            const FBox2D Victim(SeatAt,SeatAt+FVector2D(LDHudBeats::AssistSeatW,LDHudBeats::AssistSeatH));
            LDBroadcastPaint::SeatPlate(P,P.Layer+3,Victim,AssistMomentVictimSeat);
            LDBroadcastPaint::Block(P,P.Layer+4,FBox2D(FVector2D(Victim.Min.X,Victim.Max.Y+2.),FVector2D(Victim.Max.X,Victim.Max.Y+5.)),LDBroadcast::LiveRed);
            if(const float Beaten=LDTween::Progress(Age-LDHudBeats::AssistStrikeAt,LDHudBeats::AssistStrikeSeconds,LDTween::ECurve::EaseOut);Beaten>0.f)
            {
                LDBroadcastPaint::FillSlab(P,P.Layer+5,Victim,LDBroadcast::Ink.CopyWithNewOpacity(.62f*Beaten));
                const FVector2D Foot(Victim.Min.X-5.,Victim.Max.Y+2.),Head(Victim.Max.X+5.,Victim.Min.Y-2.);
                P.Line(P.Layer+6,Foot,FMath::Lerp(Foot,Head,double(Beaten)),LDBroadcast::LiveRed,4.f);
                if(!bReduced){LDHudBeats::Splinters(P,P.Layer+6,Head,LDBroadcast::LiveRed,Age-LDHudBeats::AssistShardsAt,LDHudBeats::AssistShardSeconds,6,20.f,3);}
            }
            {
                // The victim's name on an ink lip under the plate, shortened to its room.
                LDBroadcastPaint::FillSlab(P,P.Layer+1,FBox2D(FVector2D(TopLeft.X+LDHudBeats::AssistWordW,LipTop),FVector2D(TopLeft.X+Open,LipTop+24.)),
                    LDBroadcast::Ink.CopyWithNewOpacity(.92f));
                const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(15.f,true);
                const double Room=double(W-LDHudBeats::AssistWordW)-8.;
                FString Name=AssistMomentVictimName;
                if(LDBroadcastPaint::Measure(Name,NameFont).X>Room)
                {
                    while(!Name.IsEmpty()&&LDBroadcastPaint::Measure(Name+TEXT("…"),NameFont).X>Room){Name.LeftChopInline(1);}
                    Name+=TEXT("…");
                }
                LDBroadcastPaint::Text(P,P.Layer+3,Name,NameFont,FVector2D(Victim.GetCenter().X,LipTop+12.),LDBroadcast::White,FVector2D(.5,.5));
            }
            if(const float PayIn=LDTween::Progress(Age-LDHudBeats::AssistPayAt,LDHudBeats::AssistPayIn,LDTween::ECurve::EaseOut);PayIn>0.f)
            {
                // What it paid: the real rises only. Until they are seen the line says "+ 流量" like the K.O.'s; then the figures
                // roll up from 0, turn from white to gold and settle.
                struct FPart{FString Figure,Final;const TCHAR* Words;};
                TArray<FPart,TInlineAllocator<2>> Parts;
                if(!bPaid){Parts.Add({TEXT("+"),TEXT("+"),LDTerms::Experience});}
                else
                {
                    if(Pay->XP>0){Parts.Add({FString::Printf(TEXT("+%lld"),LDHudBeats::AssistRolled(Pay->XP,Age,PaidAge,false)),FString::Printf(TEXT("+%lld"),Pay->XP),LDTerms::Experience});}
                    if(Pay->Points>0){Parts.Add({FString::Printf(TEXT("+%lld"),LDHudBeats::AssistRolled(Pay->Points,Age,PaidAge,true)),FString::Printf(TEXT("+%lld"),Pay->Points),LDTerms::KillPayPoints});}
                }
                const FSlateFontInfo FigureFont=LDBroadcastPaint::FigureFont(22.f),WordFont=LDBroadcastPaint::LabelFont(17.f,true);
                double Wide=double(FMath::Max(0,Parts.Num()-1))*18.;
                for(const FPart& Part:Parts){Wide+=LDBroadcastPaint::Measure(Part.Final,FigureFont).X+6.+LDBroadcastPaint::Measure(Part.Words,WordFont).X;}
                const LDUIPaint::FContext Paid=P.WithOpacity(PayIn);
                const double Room=FMath::Max(double(W),Wide+32.),Centre=TopLeft.X+W*.5,LineY=(LineTop+LineBottom)*.5+1.;
                LDBroadcastPaint::FillSlab(Paid,P.Layer+1,FBox2D(FVector2D(Centre-Room*.5,LineTop),FVector2D(Centre+Room*.5,LineBottom)),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
                const double RollFrom=LDHudBeats::AssistRollStart(PaidAge);
                const FLinearColor FigureInk=!bPaid?LDBroadcast::Gold:FMath::Lerp(LDBroadcast::White,LDBroadcast::Gold,
                    LDTween::Progress(Age-RollFrom-LDHudBeats::AssistGoldAfter,LDHudBeats::AssistGoldSeconds,LDTween::ECurve::EaseOut));
                const float Knock=bPaid?LDHudFx::Settle(Age-RollFrom-LDHudBeats::AssistRollSeconds,LDHudBeats::AssistSettleFrom,LDHudBeats::AssistSettleSeconds):1.f;
                double PartX=Centre-Wide*.5;
                for(const FPart& Part:Parts)
                {
                    LDHudBeats::ScaledText(Paid,P.Layer+3,Part.Figure,FigureFont,FVector2D(PartX,LineY),FigureInk,FVector2D(0.,.5),Knock);
                    PartX+=LDBroadcastPaint::Measure(Part.Final,FigureFont).X+6.;
                    LDBroadcastPaint::Text(Paid,P.Layer+3,Part.Words,WordFont,FVector2D(PartX,LineY),LDBroadcast::White,FVector2D(0.,.5));
                    PartX+=LDBroadcastPaint::Measure(Part.Words,WordFont).X+18.;
                }
            }
        }
    }
    // The motes carry the real pay home: lilac ones with trails into the level bar (each landing cut, the last one sweeping the
    // bar lilac), orange ones into the points chip (each landing bursts white, the last sweeps it). A pay seen before its
    // notice has already flown the usual way.
    if(!bPaid||Pay->bEarly){return;}
    const auto Mote=[&P,bReduced](const TFunctionRef<bool(double,FVector2D&)>& At,double Since,const FLinearColor& Ink,float Radius,int32 Layer)
    {
        FVector2D Head;
        if(!At(Since,Head)){return;}
        if(!bReduced)
        {
            FVector2D Was=Head;
            for(int32 Trail=1;Trail<=LDHudBeats::AssistMoteTrail;++Trail)
            {
                FVector2D Back;
                if(!At(Since-.016*Trail,Back)){break;}
                P.Line(Layer,Was,Back,Ink.CopyWithNewOpacity(.5f*(1.f-float(Trail)/7.f)),Radius*.9f*(1.f-float(Trail)/8.f));
                Was=Back;
            }
        }
        for(int32 Ghost=3;Ghost>=1;--Ghost)
        {
            FVector2D Behind;
            if(At(Since-.016*Ghost,Behind)){LDFx::Orb(P,Layer+1,Behind,Ink.CopyWithNewOpacity(.5f*(1.f-float(Ghost)/4.f)),Radius*(1.f-float(Ghost)/5.f));}
        }
        LDFx::Orb(P,Layer+2,Head,Ink,Radius);
    };
    if(const FBox2D Bar=Pay->XP>0?BoxOn(P,LevelBar):FBox2D(ForceInit);Bar.bIsValid)
    {
        const float From=Pay->BarFrom>=0.f?Pay->BarFrom:float(LevelRoll.Shown);
        const float To=Pay->bLevelUp?1.f:FMath::Max(From,LevelFraction);
        const FLinearColor Light=LDInk::LevelLight;
        for(int32 Index=0;Index<LDHudBeats::AssistXPMotes;++Index)
        {
            const float Share=FMath::Lerp(From,To,float(Index+1)/float(LDHudBeats::AssistXPMotes));
            const FVector2D Home(LDBroadcastPaint::BarX(Bar,Share),Bar.GetCenter().Y);
            const float Side=(Index%2?1.f:-1.f)*(70.f+24.f*float(Index));
            const double Leave=LDHudBeats::AssistXPMoteLeave(Index,PaidAge);
            const auto At=[&XPFrom,&Home,Side](double Since,FVector2D& Out)
            {
                if(Since<0.||Since>=LDHudBeats::AssistXPMoteFly){return false;}
                const float T=float(Since/LDHudBeats::AssistXPMoteFly);
                Out=LDFx::Flight(XPFrom,Home,T*T,60.f,Side);
                return true;
            };
            Mote(At,Age-Leave,Light,5.5f,P.Layer+11);
            LDFx::Cut(P,P.Layer+10,Bar,Share,Age-Leave-LDHudBeats::AssistXPMoteFly,.24);
        }
        const double Last=Age-LDHudBeats::AssistXPMoteLeave(LDHudBeats::AssistXPMotes-1,PaidAge)-LDHudBeats::AssistXPMoteFly;
        LDFx::Burst(P,P.Layer+10,LDUIPaint::Grow(Bar,1.f),Light,Last,1.25f,.28,3.f);
        LDFx::Sheen(P,P.Layer+10,LDUIPaint::Grow(Bar,3.f),Last,Light.CopyWithNewOpacity(.95f),.36,true);
    }
    const int32 PointMotes=LDHudBeats::AssistPointMotes(Pay->Points);
    FBox2D Badge(ForceInit);
    if(const FBox2D Chip=PointMotes>0&&Workshop&&!Workshop->IsOpen()?Workshop->ChipAbsoluteBounds():FBox2D(ForceInit);Chip.bIsValid)
    {Badge=FBox2D(P.Geometry.AbsoluteToLocal(Chip.Min),P.Geometry.AbsoluteToLocal(Chip.Max));}
    if(Badge.bIsValid)
    {
        const FVector2D Home=Badge.GetCenter();
        for(int32 Index=0;Index<PointMotes;++Index)
        {
            const float Side=-40.f-20.f*float(Index);
            const double Leave=LDHudBeats::AssistPointMoteLeave(Index,PaidAge);
            const auto At=[&PointsFrom,&Home,Side](double Since,FVector2D& Out)
            {
                if(Since<0.||Since>=LDHudBeats::AssistPointMoteFly){return false;}
                Out=LDFx::Flight(PointsFrom,Home,LDTween::Ease(LDTween::ECurve::EaseIn,float(Since/LDHudBeats::AssistPointMoteFly)),90.f,Side);
                return true;
            };
            Mote(At,Age-Leave,LDBroadcast::Orange,5.f,P.Layer+11);
            LDFx::Burst(P,P.Layer+12,Badge,LDBroadcast::White,Age-Leave-LDHudBeats::AssistPointMoteFly,1.15f,.3,2.f);
        }
        const double Last=Age-LDHudBeats::AssistPointMoteLeave(PointMotes-1,PaidAge)-LDHudBeats::AssistPointMoteFly;
        LDFx::Sheen(P,P.Layer+12,Badge,Last,LDBroadcast::White.CopyWithNewOpacity(.6f),.36,true);
    }
}
void ULDHUD::PaintMoments(const LDUIPaint::FContext& P) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintMoments);
    const double Now=FPlatformTime::Seconds();
    const FVector2D Size(P.Geometry.GetLocalSize());
    const bool bShown=Band&&Band->IsVisible();
    // The in-match menu card holds the top centre: the kill plate and the final's guidance strip wait under it.
    const bool bCentre=bShown&&!bMenuCardCover;
    // Own kill: one compact plate under the score strip (orange K.O. block, own plate beating the victim's, red-barred).
    // It wipes in from the left in 200 ms, holds and wipes out; nothing else is drawn, so the fight stays in full view.
    // A DEV freeze holds only the newest moment at its fixed age.
    // Low own health: the four screen edges shade in the strip's low ink and breathe, never over the middle of the fight.
    // A heart's double beat rather than an even breath, so it reads as the body and not as a lamp.
    if(bShown&&bOwnLowHealth)
    {LDFx::Vignette(P,P.Layer,Size,OwnLowHealthInk.CopyWithNewOpacity(.34f+.34f*LDFx::Heartbeat(Now)));}
    // The blows of visible attackers: a red arc round the own body on the side each came from.
    if(bShown)
    {
        const auto* Controller=Cast<ALDPlayerController>(GetOwningPlayer());
        const ALDWorldViewRelay* Relay=Controller?Controller->LocalView():nullptr;
        const ALDCharacter* Own=Controller?Cast<ALDCharacter>(Controller->GetPawn()):nullptr;
        const bool bAny=Relay&&Relay->ReadIncomingBlows().ContainsByPredicate([Now](const auto& Blow){return Now-Blow.AtSeconds<LDHudFx::HitArcSeconds;});
        int32 ViewW=0,ViewH=0;if(Controller&&bAny){Controller->GetViewportSize(ViewW,ViewH);}
        if(bAny&&Own&&ViewW>0&&ViewH>0)
        {
            const FLDWorldProjector Projector(Controller);
            const FVector Body=Own->PresentedLocation();
            const FVector2D Fit=Size/FVector2D(ViewW,ViewH);
            FVector2D Centre,Toward;
            if(Projector.Project(Body,Centre))
            {
                for(const auto& Blow:Relay->ReadIncomingBlows())
                {
                    // A step from the body rather than the striker's own place, which may stand behind the camera.
                    const FVector Way=(Blow.FromCm-Body).GetSafeNormal2D();
                    if(Way.IsNearlyZero()||!Projector.Project(Body+Way*100.,Toward)){continue;}
                    LDHudFx::PaintHitArc(P,P.Layer+1,Centre*Fit,LDHudFx::BearingOf(Centre*Fit,Toward*Fit),Now-Blow.AtSeconds);
                }
            }
        }
    }
    // Back on the feet: one ring leaves the own body as the band slides back in.
    if(bShown&&OwnFx.RespawnAt>=0.&&Now-OwnFx.RespawnAt<.6)
    {
        const auto* Controller=Cast<ALDPlayerController>(GetOwningPlayer());
        const APawn* Own=Controller?Controller->GetPawn():nullptr;
        int32 ViewW=0,ViewH=0;if(Controller){Controller->GetViewportSize(ViewW,ViewH);}
        FVector2D Feet;
        if(Own&&ViewW>0&&ViewH>0&&FLDWorldProjector(Controller).Project(Own->GetActorLocation(),Feet))
        {
            const float T=LDTween::Progress(Now-OwnFx.RespawnAt,.6,LDTween::ECurve::EaseOut);
            const FVector2D At=Feet*Size/FVector2D(ViewW,ViewH);
            P.Arc(P.Layer,At,FMath::Lerp(36.f,float(Size.Y)*.62f,T),1.f,LDBroadcast::White.CopyWithNewOpacity(.85f*(1.f-T)),FMath::Lerp(9.f,3.f,T));
            P.Arc(P.Layer,At,FMath::Lerp(20.f,float(Size.Y)*.44f,T),1.f,LDHUDStyle::OwnHealthFill(false,false).CopyWithNewOpacity(.6f*(1.f-T)),5.f);
            // 10 (bold): a warm light rises and falls under the feet and the selection ring sends one round burst out.
            const double Back=Now-OwnFx.RespawnAt;
            if(Back<LDHudBeats::RespawnGlowSeconds)
            {
                const float Glow=float(FMath::Sin(UE_DOUBLE_PI*Back/LDHudBeats::RespawnGlowSeconds));
                P.Halo(P.Layer,LDUIPaint::EShape::Rounded,FBox2D(At-FVector2D(34.,12.),At+FVector2D(34.,12.)),12.f,LDBroadcast::WarmGlow.CopyWithNewOpacity(.7f*Glow),26.f);
            }
            LDFx::Burst(P,P.Layer,FBox2D(At-FVector2D(46.,18.),At+FVector2D(46.,18.)),LDBroadcast::White,Back-.05,1.8f,.5,3.f,true);
        }
    }
    if(bShown){PaintNext(P,Size,Now);PaintBeats(P,Size,Now);}
    const double Newest=FMath::Max(FMath::Max3(KillMomentAt,LevelFlipAt,StageWipeAt),AssistMomentAt);
    const auto AgeOf=[this,Now,Newest](double At){return MomentFreezeAge>=0.f&&At>=0.&&At==Newest?double(MomentFreezeAge):Now-At;};
    const double KillAge=AgeOf(KillMomentAt);
    if(bCentre&&KillMomentAt>=0.&&KillAge>=0.&&KillAge<KillMomentSeconds)
    {
        const float In=LDTween::Progress(KillAge,LDBroadcast::SlideIn,LDTween::ECurve::EaseOut);
        const float Out=1.f-LDTween::Progress(KillAge-(KillMomentSeconds-.15),.15,LDTween::ECurve::EaseIn);
        const float Shown=FMath::Min(In,Out);
        const float PlateH=44.f,PlateW=54.f,WordW=132.f,H=60.f;
        const float W=WordW+PlateW*2.f+96.f;
        const FVector2D TopLeft(Size.X*.5-W*.5,Size.Y*.185);
        // The wipe: the plate's right edge travels, the content is clipped by what is open.
        const float Open=W*Shown;
        const LDUIPaint::FContext Fade=P.WithOpacity(Shown);
        {
            // One orange line runs across the whole frame through the plate.
            const float Run=LDTween::Progress(KillAge,.26,LDTween::ECurve::EaseOut),Gone=LDTween::Progress(KillAge-.24,.2,LDTween::ECurve::EaseIn);
            if(Gone<1.f)
            {
                const double LineY=TopLeft.Y+H*.5;
                P.Line(P.Layer,FVector2D(0.,LineY),FVector2D(Size.X*Run,LineY),LDBroadcast::Orange.CopyWithNewOpacity(.95f*(1.f-Gone)),4.f);
            }
            LDFx::Burst(P,P.Layer+1,FBox2D(TopLeft,TopLeft+FVector2D(W,H)),LDBroadcast::Orange,KillAge-.16,1.16f,.4,4.f);
        }
        LDBroadcastPaint::FillSlab(Fade,P.Layer+1,FBox2D(TopLeft,TopLeft+FVector2D(Open,H)),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        LDBroadcastPaint::FillSlab(Fade,P.Layer+2,FBox2D(TopLeft,TopLeft+FVector2D(FMath::Min(Open,WordW),H)),LDBroadcast::Orange);
        if(Shown>.7f)
        {
            LDBroadcastPaint::Text(Fade,P.Layer+3,TEXT("K.O."),LDBroadcastPaint::FigureFont(46.f),TopLeft+FVector2D(WordW*.5,H*.5),LDBroadcast::Ink,FVector2D(.5,.5));
            const FVector2D Left=TopLeft+FVector2D(WordW+22.,(H-PlateH)*.5);
            LDBroadcastPaint::SeatPlate(Fade,P.Layer+3,FBox2D(Left,Left+FVector2D(PlateW,PlateH)),StripPaint.Seat);
            const FVector2D C=Left+FVector2D(PlateW+22.,PlateH*.5);
            Fade.Polygon(P.Layer+3,{C+FVector2D(-7.,-10.),C+FVector2D(9.,0.),C+FVector2D(-7.,10.)},LDUIPaint::FFill::Solid(LDBroadcast::Orange));
            const FBox2D Victim(Left+FVector2D(PlateW+44.,0.),Left+FVector2D(PlateW*2.+44.,PlateH));
            LDBroadcastPaint::SeatPlate(Fade,P.Layer+3,Victim,KillMomentVictimSeat);
            LDBroadcastPaint::Block(Fade,P.Layer+4,FBox2D(FVector2D(Victim.Min.X,Victim.Max.Y+2.),FVector2D(Victim.Max.X,Victim.Max.Y+6.)),LDBroadcast::LiveRed);
            // Then the victim's plate goes dark and is struck out.
            if(const float Beaten=LDTween::Progress(KillAge-.22,.16,LDTween::ECurve::EaseOut);Beaten>0.f)
            {
                LDBroadcastPaint::FillSlab(Fade,P.Layer+7,Victim,LDBroadcast::Ink.CopyWithNewOpacity(.62f*Beaten));
                const FVector2D Foot(Victim.Min.X-6.,Victim.Max.Y+3.),Head(Victim.Max.X+6.,Victim.Min.Y-3.);
                Fade.Line(P.Layer+8,Foot,FMath::Lerp(Foot,Head,double(Beaten)),LDBroadcast::LiveRed,6.f);
            }
            // Who and whom: the names on an ink lip under the plates.
            if(!KillMomentKillerName.IsEmpty()||!KillMomentVictimName.IsEmpty())
            {
                const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(18.f,true);
                const double LipTop=TopLeft.Y+H;
                LDBroadcastPaint::FillSlab(Fade,P.Layer+1,FBox2D(FVector2D(TopLeft.X+WordW,LipTop),FVector2D(TopLeft.X+Open,LipTop+28.)),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
                // Each name keeps to its half of the lip, shortened with an ellipsis, so long names never overlap.
                const double Half=(W-WordW)*.5,Room=Half-8.;
                const auto Fit=[&NameFont,Room](FString Name)
                {
                    if(LDBroadcastPaint::Measure(Name,NameFont).X<=Room){return Name;}
                    while(!Name.IsEmpty()&&LDBroadcastPaint::Measure(Name+TEXT("…"),NameFont).X>Room){Name.LeftChopInline(1);}
                    return Name+TEXT("…");
                };
                LDBroadcastPaint::Text(Fade,P.Layer+3,Fit(KillMomentKillerName),NameFont,FVector2D(TopLeft.X+WordW+Half*.5,LipTop+14.),LDBroadcast::White,FVector2D(.5,.5));
                LDBroadcastPaint::Text(Fade,P.Layer+3,Fit(KillMomentVictimName),NameFont,FVector2D(TopLeft.X+WordW+Half*1.5,LipTop+14.),LDBroadcast::White,FVector2D(.5,.5));
            }
            if(!KillMomentShow.Pay.IsEmpty())
            {
                // The final field: what this kill gave, under the names.
                const FSlateFontInfo PayFont=LDBroadcastPaint::LabelFont(20.f,true),PayFigure=LDBroadcastPaint::FigureFont(24.f);
                const FBox2D Line(FVector2D(TopLeft.X,TopLeft.Y+H+32.),FVector2D(TopLeft.X+W,TopLeft.Y+H+68.));
                struct FPart{FString Word,Figure;FLinearColor Ink;bool bWordFirst;};
                const LDHudNext::FKillPay& Pay=KillMomentShow.Pay;
                TArray<FPart,TInlineAllocator<3>> Parts;
                if(!Pay.Heal.IsEmpty()){Parts.Add({LDTerms::KillPayHeal,Pay.Heal,LDBroadcast::DockGreen,true});}
                if(!Pay.Momentum.IsEmpty()){Parts.Add({LDTerms::Momentum,Pay.Momentum,LDHUDStyle::Momentum,true});}
                if(!Pay.Points.IsEmpty()){Parts.Add({LDTerms::KillPayPoints,Pay.Points,LDBroadcast::Gold,false});}
                if(!Pay.XP.IsEmpty()){Parts.Add({LDTerms::Experience,Pay.XP,LDBroadcast::Gold,false});}
                double Wide=double(Parts.Num()-1)*18.;
                for(const FPart& Part:Parts){Wide+=LDBroadcastPaint::Measure(Part.Word,PayFont).X+6.+LDBroadcastPaint::Measure(Part.Figure,PayFigure).X;}
                const double PayIn=double(LDTween::Progress(KillAge-.12,.18,LDTween::ECurve::EaseOut));
                const LDUIPaint::FContext Paid=Fade.WithOpacity(float(PayIn));
                const double Room=FMath::Max(double(W),Wide+36.);
                LDBroadcastPaint::FillSlab(Paid,P.Layer+1,FBox2D(FVector2D(Line.GetCenter().X-Room*.5,Line.Min.Y),FVector2D(Line.GetCenter().X+Room*.5,Line.Max.Y)),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
                double PartX=Line.GetCenter().X-Wide*.5;
                const double PartY=Line.GetCenter().Y;
                for(const FPart& Part:Parts)
                {
                    const double WordWide=LDBroadcastPaint::Measure(Part.Word,PayFont).X,FigureWide=LDBroadcastPaint::Measure(Part.Figure,PayFigure).X;
                    LDBroadcastPaint::Text(Paid,P.Layer+3,Part.Word,PayFont,FVector2D(Part.bWordFirst?PartX:PartX+FigureWide+6.,PartY),LDBroadcast::White,FVector2D(0.,.5));
                    LDBroadcastPaint::Text(Paid,P.Layer+3,Part.Figure,PayFigure,FVector2D(Part.bWordFirst?PartX+WordWide+6.:PartX,PartY),Part.Ink,FVector2D(0.,.5));
                    PartX+=WordWide+6.+FigureWide+18.;
                }
            }
        }
        if(KillMomentShow.Streak>=2)
        {
            // Kills in a row: ×N drops onto a slab at the plate's right end, gold from the third with a gold flash at the edges.
            const bool bHot=KillMomentShow.Streak>=3;
            const FLinearColor StreakInk=bHot?LDBroadcast::Gold:LDBroadcast::Orange;
            const double StreakAge=KillAge-.1;
            if(StreakAge>=0.)
            {
                const float Drop=StreakAge<.15?FMath::Lerp(2.6f,.92f,LDTween::Progress(StreakAge,.15,LDTween::ECurve::EaseOut))
                    :FMath::Lerp(.92f,1.f,LDTween::Progress(StreakAge-.15,.09,LDTween::ECurve::EaseOut));
                const FBox2D Slab(FVector2D(TopLeft.X+W+4.,TopLeft.Y),FVector2D(TopLeft.X+W+100.,TopLeft.Y+H));
                const FVector2D Half=Slab.GetExtent()*double(Drop);
                LDBroadcastPaint::FillSlab(Fade,P.Layer+2,FBox2D(Slab.GetCenter()-Half,Slab.GetCenter()+Half),StreakInk);
                LDBroadcastPaint::Text(Fade,P.Layer+3,FString::Printf(TEXT("×%d"),KillMomentShow.Streak),LDBroadcastPaint::FigureFont(46.f*Drop),Slab.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
                LDFx::Burst(P,P.Layer+1,Slab,StreakInk,StreakAge-.12,1.5f,.36,4.f);
                if(bHot&&StreakAge<.42){LDFx::Vignette(P,P.Layer,Size,LDBroadcast::Gold.CopyWithNewOpacity(.5f*(1.f-float(StreakAge/.42))));}
            }
        }
    }
    // What the K.O. paid flies home: six points of light from the victim's plate into the level bar, each landing lights it.
    if(bCentre&&KillMomentAt>=0.&&KillAge>=.4&&KillAge<1.6&&ExperienceAt>=KillMomentAt-2.)
    {
        if(const FBox2D Bar=BoxOn(P,LevelBar);Bar.bIsValid)
        {
            const FVector2D From(Size.X*.5+110.,Size.Y*.185+30.),To=Bar.GetCenter();
            const FLinearColor Light=LDInk::LevelLight;
            for(int32 Index=0;Index<6;++Index)
            {
                const double Age=KillAge-.4-Index*.07;
                if(Age<0.){continue;}
                if(Age<.56)
                {
                    const float T=float(Age/.56);
                    const float Side=(Index%2?1.f:-1.f)*(90.f+30.f*Index);
                    LDFx::Orb(P,P.Layer+10,LDFx::Flight(From,To,T*T,60.f,Side),Light,6.f-2.f*T);
                }
                else{LDFx::Burst(P,P.Layer+10,LDUIPaint::Grow(Bar,3.f),Light,Age-.56,1.25f,.28,3.f);}
            }
        }
    }
    // 12: the own assist plate (one size under the K.O., in the same centre queue) and the motes carrying what it paid.
    if(bCentre&&AssistMomentAt>=0.)
    {
        if(const double AssistAge=AgeOf(AssistMomentAt);AssistAge<LDHudBeats::AssistTailSeconds(AssistPaidAge())){PaintAssistMoment(P,Size,AssistAge);}
    }
    // The folded vote result shrinks on its way to the badge beside the clock, which lights up as it lands.
    if(bShown&&DailyFlyAt>=0.&&Now-DailyFlyAt<DailyFlySeconds&&DailyStripPaintedBox.bIsValid)
    {
        if(const FBox2D Badge=BoxOn(P,DailyBadge);Badge.bIsValid)
        {
            const float T=LDTween::Ease(LDTween::ECurve::EaseIn,float((Now-DailyFlyAt)/DailyFlySeconds));
            const FBox2D From(P.Geometry.AbsoluteToLocal(DailyStripPaintedBox.Min),P.Geometry.AbsoluteToLocal(DailyStripPaintedBox.Max));
            const FVector2D Centre=LDFx::Flight(From.GetCenter(),Badge.GetCenter(),T,50.f),Half=FMath::Lerp(From.GetExtent(),Badge.GetExtent(),double(T));
            const FBox2D Card(Centre-Half,Centre+Half);
            // 05 (bold): three afterimages trail the folding card.
            for(int32 Ghost=3;Ghost>=1;--Ghost)
            {
                const float Was=LDTween::Ease(LDTween::ECurve::EaseIn,float(FMath::Max(0.,(Now-DailyFlyAt-LDHudBeats::RevealGhostLag*Ghost)/DailyFlySeconds)));
                const FVector2D GhostAt=LDFx::Flight(From.GetCenter(),Badge.GetCenter(),Was,50.f),GhostHalf=FMath::Lerp(From.GetExtent(),Badge.GetExtent(),double(Was));
                LDBroadcastPaint::Frame(P,P.Layer+9,FBox2D(GhostAt-GhostHalf,GhostAt+GhostHalf),LDBroadcast::Gold.CopyWithNewOpacity(.25f*float(4-Ghost)/3.f),2.f);
            }
            LDBroadcastPaint::Block(P,P.Layer+9,Card,LDBroadcast::Ink.CopyWithNewOpacity(.93f));
            LDBroadcastPaint::Frame(P,P.Layer+10,Card,LDBroadcast::Gold,3.f);
            const double Tile=FMath::Min(Card.GetSize().Y,96.);
            HudHotTile(P,P.Layer+10,FBox2D(Card.GetCenter()-FVector2D(Tile*.5,Tile*.5),Card.GetCenter()+FVector2D(Tile*.5,Tile*.5)),DailyFlyModifier,28.f);
        }
    }
    if(bShown&&DailyLandAt>=0.&&Now-DailyLandAt<.5)
    {
        if(const FBox2D Badge=BoxOn(P,DailyBadge);Badge.bIsValid)
        {
            // 05 (bold): the badge wipes in from the left, bursts twice and sweeps gold.
            const double Landed=Now-DailyLandAt;
            if(const float Wiped=LDTween::Progress(Landed,.2,LDTween::ECurve::EaseOut);Wiped<1.f)
            {LDBroadcastPaint::Block(P,P.Layer+9,FBox2D(FVector2D(FMath::Lerp(Badge.Min.X,Badge.Max.X,double(Wiped)),Badge.Min.Y),Badge.Max),LDBroadcast::Ink);}
            LDFx::Burst(P,P.Layer+9,Badge,LDBroadcast::Gold,Landed,1.3f,.46,3.f);
            LDFx::Burst(P,P.Layer+9,Badge,LDBroadcast::Gold,Landed-.1,1.18f,.4,2.f);
            LDFx::Sheen(P,P.Layer+9,Badge,Landed,LDBroadcast::Gold.CopyWithNewOpacity(.9f),.4);
        }
    }
    // 首局引导: the control the hint speaks of carries a beating white frame until it is used or the hint is gone.
    if(bShown&&GuideFocus!=EGuideFocus::None&&Now-GuideFocusAt<8.)
    {
        FBox2D On(ForceInit);
        if(GuideFocus==EGuideFocus::Build&&Workshop&&!Workshop->IsOpen())
        {
            if(const FBox2D Chip=Workshop->ChipAbsoluteBounds();Chip.bIsValid){On=FBox2D(P.Geometry.AbsoluteToLocal(Chip.Min),P.Geometry.AbsoluteToLocal(Chip.Max));}
        }
        else if(GuideFocus==EGuideFocus::Spawn){On=BoxOn(P,SpawnChoicePanel);}
        else if(GuideFocus==EGuideFocus::Turf&&TurfBarAbsolute.bIsValid)
        {On=FBox2D(P.Geometry.AbsoluteToLocal(TurfBarAbsolute.Min),P.Geometry.AbsoluteToLocal(TurfBarAbsolute.Max));}
        if(On.bIsValid&&On.GetSize().X>2.)
        {
            const double Beat=FMath::Fmod(Now-GuideFocusAt,1.2);
            LDBroadcastPaint::Frame(P,P.Layer+10,LDUIPaint::Grow(On,6.f),LDBroadcast::White.CopyWithNewOpacity(.55f+.45f*LDHudFx::Settle(Beat,0.f,.5)),3.f);
            LDFx::Burst(P,P.Layer+10,LDUIPaint::Grow(On,6.f),LDBroadcast::White,Beat,1.18f,.7,3.f);
        }
    }
    // Stage change: the countdown; then two leaning panels (orange edge, ink body) close from the left over the cut and
    // travel on to the right, leaving the bumper band (LIVE, the stage's title, the eight beats) across the middle with the
    // game in view above and below; the band leaves to the right too.
    {
        const double WipeAge=StageWipeAt>=0.?AgeOf(StageWipeAt):-1.;
        const bool bCard=WipeAge>=0.&&WipeAge<StageCardSeconds;
        const float H=float(Size.Y),W=float(Size.X),Lean=LDBroadcastPaint::Lean(H),Edge=90.f,Travel=W+Lean+Edge;
        const auto Slab=[&P,Lean,H](float X0,float X1,float Y0,float Y1,const FLinearColor& Ink,int32 Layer)
        {
            // One lean for the whole screen, so a band is a slice of the full panel.
            const auto X=[Lean,H](float At,float Y){return At+Lean*(.5f-Y/H);};
            P.Polygon(Layer,{FVector2D(X(X0,Y0),Y0),FVector2D(X(X1,Y0),Y0),FVector2D(X(X1,Y1),Y1),FVector2D(X(X0,Y1),Y1)},LDUIPaint::FFill::Solid(Ink));
        };
        // The closing panel (before the change) and the opening one (first 100..400 ms after it).
        const float Closing=!bCard?LDTween::Progress(double(StagePreCover),1.,LDTween::ECurve::EaseIn):0.f;
        const float Opening=bCard?LDTween::Progress(WipeAge-.1,.3,LDTween::ECurve::EaseIn):0.f;
        if(Closing>0.f)
        {
            const float X=-Lean*.5f-Edge+Travel*Closing;
            Slab(-Lean,X,0.f,H,LDBroadcast::Ink,P.Layer+8);Slab(X,X+Edge,0.f,H,LDBroadcast::Orange,P.Layer+8);
        }
        else if(bCard&&Opening<1.f)
        {
            const float X=-Lean*.5f+Travel*Opening;
            Slab(X,W+Lean,0.f,H,LDBroadcast::Ink,P.Layer+8);Slab(X-Edge,X,0.f,H,LDBroadcast::Orange,P.Layer+8);
        }
        if(bCard)
        {
            // The band: an ink slice with an orange lip under it, leaving to the right over the last 300 ms.
            const float Leave=LDTween::Progress(WipeAge-(StageCardSeconds-.3),.3,LDTween::ECurve::EaseIn);
            const float X0=-Lean+Travel*Leave,Y0=H*.37f,Y1=H*.60f;
            // The band's content rides with it as it leaves, so it never slides out blank.
            const float Shift=Travel*Leave;
            Slab(X0,W+Lean,Y0,Y1,LDBroadcast::Ink.CopyWithNewOpacity(.94f),P.Layer+9);
            Slab(X0,W+Lean,Y1,Y1+10.f,LDBroadcast::Orange,P.Layer+9);
            Slab(X0-Edge*.5f,X0,Y0,Y1+10.f,LDBroadcast::Orange,P.Layer+9);
            // The field's hotspot (mock card): a strip under the lip, centred: the gold glyph tile, the name, the rule, the voters.
            const float HotTop=Y1+10.f,HotH=92.f;
            if(StageHot.Modifier!=ELDDailyModifier::None)
            {
                Slab(X0,W+Lean,HotTop,HotTop+HotH,LDBroadcast::Ink.CopyWithNewOpacity(.93f),P.Layer+9);
                {
                    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(38.f,true),LineFont=LDBroadcastPaint::LabelFont(24.f,false);
                    const FString Name=LDTerms::DailyName(StageHot.Modifier);
                    const double Tile=70.,Gap=20.,Side=30.,SeatGap=4.;
                    const double NameW=LDBroadcastPaint::Measure(Name,NameFont).X,LineW=LDBroadcastPaint::Measure(StageHot.Line,LineFont).X;
                    const double VotersW=StageHot.Seats.IsEmpty()?0.:24.+StageHot.Seats.Num()*(Side+SeatGap)-SeatGap;
                    const double Mid=HotTop+HotH*.5;
                    double X=W*.5-(Tile+Gap+NameW+Gap+LineW+VotersW)*.5+Shift;
                    HudHotTile(P,P.Layer+10,FBox2D(FVector2D(X,Mid-Tile*.5),FVector2D(X+Tile,Mid+Tile*.5)),StageHot.Modifier,46.f);
                    X+=Tile+Gap;
                    LDBroadcastPaint::Text(P,P.Layer+10,Name,NameFont,FVector2D(X,Mid),LDBroadcast::White,FVector2D(0.,.5));
                    X+=NameW+Gap;
                    LDBroadcastPaint::Text(P,P.Layer+10,StageHot.Line,LineFont,FVector2D(X,Mid),LDInk::RuleGrey,FVector2D(0.,.5));
                    X+=LineW+24.;
                    HudVoterRow(P,P.Layer+10,StageHot.Seats,X,Mid,Side,SeatGap);
                }
            }
            {
                const float Mid=(Y0+Y1)*.5f;
                const float Left=W*.5f-430.f+Shift;
                // LIVE tag, the title in the figure face, the go line, and the eight beats with this one lit.
                const FBox2D Tag(FVector2D(Left,Mid-60.),FVector2D(Left+92.,Mid-24.));
                LDBroadcastPaint::FillSlab(P,P.Layer+10,Tag,LDBroadcast::LiveRed);
                LDBroadcastPaint::Text(P,P.Layer+11,TEXT("LIVE"),LDBroadcastPaint::FigureFont(24.f),Tag.GetCenter(),LDBroadcast::White,FVector2D(.5,.5));
                const FBox2D Word=LDBroadcastPaint::Text(P,P.Layer+11,StageWipeTitle,LDBroadcastPaint::FigureFont(104.f),FVector2D(Left+120.,Mid-8.),LDBroadcast::White,FVector2D(0.,.5));
                if(!StageWipeSub.IsEmpty())
                {LDBroadcastPaint::Text(P,P.Layer+11,StageWipeSub,LDBroadcastPaint::LabelFont(44.f,true),FVector2D(Word.Max.X+36.,Mid-4.),LDBroadcast::Orange,FVector2D(0.,.5));}
                const float PipW=58.f,PipH=10.f,PipGap=8.f;
                for(int32 Beat=0;Beat<8;++Beat)
                {
                    const FVector2D At(Left+120.+Beat*(PipW+PipGap),Y1-34.);
                    LDBroadcastPaint::FillSlab(P,P.Layer+10,FBox2D(At,At+FVector2D(PipW,PipH)),
                        Beat==StageWipeBeat?LDBroadcast::Orange:Beat<StageWipeBeat?LDBroadcast::White:LDBroadcast::Mute);
                }
            }
        }
        const float Cover=FMath::Max(Closing,bCard?1.f-Opening:0.f);
        if(!bCard&&!StageCount.IsEmpty()&&Cover<.97f)
        {
            // Each second lands big and settles (no bounce); the stage it leads to sits on a small slab under it, or beside it
            // when the hotspot strip leaves no room between itself and the own character.
            const float Hit=FMath::Pow(StageBeat,6.f);
            // Under the hotspot result strip while it shows, still clear of the own character.
            double Below=0.;
            bool bBeside=false;
            if(DailyResultStrip&&DailyResultStrip->IsVisible()&&GFrameCounter-DailyStripPaintedFrame<=1)
            {Below=P.Geometry.AbsoluteToLocal(DailyStripPaintedBottom).Y+90.;bBeside=true;}
            // Under the death card too: it is placed directly on the HUD canvas, so its cached geometry is current while shown.
            if(DeathBanner&&DeathBanner->IsVisible())
            {
                const FGeometry& Card=DeathBanner->GetCachedGeometry();
                Below=FMath::Max(Below,P.Geometry.AbsoluteToLocal(Card.LocalToAbsolute(FVector2D(Card.GetLocalSize()))).Y+90.);
            }
            const FVector2D At(Size.X*.5,FMath::Max(Size.Y*.21,Below));
            // One rasterized size; the landing swell is a render transform about the digit's centre, so the beat never adds
            // glyph sizes to the font atlas (a full atlas flushes the font cache and invalidates every widget).
            const FSlateFontInfo Figure=LDBroadcastPaint::FigureFont(150.f);
            const FVector2D FigureSize=LDBroadcastPaint::Measure(StageCount,Figure);
            const FSlateRenderTransform Swell(1.f+.35f*Hit);
            auto Digit=[&](int32 Layer,const FVector2D& Centre,const FLinearColor& Ink)
            {
                const FVector2D TopLeft(FMath::RoundToDouble(Centre.X-FigureSize.X*.5),FMath::RoundToDouble(Centre.Y-FigureSize.Y*.5));
                FSlateDrawElement::MakeText(P.Elements,Layer,P.Geometry.ToPaintGeometry(FVector2f(FigureSize),FSlateLayoutTransform(FVector2f(TopLeft)),Swell,
                    FVector2f(.5f,.5f)),StageCount,Figure,ESlateDrawEffect::None,P.Fade(Ink));
            };
            Digit(P.Layer+6,At+FVector2D(5.,5.),LDBroadcast::Ink);
            Digit(P.Layer+7,At,StageCount==TEXT("1")||StageCount==TEXT("2")||StageCount==TEXT("3")?LDBroadcast::Orange:LDBroadcast::White);
            const FSlateFontInfo Label=LDBroadcastPaint::LabelFont(26.f,true);
            const FVector2D NextSize=LDBroadcastPaint::Measure(StageNextTitle,Label);
            // Beside: right of the digit at its landing peak, so the slab stays put while the digit settles; under: below that peak.
            const FVector2D Peak=FigureSize*(1.35*.5);
            // A tall death card pushes the digit low: when the slab under it would leave the screen it goes beside instead.
            bBeside|=At.Y+FMath::Max(104.,Peak.Y+28.)+22.>double(Size.Y);
            const FVector2D Mid=bBeside
                ?FVector2D(At.X+Peak.X+24.+NextSize.X*.5+22.,At.Y)
                :FVector2D(At.X,At.Y+FMath::Max(104.,Peak.Y+28.));
            LDBroadcastPaint::FillSlab(P,P.Layer+6,FBox2D(Mid-FVector2D(NextSize.X*.5+22.,22.),Mid+FVector2D(NextSize.X*.5+22.,22.)),LDBroadcast::Ink.CopyWithNewOpacity(.92f));
            LDBroadcastPaint::Text(P,P.Layer+7,StageNextTitle,Label,Mid,LDBroadcast::White,FVector2D(.5,.5));
            // World labels keep off the countdown as off any HUD block (WorldLabelReservedAreas).
            FBox2D Block(At-Peak,At+Peak);
            Block+=FBox2D(Mid-FVector2D(NextSize.X*.5+22.,22.),Mid+FVector2D(NextSize.X*.5+22.,22.));
            StageCountPainted=FBox2D(P.Geometry.LocalToAbsolute(Block.Min),P.Geometry.LocalToAbsolute(Block.Max));StageCountPaintedFrame=GFrameCounter;
        }
    }
    // The final's broadcast spine (LDHUD::TurfBar, App Spec §2.2; P3-A: one LDHUDStyle::TopSpineH line, LDHUD::TopStack): the
    // current single goal (with the carrier's plate when intercepting, gold-pulsing at match point), the emblem's life or the
    // own spray and the distance to the gate, the countdown and the live hotspot's small clock. No rule sentence and no seat
    // rows stay up there; the delivery runs as a thin bar along its foot.
    if(bCentre&&SpineView().bShown&&(!DeathBanner||!DeathBanner->IsVisible()))
    {
        const LDHUD::FTurfBarView& V=SpineView();
        // The bar eases to the authority's value (a loss is at once) and flashes as it passes a floor it can no longer fall below.
        if(TurfGoalSeen!=uint8(V.Goal)){TurfGoalSeen=uint8(V.Goal);TurfRoll.Reset();TurfSeen=-1.f;}
        const float TurfOwn=V.OwnProgress>=0.f?float(TurfRoll.Advance(V.OwnProgress,Now,9.,true)):V.OwnProgress;
        if(TurfSeen>=0.f&&V.OwnProgress>TurfSeen&&V.Floors.ContainsByPredicate([this,&V](float Floor){return Floor>TurfSeen&&Floor<=V.OwnProgress;}))
        {TurfFloorAt=Now;TurfFloorCrossed=LDHudBeats::KeptFloor(V.Floors,V.OwnProgress);}
        TurfSeen=V.OwnProgress;
        // 04: the own spray freezing under another's 画地 and thawing, as reported.
        TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_SpineBeats);
        SprayFreeze.Observe(V.Goal==LDHUD::ETurfGoal::Spray,V.bOwnFrozen,Now);
        const double FrozenAge=SprayFreeze.FrozenAt>=0.?Now-SprayFreeze.FrozenAt:-1.,ThawAge=SprayFreeze.ThawAt>=0.?Now-SprayFreeze.ThawAt:-1.;
        const double KnockAge=TurfFloorAt>=0.?Now-TurfFloorAt:-1.;
        // 02: the own emblem taken: the spine flashes live red and swings sideways while the edges beat twice.
        const double LossAge=EmblemWatch.bOwnLoss&&EmblemWatch.At>=0.?Now-EmblemWatch.At:-1.;
        const bool bLossBeat=LossAge>=0.&&LossAge<LDHudBeats::OwnLossSeconds;
        const LDHUD::FTopStack Stack=LDHUD::TopStack(true,HudSafeTop);
        const float SpineH=Stack.SpineBottom-Stack.SpineTop;
        const float Pad=14.f,Gap=10.f,PlateW=30.f,PlateH=24.f,LifeW=120.f,SprayW=170.f,Icon=10.f;
        const float TypeScale=AppliedScale>0.f?AppliedScale:1.f;
        const FSlateFontInfo HeadFont=LDBroadcastPaint::LabelFont(20.f,true,TypeScale),ClockFont=LDBroadcastPaint::FigureFont(20.f,TypeScale);
        const FSlateFontInfo DistFont=LDBroadcastPaint::LabelFont(16.f,false,TypeScale),HotFont=LDBroadcastPaint::LabelFont(15.f,false,TypeScale);
        const bool bSprayRow=V.Goal==LDHUD::ETurfGoal::Spray;
        const bool bLifeRow=V.LifeLeft>=0.f&&(V.Goal==LDHUD::ETurfGoal::Intercept||V.Goal==LDHUD::ETurfGoal::Deliver||V.Goal==LDHUD::ETurfGoal::Pickup);
        const bool bCarrierPlate=V.Goal==LDHUD::ETurfGoal::Intercept&&V.CarrierSeat!=INDEX_NONE;
        const bool bMatchPointCarrier=bCarrierPlate&&V.MatchPointSeats.Contains(V.CarrierSeat);
        const FString Goal=ChannelClock.IsEmpty()?V.Head:V.Head+TEXT("   ")+ChannelClock;
        const float HeadW=float(LDBroadcastPaint::Measure(Goal,HeadFont).X);
        const float DistW=V.Distance.IsEmpty()?0.f:float(LDBroadcastPaint::Measure(V.Distance,DistFont).X);
        const float ClockW=V.Countdown.IsEmpty()?0.f:float(LDBroadcastPaint::Measure(V.Countdown,ClockFont).X);
        // Only the final's spine repeats the hotspot's clock; the field's badge has it already.
        const float HotW=SpineHotClock.IsEmpty()||!TurfBarView.bShown?0.f:float(LDBroadcastPaint::Measure(SpineHotClock,HotFont).X);
        const float Lean=LDBroadcastPaint::Lean(SpineH);
        // Phase 4 A2: one compact seat-ink diamond per contender with a delivered emblem, at the spine's right end (same height).
        const float MarkHalf=6.f,MarkStep=16.f;
        // HUD motion batch 3: the score bug's 章数 tags now say who delivered how many, so the spine no longer repeats it as
        // seat diamonds (the match point still flows round the rim and on the carrier's plate).
        const float MarksW=0.f;
        const float W=Pad*2.f+Lean+Icon*2.f+8.f+HeadW+(bCarrierPlate?Gap+PlateW:0.f)+(DistW>0.f?Gap+DistW:0.f)+(bSprayRow?Gap*1.5f+SprayW+18.f:0.f)
            +(bLifeRow?Gap+LifeW:0.f)+(ClockW>0.f?Gap+ClockW:0.f)+(HotW>0.f?Gap*2.f+HotW:0.f)+(MarksW>0.f?Gap*1.5f+MarksW:0.f);
        // The spine swings on a frozen spray and an own loss, and is knocked down as the spray passes a floor.
        float SwingX=bLossBeat?LDMotion::ShakeOffset(LossAge,.3,3.f):0.f;
        if(V.bOwnFrozen&&FrozenAge>=0.&&FrozenAge<.22){SwingX+=5.f*float(FMath::Sin(FrozenAge*70.)*(1.-FrozenAge/.22));}
        const float KnockY=KnockAge>=0.&&KnockAge<LDHudBeats::FloorKnockSeconds
            ?LDHudBeats::FloorKnockPx*float(FMath::Sin(KnockAge/LDHudBeats::FloorKnockSeconds*UE_DOUBLE_PI)*(1.-KnockAge/LDHudBeats::FloorKnockSeconds*.4)):0.f;
        const float X0=FMath::RoundToFloat(float(Size.X)*.5f-W*.5f+SwingX),Y0=Stack.SpineTop+KnockY,Mid=Y0+SpineH*.5f;
        // A bevelled slab: the broadcast lean, dark glass ink and a thin bronze rule round it.
        const FBox2D Spine(FVector2D(X0,Y0),FVector2D(X0+W,Y0+SpineH));
        LDBroadcastPaint::FillSlab(P,P.Layer+6,Spine,LDBroadcast::Ink.CopyWithNewOpacity(.92f));
        {
            TArray<FVector2D> Rim=LDBroadcastPaint::Slab(Spine);
            if(!Rim.IsEmpty()){const FVector2D First=Rim[0];Rim.Add(First);}
            P.Stroke(P.Layer+7,Rim,LDHUDStyle::TopSpineRule,1.f);
            // A1 赛点章: while a contender one delivery from the win carries the emblem, gold and live red flow round the rim.
            if(!V.MatchPointSeats.IsEmpty()&&Rim.Num()>=2)
            {
                const double Flow=FPlatformTime::Seconds()*1.6;
                for(int32 Side=0;Side+1<Rim.Num();++Side)
                {
                    const float Mix=.5f+.5f*float(FMath::Sin(Flow*UE_DOUBLE_PI*2.+double(Side)*1.4));
                    P.Stroke(P.Layer+7,{Rim[Side],Rim[Side+1]},FMath::Lerp(LDBroadcast::Gold,LDBroadcast::LiveRed,Mix),2.5f);
                }
            }
            if(bLossBeat&&Rim.Num()>=2){P.Stroke(P.Layer+7,Rim,LDBroadcast::LiveRed.CopyWithNewOpacity(1.f-float(LossAge/LDHudBeats::OwnLossSeconds)),3.f);}
        }
        // 04: frozen, the spine's corners wear slowly breathing chill brackets; they let go with the thaw.
        {
            const float Hold=V.bOwnFrozen?1.f:ThawAge>=0.?1.f-LDTween::Progress(ThawAge,.18,LDTween::ECurve::EaseIn):0.f;
            if(Hold>0.f&&bSprayRow){LDFx::Brackets(P,P.Layer+9,LDUIPaint::Grow(Spine,-3.f),2.f,LDBroadcast::Chill.CopyWithNewOpacity(Hold*(.6f+.4f*float(FMath::Sin(Now*5.)))),12.f,2.f);}
        }
        // 07: the delivery's last second lights the spine's edge on each beat, brighter beat by beat; a landed delivery bursts.
        if(V.Goal==LDHUD::ETurfGoal::Deliver&&DeliverUrgeBeat>=0&&DeliverBeatAt>=0.&&Now-DeliverBeatAt<.25)
        {P.Halo(P.Layer+5,LDUIPaint::EShape::Rounded,Spine,0.f,LDBroadcast::Gold.CopyWithNewOpacity((.25f+.18f*float(DeliverUrgeBeat))*(1.f-float((Now-DeliverBeatAt)/.25))),10.f);}
        if(DeliverDoneAt>=0.&&Now-DeliverDoneAt<.5)
        {
            LDFx::Burst(P,P.Layer+9,Spine,LDBroadcast::Gold,Now-DeliverDoneAt,1.25f,.42,3.f);
            LDFx::Sheen(P,P.Layer+9,Spine,Now-DeliverDoneAt-.04,LDBroadcast::Gold.CopyWithNewOpacity(.9f),.4,true);
        }
        TurfBarAbsolute=FBox2D(P.Geometry.LocalToAbsolute(FVector2D(X0,Y0)),P.Geometry.LocalToAbsolute(FVector2D(X0+W,Y0+SpineH)));
        // 02: the old carrier's plate cracks, splits and falls where it stood.
        if(EmblemWatch.At>=0.&&HandoffBreakBox.bIsValid){LDHudBeats::PaintPlateBreak(P,P.Layer+10,HandoffBreakBox,LDBroadcast::SeatInk(uint8(FMath::Max(0,HandoffFromSeat))),Now-EmblemWatch.At);}
        if(!bCarrierPlate){SpinePlateSeat=INDEX_NONE;}
        const float Pulse=.55f+.45f*float(FMath::Abs(FMath::Sin(FPlatformTime::Seconds()*4.)));
        float X=X0+Pad+Lean*.5f;
        LDBroadcastPaint::Text(P,P.Layer+8,V.bGateFeedback?FString(LDTerms::GateGlyph):V.Glyph.IsEmpty()?FString(LDHUD::TurfGlyph(V.Goal)):V.Glyph,LDBroadcastPaint::LabelFont(18.f,true),
            FVector2D(X+Icon,Mid),V.bOwnFrozen?LDBroadcast::LiveRed:LDBroadcast::Gold,FVector2D(.5,.5));
        X+=Icon*2.f+8.f;
        // A new goal rolls over the old one (a dropped emblem's 捡章 among them); frozen, the words turn ice white.
        if(V.Head!=SpineHeadShown)
        {
            if(!SpineHeadShown.IsEmpty()){SpineHeadRoll.Was=SpineHeadRoll.Text;SpineHeadRoll.At=Now;SpineHeadRoll.bUp=true;}
            SpineHeadShown=V.Head;
        }
        SpineHeadRoll.Text=Goal;
        if(V.Goal==LDHUD::ETurfGoal::Deliver&&DeliverUrgeBeat>=0)
        {
            // 07: the delivery's last second: its words turn gold and knock on every beat (white to gold, never red).
            LDHudBeats::ScaledText(P,P.Layer+8,Goal,HeadFont,FVector2D(X,Mid),FMath::Lerp(LDBroadcast::White,LDBroadcast::Gold,LDHudBeats::DeliverGold(V.OwnProgress,ShownDeliverMs)),
                FVector2D(0.,.5),DeliverBeatAt>=0.?LDHudBeats::ClockKnock(0,Now-DeliverBeatAt):1.f);
        }
        else LDHudFx::PaintRolling(P,P.Layer+8,SpineHeadRoll,HeadFont,FVector2D(X,Mid),
            V.bOwnFrozen&&bSprayRow?LDBroadcast::FrostWords:V.Goal==LDHUD::ETurfGoal::Wait?LDAstra::Muted:LDAstra::Linen,FVector2D(0.,.5),Now);
        X+=HeadW;
        if(bCarrierPlate)
        {
            X+=Gap;
            const FBox2D Rest(FVector2D(X,Mid-PlateH*.5f),FVector2D(X+PlateW,Mid+PlateH*.5f));
            SpinePlateBox=Rest;SpinePlateSeat=V.CarrierSeat;
            // 02: a new carrier's plate drops in from above past its place, its gold frame drawn round, then swept.
            const double NewAge=EmblemWatch.At>=0.&&V.CarrierSeat==HandoffToSeat?Now-EmblemWatch.At-LDHudBeats::HandoffPlateAt:-1.;
            const bool bArriving=NewAge>-LDHudBeats::HandoffPlateAt&&NewAge<.7;
            if(!(bArriving&&NewAge<0.))
            {
                const float Drop=bArriving?-LDHudBeats::HandoffDropPx*(1.f-LDHudFx::Arrive(NewAge,.3)):0.f;
                const FBox2D Plate(Rest.Min+FVector2D(0.,Drop),Rest.Max+FVector2D(0.,Drop));
                LDBroadcastPaint::SeatPlate(P,P.Layer+7,Plate,V.CarrierSeat);
                const FBox2D Rim(Plate.Min-FVector2D(2.,2.),Plate.Max+FVector2D(2.,2.));
                if(bArriving&&NewAge<.3){LDFx::FrameProgress(P,P.Layer+8,Rim,float(NewAge/.3),LDBroadcast::Gold,2.f);}
                else
                {
                    // Match point: the carrier one delivery from the win glows gold.
                    LDBroadcastPaint::Frame(P,P.Layer+8,Rim,bMatchPointCarrier?LDBroadcast::Gold.CopyWithNewOpacity(Pulse):LDBroadcast::Gold,bMatchPointCarrier?3.f:2.f);
                }
                if(bArriving){LDFx::Sheen(P,P.Layer+9,Plate,NewAge-.3,LDBroadcast::Gold.CopyWithNewOpacity(.9f),.34,true);}
            }
            X+=PlateW;
        }
        if(DistW>0.f)
        {
            X+=Gap;
            LDBroadcastPaint::Text(P,P.Layer+8,V.Distance,DistFont,FVector2D(X,Mid),LDBroadcast::Grey,FVector2D(0.,.5));
            X+=DistW;
        }
        if(bSprayRow)
        {
            // The own spray in the own seat ink (grey while another's 画地 freezes it), the floors it cannot fall back below as
            // white ticks.
            X+=Gap*1.5f;
            const FBox2D Track(FVector2D(X,Mid-4.f),FVector2D(X+SprayW,Mid+4.f));
            LDBroadcastPaint::Block(P,P.Layer+7,Track,LDBroadcast::White.CopyWithNewOpacity(.16f));
            // 04 (bold): frozen by 画地 the fill cools to frost grey under an ice shell over the whole track whose cracks grow in
            // three beats; the thaw shatters it. The floors come from data (SHOWDOWN spray floors).
            const float Cold=V.bOwnFrozen?LDTween::Progress(FrozenAge,LDHudBeats::FreezeSeconds,LDTween::ECurve::EaseOut):0.f;
            if(TurfOwn>0.f)
            {
                const FBox2D Run(Track.Min,FVector2D(LDBroadcastPaint::BarX(Track,TurfOwn),Track.Max.Y));
                const FLinearColor Seat=V.SelfSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(V.SelfSeat)):LDBroadcast::Orange;
                LDBroadcastPaint::Block(P,P.Layer+8,Run,FMath::Lerp(Seat,LDBroadcast::FrostFill,Cold));
                // Light runs through it while it counts.
                if(!V.bOwnFrozen){LDFx::Gloss(P,P.Layer+8,Run,Now,false,1.2f);}
            }
            // The stretch the last passed floor keeps carries a gold rule under it until the spray falls back below it.
            if(const float Kept=LDHudBeats::KeptFloor(V.Floors,V.OwnProgress);Kept>0.f)
            {
                const float Shown=KnockAge>=0.?FMath::Min(1.f,float(KnockAge/.2)):1.f;
                LDBroadcastPaint::Block(P,P.Layer+8,FBox2D(FVector2D(Track.Min.X,Track.Max.Y+3.f),FVector2D(LDBroadcastPaint::BarX(Track,Kept),Track.Max.Y+5.f)),
                    LDBroadcast::Gold.CopyWithNewOpacity(.9f*Shown));
            }
            if(V.bOwnFrozen){LDHudBeats::PaintIce(P,P.Layer+9,Track,LDHudBeats::CrackShare(FrozenAge),Now,Cold);}
            else if(ThawAge>=0.&&ThawAge<LDHudBeats::ThawSeconds)
            {
                LDHudBeats::PaintIce(P,P.Layer+9,Track,1.f,Now,1.f-LDTween::Progress(ThawAge,.18,LDTween::ECurve::EaseIn));
                LDHudBeats::PaintThaw(P,P.Layer+10,Track,ThawAge);
            }
            LDFx::Burst(P,P.Layer+9,LDUIPaint::Grow(Track,2.f),LDBroadcast::Gold,KnockAge,1.4f,.45,4.f);
            for(const float Floor:V.Floors)
            {
                const float TickX=float(LDBroadcastPaint::BarX(Track,Floor));
                // The floor just passed knocks big, gold, and throws splinters.
                const bool bPassed=KnockAge>=0.&&FMath::IsNearlyEqual(Floor,TurfFloorCrossed,1e-4f);
                const float Knock=bPassed?LDHudFx::Settle(KnockAge,3.2f,.26):1.f;
                const FLinearColor TickInk=bPassed&&KnockAge<.35?LDBroadcast::Gold:LDBroadcast::White;
                const float Reach=3.f*Knock;
                LDBroadcastPaint::Rule(P,P.Layer+10,FVector2D(TickX,Track.GetCenter().Y-4.f-Reach),FVector2D(TickX,Track.GetCenter().Y+4.f+Reach),TickInk,bPassed&&KnockAge<.12?3.f:2.f);
                if(bPassed){LDHudFx::Shards(P,P.Layer+10,FVector2D(TickX,Track.GetCenter().Y),LDBroadcast::Gold,KnockAge-.02,.4);}
            }
            // 盾在人在: a shield at the bar's end while a hard control cannot break it, cracked once the shield runs short.
            if(TurfChannelShield!=LDHUD::EChannelShield::None)
            {HudPaintChannelShield(P,P.Layer+9,FVector2D(Track.Max.X+9.f,Track.GetCenter().Y-6.f),TurfChannelShield==LDHUD::EChannelShield::Broken);}
            X+=SprayW+18.f;
        }
        if(bLifeRow)
        {
            // The emblem's life running out, red in its last quarter.
            X+=Gap;
            const FBox2D Track(FVector2D(X,Mid-3.f),FVector2D(X+LifeW,Mid+3.f));
            LDBroadcastPaint::Block(P,P.Layer+7,Track,LDBroadcast::White.CopyWithNewOpacity(.16f));
            LDBroadcastPaint::Block(P,P.Layer+8,FBox2D(Track.Min,FVector2D(LDBroadcastPaint::BarX(Track,V.LifeLeft),Track.Max.Y)),
                V.LifeLeft<.25f?LDBroadcast::LiveRed:LDBroadcast::Gold);
            X+=LifeW;
        }
        if(ClockW>0.f)
        {
            X+=Gap;
            LDBroadcastPaint::Text(P,P.Layer+8,V.Countdown,ClockFont,FVector2D(X,Mid),V.Goal==LDHUD::ETurfGoal::Wait?LDBroadcast::White:LDBroadcast::Gold,FVector2D(0.,.5));
            X+=ClockW;
        }
        if(HotW>0.f)
        {
            X+=Gap*2.f;
            LDBroadcastPaint::Text(P,P.Layer+8,SpineHotClock,HotFont,FVector2D(X,Mid),LDBroadcast::Grey,FVector2D(0.,.5));
            X+=HotW;
        }
        if(MarksW>0.f)
        {
            // Match point at a glance: who already delivered (public turf scores), in seat ink; a carrier now on match point pulses.
            X+=Gap*1.5f;
            for(const int32 MarkSeat:V.PointMarkSeats)
            {
                const FVector2D C(X+MarkHalf,Mid);
                const FLinearColor Ink=MarkSeat>=0?LDBroadcast::SeatInk(uint8(MarkSeat)):LDBroadcast::Grey;
                const float MarkAlpha=V.MatchPointSeats.Contains(MarkSeat)?Pulse:1.f;
                P.Polygon(P.Layer+8,{C+FVector2D(0.,-MarkHalf-1.f),C+FVector2D(MarkHalf+1.f,0.),C+FVector2D(0.,MarkHalf+1.f),C+FVector2D(-MarkHalf-1.f,0.)},
                    LDUIPaint::FFill::Solid(LDBroadcast::Ink));
                P.Polygon(P.Layer+9,{C+FVector2D(0.,-MarkHalf),C+FVector2D(MarkHalf,0.),C+FVector2D(0.,MarkHalf),C+FVector2D(-MarkHalf,0.)},
                    LDUIPaint::FFill::Solid(Ink),MarkAlpha);
                X+=MarkStep;
            }
        }
        // Inside the gate: the delivery as a thin bar along the spine's foot.
        if(V.Goal==LDHUD::ETurfGoal::Deliver&&V.OwnProgress>=0.f)
        {
            // 07 (bold): in its last second the bar thickens 3 -> 6 px and every beat of LDHudNext::DeliverUrgeBeat leaves a notch;
            // a landed delivery flashes the bar white (the spine's burst and sheen are above).
            const float BarH=LDHudBeats::DeliverBarHeight(TurfOwn,ShownDeliverMs);
            const FBox2D Track(FVector2D(X0+Lean+12.f,Y0+SpineH-1.f-BarH),FVector2D(X0+W-12.f,Y0+SpineH-1.f));
            LDBroadcastPaint::Block(P,P.Layer+7,Track,LDBroadcast::White.CopyWithNewOpacity(.16f));
            const FLinearColor RunInk=FMath::Lerp(LDBroadcast::White,LDAstra::Gold,FMath::Max(.6f,LDHudBeats::DeliverGold(TurfOwn,ShownDeliverMs)));
            LDBroadcastPaint::Block(P,P.Layer+8,FBox2D(Track.Min,FVector2D(LDBroadcastPaint::BarX(Track,TurfOwn),Track.Max.Y)),V.bOwnFrozen?LDAstra::Muted:RunInk);
            for(int32 Beat=0;Beat<=DeliverUrgeBeat;++Beat)
            {
                const double NotchX=LDBroadcastPaint::BarX(Track,LDHudBeats::DeliverBeatAt(Beat,ShownDeliverMs));
                LDBroadcastPaint::Block(P,P.Layer+9,FBox2D(FVector2D(NotchX-1.,Track.Min.Y-2.),FVector2D(NotchX+1.,Track.Max.Y+1.)),LDBroadcast::Ink.CopyWithNewOpacity(.85f));
            }
            if(DeliverBeatAt>=0.&&DeliverUrgeBeat>=0){LDFx::Burst(P,P.Layer+9,FBox2D(FVector2D(LDBroadcastPaint::BarX(Track,TurfOwn)-4.,Track.Min.Y-4.),
                FVector2D(LDBroadcastPaint::BarX(Track,TurfOwn)+4.,Track.Max.Y+4.)),LDBroadcast::Gold,Now-DeliverBeatAt,2.2f,.24,2.f,true);}
            // A kill's jump: the stretch it skipped burns gold over the bar, and how much it was stands under it.
            if(const double JumpAge=DeliveryJump.At>=0.?Now-DeliveryJump.At:99.;JumpAge>=0.&&JumpAge<LDHudNext::JumpWordsSeconds)
            {
                if(const float Glow=1.f-LDTween::Progress(JumpAge,LDHudNext::JumpGlowSeconds,LDTween::ECurve::EaseIn);Glow>0.f)
                {
                    const FBox2D Gain(FVector2D(LDBroadcastPaint::BarX(Track,DeliveryJump.From),Track.Min.Y-3.f),FVector2D(LDBroadcastPaint::BarX(Track,DeliveryJump.To),Track.Max.Y+3.f));
                    P.Halo(P.Layer+8,LDUIPaint::EShape::Rounded,Gain,0.f,LDBroadcast::Gold.CopyWithNewOpacity(.9f*Glow),12.f);
                    LDBroadcastPaint::Block(P,P.Layer+9,Gain,FMath::Lerp(LDBroadcast::Gold,LDBroadcast::White,.5f*Glow).CopyWithNewOpacity(Glow));
                }
                const float WordsIn=LDTween::Progress(JumpAge,.16,LDTween::ECurve::Back),WordsOut=1.f-LDTween::Progress(JumpAge-(LDHudNext::JumpWordsSeconds-.3),.3,LDTween::ECurve::EaseIn);
                const double JumpX=LDBroadcastPaint::BarX(Track,(DeliveryJump.From+DeliveryJump.To)*.5f);
                const FSlateFontInfo JumpFont=LDBroadcastPaint::LabelFont(24.f,true,TypeScale);
                const FVector2D JumpAt(JumpX,Y0+SpineH+20.-8.*(1.-double(WordsIn)));
                const LDUIPaint::FContext Words=P.WithOpacity(FMath::Clamp(FMath::Min(WordsIn,WordsOut),0.f,1.f));
                LDBroadcastPaint::Text(Words,P.Layer+9,DeliveryJumpText,JumpFont,JumpAt+FVector2D(1.5,1.5),LDHUDStyle::Rim,FVector2D(.5,.5));
                LDBroadcastPaint::Text(Words,P.Layer+10,DeliveryJumpText,JumpFont,JumpAt,LDBroadcast::Gold,FVector2D(.5,.5));
            }
            if(TurfChannelShield!=LDHUD::EChannelShield::None)
            {HudPaintChannelShield(P,P.Layer+9,FVector2D(Track.Max.X+9.f,Track.GetCenter().Y-6.f),TurfChannelShield==LDHUD::EChannelShield::Broken);}
        }
    }
    // 事件播报 (VISION_AND_UI): the public contest event callout, one at a time for LDHUD::FEventCallouts::ShowSeconds, centred
    // under the whole top stack (the final's spine and the target card, LDHUD::TopStack) and under any shown top-centre block
    // (the open arena's line, the vote band), so it covers none of them: the build page's smoky glass with the event's colour
    // tag and its words. Never over the death card, the stage card or the winner moment.
    {
        const LDHUD::FEventLine* Callout=EventCallouts.Current();
        const double CalloutAge=Callout&&GetWorld()?GetWorld()->GetRealTimeSeconds()-EventCallouts.StartedAt():-1.;
        const double CardAge=StageWipeAt>=0.?AgeOf(StageWipeAt):-1.;
        const bool bStageCard=CardAge>=0.&&CardAge<StageCardSeconds;
        if(bCentre&&Callout&&!CalloutWords.IsEmpty()&&CalloutAge>=0.&&CalloutAge<LDHUD::FEventCallouts::ShowSeconds
            &&!bStageCard&&!WinnerMomentActive()&&(!DeathBanner||!DeathBanner->IsVisible()))
        {
            const float CalloutScale=AppliedScale>0.f?AppliedScale:1.f;
            float Top=LDHUD::TopStack(SpineView().bShown,HudSafeTop).CardBottom+10.f;
            const auto Under=[&Top,&P](const UWidget* Block)
            {
                if(!Block||!Block->IsVisible()){return;}
                const FGeometry& Over=Block->GetCachedGeometry();
                if(Over.GetLocalSize().Y<=1.f){return;}
                Top=FMath::Max(Top,float(P.Geometry.AbsoluteToLocal(Over.LocalToAbsolute(FVector2D(Over.GetLocalSize()))).Y)+8.f);
            };
            Under(TopCentreSlot?TopCentreSlot->Content.Get():nullptr);
            Under(DailyVoteStage.Get());
            FLinearColor TagInk;
            const TCHAR* TagGlyph=HudEventGlyph(CalloutKind,TagInk);
            const FSlateFontInfo WordFont=LDBroadcastPaint::LabelFont(21.f,true,CalloutScale),TagFont=LDBroadcastPaint::LabelFont(20.f,true,CalloutScale);
            const float PillH=FMath::RoundToFloat(42.f*CalloutScale),TagSide=PillH-10.f;
            const float WordW=float(LDBroadcastPaint::Measure(CalloutWords,WordFont).X);
            const float PillW=5.f+TagSide+12.f+WordW+18.f;
            // In over 180 ms (a short drop as it fades in), out over its last 300 ms.
            const float FadeIn=LDTween::Progress(CalloutAge,.18,LDTween::ECurve::EaseOut);
            const float FadeOut=1.f-LDTween::Progress(CalloutAge-(LDHUD::FEventCallouts::ShowSeconds-.3),.3,LDTween::ECurve::EaseIn);
            const float CalloutAlpha=FMath::Clamp(FMath::Min(FadeIn,FadeOut),0.f,1.f);
            const float Y0=FMath::RoundToFloat(Top-8.f*(1.f-FadeIn)),X0=FMath::RoundToFloat(float(Size.X)*.5f-PillW*.5f);
            const FBox2D Pill(FVector2D(X0,Y0),FVector2D(X0+PillW,Y0+PillH));
            const LDUIPaint::FContext Faded=P.WithOpacity(CalloutAlpha);
            LDAstra::GlassPanel(Faded,P.Layer+12,Pill,.45f,.9f);
            Faded.Frame(P.Layer+13,LDUIPaint::EShape::Rounded,Pill,TagInk.CopyWithNewOpacity(.85f),1.5f,8.f);
            const FBox2D TagBox(FVector2D(X0+5.f,Y0+5.f),FVector2D(X0+5.f+TagSide,Y0+5.f+TagSide));
            Faded.Fill(P.Layer+13,TagBox,TagInk,6.f);
            LDBroadcastPaint::Text(Faded,P.Layer+14,TagGlyph,TagFont,TagBox.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
            LDBroadcastPaint::Text(Faded,P.Layer+14,CalloutWords,WordFont,FVector2D(TagBox.Max.X+12.f,Y0+PillH*.5f),LDAstra::Linen,FVector2D(0.,.5));
            // The settled box (not the drop), so world labels keep off it for the whole callout.
            const FBox2D Settled(FVector2D(X0,Top),FVector2D(X0+PillW,Top+PillH));
            CalloutPainted=FBox2D(P.Geometry.LocalToAbsolute(Settled.Min),P.Geometry.LocalToAbsolute(Settled.Max));CalloutPaintedFrame=GFrameCounter;
        }
    }
    // Level-up: an orange card flips open over the level column (scale Y 0->1 in 120 ms), holds, then flips shut.
    const double FlipAge=AgeOf(LevelFlipAt);
    if(bShown&&LevelFlipAt>=0.&&FlipAge>=0.&&FlipAge<LevelFlipSeconds&&LevelBadgeText)
    {
        const FGeometry& Level=LevelBadgeText->GetCachedGeometry();
        const FVector2D TopLeft=P.Geometry.AbsoluteToLocal(Level.LocalToAbsolute(FVector2D::ZeroVector));
        const FVector2D Extent=P.Geometry.AbsoluteToLocal(Level.LocalToAbsolute(FVector2D(Level.GetLocalSize())))-TopLeft;
        // It flips past flat and settles; a ring leaves it and the level bar under it flares.
        const float Open=FMath::Min(LDTween::Progress(FlipAge,.24,LDTween::ECurve::Back),1.f-LDTween::Progress(FlipAge-(LevelFlipSeconds-.12),.12,LDTween::ECurve::EaseIn));
        const FVector2D Centre=TopLeft+Extent*.5;
        const FVector2D Half(70.,FMath::Max(2.,32.*Open));
        const FBox2D Card(Centre-Half-FVector2D(14.,0.),Centre+Half-FVector2D(14.,0.));
        LDBroadcastPaint::FillSlab(P,P.Layer+6,Card,LDBroadcast::Orange);
        // 03: a level a camp reward crossed takes the motes' lilac first, then the white sweep.
        if(bCampRewardLevelUp){LDFx::Sheen(P,P.Layer+7,Card,FlipAge,LDInk::LevelLight.CopyWithNewOpacity(.85f),.3,true);}
        LDFx::Sheen(P,P.Layer+7,Card,FlipAge-.14,LDInk::Light(.75f),.4,true);
        LDFx::Burst(P,P.Layer+5,FBox2D(Centre-FVector2D(84.,32.),Centre+FVector2D(56.,32.)),LDBroadcast::Orange,FlipAge-.06,1.5f,.46,4.f);
        if(const FBox2D Bar=BoxOn(P,LevelBar);Bar.bIsValid){LDFx::Burst(P,P.Layer+5,LDUIPaint::Grow(Bar,2.f),LDBroadcast::White,FlipAge,1.35f,.5,3.f);}
        if(Open>.6f)
        {
            LDBroadcastPaint::Text(P,P.Layer+7,FString::Printf(TEXT("LV %d"),LevelFlipLevel),LDBroadcastPaint::FigureFont(40.f),Card.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
            if(LevelFlipPoints>0)
            {
                // Above the card, never over the health figure beside it.
                const FVector2D ChipAt(Card.Min.X,Card.Min.Y-Card.GetSize().Y-6.);
                const FString Gain=FString::Printf(TEXT("+%lld 属性点"),LevelFlipPoints);
                const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(LDBroadcast::TypeBody,true);
                const FVector2D GainSize=LDBroadcastPaint::Measure(Gain,Font);
                LDBroadcastPaint::FillSlab(P,P.Layer+6,FBox2D(ChipAt,ChipAt+FVector2D(GainSize.X+28.,Card.GetSize().Y)),LDBroadcast::White);
                LDBroadcastPaint::Text(P,P.Layer+7,Gain,Font,ChipAt+FVector2D(14.,Card.GetSize().Y*.5),LDBroadcast::Ink,FVector2D(0.,.5));
            }
        }
    }
}
int32 ULDHUD::NativePaint(const FPaintArgs& A,const FGeometry& G,const FSlateRect& C,FSlateWindowElementList& E,int32 L,const FWidgetStyle& S,bool Enabled) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_NativePaint);
    const int32 Base=Super::NativePaint(A,G,C,E,L,S,Enabled);
    PaintReconnectTags(G,E,Base+1);
    return Base+2;
}

void ULDHUD::RefreshSessionNotice(const ALDPlayerController& PC)
{
    if(!SessionNoticePanel||!SessionNoticeText){return;}
    UWorld* World=GetWorld();
    const ALDGameState* Public=World?World->GetGameState<ALDGameState>():nullptr;
    if(!World||!Public){HudSetShown(SessionNoticePanel,false,ESlateVisibility::HitTestInvisible);return;}
    const ELDMatchPhase Phase=Public->PublicMatch.Phase;
    const bool bInMatch=Phase==ELDMatchPhase::Rest||Phase==ELDMatchPhase::Development||Phase==ELDMatchPhase::CaptureOpen;
    TArray<FString> Lines;
    // The signal hint: a remote client in a running match whose Host has gone quiet. It only reads the engine's own
    // receive clock and timeout; the initial connect and map-change timeouts are never touched.
    bool bSilent=false;
    if(bInMatch&&World->GetNetMode()==NM_Client)
    {
        const UNetDriver* Driver=World->GetNetDriver();
        const UNetConnection* Connection=Driver?Driver->ServerConnection.Get():nullptr;
        int32 SecondsLeft=0;
        const double Silence=Connection&&Connection->LastReceiveRealtime>0.?FPlatformTime::Seconds()-Connection->LastReceiveRealtime:0.;
        if(Connection&&LDMatchLifecycle::SignalHint(Silence,double(Driver->ConnectionTimeout),SecondsLeft))
        {
            bSilent=true;
            Lines.Add(FString::Printf(TEXT("信号中断 · 正在重连房主 · %d 秒后断开"),SecondsLeft));
            if(!bSignalHintLogged)
            {
                bSignalHintLogged=true;
                UE_LOG(LogLDMatch,Warning,TEXT("LD_SIGNAL_HINT silence_s=%.1f timeout_s=%.1f"),Silence,double(Driver->ConnectionTimeout));
            }
        }
    }
    if(!bSilent){bSignalHintLogged=false;}
    // 候补席: whom the bench follows now (a public focus named by the public roster) and that the next match seats it.
    if(PC.bBenchSpectator&&Public->DemoLobby.Phase!=ELDMatchPhase::Lobby)
    {
        const FLDLobbyMember* Focus=PC.BenchFocus.IsValid()?Public->DemoLobby.Members.FindByPredicate([&PC](const FLDLobbyMember& Member)
            {return Member.ContenderId==PC.BenchFocus;}):nullptr;
        Lines.Add(Focus?FString::Printf(TEXT("候补席 · 正在跟播 %s · 下一局自动入座"),*Focus->Name)
            :FString(TEXT("候补席 · 等待跟播 · 下一局自动入座")));
    }
    HudSetText(SessionNoticeText,FString::Join(Lines,TEXT("\n")));
    HudSetShown(SessionNoticePanel,!Lines.IsEmpty(),ESlateVisibility::HitTestInvisible);
}

void ULDHUD::PaintReconnectTags(const FGeometry& G,FSlateWindowElementList& E,int32 Layer) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ALDWorldViewRelay* Relay=PC?PC->LocalView():nullptr;
    if(bFrozenForTeardown||!Relay){return;}
    const FLDObservedFrameRead Read=Relay->ReadObservedFrame();
    if(!Read.Frame||Read.Status!=ELDObservedViewStatus::Current){return;}
    const FVector2D LocalSize=G.GetLocalSize();
    int32 ViewW=0,ViewH=0;PC->GetViewportSize(ViewW,ViewH);
    if(LocalSize.X<=1.||LocalSize.Y<=1.||ViewW<=0||ViewH<=0){return;}
    const FVector2D ViewScale=LocalSize/FVector2D(ViewW,ViewH);
    const FLDWorldProjector Projector(PC);
    const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(HudReconnectTagFont,true);
    const FString ReconnectText=TEXT("重连中");
    for(const FLDObservedUnitView& Unit:Read.Frame->Units)
    {
        if(Unit.Kind!=ELDObservedUnitKind::Contender||(Unit.CueFlags&LDObservation::Reconnecting)==0){continue;}
        FVector At;
        FVector2D Screen;
        if(!Relay->ReadPresentedLocation(Unit.Handle,Unit.ObservationEpoch,At)
            ||!Projector.Project(At+FVector(0.,0.,HudReconnectTagLiftCm),Screen)){continue;}
        const FVector2D Centre=Screen*ViewScale;
        if(Centre.ContainsNaN()||Centre.X<0.||Centre.Y<0.||Centre.X>LocalSize.X||Centre.Y>LocalSize.Y){continue;}
        const FVector2D TextSize=LDBroadcastPaint::Measure(ReconnectText,Font);
        const FVector2D Half(TextSize.X*.5+HudReconnectTagPadX,TextSize.Y*.5+HudReconnectTagPadY);
        static const FSlateColorBrush TagBrush(FLinearColor::White);
        FSlateDrawElement::MakeBox(E,Layer,G.ToPaintGeometry(FVector2f(Half*2.),FSlateLayoutTransform(FVector2f(Centre-Half))),
            &TagBrush,ESlateDrawEffect::None,LDBroadcast::Ink.CopyWithNewOpacity(.86f));
        FSlateDrawElement::MakeText(E,Layer+1,G.ToPaintGeometry(FVector2f(TextSize),FSlateLayoutTransform(FVector2f(Centre-TextSize*.5))),ReconnectText,Font,
            ESlateDrawEffect::None,LDBroadcast::Gold);
    }
}

void ULDHUD::PaintWorldPreviews(const FGeometry& G,FSlateWindowElementList& E,int32 Layer) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(LDHUD_PaintWorldPreviews);
    WorldPreviews(&G,&E,Layer,nullptr);
}

namespace LDAimCreationDetail
{
    // The aim preview's view of the visible creations (ALDObservedProjectileProxy::ReadShownCreation), gathered once a pass.
    using FShownCreations=TArray<FLDShownCreation,TInlineAllocator<16>>;
    // A tape's trip line half width (the authority's TripLineHalfWidthCm).
    constexpr double TapeHalfWidthCm=12.;
    void Gather(const UWorld* World,FShownCreations& Out)
    {
        Out.Reset();
        if(!World){return;}
        for(TActorIterator<ALDObservedProjectileProxy> It(World);It;++It)
        {
            FLDShownCreation Each;
            if(It->ReadShownCreation(Each)){Out.Add(Each);if(Out.Num()>=32){break;}}
        }
    }
    FVector LineA(const FLDShownCreation& C){return C.Centre-FVector(C.Along.X,C.Along.Y,0.)*C.HalfLengthCm;}
    FVector LineB(const FLDShownCreation& C){return C.Centre+FVector(C.Along.X,C.Along.Y,0.)*C.HalfLengthCm;}
    bool IsWall(const FLDShownCreation& C){return C.Look==ELDObservedProjectileLook::BagWall&&C.bStanding;}
    bool IsBoard(const FLDShownCreation& C){return C.Look==ELDObservedProjectileLook::Bag&&C.Creation==uint8(LDObservation::CreationBoard);}
    bool IsStake(const FLDShownCreation& C){return C.Look==ELDObservedProjectileLook::Bag&&C.Creation==uint8(LDObservation::CreationStake);}
    // What a stake's line can run to (ALDCombatDirector::LinkSegments): a bag, a wall, another stake, an unsprung trap or a tape
    // (its middle); never a board or another line.
    bool IsLinkEnd(const FLDShownCreation& C)
    {
        using ELook=ELDObservedProjectileLook;
        if(C.Look==ELook::BagWall||C.Look==ELook::FlyerArming||C.Look==ELook::FlyerArmed){return true;}
        if(C.Look==ELook::Bag){return C.Creation==uint8(LDObservation::CreationPlain)||C.Creation==uint8(LDObservation::CreationStake);}
        return C.Look==ELook::CordonTape&&C.Creation==uint8(LDObservation::CreationTape);
    }
    // Where a body of reach Reach moving from From along Step (its whole move) first comes within it of the centre line A-B (a
    // point when A == B), as the authority's bag sweep finds it (a first touch heading away passes): the share of Step, and
    // the planar way off the line there. False when it never does.
    bool FirstTouch(const FVector& From,const FVector& Step,const FVector& A,const FVector& B,double Reach,double& OutShare,FVector& OutNormal)
    {
        const FVector P0(From.X,From.Y,0.),D(Step.X,Step.Y,0.),A0(A.X,A.Y,0.),B0(B.X,B.Y,0.);
        const double StepCm=D.Size();
        if(StepCm<=1.){return false;}
        const auto GapAt=[&P0,&D,&A0,&B0](double T){const FVector P=P0+D*T;return FVector::Dist(FMath::ClosestPointOnSegment(P,A0,B0),P);};
        double Entry=0.;
        if(GapAt(0.)<=Reach)
        {
            if(FVector::DotProduct(D,P0-FMath::ClosestPointOnSegment(P0,A0,B0))>=0.){return false;}
        }
        else
        {
            FVector OnStep,OnLine;
            FMath::SegmentDistToSegmentSafe(P0,P0+D,A0,B0,OnStep,OnLine);
            const double Closest=FMath::Clamp(FVector::Dist(P0,OnStep)/StepCm,0.,1.);
            if(GapAt(Closest)>Reach){return false;}
            double Low=0.,High=Closest;
            for(int32 Iter=0;Iter<20;++Iter){const double Mid=(Low+High)*.5;(GapAt(Mid)<=Reach?High:Low)=Mid;}
            Entry=High;
        }
        const FVector Touch=P0+D*Entry;
        OutNormal=(Touch-FMath::ClosestPointOnSegment(Touch,A0,B0)).GetSafeNormal2D();
        if(OutNormal.IsNearlyZero()){OutNormal=-D/StepCm;}
        OutShare=Entry;
        return true;
    }
}

void ULDHUD::WorldPreviews(const FGeometry* PaintGeometry,FSlateWindowElementList* Elements,int32 Layer,TArray<LDAimDecal::FMark>* Marks) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bFrozenForTeardown||!PC||!Band){return;}
    // The paint pass (Elements) draws; the decal pass (Marks) only collects. Every mark below goes through the Aim* calls, which
    // record it in the decal pass and, in the paint pass, report whether the decals carry it (else it falls back to lines).
    const bool bPaint=PaintGeometry&&Elements;
    const bool bDecalsLive=AimDecals.IsValid()&&AimDecals->IsLive();
    static const FGeometry NoGeometry;
    const FGeometry& G=bPaint?*PaintGeometry:NoGeometry;
    const FVector2D LocalSize=bPaint?G.GetLocalSize():FVector2D(2.,2.);
    if(LocalSize.X<=1.||LocalSize.Y<=1.){return;}
    int32 ViewW=0,ViewH=0;PC->GetViewportSize(ViewW,ViewH);
    const FVector2D ViewScale=LocalSize/FVector2D(FMath::Max(1,ViewW),FMath::Max(1,ViewH));
    const FVector2D ClipMin(-8.,-8.),ClipMax(LocalSize.X+8.,LocalSize.Y+8.);
    // Aim marks drawn as lines (the decals' fallback, the overreach dashes) take the banded indicator stroke; every other ground
    // line (goal arrows, rim warnings, sweet-spot ticks) a plain one of its own thickness.
    bool bAimStroke=false;
    auto Lines=[&](const TArray<FVector2D>& Points,FLinearColor Color,float Thickness=2.f)
    {
        if(!bPaint){return;}
        if(bAimStroke){LDWorldIndicatorStyle::BandedLines(*Elements,Layer,G.ToPaintGeometry(),Points,Color,Thickness);}
        else{LDWorldIndicatorStyle::PlainLines(*Elements,Layer,G.ToPaintGeometry(),Points,Color,Thickness);}
    };
    const FLDWorldProjector Projector(PC);
    auto Project=[&](const FVector& P,FVector2D& Out)
    {
        if(!bPaint){return false;}
        FVector2D Screen;
        if(!Projector.Project(P,Screen)){return false;}
        Out=Screen*ViewScale;
        return !Out.ContainsNaN();
    };
    // #335 §2.2: step along world segments every 50 cm and clip each projected sub-segment against the viewport so
    // aiming toward screen edges or past the camera near plane never drops the visible in-screen half of the corridor.
    auto DrawWorldSegment=[&](const FVector& WorldA,const FVector& WorldB,const FLinearColor& Color,float Thickness)
    {
        if(!bPaint){return;}
        const double TotalCm=FVector::Dist(WorldA,WorldB);
        const int32 Steps=FMath::Clamp(FMath::CeilToInt32(TotalCm/50.),1,64);
        TArray<FVector2D> Run;
        Run.Reserve(Steps+2);
        for(int32 Step=0;Step<Steps;++Step)
        {
            const FVector SubA=FMath::Lerp(WorldA,WorldB,double(Step)/double(Steps));
            const FVector SubB=FMath::Lerp(WorldA,WorldB,double(Step+1)/double(Steps));
            FVector2D SA,SB;
            if(!Project(SubA,SA)||!Project(SubB,SB))
            {
                if(Run.Num()>=2){Lines(Run,Color,Thickness);}
                Run.Reset();
                continue;
            }
            if(!LDOrderRules::ClipViewportSegment(SA,SB,ClipMin,ClipMax))
            {
                if(Run.Num()>=2){Lines(Run,Color,Thickness);}
                Run.Reset();
                continue;
            }
            if(Run.IsEmpty()||FVector2D::DistSquared(Run.Last(),SA)>1.5)
            {
                if(Run.Num()>=2){Lines(Run,Color,Thickness);}
                Run.Reset();
                Run.Add(SA);
            }
            Run.Add(SB);
        }
        if(Run.Num()>=2){Lines(Run,Color,Thickness);}
    };
    // The aim preview's ground marks are decals (ALDAimDecalsActor, LDAimDecal): the decal pass records them; the paint pass
    // learns from each call whether the decals carry it, and otherwise draws its screen lines.
    // The armed skill's element (OwnSkillInk), carried on its own marks for the targeting look's colour; -1 outside one.
    int8 AimElement=-1;
    auto AimMark=[&](const LDAimDecal::FMark& Mark)
    {
        if(Marks){LDAimDecal::FMark& Laid=Marks->Add_GetRef(Mark);if(!Laid.bThreat){Laid.Element=AimElement;}return true;}
        return bDecalsLive;
    };
    // A ground area: its rim on Radius, its fill and tick ring; Strength under .9 for a secondary one (no reticle).
    // ArcFrom (a thrown landing): the energy arc rises from there (the hand's height) to the landing.
    auto AimArea=[&](const FVector& Centre,float RadiusCm,const FLinearColor& Color,float Strength=1.f,float Pulse=0.f,const FVector* ArcFrom=nullptr)
    {
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Area;Mark.At=Centre;Mark.RadiusCm=RadiusCm;Mark.Ink=Color;
        Mark.Strength=Strength;Mark.Fill=Strength>=.9f?.1f:.07f;Mark.Pulse=Pulse;
        if(ArcFrom){Mark.bArc=true;Mark.From=*ArcFrom;}
        return AimMark(Mark);
    };
    auto AimReach=[&](const FVector& Centre,float RadiusCm,const FLinearColor& Color)
    {
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Reach;Mark.At=Centre;Mark.RadiusCm=RadiusCm;Mark.Ink=Color;Mark.Fill=0.f;
        return AimMark(Mark);
    };
    // One corridor from From along Along for LengthCm, HalfWidthCm out either side: rails, a flowing fill and a spearhead.
    auto AimCorridor=[&](const FVector& From,const FVector& Along,double LengthCm,double HalfWidthCm,const FLinearColor& Color)
    {
        if(LengthCm<=20.||HalfWidthCm<=1.){return false;}
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Corridor;Mark.At=From;Mark.Along=Along;Mark.RadiusCm=float(HalfWidthCm);
        Mark.LengthCm=float(LengthCm);Mark.Ink=Color;Mark.Fill=.14f;
        return AimMark(Mark);
    };
    // A placed footprint from From along Along for LengthCm, HalfWidthCm out either side, standing exactly where it will (no caster
    // gap): a wall's plan, a board's face, a tape's line, a relay's highlight. Strength under .9 for a secondary one.
    auto AimFootprint=[&](const FVector& From,const FVector& Along,double LengthCm,double HalfWidthCm,const FLinearColor& Color,float Strength=1.f,float Pulse=0.f)
    {
        if(LengthCm<=4.||HalfWidthCm<=1.){return false;}
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Corridor;Mark.At=From;Mark.Along=Along;Mark.RadiusCm=float(HalfWidthCm);
        Mark.LengthCm=float(LengthCm);Mark.Ink=Color;Mark.Fill=.14f;Mark.bFlush=true;Mark.Strength=Strength;Mark.Pulse=Pulse;
        return AimMark(Mark);
    };
    // A cone from its apex along Along, RadiusCm long, HalfDegrees either side: a dark sector, the rune and the lit rim and sides.
    auto AimCone=[&](const FVector& Apex,const FVector& Along,float RadiusCm,float HalfDegrees,const FLinearColor& Color)
    {
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Cone;Mark.At=Apex;Mark.Along=Along;Mark.RadiusCm=RadiusCm;
        Mark.HalfAngleDeg=HalfDegrees;Mark.Ink=Color;
        return AimMark(Mark);
    };
    // A lock: the reticle at the unit's feet (its invalid look out of reach) and a tether from the caster at From.
    auto AimLock=[&](const FVector& Feet,float RadiusCm,const FLinearColor& Color,bool bInReach=true,const FVector* From=nullptr)
    {
        LDAimDecal::FMark Mark;Mark.Kind=LDAimDecal::EKind::Lock;Mark.At=Feet;Mark.RadiusCm=RadiusCm;Mark.Ink=Color;Mark.Fill=.1f;
        Mark.bValid=bInReach;
        if(From){Mark.bArc=true;Mark.From=*From;}
        return AimMark(Mark);
    };
    auto RangeRing=[&](const FVector& Centre,float RadiusCm,const FLinearColor& Color,float Thickness)
    {
        if(!bPaint||!(RadiusCm>1.f)){return;}
        const int32 Segs=FMath::Clamp(FMath::CeilToInt32((2.*UE_DOUBLE_PI*double(RadiusCm))/50.),24,96);
        // Each ring point is projected once; a segment joins two neighbours.
        TArray<FVector2D,TInlineAllocator<97>> Points;TArray<bool,TInlineAllocator<97>> Seen;
        Points.SetNumUninitialized(Segs+1);Seen.SetNumUninitialized(Segs+1);
        for(int32 Step=0;Step<=Segs;++Step)
        {
            const double Angle=UE_DOUBLE_TWO_PI*double(Step)/double(Segs);
            Seen[Step]=Project(Centre+FVector(FMath::Cos(Angle)*RadiusCm,FMath::Sin(Angle)*RadiusCm,4.f),Points[Step]);
        }
        TArray<FVector2D> Run;
        Run.Reserve(Segs+2);
        for(int32 Step=0;Step<Segs;++Step)
        {
            FVector2D SA=Points[Step],SB=Points[Step+1];
            if(!Seen[Step]||!Seen[Step+1]||!LDOrderRules::ClipViewportSegment(SA,SB,ClipMin,ClipMax))
            {
                if(Run.Num()>=2){Lines(Run,Color,Thickness);}
                Run.Reset();
                continue;
            }
            if(Run.IsEmpty()||FVector2D::DistSquared(Run.Last(),SA)>1.5)
            {
                if(Run.Num()>=2){Lines(Run,Color,Thickness);}
                Run.Reset();
                Run.Add(SA);
            }
            Run.Add(SB);
        }
        if(Run.Num()>=2){Lines(Run,Color,Thickness);}
    };
    auto RationalCm=[](const FLDDemoRational& R)->double
    {
        return R.Denominator>0?double(R.Denominator?double(R.Numerator)/double(R.Denominator):0.):0.;
    };
    // P1-B overreach previews: a world line drawn as dashes, and a ring drawn as every other arc.
    auto DashedSegment=[&](const FVector& WorldA,const FVector& WorldB,const FLinearColor& Color,float Thickness)
    {
        if(!bPaint){return;}
        const double TotalCm=FVector::Dist(WorldA,WorldB);
        if(TotalCm<1.){return;}
        const double Period=HudOverreachDashCm+HudOverreachGapCm;
        for(double At=0.;At<TotalCm;At+=Period)
        {
            DrawWorldSegment(FMath::Lerp(WorldA,WorldB,At/TotalCm),FMath::Lerp(WorldA,WorldB,FMath::Min(At+HudOverreachDashCm,TotalCm)/TotalCm),
                Color,Thickness);
        }
    };
    auto DashedRing=[&](const FVector& Centre,float RadiusCm,const FLinearColor& Color,float Thickness)
    {
        if(!bPaint||!(RadiusCm>1.f)){return;}
        const int32 Segs=FMath::Clamp(2*FMath::CeilToInt32(UE_DOUBLE_PI*double(RadiusCm)/(HudOverreachDashCm+HudOverreachGapCm)),12,64);
        for(int32 Step=0;Step<Segs;Step+=2)
        {
            const double A0=UE_DOUBLE_TWO_PI*double(Step)/double(Segs),A1=UE_DOUBLE_TWO_PI*double(Step+1)/double(Segs);
            DrawWorldSegment(Centre+FVector(FMath::Cos(A0)*RadiusCm,FMath::Sin(A0)*RadiusCm,4.f),
                Centre+FVector(FMath::Cos(A1)*RadiusCm,FMath::Sin(A1)*RadiusCm,4.f),Color,Thickness);
        }
    };
    // APP_SPEC §2.1 hotspot warnings on the ground at the own feet (until the trigger, from LDHUD's read model).
    if(const auto* Body=Cast<ALDCharacter>(PC->GetPawn());bPaint&&Body&&Band->IsVisible()&&(DailyWarning.bTyphoon||DailyWarning.bSwap))
    {
        FSlateWindowElementList& E=*Elements;
        const FVector Feet=Body->PresentedLocation()-FVector(0,0,Body->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()-4.);
        const float Pulse=.6f+.4f*float(FMath::Abs(FMath::Sin(FPlatformTime::Seconds()*5.)));
        if(DailyWarning.bTyphoon)
        {
            // 台风: three gold chevrons downwind across the own feet.
            const FVector Down(DailyWarning.Wind.X,DailyWarning.Wind.Y,0.),Across(-DailyWarning.Wind.Y,DailyWarning.Wind.X,0.);
            const FLinearColor Gold=LDBroadcast::Gold.CopyWithNewOpacity(.85f*Pulse);
            for(int32 Step=0;Step<3;++Step)
            {
                const FVector Tip=Feet+Down*(140.+Step*130.);
                DrawWorldSegment(Tip-Down*90.+Across*90.,Tip,Gold,3.f);
                DrawWorldSegment(Tip-Down*90.-Across*90.,Tip,Gold,3.f);
            }
        }
        if(DailyWarning.bSwap)
        {
            // 串台: a gold ring on the own feet sweeping the warning still to run, its seconds beside it, and a dashed line
            // toward the partner; off screen his avatar plate rides the edge where the line leaves.
            const FLinearColor Ink=DailyWarning.PartnerSeat!=INDEX_NONE?LDBroadcast::SeatInk(uint8(DailyWarning.PartnerSeat)):LDBroadcast::White;
            FVector2D Centre,Rim;
            if(Project(Feet,Centre)&&Project(Feet+FVector(90.,0.,0.),Rim))
            {
                const float Radius=FMath::Max(30.f,float(FVector2D::Distance(Centre,Rim)));
                const LDUIPaint::FContext P(E,Layer,G);
                P.Arc(Layer,Centre,Radius,FMath::Clamp(DailyWarning.Left,0.f,1.f),LDBroadcast::Gold,5.f);
                LDBroadcastPaint::Text(P,Layer+1,DailyWarning.Seconds,LDBroadcastPaint::FigureFont(64.f),Centre+FVector2D(Radius+12.,-Radius),LDBroadcast::Gold,FVector2D(0.,.5));
                FVector2D Partner;
                if(DailyWarning.bPartnerAt&&Project(DailyWarning.PartnerAt,Partner))
                {
                    const FVector2D Inset(60.,60.);
                    const bool bOn=Partner.X>=Inset.X&&Partner.Y>=Inset.Y&&Partner.X<=LocalSize.X-Inset.X&&Partner.Y<=LocalSize.Y-Inset.Y;
                    FVector2D End=Partner;
                    if(!bOn)
                    {
                        // Where the ray from the own feet leaves the inset screen.
                        const FVector2D D=Partner-Centre;
                        double T=1.;
                        if(D.X>0.){T=FMath::Min(T,(LocalSize.X-Inset.X-Centre.X)/D.X);}else if(D.X<0.){T=FMath::Min(T,(Inset.X-Centre.X)/D.X);}
                        if(D.Y>0.){T=FMath::Min(T,(LocalSize.Y-Inset.Y-Centre.Y)/D.Y);}else if(D.Y<0.){T=FMath::Min(T,(Inset.Y-Centre.Y)/D.Y);}
                        End=Centre+D*FMath::Max(0.,T);
                    }
                    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(18.f,true);
                    const FVector2D NameSize=LDBroadcastPaint::Measure(DailyWarning.PartnerName,NameFont);
                    if(!bOn)
                    {
                        // The plate and its name chip keep off the HUD chrome; the dashed line follows.
                        TArray<FBox2D> Chrome;
                        for(const FSlateRect& Area:WorldLabelReservedAreas(G)){Chrome.Emplace(FVector2D(Area.Left,Area.Top),FVector2D(Area.Right,Area.Bottom));}
                        const FVector2D Half(FMath::Max(28.,NameSize.X*.5+8.),(64.+NameSize.Y)*.5);
                        const FVector2D Wanted(End.X,End.Y-28.+Half.Y);
                        End+=LDHUD::AvoidingCentre(Wanted,Half,LocalSize,Chrome,0.f,8.f)-Wanted;
                    }
                    const FVector2D Dir=(End-Centre).GetSafeNormal();
                    const FVector2D From=Centre+Dir*Radius;
                    if(FVector2D::Distance(From,End)>8.)
                    {
                        TArray<FVector2f> Dash{FVector2f(From),FVector2f(End)};
                        FSlateDrawElement::MakeDashedLines(E,Layer,G.ToPaintGeometry(),MoveTemp(Dash),ESlateDrawEffect::None,Ink,6.f,22.f);
                    }
                    if(!bOn)
                    {
                        const FBox2D Plate(End-FVector2D(28.,28.),End+FVector2D(28.,28.));
                        LDBroadcastPaint::SeatPlate(P,Layer+1,Plate,DailyWarning.PartnerSeat);
                        const FBox2D Chip(FVector2D(End.X-NameSize.X*.5-8.,Plate.Max.Y+4.),FVector2D(End.X+NameSize.X*.5+8.,Plate.Max.Y+8.+NameSize.Y));
                        LDBroadcastPaint::Block(P,Layer+1,Chip,Ink);
                        LDBroadcastPaint::Text(P,Layer+2,DailyWarning.PartnerName,NameFont,Chip.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
                    }
                }
            }
        }
    }
    if(!PC->CanWorldCommand()){return;}
    ELDCombatEntry Armed=ELDCombatEntry::None;
    const bool bArmedEntry=PC->ReadArmedCombatEntry(Armed)&&PC->ShouldShowArmedPreview();
    const auto* Self=Cast<ALDCharacter>(PC->GetPawn());
    const FLDOwnerState& Own=PC->OwnerState;
    const bool bOwnCombat=Self&&Own.Life!=0&&PC->CombatView.bHasBody&&PC->CombatView.Generation==Own.Match&&PC->CombatView.Life==Own.Life;
    // 手感火热 (Phase 2E): a bound Q/W/E's sweet spot ticks at its reach and at the radius the authority hits with (P1-C, its
    // entry view's AreaRadiusCm); empty without the card.
    const FLDProgressionView* SweetBuild=bOwnCombat&&DisplayContent?PC->ReadOwnProgression():nullptr;
    const auto SweetSpotOf=[&](const FLDCombatEntryView& Entry)
    {
        const FLDDemoEffectDefinition* Sweet=SweetBuild&&SweetBuild->bValid&&!Entry.DefinitionId.IsNone()
            ?LDHUD::SkillCardEffect(*SweetBuild,Entry.DefinitionId,&DisplayContent->Get(),ELDDemoEffectOp::SweetSpot):nullptr;
        if(!Sweet){return LDHUD::FSweetSpotTicks();}
        const ELDDemoTargetMode Mode=ELDDemoTargetMode(Entry.TargetMode);
        return LDHUD::SweetSpotTicks(Mode,*Sweet,double(Entry.RangeCm),double(Entry.AreaRadiusCm));
    };
    // Rings round the feet show only while aiming (only_on_hold_or_attack_move, PO 2026-12-19 "对标 LoL"): an armed skill's
    // preview or the attack-move's basic range below. Walking up to an enemy or a camp never draws one on its own.
    // The final's one goal (LDHUD::TurfBar) is pointed to by the top compass capsule only: no ground arrow at the feet
    // (PO 2026-12-19 "底下那个黄色箭头删掉").
    // P1-C 圈界预警 (own body only): a fine energy line on the ground from the own feet to the delivery circle's centre while
    // he carries in it; within HudRimWarnCm of its edge it turns amber and the HudRimArcDegrees of the edge facing him pulse;
    // stepping out snaps it, its two halves recoiling to their ends as they fade.
    if(Self&&RimView.bShown)
    {
        const FVector Feet=Self->PresentedLocation()-FVector(0,0,Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()-4.f);
        const FVector Centre(RimView.CentreCm.X,RimView.CentreCm.Y,RimView.CentreCm.Z+4.);
        const float Pulse=RimView.bWarn?.55f+.45f*float(FMath::Abs(FMath::Sin(FPlatformTime::Seconds()*HudRimPulseHz*UE_DOUBLE_PI))):1.f;
        DrawWorldSegment(Feet,Centre,RimView.bWarn?HudRimWarnAmber.CopyWithNewOpacity(.75f*Pulse):HudRimLineInk,RimView.bWarn?2.4f:1.6f);
        if(RimView.bWarn)
        {
            const double Half=FMath::DegreesToRadians(HudRimArcDegrees*.5);
            const double Radius=double(RimView.RadiusCm);
            constexpr int32 ArcSteps=10;
            for(int32 Step=0;Step<ArcSteps;++Step)
            {
                const double A0=RimView.FacingRad-Half+2.*Half*double(Step)/double(ArcSteps);
                const double A1=RimView.FacingRad-Half+2.*Half*double(Step+1)/double(ArcSteps);
                DrawWorldSegment(Centre+FVector(FMath::Cos(A0)*Radius,FMath::Sin(A0)*Radius,0.),Centre+FVector(FMath::Cos(A1)*Radius,FMath::Sin(A1)*Radius,0.),
                    HudRimWarnAmber.CopyWithNewOpacity(Pulse),4.2f);
            }
        }
    }
    else if(Self&&RimSnapAt>=0.)
    {
        const double Age=FMath::Clamp((FPlatformTime::Seconds()-RimSnapAt)/HudRimSnapSeconds,0.,1.);
        const FVector From(RimSnapFeet.X,RimSnapFeet.Y,RimSnapFeet.Z+4.);
        const FVector To(RimSnapCentre.X,RimSnapCentre.Y,RimSnapCentre.Z+4.);
        const FVector Mid=(From+To)*.5;
        const double Keep=.85*(1.-Age);
        const FLinearColor Ink=HudRimWarnAmber.CopyWithNewOpacity(float(1.-Age));
        DrawWorldSegment(From,FMath::Lerp(From,Mid,Keep),Ink,2.f);
        DrawWorldSegment(To,FMath::Lerp(To,Mid,Keep),Ink,2.f);
    }
    // P1-B: a ground skill's quick tap (no aim shown) flashes where it lands for LDOrderRules::TapImprintSeconds: the rim or the
    // clicked point as its overreach rule plans it, amber and dashed when the body walks there first.
    bAimStroke=true;
    {
        FVector TapAt;ELDCombatEntry TapEntry=ELDCombatEntry::None;bool bTapApproach=false;float TapShare=0.f;
        if(Self&&PC->ReadTapImprint(TapAt,TapEntry,bTapApproach,TapShare))
        {
            float TapRadius=60.f;
            const FLDCombatEntryView* TapSource=PC->CombatView.Entries.FindByPredicate([TapEntry](const FLDCombatEntryView& Candidate){return Candidate.Entry==TapEntry;});
            // The skill's own colour, as its aim, windup and landing show it (LDHudNext::OwnSkillInk).
            const FLinearColor TapInk=LDHudNext::OwnSkillInk(TapSource?OwnEntryElement(TapSource->Entry):0);
            // P1-C: the landing's true radius (its impact or zone as the authority lays it), never the ability rows.
            if(TapSource){for(const float Ring:LDHUD::AimRadiiOf(*TapSource).LandingRingsCm){TapRadius=FMath::Max(TapRadius,Ring);}}
            const float TapFade=1.f-TapShare;
            // On the standable ground the release lands it on (LDHUD::PreviewGroundLanding), not over a shore's water or off a ledge.
            const FVector TapFeet=Self->GetActorLocation()-FVector(0,0,Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            const double TapReach=bTapApproach||!TapSource||TapSource->RangeCm<=0?FVector::Dist2D(TapFeet,TapAt)+1.:double(TapSource->RangeCm);
            const FVector TapCentre=LegalLandingOf(TapLanding,*Self,TapFeet,TapAt,TapReach);
            if(bTapApproach){DashedRing(TapCentre,TapRadius,HudOverreachAmber.CopyWithNewOpacity(HudOverreachAmber.A*TapFade),3.f);}
            else if(!AimArea(TapCentre,TapRadius,TapInk.CopyWithNewOpacity(.9f*TapFade),1.f,.35f*TapFade))
            {RangeRing(TapCentre,TapRadius,TapInk.CopyWithNewOpacity(.9f*TapFade),3.f);}
            // 天女散花: the quick tap flashes every fanned landing too.
            TArray<FVector,TInlineAllocator<4>> TapFan;
            if(TapSource){FanLandingsOf(FanTapLandings,*Self,TapFeet,TapCentre,*TapSource,TapFan);}
            for(const FVector& FanAt:TapFan)
            {
                if(bTapApproach){DashedRing(FanAt,TapRadius,HudOverreachAmber.CopyWithNewOpacity(HudOverreachAmber.A*TapFade*.85f),2.4f);}
                else if(!AimArea(FanAt,TapRadius,TapInk.CopyWithNewOpacity(.8f*TapFade),.65f,.25f*TapFade))
                {RangeRing(FanAt,TapRadius,TapInk.CopyWithNewOpacity(.75f*TapFade),2.4f);}
            }
        }
    }
    // A self skill fired on its key's press (no aim shown) shows its true area round the feet through the cast's own active
    // window (ReadSelfImprint): it opens at once, stays up while the own windup runs (at least SelfAreaHoldSeconds, the
    // windup's echo) and fades over SelfAreaFadeSeconds after it, so the player sees what the cast struck.
    {
        ELDCombatEntry SelfEntry=ELDCombatEntry::None;double SelfAge=0.;
        if(Self&&PC->ReadSelfImprint(SelfEntry,SelfAge))
        {
            const FLDCombatEntryView* SelfSource=PC->CombatView.Entries.FindByPredicate([SelfEntry](const FLDCombatEntryView& Candidate){return Candidate.Entry==SelfEntry;});
            const float SelfRadius=SelfSource?FMath::Max(SelfSource->AreaRadiusCm,SelfSource->ZoneRadiusCm):0.f;
            const double Now=PC->GetWorld()?PC->GetWorld()->GetRealTimeSeconds():0.;
            const double PressAt=Now-SelfAge;
            if(FMath::Abs(PressAt-SelfAreaPressAt)>.02){SelfAreaPressAt=PressAt;SelfAreaWindupAt=-1.;}
            ULDHumanoidVisualComponent::FGroundWindup OwnTell;
            if(Self->Body&&Self->Body->ReadGroundWindup(OwnTell)&&OwnTell.ComboStep==0){SelfAreaWindupAt=Now;}
            constexpr double SelfAreaHoldSeconds=.2;
            const double HeldTo=FMath::Max(PressAt+SelfAreaHoldSeconds,SelfAreaWindupAt);
            if(SelfRadius>1.f&&Now-HeldTo<SelfAreaFadeSeconds)
            {
                const FVector SelfFeet=Self->PresentedLocation()-FVector(0,0,Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
                // A quick bloom: it opens to the area over its first 0.075 s, holds, then fades out.
                const float Open=FMath::Clamp(float(SelfAge/.075),0.f,1.f);
                const float Fade=1.f-FMath::Clamp(float((Now-HeldTo)/SelfAreaFadeSeconds),0.f,1.f);
                const float Radius=SelfRadius*(.82f+.18f*FMath::InterpEaseOut(0.f,1.f,Open,2.f));
                const FLinearColor Flash=LDHudNext::OwnSkillInk(SelfSource?OwnEntryElement(SelfSource->Entry):0).CopyWithNewOpacity(.95f*Fade);
                if(!AimArea(SelfFeet,Radius,Flash,.8f,.6f*Fade)){RangeRing(SelfFeet+FVector(0,0,4.f),Radius,Flash,3.f);}
            }
        }
    }
    if(Self&&(bArmedEntry||PC->IsAttackMoveArmed()))
    {
        float RangeCm=0.f,ConeDegrees=0.f,HalfWidthCm=0.f;
        LDHudNext::FSelfMove SelfMove;
        bool bDirection=false,bUnitTarget=false,bPoint=false,bCorridor=false;
        ELDDemoSkillElement SkillElem=ELDDemoSkillElement::None;
        TArray<float,TInlineAllocator<4>> EndpointRadiiCm;
        const FLDCombatEntryView* Source=nullptr;
        if(bArmedEntry)
        {
            Source=PC->CombatView.Entries.FindByPredicate([Armed](const FLDCombatEntryView& Candidate){return Candidate.Entry==Armed;});
            RangeCm=Source?float(Source->RangeCm):0.f;
            const ELDDemoTargetMode TargetMode=Source?ELDDemoTargetMode(Source->TargetMode):ELDDemoTargetMode::Self;
            bDirection=Source&&(TargetMode==ELDDemoTargetMode::DirectionProjectile||TargetMode==ELDDemoTargetMode::DirectionDash
                ||TargetMode==ELDDemoTargetMode::DirectionCone||TargetMode==ELDDemoTargetMode::DirectionLine);
            bCorridor=Source&&(TargetMode==ELDDemoTargetMode::DirectionProjectile||TargetMode==ELDDemoTargetMode::DirectionDash
                ||TargetMode==ELDDemoTargetMode::DirectionLine);
            bUnitTarget=Source&&TargetMode==ELDDemoTargetMode::Unit;
            bPoint=Source&&TargetMode==ELDDemoTargetMode::GroundPoint;
            bDirection|=bPoint;
            if(Source&&DisplayContent)
            {
                const FLDDemoContentDefinitions& Content=DisplayContent->Get();
                const FLDDemoAbilityDefinition* Ability=Content.FindAbility(Source->DefinitionId.ToString());
                if(Ability)
                {
                    const FLDDemoTargetDefinition& TargetDef=Ability->Target;
                    SkillElem=Ability->Element;
                    // S0: a self skill moves only through its cards (冲锋/闪电步 ahead, 隐身术 backward, 后坐力 away from what it
                    // strikes): their compile over this skill (LDHUD::CraftTerms, the server's own merge) says how far and which way.
                    if(TargetMode==ELDDemoTargetMode::Self&&Own.Growth.Progression.bValid)
                    {
                        const FLDProgressionView& Growth=Own.Growth.Progression;
                        if(const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(&Content,Source->DefinitionId))
                        {
                            const LDHUD::FInstalledBuild SelfBuild=LDHUD::InstalledBuild(Growth,Source->DefinitionId,&Content);
                            const LDHUD::FCraftTerms Crafting=LDHUD::CraftTerms(Content,*Crafted,Growth.Level,
                                SelfBuild.Cards,LDHUD::IsNonAttack(Growth,Source->DefinitionId),nullptr,nullptr,SelfBuild.Elements);
                            if(Crafting.bValid){SelfMove=LDHudNext::SelfMoveOf(Crafting.Values.Effects);}
                        }
                    }
                    // The skill's one colour (LDHudNext::OwnSkillInk): its ability's element, else its cards' main element.
                    SkillElem=ELDDemoSkillElement(OwnEntryElement(Source->Entry));
                    // P1-C 单一权威几何: the flight's half width and the landing rings are the radii the authority hits with
                    // (the entry view's, LDHUD::AimRadiiOf: cards, 战术专精, 大块头有威慑 and 越杀越大 in them).
                    const LDHUD::FAimRadii Aim=LDHUD::AimRadiiOf(*Source);
                    if(TargetMode==ELDDemoTargetMode::DirectionCone)
                    {
                        ConeDegrees=float(RationalCm(TargetDef.AngleDegrees));
                    }
                    else if(TargetMode==ELDDemoTargetMode::DirectionProjectile)
                    {
                        HalfWidthCm=Aim.HalfWidthCm;
                        if(HalfWidthCm<=0.f){HalfWidthCm=36.f;}
                    }
                    else if(TargetMode==ELDDemoTargetMode::DirectionLine)
                    {
                        HalfWidthCm=float(RationalCm(TargetDef.LineHalfWidthCm));
                        if(HalfWidthCm<=0.f){HalfWidthCm=45.f;}
                    }
                    else if(TargetMode==ELDDemoTargetMode::DirectionDash)
                    {
                        HalfWidthCm=float(Self->GetCapsuleComponent()->GetScaledCapsuleRadius());
                    }
                    EndpointRadiiCm.Append(Aim.LandingRingsCm);
                }
            }
            if(bCorridor&&HalfWidthCm<=0.f){HalfWidthCm=32.f;}
        }
        else{RangeCm=PC->CombatView.AttackRangeCm;bUnitTarget=true;}
        const FVector AuthorityFeet=Self->GetActorLocation()-FVector(0,0,Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        const FVector Feet=Self->PresentedLocation()-FVector(0,0,Self->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        // An armed skill's preview is the skill's one colour (no element: the plain aim cyan); the attack-move's basic range gold.
        FLinearColor Preview=bArmedEntry?LDHudNext::OwnSkillInk(uint8(SkillElem)).CopyWithNewOpacity(.85f):LDInk::AimDefault;
        AimElement=bArmedEntry?int8(SkillElem):int8(-1);
        // The walls and boards in the armed skill's way, read from the creations this view shows (their proxies), never from
        // the authority.
        LDAimCreationDetail::FShownCreations SeenCreations;
        if(bArmedEntry&&Source){LDAimCreationDetail::Gather(GetWorld(),SeenCreations);}
        // 拉帮结派: the stake's post (its body radius) where the release stands it (Spot), and the lines it will draw
        // (ALDCombatDirector::LinkSegments, no length limit): to the creation this same release lays (WithRelease) and to every
        // other own creation in view, else back to its owner (a line that follows the caster). With one stake skill in the build
        // the own stake in view is this skill's, which the new one replaces, so no line runs to it.
        const auto AimStake=[&](const FVector& Spot,const FVector* WithRelease)
        {
            if(!Source||Source->StakeRadiusCm<=0){return;}
            const FVector Post(Spot.X,Spot.Y,Spot.Z+4.);
            if(!AimReach(Post,float(Source->StakeRadiusCm),Preview)){RangeRing(Post,float(Source->StakeRadiusCm),Preview,2.4f);}
            const bool bOneStakeSkill=PC->CombatView.Entries.FilterByPredicate([](const FLDCombatEntryView& Each){return Each.StakeRadiusCm>0;}).Num()==1;
            TArray<FVector,TInlineAllocator<8>> Ends;
            if(WithRelease){Ends.Add(*WithRelease);}
            for(const FLDShownCreation& Seen:SeenCreations)
            {
                if(!Seen.bOwn||!LDAimCreationDetail::IsLinkEnd(Seen)||(bOneStakeSkill&&LDAimCreationDetail::IsStake(Seen))){continue;}
                Ends.Add(Seen.Centre);
            }
            Ends.RemoveAll([&Spot](const FVector& At){return FVector::Dist2D(At,Spot)<1.;});
            if(Ends.IsEmpty()){Ends.Add(Feet);}
            for(const FVector& LinkEnd:Ends)
            {
                const FVector Run(LinkEnd.X-Spot.X,LinkEnd.Y-Spot.Y,0.);
                const double RunCm=Run.Size2D();
                if(RunCm<1.){continue;}
                if(!AimFootprint(FVector(Spot.X,Spot.Y,Spot.Z),Run/RunCm,RunCm,LDAimCreationDetail::TapeHalfWidthCm,Preview,.75f))
                {DashedSegment(Post,FVector(LinkEnd.X,LinkEnd.Y,LinkEnd.Z+4.),Preview.CopyWithNewOpacity(Preview.A*.7f),1.8f);}
            }
        };
        // A unit skill (or the attack-move's basic) locks what its quick cast would strike (ResolveQuickCastUnit: the unit within
        // QuickCastSnapPx of the pointer, else the latest attack target): its feet ring in range or out of it.
        if(bUnitTarget&&RangeCm>0)
        {
            FGuid Handle;uint32 Epoch=0;FLDObservedUnitView Locked;
            const ALDWorldViewRelay* Relay=PC->LocalView();
            const bool bResolved=bArmedEntry?PC->ResolveQuickCastUnit(Handle,Epoch):PC->ObservedUnderPointer(Handle,Epoch);
            if(bResolved&&Relay&&Relay->ReadUnit(Handle,Epoch,Locked))
            {
                const bool bInRange=FVector::Dist2D(AuthorityFeet,FVector(Locked.FeetCm))<=RangeCm;
                // The targeting decal draws the lock and the reach in the skill's one colour (the lock's invalid look out of
                // reach); the attack-move's basic range turns green or red with the lock.
                const FLinearColor SkillInk=Preview;
                const FLinearColor ReachInk=bInRange?LDInk::AimInRange:LDInk::AimOutOfRange;
                if(!bArmedEntry){Preview=ReachInk;}
                const float LockRadius=Locked.Kind==ELDObservedUnitKind::CampMember?66.f:58.f;
                if(bArmedEntry&&!AimLock(FVector(Locked.FeetCm)+FVector(0,0,4.f),LockRadius,bInRange?SkillInk:ReachInk,bInRange,&Feet))
                {RangeRing(FVector(Locked.FeetCm)+FVector(0,0,4.f),LockRadius,ReachInk,2.4f);}
                else if(bArmedEntry&&Marks){OwnLockHandle=Handle;OwnLockFrame=GFrameCounter;}
                // A locked stake stands at the target's feet, or at the caster's with a creation of its own there.
                if(bArmedEntry&&Source&&Source->StakeRadiusCm>0)
                {
                    const FVector LockedFeet(Locked.FeetCm);
                    if(Source->bStakeAtFeet){AimStake(AuthorityFeet,&LockedFeet);}else{AimStake(LockedFeet,nullptr);}
                }
                // Mechanics phase 2: a pushing skill shows where its push leaves the target: an arrow to the end ring on open
                // ground, or stopped on the wall it will reach, with a strike ring there and the short rebound.
                if(bArmedEntry&&Source&&Source->KnockCm>0&&GetWorld())
                {
                    const FVector TargetFeet=FVector(Locked.FeetCm)+FVector(0,0,4.f);
                    const FVector Push=FVector(TargetFeet.X-AuthorityFeet.X,TargetFeet.Y-AuthorityFeet.Y,0.).GetSafeNormal();
                    if(!Push.IsNearlyZero())
                    {
                        FHitResult KnockWall;
                        const FCollisionQueryParams KnockQuery(SCENE_QUERY_STAT(LDAimKnockEnd),false,Self);
                        const FVector Waist=TargetFeet+FVector(0,0,60.);
                        FCollisionObjectQueryParams KnockObjects(ECC_WorldStatic);
                        KnockObjects.AddObjectTypesToQuery(ECC_WorldDynamic);
                        bool bWall=GetWorld()->LineTraceSingleByObjectType(KnockWall,Waist,Waist+Push*(double(Source->KnockCm)+40.),KnockObjects,KnockQuery)
                            &&KnockWall.Distance-40.<double(Source->KnockCm);
                        double RunCm=bWall?FMath::Max(KnockWall.Distance-40.,0.):double(Source->KnockCm);
                        // A standing wall creation in the way stops the push too (its proxy collides only on a remote client).
                        for(const FLDShownCreation& Seen:SeenCreations)
                        {
                            double Share=0.;FVector Off=FVector::ZeroVector;
                            if(!LDAimCreationDetail::IsWall(Seen)||!LDAimCreationDetail::FirstTouch(TargetFeet,Push*double(Source->KnockCm),
                                LDAimCreationDetail::LineA(Seen),LDAimCreationDetail::LineB(Seen),40.+Seen.RadiusCm,Share,Off)){continue;}
                            if(Share*double(Source->KnockCm)<RunCm){RunCm=Share*double(Source->KnockCm);bWall=true;}
                        }
                        const FVector Stop=TargetFeet+Push*RunCm;
                        if(RunCm>20.&&!AimCorridor(TargetFeet,Push,RunCm,18.,Preview)){DrawWorldSegment(TargetFeet,Stop,Preview,2.4f);}
                        if(bWall)
                        {
                            const FVector Strike=TargetFeet+Push*(RunCm+40.);
                            AimArea(Strike,34.f,Preview,.7f,.6f);
                            DashedSegment(Stop,Stop-Push*FMath::Max((double(Source->KnockCm)-RunCm)*.2,12.),Preview.CopyWithNewOpacity(Preview.A*.6f),1.6f);
                        }
                        else if(!AimReach(Stop,40.f,Preview.CopyWithNewOpacity(.8f))){RangeRing(Stop,40.f,Preview,1.8f);}
                    }
                }
            }
        }
        if(RangeCm>0&&!AimReach(Feet,RangeCm,Preview.CopyWithNewOpacity(.6f))){RangeRing(Feet,RangeCm,Preview.CopyWithNewOpacity(.55f),1.5f);}
        // S3: an armed skill whose own cards complete a named recipe rims its reach with a thin pulsing gold edge.
        if(bArmedEntry&&Source&&RangeCm>0&&LDHUD::SlotRecipe(DisplayContent?&DisplayContent->Get():nullptr,PC->ReadOwnProgression(),Source->DefinitionId))
        {
            const float Breath=.5f+.3f*FMath::Sin(float(FPlatformTime::Seconds())*2.f*PI*1.2f);
            RangeRing(Feet,RangeCm+6.f,LDBroadcast::Gold.CopyWithNewOpacity(Breath),2.f);
        }
        // S0 长按显圈: a self skill held on its key shows the area it hits round the feet (the authority's AreaRadiusCm, its
        // zone when wider), 手感火热's sweet ticks on it, and a dash it carries as an arrow to where it ends toward the pointer.
        if(bArmedEntry&&Source&&ELDDemoTargetMode(Source->TargetMode)==ELDDemoTargetMode::Self)
        {
            const FVector Ground=Feet+FVector(0,0,4.f);
            if(Source->AreaRadiusCm>0.f&&!AimArea(Feet,Source->AreaRadiusCm,Preview)){RangeRing(Ground,Source->AreaRadiusCm,Preview,3.f);}
            if(Source->ZoneRadiusCm>Source->AreaRadiusCm+1.f){DashedRing(Ground,Source->ZoneRadiusCm,Preview.CopyWithNewOpacity(Preview.A*.6f),1.8f);}
            for(const double Ring:SweetSpotOf(*Source).RingsCm){RangeRing(Ground,float(Ring),HudSweetTickInk,1.4f);}
            const double DashCm=SelfMove.Cm;
            FVector Pointer=FVector::ZeroVector;
            if(DashCm>0.&&PC->Navigation&&PC->Navigation->AimPoint(AuthorityFeet.Z,Pointer))
            {
                // A backward card (or 后坐力's leap off what it strikes) runs straight away from the pointer.
                const FVector Toward=LDOrderRules::ResolveElevationAimDirection(AuthorityFeet,Pointer,Self->GetActorForwardVector());
                const FVector Dir=SelfMove.bBackward?-Toward:Toward;
                const FVector Side(-Dir.Y,Dir.X,0.);
                const FVector Tip=Ground+Dir*DashCm;
                if(!AimCorridor(Feet,Dir,DashCm,36.,Preview))
                {
                    DrawWorldSegment(Ground,Tip,Preview,2.6f);
                    DrawWorldSegment(Tip,Tip-Dir*45.+Side*32.,Preview,2.6f);
                    DrawWorldSegment(Tip,Tip-Dir*45.-Side*32.,Preview,2.6f);
                }
                RangeRing(Tip,float(Self->GetCapsuleComponent()->GetScaledCapsuleRadius()),Preview.CopyWithNewOpacity(Preview.A*.8f),1.6f);
            }
        }
        // Every delivery but a ground point, a locked target or a flight (drawn with their aim below) stands its stake at the feet.
        if(bArmedEntry&&Source&&Source->StakeRadiusCm>0)
        {
            const ELDDemoTargetMode StakeMode=ELDDemoTargetMode(Source->TargetMode);
            if(StakeMode!=ELDDemoTargetMode::GroundPoint&&StakeMode!=ELDDemoTargetMode::Unit&&StakeMode!=ELDDemoTargetMode::DirectionProjectile)
            {AimStake(AuthorityFeet,nullptr);}
        }
        FVector AimWorldPoint=FVector::ZeroVector;
        if(bDirection&&PC->Navigation&&PC->Navigation->AimPoint(AuthorityFeet.Z,AimWorldPoint))
        {
            const FVector Dir=LDOrderRules::ResolveElevationAimDirection(AuthorityFeet,AimWorldPoint,Self->GetActorForwardVector());
            const double AimDist=FVector::Dist2D(AimWorldPoint,AuthorityFeet);
            // P1-B 地面投掷超射程规则: a ground skill aimed beyond its range previews what the server will do with it
            // (LDOrderRules::GroundCastPlan with the Settings rule this order carries): cast now on the rim (the landing snaps
            // to the rim, its 30° of the range ring heavier, a dashed rod out to the pointer) or walk in and land on the
            // pointer (the landing follows the pointer as an amber dashed ring, a dashed walk line from the feet).
            LDOrderRules::EGroundCast Overreach=LDOrderRules::EGroundCast::InReach;
            if(bPoint&&bArmedEntry&&Source&&RangeCm>0.f)
            {
                FVector Planned;
                Overreach=LDOrderRules::GroundCastPlan(AuthorityFeet,AimWorldPoint,double(RangeCm),
                    PC->Controls?PC->Controls->GetGroundOverreach():ELDGroundOverreach::Smart,Source->bPrecisePlacement,Planned);
            }
            const bool bApproachAim=Overreach==LDOrderRules::EGroundCast::Approach;
            const double ReachCm=bApproachAim?AimDist
                :RangeCm>0.f?(bPoint?FMath::Min(double(RangeCm),AimDist):double(RangeCm)):AimDist;
            const FVector Start=Feet+FVector(0,0,4.f);
            const FVector End=Start+Dir*ReachCm;
            // P1-B legal ground: a ground cast's landing marks (its rings, the rim rod, the walk line, an unpinned wall) stand
            // where the release lands it, the same LDGroundLanding the authority uses (back along the cast onto standable ground
            // on a shore or a ledge), on that ground's height.
            FVector Land=End;
            if(bPoint)
            {
                const FVector Asked=AuthorityFeet+Dir*ReachCm;
                const FVector Legal=LegalLandingOf(AimLanding,*Self,AuthorityFeet,Asked,bApproachAim?AimDist+1.:double(RangeCm));
                Land=FVector::Dist2D(Legal,Asked)<1.?FVector(End.X,End.Y,Legal.Z+4.):Legal+FVector(0,0,4.);
            }
            // Mechanics phase 2: a bouncing flight's path off the walls it will meet (its real bounce count, the same reach), and a
            // returning one's way home. The first leg is the corridor below; the later ones fade. A skill flight also meets the
            // creations in sight: a standing wall stops it (a bounce turns it off one too), a board (its own too) turns it off its
            // face up to MaxFlightReflections times, straight back end on. The legs are the authority's (AdvanceProjectiles,
            // ReflectFlight): launched at the feet, stopped by a static wall on the same skill-reach query (the registered sight
            // this client built for its fog, LDFlightPath::ClearCm) and mirrored off the normal traced at eye height there.
            double FirstLegCm=ReachCm;
            const bool bBounceAim=bArmedEntry&&Source&&(Source->FlightBounces>0||Source->bFlightReturns);
            const bool bFlightAim=bArmedEntry&&Source&&ELDDemoTargetMode(Source->TargetMode)==ELDDemoTargetMode::DirectionProjectile;
            if(bCorridor&&(bBounceAim||(bFlightAim&&!SeenCreations.IsEmpty()))&&ReachCm>20.&&GetWorld())
            {
                const ULDMapRegistry* PathRegistry=GetWorld()->GetSubsystem<ULDMapRegistry>();
                const ALDWorldViewRelay* PathView=PC->LocalView();
                const FLDSightGeometry* PathSight=PathView?PathView->ReadLocalSight():nullptr;
                const double PathEye=PathRegistry?LDFlightPath::EyeCm(*PathRegistry):100.;
                const double EdgeOn=DisplayContent?double(DisplayContent->Get().Parameters.Grammar.BoardEdgeOnBp)/10000.:.2;
                FVector LegFrom=AuthorityFeet;
                FVector LegDir=Dir;
                // The leg's own reach: a wall bounce leaves what is left of it, a board turn starts it over (ReflectFlight).
                double LegRangeCm=ReachCm;
                double LeftCm=ReachCm;
                int32 BouncesLeft=bBounceAim?int32(Source->FlightBounces):0;
                int32 Reflections=0;
                int32 LastBoard=INDEX_NONE;
                for(int32 Leg=0;Leg<8&&LeftCm>20.;++Leg)
                {
                    double LegCm=LeftCm;
                    bool bStatic=false;
                    if(bBounceAim&&PathSight)
                    {
                        double ClearCm=LeftCm;
                        if(LDFlightPath::ClearCm(*PathSight,LegFrom,LegDir,LeftCm,ClearCm)&&ClearCm<LeftCm){LegCm=FMath::Max(ClearCm,0.);bStatic=true;}
                    }
                    FVector Normal=FVector::ZeroVector;
                    int32 Struck=INDEX_NONE;
                    if(bFlightAim)
                    {
                        for(int32 Index=0;Index<SeenCreations.Num();++Index)
                        {
                            const FLDShownCreation& Seen=SeenCreations[Index];
                            // Any board turns it, its owner's own too; the board that turned the last leg is passed (as the
                            // authority passes it until the flight is clear, FLDCombatProjectile::LastBoardKey).
                            const bool bBoard=LDAimCreationDetail::IsBoard(Seen);
                            if((!LDAimCreationDetail::IsWall(Seen)&&!bBoard)||Index==LastBoard){continue;}
                            double Share=0.;FVector Off=FVector::ZeroVector;
                            if(!LDAimCreationDetail::FirstTouch(LegFrom,LegDir*LegCm,LDAimCreationDetail::LineA(Seen),LDAimCreationDetail::LineB(Seen),
                                double(HalfWidthCm)+Seen.RadiusCm,Share,Off)||Share*LegCm<1.){continue;}
                            LegCm=Share*LegCm;
                            Struck=Index;
                            bStatic=false;
                            if(bBoard)
                            {
                                // A board turns it off its face line, whichever side it comes from.
                                Normal=FVector(-Seen.Along.Y,Seen.Along.X,0.);
                                if(FVector::DotProduct(Normal,LegDir)>0.){Normal=-Normal;}
                            }
                            else{Normal=Off;}
                        }
                    }
                    const FVector Ground(LegFrom.X,LegFrom.Y,Feet.Z);
                    const FVector LegEnd=Ground+LegDir*LegCm;
                    if(Leg==0){FirstLegCm=FMath::Max(LegCm,21.);}
                    else
                    {
                        LDAimDecal::FMark LegMark;LegMark.Kind=LDAimDecal::EKind::Corridor;LegMark.At=Ground;LegMark.Along=LegDir;
                        LegMark.RadiusCm=float(HalfWidthCm);LegMark.LengthCm=float(LegCm);LegMark.Ink=Preview;LegMark.Fill=.1f;
                        LegMark.Strength=Leg==1?.75f:.55f;LegMark.bFlush=true;
                        if(LegCm>20.&&!AimMark(LegMark)){DrawWorldSegment(Ground+FVector(0,0,4.),LegEnd+FVector(0,0,4.),Preview.CopyWithNewOpacity(Preview.A*.6f),2.f);}
                    }
                    LeftCm-=LegCm;
                    const FVector In=LegDir;
                    LegFrom+=LegDir*LegCm;
                    const bool bBoardTurn=Struck!=INDEX_NONE&&LDAimCreationDetail::IsBoard(SeenCreations[Struck])
                        &&Reflections<ALDCombatDirector::MaxFlightReflections;
                    if(bBoardTurn)
                    {
                        ++Reflections;
                        LastBoard=Struck;
                        LegDir=LDFlightPath::BoardTurn(In,Normal,EdgeOn);
                        LeftCm=LegRangeCm;
                    }
                    // A wall (static, a standing one, or a board past its reflections) turns it only while it has a bounce left.
                    else if((bStatic||Struck!=INDEX_NONE)&&BouncesLeft>0)
                    {
                        --BouncesLeft;
                        const FVector WallNormal=bStatic&&PathRegistry
                            ?LDFlightPath::StaticWallNormal(*GetWorld(),LDFlightPath::OnGround(*PathRegistry,LegFrom),PathEye,In):Normal;
                        LegDir=LDFlightPath::WallBounce(In,WallNormal);
                        // Off the map's geometry the flight starts again 2 cm short of the wall.
                        if(bStatic){LegFrom-=In*2.;}
                        LegRangeCm=LeftCm;
                    }
                    else{break;}
                    // The turn: a short flash ring where it strikes.
                    AimReach(FVector(LegFrom.X,LegFrom.Y,Feet.Z)+FVector(0,0,4.),26.f,Preview.CopyWithNewOpacity(.8f));
                    if(LegDir.IsNearlyZero()){break;}
                }
                if(bBounceAim&&Source->bFlightReturns)
                { DashedSegment(FVector(LegFrom.X,LegFrom.Y,Feet.Z+4.),Start,Preview.CopyWithNewOpacity(Preview.A*.55f),1.8f); }
            }
            if(bCorridor&&HalfWidthCm>0.f&&ReachCm>20.)
            {
                const double LegReach=FMath::Min(ReachCm,FirstLegCm);
                const FVector LegEnd=Start+Dir*LegReach;
                const FVector Right(-Dir.Y,Dir.X,0.);
                const double HeadBack=FMath::Min(52.,LegReach*.28);
                const FVector Neck=LegEnd-Dir*HeadBack;
                // One piece: the rounded back, the rails HalfWidthCm out, the flowing fill and the spearhead (LDAimDecal::EKind::Corridor).
                if(!AimCorridor(Feet,Dir,LegReach,HalfWidthCm,Preview))
                {
                DrawWorldSegment(Start+Right*HalfWidthCm,Neck+Right*HalfWidthCm,Preview,2.2f);
                DrawWorldSegment(Start-Right*HalfWidthCm,Neck-Right*HalfWidthCm,Preview,2.2f);
                DrawWorldSegment(Start,LegEnd,Preview.CopyWithNewOpacity(Preview.A*.42f),1.4f);
                const double Wing=HalfWidthCm*1.28;
                DrawWorldSegment(Neck+Right*Wing,LegEnd,Preview,2.6f);
                DrawWorldSegment(Neck-Right*Wing,LegEnd,Preview,2.6f);
                DrawWorldSegment(Neck+Right*HalfWidthCm,Neck+Right*Wing,Preview,2.f);
                DrawWorldSegment(Neck-Right*HalfWidthCm,Neck-Right*Wing,Preview,2.f);
                }
            }
            else if(!bPoint&&!(ConeDegrees>0.f&&RangeCm>0.f))
            {
                if(!AimCorridor(Feet,Dir,ReachCm,32.,Preview)){DrawWorldSegment(Start,End,Preview,2.6f);}
            }
            if(ConeDegrees>0.f&&RangeCm>0.f&&!AimCone(Feet,Dir,RangeCm,ConeDegrees*.5f,Preview))
            {
                const double Heading=FMath::Atan2(Dir.Y,Dir.X);
                const double Half=FMath::DegreesToRadians(double(ConeDegrees)*.5);
                DrawWorldSegment(Start,Start+FVector(FMath::Cos(Heading-Half)*RangeCm,FMath::Sin(Heading-Half)*RangeCm,0.),Preview,2.2f);
                DrawWorldSegment(Start,Start+FVector(FMath::Cos(Heading+Half)*RangeCm,FMath::Sin(Heading+Half)*RangeCm,0.),Preview,2.2f);
                for(int32 Step=0;Step<24;++Step)
                {
                    const double A0=Heading-Half+2.*Half*double(Step)/24.;
                    const double A1=Heading-Half+2.*Half*double(Step+1)/24.;
                    DrawWorldSegment(Start+FVector(FMath::Cos(A0)*RangeCm,FMath::Sin(A0)*RangeCm,0.),
                        Start+FVector(FMath::Cos(A1)*RangeCm,FMath::Sin(A1)*RangeCm,0.),Preview,2.2f);
                }
            }
            // 天女散花: every fanned landing the release lays beside the aimed one (FanLandingsOf, the authority's LDGroundFan),
            // spread wider the farther the throw, with the same rings (and sweet-spot ticks below), and a faint line from the feet.
            // A fanned landing is a secondary area (its rim and fill, a quieter tick ring, no reticle); the aimed one is laid last,
            // over them, with every layer.
            TArray<FVector,TInlineAllocator<4>> FanLands;
            if(bPoint&&bArmedEntry&&Source){FanLandingsOf(FanAimLandings,*Self,AuthorityFeet,Land-FVector(0,0,4.f),*Source,FanLands);}
            float OuterRadius=0.f;
            // A landing's rings, once each (an impact whose inner radius equals its own lists the same ring twice).
            TArray<float,TInlineAllocator<4>> LandingRings;
            // A placed creation's own body (a wall's half thickness, a board's half face, a trap's catch) is no landing area: its
            // footprint below shows it, so no generic ring stands at the point.
            const auto CreationBody=[&](float Candidate)
            {
                if(!bArmedEntry||!Source){return false;}
                const auto Near=[Candidate](double Cm){return Cm>0.&&FMath::Abs(double(Candidate)-Cm)<3.;};
                return Near(double(Source->WallThickCm)*.5)||Near(double(Source->BoardWidthCm)*.5)||Near(double(Source->TrapRadiusCm))
                    ||Near(double(Source->StakeRadiusCm))
                    ||((Source->WallLengthCm>0||Source->TapeLengthCm>0)&&Near(LDAimCreationDetail::TapeHalfWidthCm));
            };
            for(const float Ring:EndpointRadiiCm)
            {
                if(CreationBody(Ring)){continue;}
                OuterRadius=FMath::Max(OuterRadius,Ring);
                if(!LandingRings.ContainsByPredicate([Ring](float Kept){return FMath::Abs(Kept-Ring)<1.f;})){LandingRings.Add(Ring);}
            }
            const auto LandingMarks=[&](const FVector& At,float Strength)
            {
                for(int32 RIdx=0;RIdx<LandingRings.Num();++RIdx)
                {
                    const bool bInnerSweetSpot=LandingRings.Num()>1&&RIdx==0;
                    const FLinearColor RingTint=bInnerSweetSpot
                        ?FLinearColor(FMath::Min(1.f,Preview.R+.18f),FMath::Min(1.f,Preview.G+.18f),FMath::Min(1.f,Preview.B+.12f),.95f)
                        :Preview;
                    const FLinearColor Shown=RingTint.CopyWithNewOpacity(RingTint.A*(Strength>=.9f?1.f:.85f));
                    if(bApproachAim){DashedRing(At,LandingRings[RIdx],HudOverreachAmber,bInnerSweetSpot?2.4f:(Strength>=.9f?2.f:1.6f));continue;}
                    const bool bOuter=LandingRings[RIdx]>=OuterRadius-.5f;
                    const FVector ArcFrom=Feet+FVector(0,0,LDAimDecal::ArcFromCm);
                    const bool bDecal=bOuter?AimArea(At,LandingRings[RIdx],Shown,Strength,0.f,bPoint&&bArmedEntry?&ArcFrom:nullptr)
                        :AimReach(At,LandingRings[RIdx],Shown);
                    if(!bDecal){RangeRing(At,LandingRings[RIdx],Shown,bInnerSweetSpot?2.4f:(Strength>=.9f?2.f:1.8f));}
                }
            };
            for(const FVector& FanLand:FanLands)
            {
                // The decals arch an energy ribbon to each landing; without them a faint dashed line runs to it.
                if(!bDecalsLive||bApproachAim)
                {DashedSegment(Start,FanLand+FVector(0,0,4.f),(bApproachAim?HudOverreachAmber:Preview).CopyWithNewOpacity(Preview.A*.35f),1.2f);}
                LandingMarks(FanLand,.65f);
            }
            LandingMarks(Land-FVector(0,0,4.f),1.f);
            if(Overreach==LDOrderRules::EGroundCast::ClampToRange)
            {
                // The rim cast: the range ring's arc toward the aim drawn heavier, and a dashed rod from the landing to the pointer.
                const double Heading=FMath::Atan2(Dir.Y,Dir.X);
                const double HalfArc=FMath::DegreesToRadians(LDOrderRules::OverreachArcDegrees*.5);
                for(int32 Step=0;Step<8;++Step)
                {
                    const double A0=Heading-HalfArc+2.*HalfArc*double(Step)/8.;
                    const double A1=Heading-HalfArc+2.*HalfArc*double(Step+1)/8.;
                    DrawWorldSegment(Start+FVector(FMath::Cos(A0)*RangeCm,FMath::Sin(A0)*RangeCm,0.),
                        Start+FVector(FMath::Cos(A1)*RangeCm,FMath::Sin(A1)*RangeCm,0.),Preview,4.6f);
                }
                DashedSegment(Land,FVector(AimWorldPoint.X,AimWorldPoint.Y,Land.Z),Preview.CopyWithNewOpacity(Preview.A*.7f),1.8f);
            }
            else if(bApproachAim)
            {
                // The walk in: a dashed line from the feet to where the skill will land.
                DashedSegment(Start,Land,HudOverreachAmber,1.8f);
            }
            // 手感火热: the sweet spot's fine gold ticks on the measures the authority judges (LDHUD::SweetSpotTicks).
            if(bArmedEntry&&Source)
            {
                bAimStroke=false;
                const LDHUD::FSweetSpotTicks Sweet=SweetSpotOf(*Source);
                if(bCorridor&&Sweet.FlightToCm>Sweet.FlightFromCm&&Sweet.FlightFromCm>=0.)
                {
                    const FVector Right(-Dir.Y,Dir.X,0.);
                    const double Tick=FMath::Max(double(HalfWidthCm)*HudSweetTickSpan,12.);
                    const int32 Ticks=FMath::Max(1,FMath::FloorToInt32((Sweet.FlightToCm-Sweet.FlightFromCm)/HudSweetTickStepCm))+1;
                    for(int32 Index=0;Index<Ticks;++Index)
                    {
                        const FVector Mid=Start+Dir*FMath::Min(Sweet.FlightFromCm+HudSweetTickStepCm*Index,Sweet.FlightToCm);
                        DrawWorldSegment(Mid-Right*Tick,Mid+Right*Tick,HudSweetTickInk,Index==0?2.2f:1.2f);
                    }
                    DrawWorldSegment(Start+Dir*Sweet.FlightFromCm,Start+Dir*Sweet.FlightToCm,HudSweetTickInk,1.2f);
                }
                if(bPoint){for(const double Ring:Sweet.RingsCm)
                {
                    RangeRing(Land-FVector(0,0,4.f),float(Ring),HudSweetTickInk,1.4f);
                    for(const FVector& FanLand:FanLands){RangeRing(FanLand,float(Ring),HudSweetTickInk,1.2f);}
                }}
            }
            // A dragged ground skill (tape, wall): the line it lays, centred where the press pinned it (or the aim point),
            // along the drag; a short drag lays it square to the throw. A flight's tape runs along its aim from the feet. Both
            // lie on the ground they will stand on.
            const auto GroundLine=[&](const FVector& Centre,const FVector& Along,double LengthCm)
            {
                if(!bPaint){return;}
                const UWorld* LineWorld=GetWorld();
                const double Half=LengthCm*.5;
                const int32 Count=LDCreationGround::SegmentsFor(Half);
                TArray<FVector> Feet;
                if (LineWorld) { LDCreationGround::LineFeet(*LineWorld,Centre,FVector2D(Along),Half,Count,Feet); }
                else { Feet.Add(Centre); }
                TArray<FVector,TInlineAllocator<26>> Points;
                Points.Add(FVector(Centre.X,Centre.Y,Feet[0].Z)-Along*Half);
                Points.Append(Feet);
                Points.Add(FVector(Centre.X,Centre.Y,Feet.Last().Z)+Along*Half);
                for(int32 Index=1;Index<Points.Num();++Index)
                {DrawWorldSegment(Points[Index-1]+FVector(0,0,4.f),Points[Index]+FVector(0,0,4.f),Preview,4.f);}
            };
            if(bPoint&&bArmedEntry)
            {
                const double LineCm=PC->LineAimLengthCm(Armed);
                // Where the release lays its creation: the landing, or a dragged line's pinned centre.
                FVector ReleaseAt(Land.X,Land.Y,Land.Z-4.);
                if(LineCm>0.)
                {
                    FVector Anchor;
                    const bool bPinned=PC->ReadLineAnchor(Anchor);
                    // The release lands its pin as the overreach rule plans it (LDOrderRules::GroundCastPlan): on the pin once the
                    // body walked in, or on the range's rim toward it, then on the legal ground there (LDHUD::PreviewGroundLanding);
                    // the drag still runs from the pin.
                    FVector Centre=FVector(Land.X,Land.Y,Land.Z-4.);
                    if(bPinned)
                    {
                        FVector Planned=Anchor;
                        LDOrderRules::EGroundCast PinPlan=LDOrderRules::EGroundCast::InReach;
                        if(Source&&RangeCm>0.f)
                        {
                            PinPlan=LDOrderRules::GroundCastPlan(AuthorityFeet,Anchor,double(RangeCm),
                                PC->Controls?PC->Controls->GetGroundOverreach():ELDGroundOverreach::Smart,Source->bPrecisePlacement,Planned);
                        }
                        const FVector PinAsked(Planned.X,Planned.Y,Anchor.Z);
                        const FVector PinLegal=LegalLandingOf(LineLanding,*Self,AuthorityFeet,PinAsked,
                            PinPlan==LDOrderRules::EGroundCast::Approach?FVector::Dist2D(AuthorityFeet,PinAsked)+1.:double(RangeCm));
                        Centre=FVector::Dist2D(PinLegal,PinAsked)<1.?PinAsked:PinLegal;
                    }
                    ReleaseAt=Centre;
                    const FVector Drag(AimWorldPoint.X-(bPinned?Anchor.X:Centre.X),AimWorldPoint.Y-(bPinned?Anchor.Y:Centre.Y),0.);
                    const FVector Throw=FVector(Centre.X-AuthorityFeet.X,Centre.Y-AuthorityFeet.Y,0.).GetSafeNormal2D();
                    const bool bDragged=bPinned&&Drag.Size2D()>=40.;
                    const FVector Along=bDragged?Drag.GetSafeNormal2D()
                        :(Throw.IsNearlyZero()?FVector(-Dir.Y,Dir.X,0.):FVector(-Throw.Y,Throw.X,0.));
                    // Mechanics phase 2 aim shapes: a wall's footprint turning with the drag, a tape's line, a spring trap's catch and
                    // launch arrow, a standing board's face and the side it turns flights off.
                    if(Source&&Source->WallLengthCm>0)
                    {
                        const double Half=double(Source->WallLengthCm)*.5;
                        // Exactly the barrier's plan: its whole length and thickness (2 x its body), centred where it will stand.
                        if(!AimFootprint(Centre-Along*Half,Along,double(Source->WallLengthCm),FMath::Max(double(Source->WallThickCm)*.5,12.),Preview))
                        {GroundLine(Centre,Along,double(Source->WallLengthCm));}
                    }
                    if(Source&&Source->TapeLengthCm>0)
                    {
                        const double Half=double(Source->TapeLengthCm)*.5;
                        if(!AimFootprint(Centre-Along*Half,Along,double(Source->TapeLengthCm),LDAimCreationDetail::TapeHalfWidthCm,Preview))
                        {GroundLine(Centre,Along,double(Source->TapeLengthCm));}
                    }
                    if(Source&&Source->TrapRadiusCm>0)
                    {
                        const FVector Launch=bDragged?Drag.GetSafeNormal2D():(Throw.IsNearlyZero()?Dir:Throw);
                        if(!AimArea(Centre,float(Source->TrapRadiusCm),Preview)){RangeRing(Centre,float(Source->TrapRadiusCm),Preview,2.4f);}
                        if(Source->TrapLaunchCm>0&&!AimCorridor(Centre,Launch,double(Source->TrapLaunchCm),16.,Preview))
                        {DrawWorldSegment(Centre,Centre+Launch*double(Source->TrapLaunchCm),Preview,2.6f);}
                    }
                    if(Source&&Source->BoardWidthCm>0)
                    {
                        const FVector Face=bDragged?Drag.GetSafeNormal2D():FVector(-Dir.Y,Dir.X,0.);
                        const FVector Spot=Feet+Dir*double(Source->BoardAheadCm);
                        const double Width=double(Source->BoardWidthCm);
                        if(!AimFootprint(Spot-Face*Width*.5,Face,Width,7.,Preview)){DrawWorldSegment(Spot-Face*Width*.5,Spot+Face*Width*.5,Preview,3.f);}
                        FVector Normal(-Face.Y,Face.X,0.);
                        if(FVector::DotProduct(Normal,Dir)<0.){Normal=-Normal;}
                        if(!AimFootprint(Spot,Normal,45.,5.,Preview)){DrawWorldSegment(Spot,Spot+Normal*45.,Preview,2.f);}
                    }
                    if(bPinned){DrawWorldSegment(Centre+FVector(0,0,4.f),FVector(AimWorldPoint.X,AimWorldPoint.Y,AimWorldPoint.Z+4.f),Preview.CopyWithNewOpacity(Preview.A*.4f),1.4f);}
                }
                // The stake on the landing, or at the caster's feet with a line to what this release lays there.
                if(Source&&Source->StakeRadiusCm>0)
                {
                    if(Source->bStakeAtFeet){AimStake(AuthorityFeet,&ReleaseAt);}else{AimStake(ReleaseAt,nullptr);}
                }
            }
            else if(bArmedEntry&&Source&&ELDDemoTargetMode(Source->TargetMode)==ELDDemoTargetMode::DirectionProjectile)
            {
                // A flight's tape runs along its aim from the feet; its wall stands square to the aim where the flight lands.
                double WallCm=0.,TapeCm=0.;
                PC->ReadLineLengths(Armed,WallCm,TapeCm);
                if(TapeCm>0.&&!AimFootprint(AuthorityFeet,Dir,TapeCm,LDAimCreationDetail::TapeHalfWidthCm,Preview)){GroundLine(AuthorityFeet+Dir*TapeCm*.5,Dir,TapeCm);}
                if(WallCm>0.)
                {
                    const FVector Square(-Dir.Y,Dir.X,0.);
                    const FVector WallMid(End.X,End.Y,AuthorityFeet.Z);
                    if(!AimFootprint(WallMid-Square*WallCm*.5,Square,WallCm,FMath::Max(double(Source->WallThickCm)*.5,12.),Preview))
                    {GroundLine(WallMid,Square,WallCm);}
                }
                // A flight's trap lands where it stops and launches along the throw; its board stands ahead of the feet.
                if(Source->TrapRadiusCm>0)
                {
                    const FVector TrapAt(End.X,End.Y,AuthorityFeet.Z);
                    if(!AimArea(TrapAt,float(Source->TrapRadiusCm),Preview)){RangeRing(TrapAt,float(Source->TrapRadiusCm),Preview,2.4f);}
                    if(Source->TrapLaunchCm>0){AimCorridor(TrapAt,Dir,double(Source->TrapLaunchCm),16.,Preview);}
                }
                if(Source->BoardWidthCm>0)
                {
                    const FVector Face(-Dir.Y,Dir.X,0.);
                    const FVector Spot=Feet+Dir*double(Source->BoardAheadCm);
                    const double Width=double(Source->BoardWidthCm);
                    if(!AimFootprint(Spot-Face*Width*.5,Face,Width,7.,Preview)){DrawWorldSegment(Spot-Face*Width*.5,Spot+Face*Width*.5,Preview,3.f);}
                    if(!AimFootprint(Spot,Dir,45.,5.,Preview)){DrawWorldSegment(Spot,Spot+Dir*45.,Preview,2.f);}
                }
                // A flight's stake stands at the feet as it leaves, its line to the wall, trap or zone it lands (else its tape's
                // middle); a board is no line's end.
                if(Source->StakeRadiusCm>0)
                {
                    const FVector Landed(End.X,End.Y,AuthorityFeet.Z);
                    const FVector TapeMiddle=AuthorityFeet+Dir*TapeCm*.5;
                    const bool bLands=WallCm>0.||Source->TrapRadiusCm>0||Source->ZoneRadiusCm>0.f;
                    AimStake(AuthorityFeet,bLands?&Landed:(TapeCm>0.?&TapeMiddle:nullptr));
                }
            }
        }
        // A locked wall or tape pinned on a body: its line stands at that body's feet, along the drag from the press point
        // (square to the lock without one).
        FVector Pin=FVector::ZeroVector;
        if(bUnitTarget&&bArmedEntry&&PC->ReadLineAnchor(Pin)&&PC->Navigation&&PC->Navigation->AimPoint(AuthorityFeet.Z,AimWorldPoint))
        {
            FVector Centre=Pin;
            PC->ReadLineUnitFeet(Centre);
            const double LineCm=PC->LineAimLengthCm(Armed);
            const FVector Drag(AimWorldPoint.X-Pin.X,AimWorldPoint.Y-Pin.Y,0.);
            const FVector Throw=FVector(Centre.X-AuthorityFeet.X,Centre.Y-AuthorityFeet.Y,0.).GetSafeNormal2D();
            const FVector Along=Drag.Size2D()>=40.?Drag.GetSafeNormal2D():FVector(-Throw.Y,Throw.X,0.);
            if(LineCm>0.&&!Along.IsNearlyZero())
            {
                const FVector Half=Along*LineCm*.5;
                DrawWorldSegment(Centre-Half+FVector(0,0,4.f),Centre+Half+FVector(0,0,4.f),Preview,4.f);
                DrawWorldSegment(Pin+FVector(0,0,4.f),FVector(AimWorldPoint.X,AimWorldPoint.Y,AimWorldPoint.Z+4.f),Preview.CopyWithNewOpacity(Preview.A*.4f),1.4f);
            }
        }
    }
}

FVector ULDHUD::LegalLandingOf(FLandingMemo& Memo,const ALDCharacter& Self,const FVector& Foot,const FVector& Aim,double ReachCm) const
{
    constexpr double SameSquaredCm=4.;
    if(Memo.ReachCm==ReachCm&&FVector::DistSquared(Memo.Foot,Foot)<SameSquaredCm&&FVector::DistSquared(Memo.Aim,Aim)<SameSquaredCm){return Memo.At;}
    const UWorld* World=GetWorld();
    const UCapsuleComponent* Capsule=Self.GetCapsuleComponent();
    Memo.Foot=Foot;Memo.Aim=Aim;Memo.ReachCm=ReachCm;
    const ULDMapRegistry* Registry=World?World->GetSubsystem<ULDMapRegistry>():nullptr;
    const auto* Geometry=Registry?Registry->GetGeometry():nullptr;
    bool bLanded=false;
    Memo.At=World&&Capsule?LDHUD::PreviewGroundLanding(Registry,Foot,Aim,ReachCm,Capsule->GetCollisionShape(),&bLanded):Aim;
    Memo.bNoGround=!bLanded&&Capsule&&Registry&&Registry->Enabled()&&Geometry&&!Geometry->Surfaces.IsEmpty();
    return Memo.At;
}

void ULDHUD::FanLandingsOf(TArray<FLandingMemo,TInlineAllocator<4>>& Memos,const ALDCharacter& Self,const FVector& Foot,const FVector& Landing,
    const FLDCombatEntryView& Source,TArray<FVector,TInlineAllocator<4>>& Out) const
{
    Out.Reset();
    if(Source.GroundFanCount<2){return;}
    // The authority's own fan (LDGroundFan::Spots from the caster's foot to the aimed landing, as wide as the throw is long),
    // each fanned landing then on the legal ground back along its own throw, or dropped where none stands (LandFanSpots).
    TArray<FVector> Spots;
    LDGroundFan::Spots(Foot,Landing,int32(Source.GroundFanCount),double(Source.GroundFanAngleDegrees),double(Source.RangeCm),Spots);
    Memos.SetNum(FMath::Max(0,Spots.Num()-1));
    for(int32 Index=1;Index<Spots.Num();++Index)
    {
        FLandingMemo& Memo=Memos[Index-1];
        const FVector At=LegalLandingOf(Memo,Self,Foot,Spots[Index],FVector::Dist2D(Foot,Spots[Index])+1.);
        if(!Memo.bNoGround){Out.Add(At);}
    }
}

void ULDHUD::BuildFormulaStyles(float TextScale)
{
    if(!ActionFormulaText){return;}
    FTextBlockStyle Plain;
    FSlateFontInfo Font=FormulaFont;
    Font.Size=FMath::Max(1.f,FMath::RoundToFloat(float(LDHUDStyle::TypeTiny)*TextScale));
    FormulaFont=Font;
    Plain.SetFont(Font);Plain.SetColorAndOpacity(FSlateColor(LDInk::PlainWords));
    ActionFormulaStyles=NewObject<UDataTable>(this);ActionFormulaStyles->RowStruct=FRichTextStyleRow::StaticStruct();
    const auto AddInk=[this,&Plain](const TCHAR* Tag,const FLinearColor& Ink)
    {FRichTextStyleRow Row;Row.TextStyle=Plain;if(Tag){Row.TextStyle.SetColorAndOpacity(FSlateColor(Ink));}ActionFormulaStyles->AddRow(FName(Tag?Tag:TEXT("Default")),Row);};
    AddInk(nullptr,FLinearColor::White);
    using EInk=LDHUD::ECardInk;
    for(const TPair<EInk,FLinearColor>& Each:TArray<TPair<EInk,FLinearColor>>{{EInk::AttackDamage,LDHUDStyle::StatAttackDamage},
        {EInk::AbilityPower,LDHUDStyle::StatAbilityPower},{EInk::Health,LDHUDStyle::StatHealth},{EInk::Resist,LDHUDStyle::StatResist},
        {EInk::AttackSpeed,LDHUDStyle::StatAttackSpeed},{EInk::MoveSpeed,LDHUDStyle::StatMoveSpeed},{EInk::Haste,LDHUDStyle::StatHaste},
        {EInk::Crit,LDHUDStyle::StatCrit},{EInk::Fold,LDHUDStyle::FoldAmber}})
    {AddInk(LDHUD::FormulaInkTag(Each.Key),Each.Value);}
    // A line's kind: the section heads white, a card's own factor orange, release-time growth gold, the temporary part and
    // what it becomes once it ends cyan, costs red.
    using EKind=LDHUD::EFormulaKind;
    for(const TPair<EKind,FLinearColor>& Each:TArray<TPair<EKind,FLinearColor>>{{EKind::Head,FLinearColor::White},{EKind::Card,LDBroadcast::Orange},
        {EKind::Release,LDBroadcast::Gold},{EKind::Temporary,LDHUDStyle::Shield},{EKind::Cost,LDHUDStyle::StatusNegative}})
    {AddInk(LDHUD::FormulaKindTag(Each.Key),Each.Value);}
    ActionFormulaText->SetTextStyleSet(ActionFormulaStyles);
}

FBox2D ULDHUD::RightmostActionSlotBox() const
{
    FBox2D Best(ForceInit);
    const FGeometry& Root=GetCachedGeometry();
    if(Root.GetLocalSize().X<=1.f){return Best;}
    for(const FLDHUDActionSlot& Entry:ActionSlots)
    {
        if(!Entry.Box||!Entry.Box->IsVisible()){continue;}
        const FGeometry& G=Entry.Box->GetCachedGeometry();
        if(G.GetLocalSize().X<=1.f){continue;}
        const FVector2D Min=Root.AbsoluteToLocal(G.LocalToAbsolute(FVector2D::ZeroVector)),Max=Root.AbsoluteToLocal(G.LocalToAbsolute(G.GetLocalSize()));
        if(!Best.bIsValid||Min.X>Best.Min.X){Best=FBox2D(Min,Max);}
    }
    return Best;
}
