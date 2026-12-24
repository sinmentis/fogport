#include "UI/LDWorkshop.h"
#include "Blueprint/WidgetTree.h"
#include "Character/LDCastLook.h"
#include "Combat/LDAttributeProjection.h"
#include "Combat/LDCombatElements.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDSkillCraft.h"
#include "Components/CanvasPanel.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/LDPlayerController.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDComponentStorage.h"
#include "UI/LDControlSettings.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDStatBar.h"
#include "UI/LDTerms.h"
#include "UI/LDUIFonts.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIInks.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDWorkshopModel.h"
#include "LDAstraStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDUIPaint.h"
#include "Vision/LDWorldViewRelay.h"

using namespace LDBuildRing;
using LDRingPaint::FPainter;

namespace
{
// The approved comp's measures (design px at 1080p, Artifacts/Audits/LowLoadUI/_src/b2.html).
constexpr float WingEdge=36.f;            // the wings' outer margin
constexpr float WingWidth=600.f;
constexpr float HeadTop=134.f;        // the left wing's 构筑 header and the right wing's tab bar
constexpr float StatTop=180.f;        // the compact stat line
constexpr float StatHeight=32.f;
constexpr float WorkshopStatGap=6.f;
constexpr float TableTop=224.f;       // the first skill block
constexpr float RowGap=8.f;
constexpr float KeyCap=44.f;          // a block's key cap; its content starts at ContentX
constexpr float ContentX=60.f;
constexpr float SkillBlock=106.f;     // summary (0..56) over the card strip (62..98)
constexpr float StripTop=62.f;
constexpr float LockedBlock=44.f;
constexpr float CompactBlock=58.f;    // a skill block's summary alone, while the body's breakdown is open
constexpr float BodyBlock=58.f;
constexpr float StripTile=36.f;
// The damage breakdown under an open skill row (design px): rule, title, bar, rows.
constexpr float BreakdownPad=6.f;
constexpr float BreakdownTitle=44.f;
constexpr float BreakdownBar=12.f;
constexpr float BreakdownGap=10.f;
constexpr float BreakdownLine=26.f;
constexpr float BreakdownAmount=250.f;
float BreakdownBlock(const LDHUD::FDamageBreakdown& Shown)
{return BreakdownPad+BreakdownTitle+BreakdownBar+BreakdownGap+BreakdownLine*float(Shown.Rows.Num()+(Shown.PerSecondP2>0?1:0))+8.f;}
constexpr float StripPitch=40.f;
constexpr float StripRule=18.f;
constexpr float TabHeight=40.f;
constexpr float TabGap=6.f;
constexpr float BodyTop=188.f;        // the tab body's first line
constexpr float ActionLine=36.f;      // a tab body's first line of buttons
constexpr float BatchHead=36.f;
constexpr float OptionLineH=21.f;      // a sentence line on an open option, scaled with the text
constexpr int32 OptionLines=3;
constexpr float OptionInsetLeft=16.f,OptionInsetRight=12.f;
constexpr float OptionTextPx=16.f;
// An open option leads with its picture on a band of its stat's colour; the name, place and sentence stand under it.
constexpr float OptionPicture=76.f,OptionPictureSide=66.f;
constexpr float OptionHead=OptionPicture+42.f,OptionFootH=34.f;
constexpr float TagH=18.f,TagPitch=20.f;   // a face tag and a row of them
constexpr float SmallestPx=15.f;           // no text on the page goes under 15 design px
// An open option: its picture (76), its header (42), the sentence's three lines (they grow with the text), a row of tags (20) and the foot (34),
// so 125% text never runs the sentence into the tags.
float OptionHeight(float U,float F){return (OptionPicture+96.f)*U+OptionLines*OptionLineH*F;}
float OpenBatchHeight(float U,float F){return (BatchHead+6.f)*U+OptionHeight(U,F);}
constexpr float FoldedBatch=50.f;
constexpr float BatchGap=10.f;
constexpr float PageBar=30.f;
constexpr float LibraryGap=7.f;
constexpr float ShopRow=58.f;
// The 配方 tab: a recipe's line, the card squares at its right and the element help's table line.
constexpr float RecipeRow=78.f;
constexpr float RecipeGap=6.f;
constexpr float RecipeCard=42.f;
constexpr float ElementLine=46.f;
constexpr float ShopGap=6.f;
constexpr float HoverWidth=290.f;
// The 属性 tab (the approved mock A): the temporary strip, a group's heading, a row at most, the legend; its popover's width.
constexpr float SheetStrip=30.f;
constexpr float SheetHead=22.f;
constexpr float SheetRow=44.f;
constexpr float SheetLegend=34.f;
// The attributes' shape under the legend, and the smallest row it may squeeze the rows to.
constexpr float SheetShape=132.f;
constexpr float SheetRowLeast=34.f;
constexpr float SheetCardWidth=420.f;
constexpr int32 FullLines=12;          // detail and hover text wrap in full (no ellipsis) up to this many lines
constexpr float GroupHead=24.f;        // a library group's heading
constexpr float RingHub=39.f;          // the field marking menu's centre hub
constexpr float RingInner=68.f;        // generous negative-space moat outside the hub
constexpr float RingOuter=154.f;       // sleek annular outer rim (no pizza-slice wedge)
constexpr float RingArcRadius=164.f;   // single milestone progress arc outside each sector, ticked at the three tiers
constexpr float RingEdgePad=28.f;      // viewport clamp padding outside RingOuter
// The ring's hover detail (design px; rows scale with text): padding, row heights and the rule's wrap width.
constexpr float CalloutPadX=16.f;
constexpr float CalloutPadY=12.f;
constexpr float CalloutHeadRow=24.f;
constexpr float CalloutGainRow=27.f;
constexpr float CalloutDivider=12.f;
constexpr float CalloutKsRow=19.f;
constexpr float CalloutRuleRow=17.f;
constexpr float CalloutRuleWrap=232.f;
constexpr double RingOpenTime=.115;    // cursor-outward bloom
constexpr double RingCloseTime=.082;   // inward collapse on key release
constexpr double RingConfirmTime=.22;  // server-confirmed point pop & arc shimmer
constexpr double RingTierTime=.48;     // restrained milestone unlock wave
constexpr double FlyTime=.8;           // arriving points' flight to the chip, which they knock
// Motion (seconds): the wings slide in from their edges and the batches deal; nothing holds back a click or a key.
constexpr double OpenTime=.16;
constexpr double CloseTime=.12;
constexpr double TabTime=.14;
constexpr double BornTime=.18;
constexpr double PulseTime=.45;
constexpr double DealTime=.16;
constexpr double DealStagger=.03;
constexpr float SlideBy=48.f;          // the wings' slide from (and back to) their edges
// Cards and confirmed changes (painted over a page that already shows the new state).
constexpr double LiftTime=.10;         // a hovered card rising, or settling back
constexpr float LiftBy=6.f;
constexpr double HoverCueGap=.045;
constexpr double FlightTime=.32;       // a card's picture to its new place, then the place's ring
constexpr double LandTime=.42;
constexpr int32 MostFlights=8;
constexpr double GhostTime=.2;         // the options of a batch that left
constexpr double StampTime=.16;        // 已买 coming down
constexpr double FlipTime=.2;          // one shelf item turning over, and the next one's delay
constexpr double FlipStagger=.045;
constexpr double RedrawTime=.16;       // A5: one rerolled card turning over, the next one this much later
constexpr double RedrawStagger=.05;
constexpr double RedrawSweep=.42;      // the gold sweep over a redrawn card that completes a recipe at once
constexpr double ShakeTime=.3;
// A recipe completing, inside its row: the gold line round the row, the icon turning over (half and half) and its name with it,
// then the link between its cards. A new bolt shape every LinkBeat.
constexpr double TraceTime=.68;
constexpr double TurnDelay=.16;
constexpr double TurnHalf=.15;
constexpr double TurnBack=.28;
constexpr double LinkDelay=.43;
constexpr double RecipeTime=1.6;
constexpr double LinkBeat=.07;
// A card that completes a recipe: the seconds its light takes round the edge, and how fast the row it is held over is drawn.
constexpr double JoinLap=2.2;
constexpr double JoinTrace=.28;
constexpr double SentMemory=2.;
constexpr double ChipDimTime=.2;
constexpr double ChipWakeTime=.3;
constexpr float ChipQuietAlpha=.38f;
// The tree under a row (the approved mock B · 树形): its width, padding, root line, node height and the branch's indent.
constexpr float TreeWidth=340.f;
constexpr float TreePad=10.f;
constexpr float TreeHead=34.f;
constexpr float TreeNode=40.f;
constexpr float TreeIndent=26.f;

FLinearColor ElementInk(ELDDemoElement Element)
{
    switch(Element)
    {
    case ELDDemoElement::Fire: return LDBroadcast::Fire;
    case ELDDemoElement::Water: return LDBroadcast::Water;
    case ELDDemoElement::Electric: return LDBroadcast::Shock;
    case ELDDemoElement::Chill: return LDBroadcast::Chill;
    case ELDDemoElement::Rot: return LDBroadcast::Rot;
    default: return LDBroadcast::Mute;
    }
}
// An element node's line for a card that lays the chosen element's ground: the ground and its life ("火场 · 4 秒").
FString GroundChoiceLine(const FLDDemoContentDefinitions* Content,FName Definition,ELDDemoElement Element)
{
    const FLDDemoCardDefinition* Card=LDHUD::CardDefinitionOf(Content,Definition);
    if(!Content||!Card||!Card->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Each){return Each.GetOp()==ELDDemoEffectOp::GroundMark;}))
    {return FString();}
    const ELDGroundStateKind Kind=LDCombatElements::GroundForElement(LDCombatElements::FromDemo(Element));
    const int64 LifeMs=FLDGroundTerms::From(Content->Parameters).Of(Kind).LifeMs;
    return FString::Printf(TEXT("%s · %s 秒"),LDTerms::GroundNames[int32(Kind)],*FString::SanitizeFloat(double(LifeMs)/1000.,0));
}
// The element a card carries (none for most): its strip colour.
ELDDemoElement CardElement(const FLDDemoContentDefinitions* Content,FName Definition)
{
    const FLDDemoCardDefinition* Card=LDHUD::CardDefinitionOf(Content,Definition);
    if(!Card){return ELDDemoElement::None;}
    const FLDDemoCardDefinition* Cards[]={Card};
    return LDCastLook::MainElement(LDCastLook::ElementsOf(Cards));
}
FBox2D Grow(const FBox2D& Box,float By){return FBox2D(Box.Min-FVector2D(By,By),Box.Max+FVector2D(By,By));}
// A rounded rectangle's outline, clockwise from the top-left corner, closed (its first point repeated at the end).
TArray<FVector2D> RoundRect(const FBox2D& Box,float Radius,int32 Segments=5)
{
    const float R=FMath::Clamp(Radius,0.f,float(FMath::Min(Box.GetSize().X,Box.GetSize().Y))*.5f);
    const FVector2D Corners[4]={FVector2D(Box.Min.X+R,Box.Min.Y+R),FVector2D(Box.Max.X-R,Box.Min.Y+R),
        FVector2D(Box.Max.X-R,Box.Max.Y-R),FVector2D(Box.Min.X+R,Box.Max.Y-R)};
    TArray<FVector2D> Out;
    for(int32 Corner=0;Corner<4;++Corner)
    {
        const float From=180.f+90.f*Corner;
        for(int32 Index=0;Index<=Segments;++Index)
        {
            const float T=FMath::DegreesToRadians(From+90.f*Index/Segments);
            Out.Add(Corners[Corner]+FVector2D(FMath::Cos(T),FMath::Sin(T))*R);
        }
    }
    const FVector2D First=Out[0];
    Out.Add(First);
    return Out;
}
FBox2D BoxAt(FVector2D Min,FVector2D Size){return FBox2D(Min,Min+Size);}
// The library grid's height (design px) at Columns cells of Cell: per run of a group, its heading and its lines of cells.
float LibraryHeight(const TArray<FCard>& Hand,int32 Columns,float Cell)
{
    float H=0.f;
    int32 Run=0;
    for(int32 Index=0;Index<=Hand.Num();++Index)
    {
        if(Index>0&&(Index==Hand.Num()||Hand[Index].Group!=Hand[Index-1].Group))
        {
            H+=GroupHead+FMath::DivideAndRoundUp(Run,Columns)*(Cell+LibraryGap);
            Run=0;
        }
        ++Run;
    }
    return H;
}
// A windup as the table writes it: 瞬发, 0.35 秒, 0.4 秒, 1 秒.
FString WindupText(int64 Ms)
{
    if(Ms<=0){return TEXT("瞬发");}
    if(Ms%1000==0){return FString::Printf(TEXT("%lld 秒"),Ms/1000);}
    return Ms%100==0?FString::Printf(TEXT("%.1f 秒"),double(Ms)/1000.):FString::Printf(TEXT("%.2f 秒"),double(Ms)/1000.);
}
// Motion: an ease-out of the time since At over Duration (1 when At is unset or past).
float EaseSince(double Now,double At,double Duration)
{
    if(At<0.){return 1.f;}
    const float T=FMath::Clamp(float((Now-At)/Duration),0.f,1.f);
    return 1.f-FMath::Square(1.f-T);
}
// A short emphasis after At: 1 then fading to 0 over Duration.
float PulseSince(double Now,double At,double Duration)
{
    if(At<0.){return 0.f;}
    const float T=float((Now-At)/Duration);
    return T<0.f||T>=1.f?0.f:FMath::Square(1.f-T);
}
// The board's smoked glass, the field ring's materials: a cool deep tint that lifts toward the top, an ice rim catching light,
// ember only where the player acts.
namespace Glass
{
const FLinearColor Deep=LDInk::GlassDeep;
const FLinearColor Lift=LDInk::GlassLift;
const FLinearColor Ice=LDInk::GlassIce;
const FLinearColor Mist=LDInk::GlassMist;
const FLinearColor Dim=LDInk::GlassDim;
const FLinearColor Ember=LDInk::GlassEmber;
// A panel: rounded, lit from its top edge, with a hairline rim that firms up and whitens as Lit rises (hover, selection).
void Panel(FPainter& P,const FBox2D& Box,float U,float Lit=0.f,float Radius=8.f,float Alpha=1.f)
{
    const float R=Radius*U;
    TArray<FVector2D> Shape=RoundRect(Box,R);
    TArray<FVector2D> Fill=Shape;Fill.Pop();
    const float Top=float(Box.Min.Y),H=FMath::Max(1.f,float(Box.GetSize().Y));
    P.FillShaded(Fill,[&](FVector2D At)
    {
        const float T=FMath::Clamp((float(At.Y)-Top)/H,0.f,1.f);
        return LDRingPaint::Mix(Lift,Deep,FMath::Lerp(.45f,1.f,T)).CopyWithNewOpacity(FMath::Lerp(.62f,.74f,T)*Alpha);
    });
    P.Stroke(Shape,FMath::Lerp(1.f,1.6f,Lit)*U,Ice.CopyWithNewOpacity(FMath::Lerp(.09f,.92f,Lit)*Alpha));
    // The sheen along the top edge, brightest in the middle.
    const float Y=Top+1.f*U;
    const FVector2D Mid(Box.GetCenter().X,Y);
    P.Stroke({FVector2D(Box.Min.X+R,Y),Mid},1.f*U,Ice.CopyWithNewOpacity(0.f),false,Ice.CopyWithNewOpacity(.2f*Alpha));
    P.Stroke({Mid,FVector2D(Box.Max.X-R,Y)},1.f*U,Ice.CopyWithNewOpacity(.2f*Alpha),false,Ice.CopyWithNewOpacity(0.f));
}
// A rim alone, round-cornered.
void Rim(FPainter& P,const FBox2D& Box,float U,float Width,const FLinearColor& Color,float Radius=8.f)
{
    P.Stroke(RoundRect(Box,Radius*U),Width*U,Color);
}
// A pill button; returns the ink of its content (dim when it cannot act).
FLinearColor Pill(FPainter& P,const FBox2D& Box,float U,bool bHot,bool bOff,const FLinearColor& Accent=Ice,bool bReady=false)
{
    const float R=float(Box.GetSize().Y)*.5f/FMath::Max(U,.01f);
    TArray<FVector2D> Fill=RoundRect(Box,R*U,6);Fill.Pop();
    P.Fill(Fill,bReady?Accent.CopyWithNewOpacity(.16f):Deep.CopyWithNewOpacity(.55f));
    Rim(P,Box,U,bHot?1.5f:1.f,Accent.CopyWithNewOpacity(bHot?.9f:bReady?.7f:.16f),R);
    return bOff?Dim:bReady||bHot?Accent:Ice.CopyWithNewOpacity(.9f);
}
}
// The chip's ring key label (C).
FString RingKeyLabel(const FString& Key){return Key.IsEmpty()?FString(TEXT("C")):Key;}
TArray<FVector2D> RectOf(const FBox2D& Box){return {Box.Min,FVector2D(Box.Max.X,Box.Min.Y),Box.Max,FVector2D(Box.Min.X,Box.Max.Y)};}
// The broadcast lean of chips and tabs: the top-left corner cut in by Left, the bottom-right by Right.
TArray<FVector2D> Lean(const FBox2D& Box,float Left,float Right)
{
    return {FVector2D(Box.Min.X+Left,Box.Min.Y),FVector2D(Box.Max.X,Box.Min.Y),FVector2D(Box.Max.X-Right,Box.Max.Y),FVector2D(Box.Min.X,Box.Max.Y)};
}
// A body card's cut top-right corner.
TArray<FVector2D> Cut(const FBox2D& Box,float By)
{
    return {Box.Min,FVector2D(Box.Max.X-By,Box.Min.Y),FVector2D(Box.Max.X,Box.Min.Y+By),Box.Max,FVector2D(Box.Min.X,Box.Max.Y)};
}
// A square rule of Width inside Box.
void Frame(FPainter& P,const FBox2D& Box,float Width,const FLinearColor& Color)
{
    const float W=FMath::Min(Width,float(FMath::Min(Box.GetSize().X,Box.GetSize().Y))*.5f);
    P.Fill(RectOf(FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+W))),Color);
    P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Max.Y-W),Box.Max)),Color);
    P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Min.Y+W),FVector2D(Box.Min.X+W,Box.Max.Y-W))),Color);
    P.Fill(RectOf(FBox2D(FVector2D(Box.Max.X-W,Box.Min.Y+W),FVector2D(Box.Max.X,Box.Max.Y-W))),Color);
}
bool Touches(const FBox2D& A,const FBox2D& B){return A.Min.X<B.Max.X-.5&&B.Min.X<A.Max.X-.5&&A.Min.Y<B.Max.Y-.5&&B.Min.Y<A.Max.Y-.5;}
// The page's faces at a design px size times Scale (local units per design px): Source Han Sans Regular, Bold and Heavy, and
// the condensed italic figure face of numbers and keys.
enum class EFace : uint8 { Regular, Bold, Heavy, Figure };
FSlateFontInfo Face(EFace Kind,float DesignPx,float Scale)
{
    // 1 pt = 4/3 px: a design px size reads at 0.75 pt.
    const float Points=FMath::Max(1.f,DesignPx*.75f*Scale);
    switch(Kind)
    {
    case EFace::Regular: return LDUIFonts::Font(LDUIFonts::ERole::Body,Points);
    case EFace::Figure: return LDUIFonts::Font(LDUIFonts::ERole::Figure,Points);
    case EFace::Heavy:
    {
        FSlateFontInfo Font=LDUIFonts::Font(LDUIFonts::ERole::Strong,Points);
        Font.TypefaceFontName=FName(TEXT("Heavy"));
        return Font;
    }
    default: return LDUIFonts::Font(LDUIFonts::ERole::Strong,Points);
    }
}
float WidthOf(const FString& Text,const FSlateFontInfo& Font){return float(LDRingPaint::Measure(Text,Font).X);}
// One line of Text inside Width, ellipsised.
FString OneLine(const FString& Text,const FSlateFontInfo& Font,float Width)
{
    const TArray<FString> Lines=LDRingPaint::Wrap(Text,Font,Width,1);
    return Lines.IsEmpty()?FString():Lines[0];
}
// The largest size from Points down to MinPoints at which Text fits Width (a name shrinks before it is ellipsised).
FSlateFontInfo FitFace(const FString& Text,EFace Kind,float Points,float MinPoints,float F,float Width)
{
    for(float Size=Points;Size>MinPoints;Size-=1.f)
    {
        const FSlateFontInfo Font=Face(Kind,Size,F);
        if(WidthOf(Text,Font)<=Width){return Font;}
    }
    return Face(Kind,MinPoints,F);
}
// The attributes a stat's points raise, with their current values (the stat row's grey line).
FString StatLine(TConstArrayView<FDerived> Derived,int32 Stat)
{
    TArray<FString> Parts;
    for(const FDerived& Row:Derived){if(Row.Source==Stat){Parts.Add(Row.Name+TEXT(" ")+Row.Value);}}
    return FString::Join(Parts,TEXT(" "));
}
// Seconds as the table writes them: 7 秒, 6.5 秒.
FString Seconds(int64 Ms)
{
    return Ms%1000==0?FString::Printf(TEXT("%lld 秒"),Ms/1000):FString::Printf(TEXT("%.1f 秒"),double(Ms)/1000.);
}
FString Points(int64 P2){return FString::Printf(TEXT("%lld"),(P2+50)/100);}
// A card sentence's ink by run (LDHUD::CardRuns): an element in its HUD colour, an effect by its family.
FLinearColor CardInk(LDHUD::ECardInk Ink)
{
    switch(Ink)
    {
    case LDHUD::ECardInk::Fire: return LDBroadcast::Fire;
    case LDHUD::ECardInk::Water: return LDBroadcast::Water;
    case LDHUD::ECardInk::Shock: return LDBroadcast::Shock;
    case LDHUD::ECardInk::Chill: return LDBroadcast::Chill;
    case LDHUD::ECardInk::Rot: return LDBroadcast::Rot;
    case LDHUD::ECardInk::Damage: return LDInk::CardDamage;
    case LDHUD::ECardInk::Control: return LDInk::CardControl;
    case LDHUD::ECardInk::Guard: return LDInk::CardGuard;
    case LDHUD::ECardInk::Move: return LDInk::CardMove;
    case LDHUD::ECardInk::Stat: return LDInk::CardStat;
    // A formula line's attributes (LDHUD::FormulaRuns), each in its own colour.
    case LDHUD::ECardInk::AttackDamage: return LDHUDStyle::StatAttackDamage;
    case LDHUD::ECardInk::AbilityPower: return LDHUDStyle::StatAbilityPower;
    case LDHUD::ECardInk::Health: return LDHUDStyle::StatHealth;
    case LDHUD::ECardInk::Resist: return LDHUDStyle::StatResist;
    case LDHUD::ECardInk::AttackSpeed: return LDHUDStyle::StatAttackSpeed;
    case LDHUD::ECardInk::MoveSpeed: return LDHUDStyle::StatMoveSpeed;
    case LDHUD::ECardInk::Haste: return LDHUDStyle::StatHaste;
    case LDHUD::ECardInk::Crit: return LDHUDStyle::StatCrit;
    // P1-E: a 折算 badge inside the existing formula text (LDHUD::FoldBadge), high-contrast amber; no new widget.
    case LDHUD::ECardInk::Fold: return LDHUDStyle::FoldAmber;
    default: return Glass::Ice;
    }
}
// The 属性 tab's source colours (the approved mock): 基础 grey, 等级 white, 加点 orange, 牌 blue, the DEV layer violet, 临时 cyan.
const FLinearColor SheetCyan=LDInk::SourceNow;
FLinearColor SheetInk(LDHUD::EStatSource Source)
{
    switch(Source)
    {
    case LDHUD::EStatSource::Base: return LDInk::SourceBase;
    case LDHUD::EStatSource::Level: return LDInk::SourceLevel;
    case LDHUD::EStatSource::Points: return LDBroadcast::Orange;
    case LDHUD::EStatSource::Cards: return LDInk::SourceCards;
    case LDHUD::EStatSource::Dev: return LDInk::CardControl;
    default: return SheetCyan;
    }
}
// The temporary share's stripes: 45-degree strokes every Step across Box, clipped to its sides.
void Stripes(FPainter& P,const FBox2D& Box,float Step,float Width,const FLinearColor& Color)
{
    const float X0=float(Box.Min.X),X1=float(Box.Max.X),Y0=float(Box.Min.Y),Y1=float(Box.Max.Y),H=Y1-Y0;
    for(float K=X0-H;K<X1;K+=FMath::Max(Step,1.f))
    {
        const float A=FMath::Max(K,X0),B=FMath::Min(K+H,X1);
        if(B>A){P.Stroke({FVector2D(A,Y1-(A-K)),FVector2D(B,Y1-(B-K))},Width,Color);}
    }
}
// One line of a card sentence, run by run: a thing sits on a soft chip.
void PaintCardLine(FPainter& P,const TArray<LDHUD::FCardRun>& Runs,FVector2D At,const FSlateFontInfo& Font,float U)
{
    float X=float(At.X);
    for(const LDHUD::FCardRun& Run:Runs)
    {
        const FVector2D Size=LDRingPaint::Measure(Run.Text,Font);
        const FLinearColor Ink=CardInk(Run.Ink);
        const bool bThing=Run.Ink==LDHUD::ECardInk::Thing;
        if(bThing)
        {
            X+=3.f*U;
            P.Fill(RoundRect(FBox2D(FVector2D(X-3.f*U,At.Y+1.f*U),FVector2D(X+Size.X+3.f*U,At.Y+Size.Y-1.f*U)),4.f*U),Glass::Ice.CopyWithNewOpacity(.16f));
        }
        if(Run.Ink==LDHUD::ECardInk::Element)
        {
            // Any element: each glyph in the next element's colour.
            static const FLinearColor Cycle[]={LDBroadcast::Fire,LDBroadcast::Water,LDBroadcast::Shock,LDBroadcast::Chill,LDBroadcast::Rot};
            float GX=X;
            for(int32 Glyph=0;Glyph<Run.Text.Len();++Glyph)
            {
                const FString One=Run.Text.Mid(Glyph,1);
                GX+=float(P.Text(One,FVector2D(GX,At.Y),Font,Cycle[Glyph%UE_ARRAY_COUNT(Cycle)]).X);
            }
        }
        else{P.Text(Run.Text,FVector2D(X,At.Y),Font,Ink);}
        X+=float(Size.X)+(bThing?3.f*U:0.f);
    }
}
// Runs on at most MaxLines lines of Width: it breaks between glyphs of plain text (a run of ASCII figures stays whole) and
// around whole terms, so a term keeps its ink; closing punctuation never opens a line; what does not fit ends the last line
// with an ellipsis.
TArray<TArray<LDHUD::FCardRun>> WrapRuns(const TArray<LDHUD::FCardRun>& Runs,const FSlateFontInfo& Font,float Width,int32 MaxLines,float U)
{
    struct FUnit{LDHUD::FCardRun Run;float W;};
    TArray<FUnit> Units;
    for(const LDHUD::FCardRun& Run:Runs)
    {
        if(Run.bTerm){Units.Add({Run,float(LDRingPaint::Measure(Run.Text,Font).X)+(Run.Ink==LDHUD::ECardInk::Thing?6.f*U:0.f)});continue;}
        for(int32 Glyph=0;Glyph<Run.Text.Len();)
        {
            int32 Span=1;
            const auto IsAscii=[](TCHAR C){return C>TEXT(' ')&&C<128;};
            if(IsAscii(Run.Text[Glyph])){while(Glyph+Span<Run.Text.Len()&&IsAscii(Run.Text[Glyph+Span])){++Span;}}
            LDHUD::FCardRun One;One.Text=Run.Text.Mid(Glyph,Span);
            Units.Add({One,float(LDRingPaint::Measure(One.Text,Font).X)});
            Glyph+=Span;
        }
    }
    TArray<TArray<LDHUD::FCardRun>> Lines;Lines.AddDefaulted();
    float LineW=0.f;
    for(const FUnit& Unit:Units)
    {
        const bool bClosing=!Unit.Run.bTerm&&FString(TEXT("，。、；：！？）」…")).Contains(Unit.Run.Text);
        if(LineW+Unit.W>Width&&!Lines.Last().IsEmpty()&&!bClosing)
        {
            if(Lines.Num()>=MaxLines)
            {
                LDHUD::FCardRun Ellipsis;Ellipsis.Text=TEXT("…");Lines.Last().Add(Ellipsis);
                break;
            }
            Lines.AddDefaulted();LineW=0.f;
        }
        TArray<LDHUD::FCardRun>& Line=Lines.Last();
        if(!Unit.Run.bTerm&&!Line.IsEmpty()&&!Line.Last().bTerm){Line.Last().Text+=Unit.Run.Text;}
        else{Line.Add(Unit.Run);}
        LineW+=Unit.W;
    }
    return Lines;
}
// A card sentence on at most MaxLines lines of Width (WrapRuns), its terms in their inks.
void PaintCardSentence(FPainter& P,const FString& Text,FVector2D At,const FSlateFontInfo& Font,float Width,int32 MaxLines,float LineH,float U)
{
    const TArray<TArray<LDHUD::FCardRun>> Lines=WrapRuns(LDHUD::CardRuns(Text),Font,Width,MaxLines,U);
    for(int32 Index=0;Index<Lines.Num();++Index){PaintCardLine(P,Lines[Index],At+FVector2D(0.,LineH*Index),Font,U);}
}
// The foot's ink: gold for a recipe completed, cyan for one a card short, the ember of a refusal, mist for where it goes.
FLinearColor RadarInk(ERadar Kind)
{
    switch(Kind)
    {
    case ERadar::Refused: return Glass::Ember;
    case ERadar::Completes: return LDBroadcast::Gold;
    case ERadar::OneAway: return SheetCyan;
    default: return Glass::Mist;
    }
}
float TagWidth(const FString& Text,float U,float F){return WidthOf(Text,Face(EFace::Bold,SmallestPx*U/F,F))+8.f*U;}
void PaintTag(FPainter& P,const FString& Text,float X,float Y,const FLinearColor& Ink,float U,float F)
{
    const FSlateFontInfo Font=Face(EFace::Bold,SmallestPx*U/F,F);
    const FBox2D Box=BoxAt(FVector2D(X,Y),FVector2D(TagWidth(Text,U,F),TagH*U));
    P.Fill(RoundRect(Box,3.f*U),Ink.CopyWithNewOpacity(.16f));
    P.Text(Text,Box.GetCenter(),Font,Ink,FVector2D(.5,.5));
}
const FLinearColor ScaleTagInk=LDInk::ScaleTag,CostTagInk=LDInk::CostTag;
// A face's tags in Rows rows ending at Bottom: what raises the card from the left, what it costs from the right. Its costs come
// first when the room runs out, its exclusions last; the hover holds what did not fit.
void PaintTags(FPainter& P,const LDHUD::FCardQuickTags& Tags,float X0,float X1,float Bottom,int32 Rows,float U,float F)
{
    const float Gap=4.f*U;
    // One row holds both when they fit.
    float All=0.f;
    for(const TArray<FString>* Each:{&Tags.ScaleTags,&Tags.CostTags}){for(const FString& Tag:*Each){All+=TagWidth(Tag,U,F)+Gap;}}
    if(All-Gap<=X1-X0){Rows=1;}
    struct FRow{float Left,Right;};
    TArray<FRow> Free;Free.Init(FRow{X0,X1},Rows);
    const auto Put=[&](const FString& Tag,bool bCost)
    {
        const float W=TagWidth(Tag,U,F);
        // With two rows the raises take the upper one and the costs the lower; either borrows the other's room.
        for(int32 Try=0;Try<Rows;++Try)
        {
            FRow& Row=Free[bCost?Try:Rows-1-Try];
            if(Row.Right-Row.Left<W){continue;}
            const float X=bCost?Row.Right-W:Row.Left;
            PaintTag(P,Tag,X,Bottom-TagH*U-float(&Row-Free.GetData())*TagPitch*U,bCost?CostTagInk:ScaleTagInk,U,F);
            if(bCost){Row.Right=X-Gap;}
            else{Row.Left=X+W+Gap;}
            return;
        }
    };
    for(const FString& Tag:Tags.CostTags){Put(Tag,true);}
    for(const FString& Tag:Tags.ScaleTags){Put(Tag,false);}
}
// The small painted marks: a fold triangle (open points down), a check and a cross.
void PaintFold(FPainter& P,FVector2D Centre,float Size,bool bOpen,const FLinearColor& Color)
{
    const float H=Size*.5f;
    if(bOpen){P.Fill({Centre+FVector2D(-H,-H*.6f),Centre+FVector2D(H,-H*.6f),Centre+FVector2D(0.,H*.6f)},Color);}
    else{P.Fill({Centre+FVector2D(-H*.6f,-H),Centre+FVector2D(H*.6f,0.),Centre+FVector2D(-H*.6f,H)},Color);}
}
void PaintCheck(FPainter& P,FVector2D Min,float Size,bool bYes,const FLinearColor& Color)
{
    const float S=Size,W=FMath::Max(2.f,S*.14f);
    if(bYes){P.Stroke({Min+FVector2D(S*.12f,S*.52f),Min+FVector2D(S*.4f,S*.8f),Min+FVector2D(S*.9f,S*.18f)},W,Color);}
    else{P.Stroke({Min+FVector2D(S*.18f,S*.18f),Min+FVector2D(S*.82f,S*.82f)},W,Color);P.Stroke({Min+FVector2D(S*.82f,S*.18f),Min+FVector2D(S*.18f,S*.82f)},W,Color);}
}
// The host form a card goes on: a build card sits on a (crafted) skill row.
ELDCardForm HostFormOf(ELDCardForm Form){return Form==ELDCardForm::Build?ELDCardForm::Skill:Form;}
// An element build card also goes on the body row (its element on the basics, LDSkillCraft::SitsOnBody).
bool SitsOnBodyIn(const FLDDemoContentDefinitions* Content,FName Definition)
{
    const FLDDemoCardDefinition* Card=LDHUD::CardDefinitionOf(Content,Definition);
    return Card&&LDSkillCraft::SitsOnBody(*Card);
}
// The painted line icons of the page's buttons (no text): reroll, stash, the batches' stack, the library's tray, the stats'
// pentagon, the shop's bag, the respec's turn and pentagon. Size is the icon's height in local units.
enum class EIcon : uint8 { Reroll, Stash, Stack, Tray, Radar, Bag, Reset, Recipe };
float IconWidth(EIcon Icon){return Icon==EIcon::Tray?1.1f:Icon==EIcon::Bag?.9f:1.f;}
void PaintIcon(FPainter& P,EIcon Icon,FVector2D Min,float Size,const FLinearColor& Color)
{
    const float S=Size/20.f;
    const auto At=[&](float X,float Y){return Min+FVector2D(X*S,Y*S);};
    const float W=2.4f*S;
    const auto Circle=[&](FVector2D C,float R,float From,float To){return LDRingPaint::Arc(C,R,From,To,16);};
    switch(Icon)
    {
    case EIcon::Reroll:
        P.Stroke(Circle(At(10,10.5f),6.5f*S,30.f,320.f),W,Color);
        P.Stroke({At(16,2),At(16,7),At(11,7)},W,Color);
        break;
    case EIcon::Stash:
        P.Stroke({At(10,2),At(10,11)},W,Color);
        P.Stroke({At(6,7.5f),At(10,11.5f),At(14,7.5f)},W,Color);
        P.Stroke({At(3,12),At(3,17),At(17,17),At(17,12)},W,Color);
        break;
    case EIcon::Stack:
        P.Stroke(RectOf(FBox2D(At(7,2),At(19,17))),W,Color,true);
        P.Stroke({At(4,6),At(4,20),At(16,20)},W,Color);
        break;
    case EIcon::Tray:
        P.Stroke({At(2,9),At(5,2),At(17,2),At(20,9),At(20,18),At(2,18)},W,Color,true);
        P.Stroke({At(2,9),At(8,9),At(9,12),At(13,12),At(14,9),At(20,9)},W,Color);
        break;
    case EIcon::Radar:
    {
        P.Stroke({At(11,2),At(20,8.5f),At(16.6f,19),At(5.4f,19),At(2,8.5f)},W,Color,true);
        P.Fill({At(11,7),At(15.5f,10.3f),At(13.8f,15.5f),At(8.2f,15.5f),At(6.5f,10.3f)},Color);
        break;
    }
    case EIcon::Recipe:
        // Two cards joined by a spark.
        P.Stroke({At(1,9),At(8,9),At(8,18),At(1,18)},W,Color,true);
        P.Stroke({At(12,9),At(19,9),At(19,18),At(12,18)},W,Color,true);
        P.Stroke({At(4.5f,6),At(8,2),At(11,5.5f),At(15.5f,2.5f)},W,Color);
        break;
    case EIcon::Bag:
        P.Stroke({At(3,7),At(17,7),At(16,20),At(4,20)},W,Color,true);
        P.Stroke(Circle(At(10,6),3.f*S,-90.f,90.f),W,Color);
        P.Stroke({At(7,9),At(7,6)},W,Color);P.Stroke({At(13,9),At(13,6)},W,Color);
        break;
    case EIcon::Reset:
        P.Stroke(Circle(At(11,11),7.f*S,-150.f,170.f),W,Color);
        P.Stroke({At(5,1.5f),At(5,6.5f),At(10,6.5f)},W,Color);
        P.Fill({At(11,8),At(14.3f,10.4f),At(13,14.3f),At(9,14.3f),At(7.7f,10.4f)},Color);
        break;
    }
}
// Layers of this painter's order handed to the shared effects (LDFx), over everything painted so far.
LDUIPaint::FContext FxOver(FPainter& P,int32 Layers=1)
{
    P.Flush();
    const int32 First=P.Layer+1;
    P.Layer+=Layers;
    return LDUIPaint::FContext(P.Elements,First,P.Geometry,P.Opacity);
}
// Body painted moved, scaled and turned about Pivot. Only the drawing moves, and its text keeps its font sizes.
void PaintMoved(FPainter& P,FVector2D Pivot,const FWidgetTransform& By,TFunctionRef<void(FPainter&)> Body)
{
    P.Flush();
    const FVector2f Size(P.Geometry.GetLocalSize());
    const FVector2f At(float(Pivot.X)/FMath::Max(1.f,Size.X),float(Pivot.Y)/FMath::Max(1.f,Size.Y));
    const FGeometry Place=P.Geometry.MakeChild(Size,FSlateLayoutTransform(),By.ToSlateRenderTransform(),At);
    FPainter Moved(P.Elements,Place,P.Layer);
    Moved.Opacity=P.Opacity;
    Body(Moved);
    Moved.Flush();
    P.Layer=Moved.Layer;
}
// The gold of a completed recipe: its edge, name and link, and the pale heart of the link.
const FLinearColor RecipeGold=LDInk::RecipeGold,RecipePale=LDInk::RecipePale;
// A recipe's words, leaned about their own line: the drawing is sheared, because the imported CJK faces ignore a font's skew.
FVector2D PaintItalic(FPainter& P,const FString& Text,FVector2D At,const FSlateFontInfo& Font,const FLinearColor& Ink,FVector2D Align=FVector2D::ZeroVector)
{
    const FVector2D Size=LDRingPaint::Measure(Text,Font);
    PaintMoved(P,At+Size*(FVector2D(.5,.5)-Align),FWidgetTransform(FVector2D::ZeroVector,FVector2D(1.,1.),FVector2D(-12.,0.),0.f),
        [&](FPainter& Q){Q.Text(Text,At,Font,Ink,Align);});
    return Size;
}
// A recipe on a hover: its name leads unless the title already says it.
FString RecipeWords(const LDRecipeView::FFormed& Formed,const FString& Title)
{return Formed.Name.IsEmpty()||Formed.Name==Title?Formed.Effect:Formed.Name+TEXT("：")+Formed.Effect;}
// The first Share (0..1) of a path, by length.
TArray<FVector2D> PathTo(const TArray<FVector2D>& Path,float Share)
{
    if(Share>=1.f||Path.Num()<2){return Path;}
    double Whole=0.;
    for(int32 Index=0;Index+1<Path.Num();++Index){Whole+=FVector2D::Distance(Path[Index],Path[Index+1]);}
    double Left=Whole*FMath::Max(0.f,Share);
    TArray<FVector2D> Out{Path[0]};
    for(int32 Index=0;Index+1<Path.Num();++Index)
    {
        const double Step=FVector2D::Distance(Path[Index],Path[Index+1]);
        if(Step>=Left){Out.Add(FMath::Lerp(Path[Index],Path[Index+1],Step>0.?Left/Step:0.));break;}
        Out.Add(Path[Index+1]);Left-=Step;
    }
    return Out;
}
// Lightning along a path: a gold glow, its pale body and a white heart.
void PaintBolt(FPainter& P,const TArray<FVector2D>& Path,bool bHot,float Alpha,float U)
{
    P.Stroke(Path,(bHot?8.f:5.f)*U,RecipeGold.CopyWithNewOpacity((bHot?.32f:.2f)*Alpha));
    P.Stroke(Path,(bHot?2.8f:1.8f)*U,RecipePale.CopyWithNewOpacity(Alpha));
    P.Stroke(Path,1.f*U,LDBroadcast::White.CopyWithNewOpacity(Alpha));
}
// What a card not installed yet completes, for its hover: one line per recipe with the skills and cards it joins.
TArray<LDRecipeView::FFormed> JoinWords(const LDBuildRing::FView& Page,const TArray<LDRecipeView::FJoin>& Joins)
{
    TArray<LDRecipeView::FFormed> Out;
    for(const LDRecipeView::FJoin& Join:Joins)
    {
        if(Out.ContainsByPredicate([&Join](const LDRecipeView::FFormed& Each){return Each.Id==Join.Recipe.Id;})){continue;}
        TArray<FString> Places;
        for(const LDRecipeView::FJoin& Each:Joins)
        {
            if(Each.Recipe.Id!=Join.Recipe.Id||!Page.Hosts.IsValidIndex(Each.Host)){continue;}
            const FHost& Host=Page.Hosts[Each.Host];
            TArray<FString> Names;
            for(const int32 Face:Each.Recipe.Cards){if(Host.Cards.IsValidIndex(Face)){Names.Add(Host.Cards[Face].Name);}}
            Places.Add((Each.Host==0?FString(TEXT("本体")):TEXT("[")+Host.Key+TEXT("]"))+TEXT("「")+FString::Join(Names,TEXT("」「"))+TEXT("」"));
        }
        LDRecipeView::FFormed& Told=Out.Add_GetRef(Join.Recipe);
        Told.Name=TEXT("和 ")+FString::Join(Places,TEXT("、"))
            +(Join.Element==ELDDemoElement::None?FString():TEXT("，选")+LDHUD::ElementName(Join.Element))+TEXT(" 配成【")+Join.Recipe.Name+TEXT("】");
    }
    return Out;
}
FWidgetTransform ScaledBy(float Scale,float Degrees=0.f){return FWidgetTransform(FVector2D::ZeroVector,FVector2D(Scale,Scale),FVector2D::ZeroVector,Degrees);}
// A card's picture inside its part: an option (open or folded), a library cell and a shelf item.
FBox2D OptionTile(const FBox2D& Box,bool bOpen,float U)
{
    return bOpen?BoxAt(FVector2D(Box.GetCenter().X-OptionPictureSide*.5f*U,Box.Min.Y+5.f*U),FVector2D(OptionPictureSide,OptionPictureSide)*U):BoxAt(Box.Min+FVector2D(2.f,2.f)*U,FVector2D(36.f,36.f)*U);
}
FBox2D LibraryTile(const FBox2D& Box,float U)
{
    const bool bNamed=float(Box.GetSize().Y)>=80.f*U;
    const float Side=bNamed?54.f*U:FMath::Min(float(Box.GetSize().Y)-14.f*U,44.f*U);
    return BoxAt(FVector2D(Box.GetCenter().X-Side*.5f,bNamed?Box.Min.Y+8.f*U:Box.GetCenter().Y-Side*.5f),FVector2D(Side,Side));
}
FBox2D ShelfTile(const FBox2D& Box,float U){return BoxAt(Box.Min+FVector2D(8.f,8.f)*U,FVector2D(42.f,42.f)*U);}
bool IsLiftedKind(ULDWorkshop::EHit Kind)
{return Kind==ULDWorkshop::EHit::Option||Kind==ULDWorkshop::EHit::Hand||Kind==ULDWorkshop::EHit::Installed||Kind==ULDWorkshop::EHit::Shop;}

}

// Match overlays use the workshop's material without changing the paint of any workshop page.
void LDAstra::GlassPanel(const LDUIPaint::FContext& Paint,int32 Layer,const FBox2D& Box,float Lit,float Opacity)
{
    LDRingPaint::FPainter Painter(Paint.Elements,Paint.Geometry,Layer-1);
    Painter.Opacity=Paint.Opacity;
    Glass::Panel(Painter,Box,1.f,Lit,8.f,Opacity);
}

// ---- lifetime ------------------------------------------------------------------------------------------------------------

TSharedRef<SWidget> ULDWorkshop::RebuildWidget()
{
    if(!WidgetTree->RootWidget)
    {
        UCanvasPanel* Root=WidgetTree->ConstructWidget<UCanvasPanel>();
        Root->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        WidgetTree->RootWidget=Root;
        SetVisibility(ESlateVisibility::Collapsed);
    }
    return Super::RebuildWidget();
}
double ULDWorkshop::UiNow() const{return FPlatformTime::Seconds();}
bool ULDWorkshop::IsOpening() const
{
    const double Now=UiNow();
    return (IsOpen()&&OpenedAt>=0.&&Now-OpenedAt<OpenTime)||(!IsOpen()&&OpenAmount()>0.f)||Now<AnimUntil
        ||(BatchAt>=0.&&Now-BatchAt<DealTime+3*DealStagger)||IsRingAnimating();
}
bool ULDWorkshop::IsRingActive() const
{
    if(IsOpen()||!Latest.bShown||!Ring.bValid||Ring.Stats.IsEmpty()){return false;}
    if(bPinnedRing){return true;}
    if(Latest.bVeiled){return false;}
    if(const ALDPlayerController* PC=GetOwningPlayer<ALDPlayerController>())
    {
        const FKey Key=PC->BindingKey(TEXT("Details"));
        return Key.IsValid()&&PC->IsInputKeyDown(Key)&&!PC->IsWorldInputSuppressed();
    }
    return Latest.bStatRing;
}
void ULDWorkshop::FinishStatAllocation(bool bCommit)
{
    if(StatBar.IsValid()&&StatBar->StagedTotal()>0)
    {
        StatBar->FinishAllocationDraft(bCommit);
        Rebuild();
    }
}
bool ULDWorkshop::IsRingAnimating() const
{
    if(IsOpen()){return false;}
    const double Now=UiNow();
    if(RingOpenLinear>0.f&&RingOpenLinear<1.f){return true;}
    if(RingHubConfirmAt>=0.&&Now-RingHubConfirmAt<RingConfirmTime){return true;}
    for(int32 Index=0;Index<Ring.Stats.Num();++Index)
    {
        if(RingHover.IsValidIndex(Index)&&RingHover[Index]>.005f&&RingHover[Index]<.995f){return true;}
        if(RingShownPoints.IsValidIndex(Index)&&!FMath::IsNearlyEqual(RingShownPoints[Index],float(ConfirmedStatPoints(Index)),.02f)){return true;}
        if(RingConfirmAt.IsValidIndex(Index)&&RingConfirmAt[Index]>=0.&&Now-RingConfirmAt[Index]<RingConfirmTime){return true;}
        if(RingTierAt.IsValidIndex(Index)&&RingTierAt[Index]>=0.&&Now-RingTierAt[Index]<RingTierTime){return true;}
    }
    return false;
}
int32 ULDWorkshop::ConfirmedStatPoints(int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)){return 0;}
    if(!View0.bValid){return Ring.Stats[Stat].Points;}
    const int32 Base=LDHUD::StatPointsOf(View0,Ring.Stats[Stat].Id);
    const int32 Acked=(RingAckRevision!=0&&View0.BuildRevision<RingAckRevision&&RingAckBonus.IsValidIndex(Stat))?RingAckBonus[Stat]:0;
    return FMath::Max(0,Base+Acked);
}
int32 ULDWorkshop::ConfirmedTier(int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)||!Latest.Content){return 0;}
    return LDMilestones::TierFor(Latest.Content->Parameters.Milestone,ConfirmedStatPoints(Stat)+Ring.Stats[Stat].CardPoints);
}
FString ULDWorkshop::LostMilestones(const LDMilestones::FStatPoints& After) const
{
    if(!Latest.Content||!View0.bValid){return FString();}
    return LDHUD::MilestoneShift(Latest.Content->Parameters.Milestone,LDHUD::OwnMilestonePoints(View0,*Latest.Content),After,false);
}
bool ULDWorkshop::ConfirmLoss(FName Action,const FString& Lost,const FString& Again)
{
    // A change that loses a milestone tier asks once more: the first try names the tiers, the same action again within the
    // window commits it. Only the same change confirms: the action (with its target), the tiers it loses and the build it
    // was judged on all match.
    constexpr double ConfirmWindow=4.;
    const double Now=UiNow();
    const FString Key=FString::Printf(TEXT("%s|%llu|%s"),*Action.ToString(),(unsigned long long)(View0.bValid?View0.BuildRevision:0),*Lost);
    if(Lost.IsEmpty()||(ArmedLoss==Key&&Now-ArmedLossAt<=ConfirmWindow)){ArmedLoss.Reset();ArmedLossAt=-1.;return true;}
    ArmedLoss=Key;
    ArmedLossAt=Now;
    Tell(LDTerms::LossConfirm(Lost,Again));
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    return false;
}
bool ULDWorkshop::ConfirmChange(FName Action,const LDWorkshop::FBuildChange& Change,const TCHAR* Again)
{
    // The cards going back with it are named in the same line (counted by growth's rule, not only the card clicked).
    const FString Tail=LDWorkshop::ReturnedTail(Change.Returned);
    return ConfirmLoss(Action,Change.bApplies?Change.Lost:FString(),(Tail.IsEmpty()?FString():Tail.Mid(3)+TEXT(" · "))+Again);
}
LDProgression::FBuildContext ULDWorkshop::ChangeContext() const
{
    LDProgression::FBuildContext Context;
    Context.Stage=Latest.Stage;
    Context.LifePhase=View0.bValid?View0.LifePhase:ELDLifePhase::Unspawned;
    return Context;
}
LDWorkshop::FBuildChange ULDWorkshop::CardOnRowChange(FName Key,int32 Host,FName Replacing) const
{
    // The drop the card storage would commit (ULDComponentStorage::DropOn): a free place of the row, else on a full build the
    // replace drop on the named installed card.
    if(!Latest.Content||!View0.bValid||!Ring.Hosts.IsValidIndex(Host)){return LDWorkshop::FBuildChange();}
    const FLDCardInstanceView* Owned=LDHUD::FindCard(View0,Key);
    if(!Owned){return LDWorkshop::FBuildChange();}
    const LDHUD::EStorageColumn Column=Ring.Hosts[Host].Column;
    const TArray<LDHUD::FCardDrop> Drops=LDHUD::CardDrops(Key,View0,Latest.Content);
    const LDHUD::FCardDrop* Drop=LDHUD::FindDrop(Drops,Column,NAME_None);
    TArray<LDHUD::FCardDrop> Replaces;
    if(!Drop&&!Replacing.IsNone()&&!Owned->IsInstalled())
    {
        Replaces=LDHUD::ColumnReplaceDrops(Key,Column,View0,Latest.Content);
        Drop=Replaces.FindByPredicate([Replacing](const LDHUD::FCardDrop& Each){return Each.Replacing==Replacing;});
    }
    if(!Drop){return LDWorkshop::FBuildChange();}
    FLDCardTarget Target;
    Target.Kind=Drop->Kind;Target.Active=Drop->TargetId;
    Target.Element=Drop->Elements.IsEmpty()?ELDDemoElement::None:Drop->Elements[0];
    const uint16 ReplacedSerial=Drop->Replacing.IsNone()?0:LDHUD::CardSerial(Drop->Replacing);
    return LDWorkshop::InstallChange(View0,*Latest.Content,ChangeContext(),Owned->Serial,Target,ReplacedSerial);
}
int32 ULDWorkshop::RingAllocateStep(int32 Stat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)||Ring.Unspent<=0){return 1;}
    const FModifierKeysState Mods=FSlateApplication::IsInitialized()?FSlateApplication::Get().GetModifierKeys():FModifierKeysState();
    if(Mods.IsControlDown())
    {
        // Up to the stat's next milestone tier (installed cards' points count).
        const int32 Total=Ring.Stats[Stat].Points+Ring.Stats[Stat].CardPoints;
        const int32 Next=Ring.TierPoints[FMath::Clamp(Ring.Stats[Stat].Tier,0,LDMilestones::TopTier-1)];
        const int32 Needed=Next>Total?Next-Total:1;
        return int32(FMath::Min<int64>(Ring.Unspent,Needed));
    }
    if(Mods.IsShiftDown()){return LDStatSteps::ModifierStep(true,Ring.Unspent);}
    return 1;
}
float ULDWorkshop::OpenAmount() const
{
    // The wings slide in from their edges and fade in; on a close they slide back faster (taking no pointer meanwhile).
    if(!IsOpen())
    {
        if(ClosedAt<0.){return 0.f;}
        const float T=FMath::Clamp(float((UiNow()-ClosedAt)/CloseTime),0.f,1.f);
        return FMath::Square(1.f-T);
    }
    const float T=OpenedAt<0.?1.f:FMath::Clamp(float((UiNow()-OpenedAt)/OpenTime),0.f,1.f);
    return 1.f-FMath::Square(1.f-T);
}
void ULDWorkshop::Tell(const FString& Text) const{if(!Text.IsEmpty()&&Notify){Notify(Text);}}
void ULDWorkshop::TellRefusal(const FString& Text) const
{
    if(Text.IsEmpty()){return;}
    Tell(Text);
    LDWidgets::PlayCue(this,ELDAudioCue::UIReject);
}
FString ULDWorkshop::BuildKeyChip() const
{
    const bool bCanBuild=Latest.bShown&&!IsOpen()&&!Latest.bReadOnly;
    return bCanBuild&&!Latest.BuildKey.IsEmpty()?FString::Printf(TEXT("%s 构筑"),*Latest.BuildKey):FString();
}
bool ULDWorkshop::ChangesBuild(EHit Kind)
{
    // The read-only page (the field) still browses: tabs, pages, folds, trees, stash and the stat cells (field points are allowed).
    switch(Kind)
    {
    case EHit::Reroll: case EHit::Skip: case EHit::Option: case EHit::Hand: case EHit::Row: case EHit::Installed: case EHit::Choice:
    case EHit::Toggle: case EHit::Mark: case EHit::Sell: case EHit::Trade: case EHit::Respec: case EHit::Shop: case EHit::ShopRefresh:
        return true;
    default: return false;
    }
}
void ULDWorkshop::ApplyTextScale(float Scale){TextScale=FMath::Clamp(Scale,.5f,2.f);}
void ULDWorkshop::AllocationApplied(const FLDBuildReceipt& Receipt)
{
    LDWidgets::PlayCue(this,ELDAudioCue::UIAddPoint);
    const double Now=UiNow();
    RingHubConfirmAt=Now;
    const int32 Count=Ring.Stats.Num();
    if(Count<=0||Receipt.PointsSpent.Num()!=Count){return;}
    RingConfirmAt.SetNum(Count);
    RingTierAt.SetNum(Count);
    RingKnownTiers.SetNumZeroed(Count);
    RingAckBonus.SetNumZeroed(Count);
    if(Receipt.Header.Revisions.bHasBuild&&Receipt.Header.Revisions.BuildRevision>View0.BuildRevision)
    {
        RingAckRevision=FMath::Max<uint64>(RingAckRevision,Receipt.Header.Revisions.BuildRevision);
        for(int32 Stat=0;Stat<Count;++Stat){RingAckBonus[Stat]+=int32(Receipt.PointsSpent[Stat]);}
    }
    // A tier opened here sounds from the HUD milestone notice (LDHUD::MilestoneCue), with its toast.
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        if(Receipt.PointsSpent[Stat]==0){continue;}
        RingConfirmAt[Stat]=Now;
        const int32 Tier=ConfirmedTier(Stat);
        if(Tier>RingKnownTiers[Stat])
        {
            RingKnownTiers[Stat]=uint8(Tier);
            RingTierAt[Stat]=Now;
        }
    }
}

void ULDWorkshop::Present(const FInput& Input,const FGeometry*)
{
    const EMode Previous=Mode;
    if(Input.Match!=RingStateMatch)
    {
        RingStateMatch=Input.Match;
        bRingLatched=false;RingAnchorRaw=FVector2D(-1.,-1.);RingOpenLinear=0.f;
        RingHover.Reset();RingShownPoints.Reset();RingConfirmAt.Reset();RingTierAt.Reset();RingAckBonus.Reset();
        RingAckRevision=0;RingKnownTiers.Reset();bRingPointsSeeded=false;RingHubConfirmAt=-1.;LastHoveredRingStat=INDEX_NONE;
        bRingSounded=false;
    }
    // Points that arrive on the field fly from the own character to the chip: the earned total's rise, so an allocation in
    // the same view never hides a grant (a sale opens no flight: the page is open then).
    const int64 Earned=Input.Progression&&Input.Progression->bValid?LDWorldFeedback::PointsEarned(*Input.Progression):-1;
    if(Input.Match!=FlyMatch)
    {
        FlyMatch=Input.Match;Flies.Reset();
        Flights.Reset();Ghosts.Reset();RecipeRuns.Reset();MarkedRecipe=NAME_None;SoldAt.Reset();OldShelf.Reset();ShelfAt=-1.;Sent=FSent();
        RerollSent.Invalidate();RedrawnOffer.Invalidate();RedrawnOld.Reset();RedrawnAt=-1.;
    }
    else if(LastEarned>=0&&Earned>LastEarned&&Input.bShown&&Input.Mode==EMode::Closed)
    {
        if(const int64 Gain=Earned-LastEarned-FMath::Max<int64>(0,Input.QuietPoints);Gain>0){Flies.Add({Gain,UiNow(),Input.OwnScreen});}
        LDWidgets::PlayCue(this,ELDAudioCue::UIPointGain);
    }
    LastEarned=Earned;
    Mode=Input.bShown?Input.Mode:EMode::Closed;
    if(Previous!=EMode::Open&&Mode==EMode::Open)
    {
        OpenedAt=UiNow();ClosedAt=-1.;LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopOpen);
        bRingLatched=false;RingOpenLinear=0.f;
    }
    const bool bNewLife=Input.Match!=Latest.Match||(Input.Progression
        &&(Input.Progression->Life!=View0.Life||Input.Progression->LifePhase!=View0.LifePhase));
    if((Previous==EMode::Open&&Mode!=EMode::Open)||bNewLife)
    {
        Selected=NAME_None;Marked.Reset();bDragging=false;bPressing=false;DraggedOption=FHit();CloseTree();
        if(const TSharedPtr<SWidget> Widget=GetCachedWidget();Widget.IsValid()&&Widget->HasMouseCapture()
            &&FSlateApplication::IsInitialized()){FSlateApplication::Get().ReleaseAllPointerCapture();}
    }
    if(Previous==EMode::Open&&Mode!=EMode::Open)
    {
        ClosedAt=UiNow();
        LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);
    }
    Latest=Input;
    Latest.bStatRing|=bPinnedRing;
    if(Input.Progression){if(!LDHUD::SameProgression(View0,*Input.Progression)){View0=*Input.Progression;}}
    else if(View0.bValid){View0=FLDProgressionView();}
    const auto* PC=GetOwningPlayer<ALDPlayerController>();
    if(!Input.bShown||IsOpen()||!View0.bValid||(PC&&PC->IsWorldInputSuppressed())){FinishStatAllocation(false);}
    else if(!IsRingActive()){FinishStatAllocation(true);}
    // The hold-C ring sounds as it opens and as it closes (held key, pinned or panel state alike).
    if(const bool bRingNow=IsRingActive();bRingNow!=bRingSounded)
    {
        bRingSounded=bRingNow;
        LDWidgets::PlayCue(this,bRingNow?ELDAudioCue::UIRadialOpen:ELDAudioCue::UIRadialClose);
    }
    if(RingAckRevision!=0&&View0.bValid&&View0.BuildRevision>=RingAckRevision)
    {
        RingAckRevision=0;
        for(int32& Bonus:RingAckBonus){Bonus=0;}
    }
    Rebuild();
    // A tree whose option left its batch (taken, rerolled) or whose library copy is gone closes.
    if(Tree.Kind==FTree::EKind::Element&&(Tree.Offer.IsValid()
        ?!Ring.Batches.ContainsByPredicate([this](const FBatch& Each){return Each.Offer==Tree.Offer&&Each.Options.IsValidIndex(Tree.Option)&&Each.Options[Tree.Option].Id==Tree.Card;})
        :!LDHUD::FindCard(View0,Tree.Key))){CloseTree();}
    // The tab: on opening the batches when one waits, else the library; an emptied batches tab moves on to the library.
    // Nothing else takes focus.
    if(Ring.bValid&&IsOpen())
    {
        if(Previous!=EMode::Open){Tab=!Ring.Batches.IsEmpty()?ETab::Offers:ETab::Library;bTabManual=false;TabAt=-1.;BatchPage=0;TabPage=0;}
        else if(Tab==ETab::Offers&&Ring.Batches.IsEmpty()){SetTab(ETab::Library,false);}
    }
    if(Ring.bValid&&!Ring.Stats.IsEmpty())
    {
        const int32 Count=Ring.Stats.Num();
        const int32 OldHover=RingHover.Num(),OldConfirm=RingConfirmAt.Num(),OldTier=RingTierAt.Num();
        RingHover.SetNumZeroed(Count);
        RingConfirmAt.SetNum(Count);for(int32 Index=OldConfirm;Index<Count;++Index){RingConfirmAt[Index]=-1.;}
        RingTierAt.SetNum(Count);for(int32 Index=OldTier;Index<Count;++Index){RingTierAt[Index]=-1.;}
        RingKnownTiers.SetNumZeroed(Count);
        RingAckBonus.SetNumZeroed(Count);
        if(!bRingPointsSeeded||RingShownPoints.Num()!=Count||OldHover!=Count)
        {
            RingShownPoints.SetNum(Count);
            for(int32 Stat=0;Stat<Count;++Stat)
            {
                RingShownPoints[Stat]=float(ConfirmedStatPoints(Stat));
                RingKnownTiers[Stat]=uint8(ConfirmedTier(Stat));
            }
            bRingPointsSeeded=true;
        }
        else
        {
            // A tier reached waves once; a tier lost (a respec, an uninstall) is simply forgotten.
            const double Now=UiNow();
            for(int32 Stat=0;Stat<Count;++Stat)
            {
                const int32 Tier=ConfirmedTier(Stat);
                if(Tier>RingKnownTiers[Stat]){RingTierAt[Stat]=Now;}
                RingKnownTiers[Stat]=uint8(Tier);
            }
        }
    }
    bWantShown=Input.bShown&&Ring.bValid;
    ApplyVisibility();
}
void ULDWorkshop::ApplyVisibility()
{
    const ESlateVisibility Wanted=!bWantShown||Latest.bVeiled?ESlateVisibility::Collapsed:bTakesPointer?ESlateVisibility::Visible:ESlateVisibility::HitTestInvisible;
    if(GetVisibility()!=Wanted){SetVisibility(Wanted);}
    if(Latest.bVeiled&&(bPressing||bDragging))
    {
        // A press or drag under the veil is dropped, so its release cannot act on the hidden page; tab, page and selection stay.
        bPressing=false;bDragging=false;bDragFromRow=false;DraggedOption=FHit();PressHit=FHit();
        if(const TSharedPtr<SWidget> Widget=GetCachedWidget();Widget.IsValid()&&Widget->HasMouseCapture()
            &&FSlateApplication::IsInitialized()){FSlateApplication::Get().ReleaseAllPointerCapture();}
    }
    // The veiled page lays nothing out, so a ring released under it would keep its latch and open state: the next ring
    // would reuse the old centre and skip its own placement. The page's tab, page and selection stay.
    if(Latest.bVeiled){bRingLatched=false;RingOpenLinear=0.f;}
}
const FLDBuildPin* ULDWorkshop::LocalPin() const
{
    const ALDPlayerController* PC=GetOwningPlayer<ALDPlayerController>();
    return PC&&PC->Controls&&PC->Controls->GetBuildPin().IsSet()?&PC->Controls->GetBuildPin():nullptr;
}
void ULDWorkshop::Rebuild()
{
    FInputs In;
    In.Progression=&View0;In.Storage=&StorageView;In.Content=Latest.Content;In.Attributes=&Latest.Attributes;
    In.Stats=Latest.Stats;In.Keys=Latest.Keys;In.DashKey=Latest.DashKey;In.RestIndex=Latest.RestIndex;
    In.bCanShop=LDProgression::CommandGate(ELDBuildCommandKind::ShopBuy,{Latest.Stage,View0.LifePhase})==ELDGrowthReason::None;
    In.Unspent=StatBar.IsValid()&&View0.bValid?StatBar->EffectiveUnspent():FMath::Max<int64>(0,View0.UnspentPoints);
    if(StatBar.IsValid()&&Latest.Content)
    {
        const int32 Count=Latest.Content->StatsInDesignOrder().Num();
        In.Unspent=FMath::Max<int64>(0,In.Unspent-StatBar->StagedTotal());
        for(int32 Index=0;Index<Count;++Index){In.Points.Add(StatBar->EffectivePoints(Index)+StatBar->StagedPoints(Index));}
    }
    // The model is a pure function of these inputs: an unchanged sample keeps the last one. The library's own model follows
    // the view, the catalog and its unseen marks, so the marks stand in for it.
    const LDHUD::FStorageView* Library=Storage.IsValid()?&Storage->Model():nullptr;
    // P3-F: the closed page's batches are not on screen, so their CraftPreview waits (FInputs::bSkipBatchPreview); the key
    // holds it, so opening the page builds again with every preview. The live shield is compared apart (below).
    In.bSkipBatchPreview=!IsOpen();
    In.Pin=LocalPin();
    const FLDBuildPin ShownPin=In.Pin?*In.Pin:FLDBuildPin();
    LDHUD::FCardStats KeyStats=ModelKey.Stats,InStats=In.Stats;
    KeyStats.CurrentShieldP2.Reset();InStats.CurrentShieldP2.Reset();
    bool bSame=ModelKey.bBuilt&&ModelKey.Content==In.Content&&ModelKey.RestIndex==In.RestIndex&&ModelKey.bCanShop==In.bCanShop&&ModelKey.Unspent==In.Unspent
        &&ModelKey.bOwnStorage==(Library==nullptr)&&ModelKey.Points==In.Points&&KeyStats==InStats&&ModelKey.Keys==In.Keys
        &&ModelKey.bSkipBatchPreview==In.bSkipBatchPreview&&ModelKey.Pin==ShownPin
        &&ModelKey.DashKey==In.DashKey&&LDHUD::SameAttributes(ModelKey.Attributes,Latest.Attributes)&&LDHUD::SameProgression(ModelKey.View,View0);
    if(bSame&&Library)
    {
        bSame=Library->Stored.Num()==ModelKey.StoredCards.Num();
        for(int32 Index=0;bSame&&Index<Library->Stored.Num();++Index)
        {bSame=Library->Stored[Index].Card==ModelKey.StoredCards[Index]&&Library->Stored[Index].bFresh==ModelKey.StoredFresh[Index];}
    }
    // Only the live shield moved: the faces and formulas take it, but no option's fit can change (installing never reads the
    // shield), so the batches keep the fits of the last build instead of running CraftPreview again.
    const bool bShieldOnly=bSame&&ModelKey.Stats.CurrentShieldP2!=In.Stats.CurrentShieldP2;
    if(bSame&&!bShieldOnly){return;}
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_BuildModel);
        StorageView=Library?*Library:LDHUD::CardStorage(View0,Latest.Content);
        // PV-04: the pending cards' cost preview reads the permanent stats, projected fresh from this view (the memo is
        // keyed to the model serial, which moves only below) and kept for the new serial.
        bLastingMemo=false;
        In.Lasting=&LastingStats();
        const bool bVisiblePreviews=!In.bSkipBatchPreview;
        if(bShieldOnly){In.bSkipBatchPreview=true;}
        FView Next=Build(In);
        if(bShieldOnly&&bVisiblePreviews)
        {
            for(FBatch& Batch:Next.Batches)
            {
                const FBatch* Before=Ring.Batches.FindByPredicate([&Batch](const FBatch& Each){return Each.Offer==Batch.Offer;});
                for(int32 Index=0;Before&&Index<Batch.Options.Num();++Index)
                {
                    if(!Before->Options.IsValidIndex(Index)||Before->Options[Index].Id!=Batch.Options[Index].Id){continue;}
                    Batch.Options[Index].bFits=Before->Options[Index].bFits;Batch.Options[Index].Miss=Before->Options[Index].Miss;
                    Batch.Options[Index].Radar=Before->Options[Index].Radar;
                }
            }
            for(FShopItem& Item:Next.Shop)
            {
                const FShopItem* Before=Ring.Shop.FindByPredicate([&Item](const FShopItem& Each){return Each.Slot==Item.Slot&&Each.Id==Item.Id;});
                if(Before){Item.Radar=Before->Radar;}
            }
        }
        // What moved is told from the layout of the build shown until now, so only while that one is still laid out.
        const bool bMoves=!bShieldOnly&&IsOpen()&&!Latest.bVeiled&&ModelKey.bBuilt&&TrackMatch==Latest.Match&&LayoutModel==ModelSerial&&Layout.Right.bIsValid;
        FView Before;
        if(bMoves){Before=MoveTemp(Ring);}
        Ring=MoveTemp(Next);
        if(bMoves){TrackMoves(Before);}
        ++ModelSerial;
        LastingMemoModel=ModelSerial;
        ModelKey.bBuilt=true;ModelKey.View=View0;ModelKey.Content=In.Content;ModelKey.Attributes=Latest.Attributes;ModelKey.Stats=In.Stats;
        ModelKey.Keys=In.Keys;ModelKey.DashKey=In.DashKey;ModelKey.Points=In.Points;ModelKey.Unspent=In.Unspent;ModelKey.RestIndex=In.RestIndex;
        ModelKey.bOwnStorage=Library==nullptr;
        ModelKey.bCanShop=In.bCanShop;
        ModelKey.bSkipBatchPreview=!bVisiblePreviews;
        ModelKey.Pin=ShownPin;
        ModelKey.StoredCards.Reset();ModelKey.StoredFresh.Reset();
        if(Library){for(const LDHUD::FStoredView& Each:Library->Stored){ModelKey.StoredCards.Add(Each.Card);ModelKey.StoredFresh.Add(Each.bFresh);}}
    }
    TrackChanges();
    // A selection the view no longer holds is dropped (taken or consumed elsewhere).
    if(!Selected.IsNone()&&!Ring.Hand.ContainsByPredicate([this](const FCard& Card){return Card.Key==Selected;})){Selected=NAME_None;}
    Marked.RemoveAll([this](FName Key){return !Ring.Hand.ContainsByPredicate([Key](const FCard& Card){return Card.Keys.Contains(Key);});});
    // The shown order: the queue's order, then the stashed batches in the order they were stashed. A batch that left forgets
    // its stash and its fold.
    Stashed.RemoveAll([this](const FGuid& Id){return !Ring.Batches.ContainsByPredicate([&Id](const FBatch& Batch){return Batch.Offer==Id;});});
    for(auto It=Folded.CreateIterator();It;++It)
    {
        const FGuid Id=It.Key();
        if(!Ring.Batches.ContainsByPredicate([&Id](const FBatch& Batch){return Batch.Offer==Id;})){It.RemoveCurrent();}
    }
    Shown.Reset();
    for(int32 Index=0;Index<Ring.Batches.Num();++Index){if(!Stashed.Contains(Ring.Batches[Index].Offer)){Shown.Add(Index);}}
    for(const FGuid& Id:Stashed){Shown.Add(Ring.Batches.IndexOfByPredicate([&Id](const FBatch& Batch){return Batch.Offer==Id;}));}
    // The deal plays whenever a batch comes or goes.
    uint32 Key=uint32(Ring.Batches.Num());
    for(const FBatch& Batch:Ring.Batches){Key=HashCombine(Key,GetTypeHash(Batch.Offer));}
    if(Key!=BatchKey)
    {
        const bool bMore=Ring.Batches.Num()>0;
        BatchKey=Key;BatchAt=bMore?UiNow():-1.;
        if(bMore&&IsOpen()){LDWidgets::PlayCue(this,ELDAudioCue::UIOfferDeal);}
    }
}
bool ULDWorkshop::ShowsFormula() const
{
    return bPinnedFormula||(FSlateApplication::IsInitialized()&&FSlateApplication::Get().GetModifierKeys().IsAltDown());
}
int32 ULDWorkshop::KeyBatch() const
{
    const int32 From=BatchPages.IsValidIndex(BatchPage)?BatchPages[BatchPage]:0;
    for(int32 Place=0;Place<Layout.Batches.Num();++Place)
    {
        if(float(Layout.Batches[Place].GetSize().Y)>FoldedBatch*Layout.U+1.f){return From+Place;}
    }
    return INDEX_NONE;
}
bool ULDWorkshop::IsExpanded(int32 ShownIndex) const
{
    const FBatch* Batch=BatchOf(ShownIndex);
    if(!Batch){return false;}
    if(const bool* Choice=Folded.Find(Batch->Offer)){return *Choice;}
    // Every batch is open unless it was stashed (the layout folds the later ones when they do not fit).
    return !Stashed.Contains(Batch->Offer);
}
void ULDWorkshop::TrackChanges()
{
    // What changed since the last build: a skill's numbers, the capacity, the points and every card face that appeared or
    // gained a copy. The first build of a match only learns them.
    const double Now=UiNow();
    const bool bSeed=TrackMatch!=Latest.Match||LastInstalled<0;
    TrackMatch=Latest.Match;
    LastNumbers.SetNum(Ring.Hosts.Num());
    NumbersAt.SetNum(Ring.Hosts.Num());
    LastLooks.SetNum(Ring.Hosts.Num());
    bool bAny=false;
    bool bRecipe=false;
    for(int32 Index=0;Index<Ring.Hosts.Num();++Index)
    {
        const FHost& Host=Ring.Hosts[Index];
        // A row completing a recipe it did not have, its second as much as its first (not one losing a recipe).
        FHostLook& Look=LastLooks[Index];
        const bool bFormed=Host.Recipes.ContainsByPredicate([&Look](const LDRecipeView::FFormed& Each){return !Look.Recipes.Contains(Each.Id);});
        if(!bSeed&&bFormed)
        {
            // On the open page it starts once the card that completes it has landed, and the cue comes as the icon turns.
            if(IsOpen()&&!Latest.bVeiled)
            {
                const bool bArriving=Flights.ContainsByPredicate([Index](const FFlight& Each){return Each.Host==Index;});
                RecipeRuns.RemoveAll([Index](const FRecipeRun& Each){return Each.Host==Index;});
                FRecipeRun& Run=RecipeRuns.AddDefaulted_GetRef();
                Run.Host=Index;Run.At=Now+(bArriving?FlightTime:0.);Run.OldIcon=Look.IconId;Run.OldName=Look.Name;
            }
            else{bRecipe=true;}
        }
        Look.Recipes.Reset();Look.IconId=Host.IconId;Look.Name=Host.Name;
        for(const LDRecipeView::FFormed& Each:Host.Recipes){Look.Recipes.Add(Each.Id);}
        FHostNumbers& Last=LastNumbers[Index];
        if(bSeed){NumbersAt[Index]=-1.;}
        else if(Last.CostP2!=Host.CostP2||Last.CooldownMs!=Host.CooldownMs||Last.WindupMs!=Host.WindupMs){NumbersAt[Index]=Now;bAny=true;}
        Last.CostP2=Host.CostP2;Last.CooldownMs=Host.CooldownMs;Last.WindupMs=Host.WindupMs;
    }
    if(!bSeed&&LastInstalled!=Ring.Installed){InstalledAt=Now;bAny=true;}
    if(!bSeed&&LastUnspent!=Ring.Unspent){UnspentAt=Now;bAny=true;}
    if(!bSeed&&Ring.Batches.Num()>LastBatches&&!IsOpen()){KnockFieldChip();}
    LastInstalled=Ring.Installed;LastUnspent=Ring.Unspent;LastBatches=Ring.Batches.Num();
    TMap<FName,int32> Copies;
    for(const FHost& Host:Ring.Hosts){for(const FCard& Card:Host.Cards){Copies.Add(Card.Key,Card.Copies);}}
    for(const FCard& Card:Ring.Hand){Copies.Add(Card.Key,Card.Copies);}
    if(bSeed){BornAt.Reset();}
    else
    {
        for(const TPair<FName,int32>& Each:Copies)
        {
            const int32* Known=KnownCopies.Find(Each.Key);
            if(!Known||*Known<Each.Value){BornAt.Add(Each.Key,Now);bAny=true;}
        }
        for(auto It=BornAt.CreateIterator();It;++It){if(Now-It.Value()>PulseTime){It.RemoveCurrent();}}
    }
    KnownCopies=MoveTemp(Copies);
    if(bAny){AnimUntil=FMath::Max(AnimUntil,Now+PulseTime);}
    if(bRecipe){LDWidgets::PlayCue(this,ELDAudioCue::UIRecipe);}
}
void ULDWorkshop::SetTab(ETab Next,bool bManual)
{
    if(bManual){bTabManual=true;}
    if(Next==Tab){return;}
    PrevTab=Tab;Tab=Next;TabAt=UiNow();TabPage=0;
    AnimUntil=FMath::Max(AnimUntil,TabAt+TabTime);
}
const FBatch* ULDWorkshop::BatchOf(int32 ShownIndex) const
{
    return Shown.IsValidIndex(ShownIndex)&&Ring.Batches.IsValidIndex(Shown[ShownIndex])?&Ring.Batches[Shown[ShownIndex]]:nullptr;
}
const FOption* ULDWorkshop::OptionOf(const FHit& Hit) const
{
    const FBatch* Batch=Hit.Kind==EHit::Option?BatchOf(Hit.Host):nullptr;
    return Batch&&Batch->Options.IsValidIndex(Hit.Index)?&Batch->Options[Hit.Index]:nullptr;
}

// ---- layout --------------------------------------------------------------------------------------------------------------

void ULDWorkshop::ComputeLayout(const FGeometry& Geometry)
{
    FLayout& L=Layout;
    LayoutModel=ModelSerial;
    // The row preview reads the last frame's parts (the row under a dragged card).
    const FRowPreview RowPreview=PreviewOf();
    L.Boxes.Reset();L.Rows.Reset();L.Batches.Reset();L.Shape=FBox2D(ForceInit);
    L.Card=FBox2D(ForceInit);L.Left=FBox2D(ForceInit);L.Right=FBox2D(ForceInit);L.PageBar=FBox2D(ForceInit);L.Strips.Reset();
    L.Breakdown=FBox2D(ForceInit);
    L.Chip=FBox2D(ForceInit);L.RingInner=0.f;L.RingOuter=0.f;L.RingCallout=FBox2D(ForceInit);L.Groups.Reset();
    L.Size=Geometry.GetLocalSize();
    if(L.Size.X<2.||L.Size.Y<2.){L.Size=FVector2D(1920.,1080.);}
    L.Avoid.Reset();
    for(const FSlateRect& R:Latest.Avoid)
    {
        const FVector2D A=Geometry.AbsoluteToLocal(FVector2D(R.Left,R.Top)),B=Geometry.AbsoluteToLocal(FVector2D(R.Right,R.Bottom));
        L.Avoid.Add(FBox2D(FVector2D::Min(A,B),FVector2D::Max(A,B)));
    }
    L.K=FMath::Max(.01f,Geometry.Scale);
    const FScale S=ScaleFor(float(L.Size.Y)*L.K,TextScale);
    L.U=S.Layout/L.K;L.F=S.Text/L.K;
    const float U=L.U,F=L.F;
    L.Band=Latest.Band.Right>Latest.Band.Left&&Latest.Band.Bottom>Latest.Band.Top
        ?FBox2D(Geometry.AbsoluteToLocal(FVector2D(Latest.Band.Left,Latest.Band.Top)),Geometry.AbsoluteToLocal(FVector2D(Latest.Band.Right,Latest.Band.Bottom)))
        :FBox2D(ForceInit);
    bool bBoard=false;
    const auto Add=[&L,&bBoard](EHit Kind,int32 Host,int32 Index,const FBox2D& Box){FBoxHit& Each=L.Boxes.AddDefaulted_GetRef();Each.Hit={Kind,Host,Index};Each.Box=Box;Each.bBoard=bBoard;};
    if(!Ring.bValid){return;}
    // The field: the chip right of the band and, while the ring key is held, the cursor-centric five-stat marking menu.
    {
        const float X0=L.Band.bIsValid?float(L.Band.Max.X)+14.f*U:1446.f*U;
        const float Y0=float(L.Size.Y)-105.f*U;
        float W=0.f;
        if(Ring.Unspent>0)
        {
            W+=24.f*F+WidthOf(FString::Printf(TEXT("◆%lld"),Ring.Unspent),Face(EFace::Figure,30.f,F));
            W+=16.f*F+WidthOf(RingKeyLabel(Latest.StatKey),Face(EFace::Bold,20.f,F));
        }
        if(!Ring.Batches.IsEmpty()){W+=36.f*F+22.f*F+WidthOf(FString::FromInt(Ring.Batches.Num()),Face(EFace::Figure,30.f,F));}
        if(const FString Key=BuildKeyChip();!Key.IsEmpty()){W+=20.f*F+WidthOf(Key,Face(EFace::Bold,20.f,F));}
        L.Chip=FBox2D(FVector2D(X0,Y0),FVector2D(X0+FMath::Max(W,1.f),Y0+48.f*U));
        if(!IsOpen()&&W>0.f){Add(EHit::Chip,INDEX_NONE,INDEX_NONE,L.Chip);}
        const bool bRing=IsRingActive();
        if(bRing&&!bRingLatched)
        {
            bRingLatched=true;
            if(PinnedRingOrigin.X>=0.&&PinnedRingOrigin.Y>=0.)
            {
                RingAnchorRaw=PinnedRingOrigin;
            }
            else if(bPinnedRing)
            {
                // Offscreen probe showcase: offset beside the centre character so both body and radial menu read cleanly.
                RingAnchorRaw=FVector2D(L.Size.X*.62,L.Size.Y*.47);
            }
            else if(FSlateApplication::IsInitialized())
            {
                const FVector2D Pointer=Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
                if(Pointer.X>=0.&&Pointer.Y>=0.&&Pointer.X<=L.Size.X&&Pointer.Y<=L.Size.Y)
                {
                    if(RingOpenLinear<=.15f||RingAnchorRaw.X<0.||FVector2D::Distance(Pointer,RingAnchorRaw)>48.f*U)
                    {
                        RingAnchorRaw=Pointer;
                    }
                }
                else{RingAnchorRaw=L.Size*.5;}
            }
            else{RingAnchorRaw=L.Size*.5;}
            if(PinnedRingOrigin.X<0.||PinnedRingOrigin.Y<0.)
            {
                // Opened clear of the HUD's standing blocks, then locked there while the ring stays open.
                const float Reach=(RingOuter+RingEdgePad)*U;
                RingAnchorRaw=LDHUD::AvoidingCentre(RingAnchorRaw,FVector2D(Reach),L.Size,L.Avoid,0.f,24.f*U);
            }
        }
        else if(!bRing)
        {
            bRingLatched=false;
        }
        if(!IsOpen()&&(bRing||RingOpenLinear>0.f)&&!Ring.Stats.IsEmpty())
        {
            const FVector2D Raw=RingAnchorRaw.X>=0.?RingAnchorRaw:L.Size*.5;
            const float Pad=(RingOuter+RingEdgePad)*U;
            L.RingCentre=FVector2D(
                FMath::Clamp(float(Raw.X),Pad,FMath::Max(Pad,float(L.Size.X)-Pad)),
                FMath::Clamp(float(Raw.Y),Pad,FMath::Max(Pad,float(L.Size.Y)-Pad)));
            if(bRing)
            {
                L.RingInner=RingInner*U;L.RingOuter=RingOuter*U;
                const float Step=360.f/Ring.Stats.Num();
                for(int32 Stat=0;Stat<Ring.Stats.Num();++Stat)
                {
                    FBox2D Bounds(ForceInit);
                    for(const float Radius:{L.RingInner,L.RingOuter})
                    {
                        for(const FVector2D& At:LDRingPaint::Arc(L.RingCentre,Radius,Stat*Step-Step*.5f,Stat*Step+Step*.5f,12)){Bounds+=At;}
                    }
                    Add(EHit::Stat,INDEX_NONE,Stat,Bounds);
                }
            }
        }
    }
    // The board lays out while it shows: open, or sliding back after a close (its parts then take no pointer).
    if(!IsOpen()&&OpenAmount()<=0.f){LayoutCard();return;}
    bBoard=true;
    // The bottom the wings stop at: above the HUD band.
    const float Floor=(L.Band.bIsValid?float(L.Band.Min.Y):float(L.Size.Y)-150.f*U)-12.f*U;
    const FSlateFontInfo LabelFont=Face(EFace::Regular,15.f,F),CountFont=Face(EFace::Figure,20.f,F);
    // The left wing: the header (the respec at its right end), the five stats, then a block per skill and 本体.
    const float LX=WingEdge*U,LW=WingWidth*U;
    const float RulesX=float(L.Size.X)-WingEdge*U-194.f*U;
    for(int32 Index=0;Index<2;++Index)
    {
        Add(EHit::Rules,INDEX_NONE,Index,BoxAt(FVector2D(RulesX+Index*100.f*U,(HeadTop-34.f)*U),FVector2D(94.f,28.f)*U));
    }
    {
        Add(EHit::Respec,INDEX_NONE,INDEX_NONE,BoxAt(FVector2D(LX+LW-40.f*U,(HeadTop+5.f)*U),FVector2D(40.f,30.f)*U));
        if(!Ring.Stats.IsEmpty())
        {
            const int32 Count=Ring.Stats.Num();
            const float W=(LW-(Count-1)*WorkshopStatGap*U)/Count;
            for(int32 Stat=0;Stat<Count;++Stat){Add(EHit::Stat,INDEX_NONE,Stat,BoxAt(FVector2D(LX+Stat*(W+WorkshopStatGap*U),StatTop*U),FVector2D(W,StatHeight*U)));}
        }
        // A block's card strip: the element cards and the build cards (the body's passives as one group), each a label with its
        // copies then one tile per face; past what fits the last place is a +N chip that pages through the rest. The previewed card
        // takes the end of its group.
        const auto LayStrip=[&](int32 HostIndex,float X0,float X1,float Top)
        {
            const FHost& Host=Ring.Hosts[HostIndex];
            FLayout::FStrip& S=L.Strips[HostIndex];
            S.bShown=true;S.Top=Top;
            TArray<int32> Faces[2];
            const bool bBody=HostIndex==0;
            S.Count=bBody?1:2;
            S.Group[0]=bBody?ECardGroup::Body:ECardGroup::Element;S.Group[1]=ECardGroup::Build;
            for(int32 Index=0;Index<Host.Cards.Num();++Index)
            {
                const int32 G=bBody||Host.Cards[Index].Group==ECardGroup::Element?0:1;
                Faces[G].Add(Index);S.Copies[G]+=Host.Cards[Index].Copies;
            }
            int32 PreviewGroup=INDEX_NONE;
            if(RowPreview.Host==HostIndex&&RowPreview.Slot&&RowPreview.Slot->Fit==LDHUD::ECraftFit::Fits)
            {
                const FLDDemoCardDefinition* Card=LDHUD::CardDefinitionOf(Latest.Content,RowPreview.Card);
                PreviewGroup=!bBody&&Card&&Card->Type==ELDCardType::Element?0:bBody?0:1;
                Faces[PreviewGroup].Add(INDEX_NONE);
            }
            const auto LabelW=[&](int32 G)
            {
                const FString Word=G==0?(bBody?TEXT("被动"):TEXT("元素")):TEXT("构筑");
                return WidthOf(Word,LabelFont)+5.f*U+WidthOf(FString::FromInt(S.Copies[G]),CountFont)+10.f*U;
            };
            bool bShow[2]={!Faces[0].IsEmpty(),S.Count>1&&!Faces[1].IsEmpty()};
            if(!bShow[0]&&!bShow[1]){return;}
            float Labels=0.f;
            for(int32 G=0;G<S.Count;++G){if(bShow[G]){Labels+=LabelW(G);}}
            if(bShow[0]&&bShow[1]){Labels+=StripRule*U;}
            const float Pitch=StripPitch*U;
            const int32 Slots=FMath::Max(2,int32((X1-X0-Labels+(StripPitch-StripTile)*U)/Pitch));
            int32 Room[2]={Faces[0].Num(),Faces[1].Num()};
            if(bShow[0]&&bShow[1])
            {
                Room[0]=FMath::Min(Faces[0].Num(),3);Room[1]=Slots-Room[0];
                if(Faces[1].Num()<Room[1]){Room[0]=FMath::Min(Faces[0].Num(),Room[0]+Room[1]-Faces[1].Num());Room[1]=Faces[1].Num();}
                Room[1]=FMath::Max(Room[1],1);
            }
            else{Room[bShow[0]?0:1]=Slots;}
            float X=X0;
            for(int32 G=0;G<S.Count;++G)
            {
                if(!bShow[G]){continue;}
                if(G==1&&bShow[0]){S.RuleX=X+StripRule*.5f*U;X+=StripRule*U;}
                S.LabelX[G]=X;X+=LabelW(G);
                TArray<int32> Kept=Faces[G];
                const bool bMore=Kept.Num()>Room[G];
                if(bMore)
                {
                    // A window of the group's cards from the strip's page; the +N chip turns the page.
                    const bool bPreview=Kept.Last()==INDEX_NONE;
                    if(bPreview){Kept.Pop();}
                    const int32 Window=FMath::Max(1,Room[G]-1-(bPreview?1:0));
                    int32& From=StripFrom.FindOrAdd(HostIndex*2+G);
                    if(From>=Kept.Num()){From=0;}
                    const int32 Total=Kept.Num();
                    Kept=TArray<int32>(Kept.GetData()+From,FMath::Min(Window,Total-From));
                    if(bPreview){Kept.Add(INDEX_NONE);}
                    S.Window[G]=Window;
                    S.Hidden[G]=Faces[G].Num()-Kept.Num();
                }
                else{StripFrom.Remove(HostIndex*2+G);}
                for(const int32 Index:Kept)
                {
                    const FBox2D Tile=BoxAt(FVector2D(X,Top),FVector2D(StripTile,StripTile)*U);
                    if(Index==INDEX_NONE){S.Preview=Tile;}else{Add(EHit::Installed,HostIndex,Index,Tile);}
                    X+=Pitch;
                }
                if(bMore){S.More[G]=BoxAt(FVector2D(X,Top),FVector2D(StripTile,StripTile)*U);Add(EHit::More,HostIndex,G,S.More[G]);X+=Pitch;}
            }
        };
        float Y=TableTop*U;
        L.Rows.Init(FBox2D(ForceInit),Ring.Hosts.Num());
        L.Strips.Init(FLayout::FStrip(),Ring.Hosts.Num());
        L.bCompactSkills=BreakdownHost==0&&BreakdownOf(0)!=nullptr;
        for(const int32 HostIndex:{1,2,3,0})
        {
            if(!Ring.Hosts.IsValidIndex(HostIndex)){continue;}
            const FHost& Host=Ring.Hosts[HostIndex];
            const bool bLocked=HostIndex!=0&&(Host.bLocked||Host.Active.IsNone());
            const bool bCompact=L.bCompactSkills&&HostIndex!=0;
            float H=(bLocked?LockedBlock:HostIndex==0?BodyBlock:bCompact?CompactBlock:SkillBlock)*U;
            // The open skill's (or the body's basic attack's) damage breakdown hangs under its row: the row grows by it.
            const float Own=HostIndex==0?BodyBlock:SkillBlock;
            const LDHUD::FDamageBreakdown* Open=!bLocked&&HostIndex==BreakdownHost?BreakdownOf(HostIndex):nullptr;
            if(Open){H+=BreakdownBlock(*Open)*U;L.Breakdown=FBox2D(FVector2D(LX,Y+Own*U),FVector2D(LX+LW,Y+H));}
            const FBox2D Row(FVector2D(LX,Y),FVector2D(LX+LW,Y+H));
            L.Rows[HostIndex]=Row;
            Add(EHit::Row,HostIndex,INDEX_NONE,Row);
            if(!bLocked&&HostIndex!=0)
            {
                // The skill icon, where the summary paints it, opens the delivery tree (deliveries and the 攻击/非攻击 switch).
                const LDHUD::FDeliveryPicker* Picker=PickerOf(HostIndex);
                if(Picker&&Picker->bShown&&!Picker->bLocked)
                {
                    Add(EHit::Deliveries,HostIndex,INDEX_NONE,BoxAt(FVector2D(LX+ContentX*U,Y+8.f*U),FVector2D(44.f,44.f)*U));
                }
            }
            if(!bLocked&&!bCompact)
            {
                const float Top=HostIndex==0?Y+(BodyBlock-StripTile)*.5f*U:Y+StripTop*U;
                LayStrip(HostIndex,LX+ContentX*U,LX+LW-12.f*U,Top);
            }
            Y+=H+RowGap*U;
        }
        L.Left=FBox2D(FVector2D(LX,HeadTop*U),FVector2D(LX+LW,Y-RowGap*U));
    }
    // The right wing: the tab bar and the tab's body.
    const float RX=float(L.Size.X)-(WingEdge+WingWidth)*U,RW=WingWidth*U;
    {
        // The batches tab shows only while a batch waits (an empty one would only bounce to the next).
        TArray<int32> Tabs;
        for(int32 Index=0;Index<=int32(ETab::Recipes);++Index){if(Index!=int32(ETab::Offers)||!Ring.Batches.IsEmpty()){Tabs.Add(Index);}}
        const float TW=(RW-(Tabs.Num()-1)*TabGap*U)/Tabs.Num();
        for(int32 Place=0;Place<Tabs.Num();++Place){Add(EHit::Tab,INDEX_NONE,Tabs[Place],BoxAt(FVector2D(RX+Place*(TW+TabGap*U),HeadTop*U),FVector2D(TW,TabHeight*U)));}
        float Y=BodyTop*U;
        L.BodyTop=Y;
        if(Tab==ETab::Offers)
        {
            // Every batch open when they fit; else the later ones fold to a line; past that, pages.
            TArray<bool> Open;
            for(int32 Index=0;Index<Shown.Num();++Index){Open.Add(IsExpanded(Index));}
            const auto HeightOf=[&](int32 Index){return Open[Index]?OpenBatchHeight(U,F)+BatchGap*U:(FoldedBatch+BatchGap)*U;};
            const auto Total=[&]{float T=0.f;for(int32 Index=0;Index<Open.Num();++Index){T+=HeightOf(Index);}return T;};
            // The batch the player opened last keeps its room; the others fold from the last (the first only for it).
            const int32 Kept=Shown.IndexOfByPredicate([this](int32 Batch){return Ring.Batches.IsValidIndex(Batch)&&Ring.Batches[Batch].Offer==OpenedOffer;});
            for(int32 Index=Open.Num()-1;Index>=0&&Y+Total()>Floor+BatchGap*U;--Index)
            {
                if(Index!=Kept&&(Index>0||Kept!=INDEX_NONE)){Open[Index]=false;}
            }
            BatchPages.Reset();BatchPages.Add(0);
            if(Y+Total()>Floor+BatchGap*U)
            {
                const float Limit=Floor-(PageBar+4.f)*U+BatchGap*U;
                float At=Y;
                for(int32 Index=0;Index<Open.Num();++Index)
                {
                    if(At+HeightOf(Index)>Limit&&Index>BatchPages.Last()){BatchPages.Add(Index);At=Y;}
                    At+=HeightOf(Index);
                }
            }
            // A batch just opened by its head: show the page it now lands on (once; paging stays free after).
            if(bFollowOpened)
            {
                bFollowOpened=false;
                if(Kept!=INDEX_NONE){for(int32 Page=0;Page<BatchPages.Num();++Page){if(BatchPages[Page]<=Kept){BatchPage=Page;}}}
            }
            BatchPage=FMath::Clamp(BatchPage,0,BatchPages.Num()-1);
            const int32 From=BatchPages[BatchPage],To=BatchPages.IsValidIndex(BatchPage+1)?BatchPages[BatchPage+1]:Shown.Num();
            const FSlateFontInfo PillFont=Face(EFace::Bold,15.f,F),PillFigure=Face(EFace::Figure,18.f,F);
            for(int32 Index=From;Index<To;++Index)
            {
                const float H=Open[Index]?OpenBatchHeight(U,F):FoldedBatch*U;
                const FBox2D Plate(FVector2D(RX,Y),FVector2D(RX+RW,Y+H));
                L.Batches.Add(Plate);
                const FBatch& Batch=*BatchOf(Index);
                const float HeadH=(Open[Index]?BatchHead:FoldedBatch)*U;
                Add(EHit::Batch,Index,INDEX_NONE,FBox2D(Plate.Min,FVector2D(Plate.Max.X,Plate.Min.Y+HeadH)));
                // The batch's own reroll and stash: with their words when open, icons when folded.
                const float BH=28.f*U,BY=Plate.Min.Y+(HeadH-BH)*.5f;
                const float StashW=Open[Index]?30.f*U+WidthOf(TEXT("暂存"),PillFont)+12.f*U:36.f*U;
                const float RerollW=(Open[Index]?30.f*U+WidthOf(TEXT("重抽"),PillFont)+6.f*U:30.f*U)+WidthOf(FString::FromInt(Ring.Rerolls),PillFigure)+12.f*U;
                const FBox2D Stash(FVector2D(Plate.Max.X-StashW,BY),FVector2D(Plate.Max.X,BY+BH));
                Add(EHit::Stash,Index,INDEX_NONE,Stash);
                const float RerollX=Stash.Min.X-6.f*U-RerollW;
                Add(EHit::Reroll,Index,INDEX_NONE,FBox2D(FVector2D(RerollX,BY),FVector2D(Stash.Min.X-6.f*U,BY+BH)));
                // FB-07: an open batch can be skipped for points.
                if(Open[Index])
                {
                    const float SkipW=WidthOf(LDTerms::SkipOffer(Ring.SkipPoints),PillFont)+24.f*U;
                    Add(EHit::Skip,Index,INDEX_NONE,FBox2D(FVector2D(RerollX-6.f*U-SkipW,BY),FVector2D(RerollX-6.f*U,BY+BH)));
                }
                const float CellW=(RW-16.f*U)/3.f;
                for(int32 Option=0;Option<Batch.Options.Num()&&Option<3;++Option)
                {
                    const FBox2D Cell=Open[Index]
                        ?BoxAt(FVector2D(RX+Option*(CellW+8.f*U),Y+BatchHead*U),FVector2D(CellW,OptionHeight(U,F)))
                        :BoxAt(FVector2D(RX+(126.f+Option*122.f)*U,Y+5.f*U),FVector2D(116.f,40.f)*U);
                    Add(EHit::Option,Index,Option,Cell);
                }
                Y+=H+BatchGap*U;
            }
            if(BatchPages.Num()>1)
            {
                const float PY=Floor-PageBar*U;
                L.PageBar=FBox2D(FVector2D(RX,PY),FVector2D(RX+RW,PY+PageBar*U));
                Add(EHit::Page,INDEX_NONE,-1,BoxAt(FVector2D(RX+RW-120.f*U,PY),FVector2D(36.f,PageBar)*U));
                Add(EHit::Page,INDEX_NONE,1,BoxAt(FVector2D(RX+RW-36.f*U,PY),FVector2D(36.f,PageBar)*U));
                Y=PY+PageBar*U;
            }
        }
        else if(Tab==ETab::Library)
        {
            // The outlet first (sell the marked cards, or trade three), then the grid by group; a full library takes smaller
            // cells (icons only) rather than scrolling.
            const float BW=124.f*U,BH=28.f*U,BY=Y+(ActionLine*U-BH)*.5f;
            Add(EHit::Trade,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-BW,BY),FVector2D(RX+RW,BY+BH)));
            Add(EHit::Sell,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-8.f*U-2.f*BW,BY),FVector2D(RX+RW-8.f*U-BW,BY+BH)));
            Y+=(ActionLine+4.f)*U;
            int32 Columns=6;float Cell=86.f;
            bool bFits=true;
            for(const FIntPoint& Size:{FIntPoint(6,86),FIntPoint(8,64),FIntPoint(10,50)})
            {
                Columns=Size.X;Cell=float(Size.Y);
                bFits=Y+LibraryHeight(Ring.Hand,Columns,Cell)*U<=Floor+LibraryGap*U;
                if(bFits){break;}
            }
            const float CellW=(RW-(Columns-1)*LibraryGap*U)/Columns,Pitch=(Cell+LibraryGap)*U;
            const float MarkSize=(Cell>=80.f?22.f:16.f)*U;
            // Even the smallest cells do not fit: pages, each starting with its group's head, over the page bar.
            TabPages.Reset();TabPages.Add(0);
            if(!bFits)
            {
                const float Limit=Floor-(PageBar+4.f)*U+LibraryGap*U;
                float At=Y;int32 Column=0,PageStart=0;
                for(int32 Index=0;Index<Ring.Hand.Num();++Index)
                {
                    const bool bHead=Index==PageStart||Ring.Hand[Index-1].Group!=Ring.Hand[Index].Group;
                    float Top=At;int32 Taken=Column;
                    if(bHead){if(Taken>0){Top+=Pitch;Taken=0;}Top+=GroupHead*U;}
                    if(Taken==0&&Top+Pitch>Limit&&Index>PageStart){PageStart=Index;TabPages.Add(Index);Top=Y+GroupHead*U;}
                    At=Top;Column=Taken+1;
                    if(Column==Columns){Column=0;At+=Pitch;}
                }
            }
            TabPage=FMath::Clamp(TabPage,0,TabPages.Num()-1);
            const int32 From=TabPages[TabPage],To=TabPages.IsValidIndex(TabPage+1)?TabPages[TabPage+1]:Ring.Hand.Num();
            int32 Column=0;
            for(int32 Index=From;Index<To;++Index)
            {
                const ECardGroup Group=Ring.Hand[Index].Group;
                if(Index==From||Ring.Hand[Index-1].Group!=Group)
                {
                    if(Column>0){Y+=Pitch;Column=0;}
                    FLayout::FGroupHead& Head=L.Groups.AddDefaulted_GetRef();
                    Head.Box=FBox2D(FVector2D(RX,Y),FVector2D(RX+RW,Y+GroupHead*U));Head.Group=Group;
                    for(const FCard& Card:Ring.Hand){Head.Count+=Card.Group==Group?Card.Copies:0;}
                    Y+=GroupHead*U;
                }
                const FBox2D Box=BoxAt(FVector2D(RX+Column*(CellW+LibraryGap*U),Y),FVector2D(CellW,Cell*U));
                Add(EHit::Hand,INDEX_NONE,Index,Box);
                Add(EHit::Mark,INDEX_NONE,Index,BoxAt(Box.Min+FVector2D(3.f,3.f)*U,FVector2D(MarkSize,MarkSize)));
                if(++Column==Columns){Column=0;Y+=Pitch;}
            }
            if(Column>0){Y+=Pitch;}
        }
        else if(Tab==ETab::Shop)
        {
            // The refresh on the first line, then the shelf one item to a line.
            if(Ring.bShop)
            {
                const float BW=26.f*U+18.f*F+WidthOf(FString::Printf(TEXT("◆%d"),Ring.RefreshPrice),Face(EFace::Figure,18.f,F)),BH=28.f*U;
                const float BY=Y+(ActionLine*U-BH)*.5f;
                Add(EHit::ShopRefresh,INDEX_NONE,INDEX_NONE,FBox2D(FVector2D(RX+RW-BW,BY),FVector2D(RX+RW,BY+BH)));
                Y+=(ActionLine+4.f)*U;
                // A shelf longer than the room pages over the page bar; no item is ever left out.
                TabPages.Reset();TabPages.Add(0);
                const float Step=(ShopRow+ShopGap)*U;
                if(Y+Ring.Shop.Num()*Step-ShopGap*U>Floor)
                {
                    const int32 PerPage=FMath::Max(1,FMath::FloorToInt((Floor-(PageBar+4.f)*U-Y+ShopGap*U)/Step));
                    for(int32 First=PerPage;First<Ring.Shop.Num();First+=PerPage){TabPages.Add(First);}
                }
                TabPage=FMath::Clamp(TabPage,0,TabPages.Num()-1);
                const int32 From=TabPages[TabPage],To=TabPages.IsValidIndex(TabPage+1)?TabPages[TabPage+1]:Ring.Shop.Num();
                for(int32 Item=From;Item<To;++Item)
                {
                    Add(EHit::Shop,INDEX_NONE,Item,BoxAt(FVector2D(RX,Y),FVector2D(RW,ShopRow*U)));
                    Y+=Step;
                }
            }
            else{Y+=ActionLine*U;TabPages.Reset();TabPages.Add(0);TabPage=0;}
        }
        else if(Tab==ETab::Stats)
        {
            // The 现在 / 只看永久 switch on the first line, the temporary strip under it, then the rows by group sharing the room
            // down to the floor, the legend at the foot. Nothing pages.
            TabPages.Reset();TabPages.Add(0);TabPage=0;
            const FSlateFontInfo SwitchFont=Face(EFace::Bold,15.f,F);
            const float SH=28.f*U,SY=Y+(ActionLine*U-SH)*.5f;
            float SX=RX+RW;
            for(int32 Which=1;Which>=0;--Which)
            {
                const float SW=WidthOf(Which==0?TEXT("现在"):TEXT("只看永久"),SwitchFont)+24.f*U;
                Add(EHit::SheetMode,INDEX_NONE,Which,FBox2D(FVector2D(SX-SW,SY),FVector2D(SX,SY+SH)));
                SX-=SW+4.f*U;
            }
            Y+=(ActionLine+4.f)*U;
            const LDHUD::FStatSheet& Model=Sheet();
            if(!Model.Temporary.IsEmpty()){Y+=(SheetStrip+6.f)*U;}
            int32 Heads=0;
            for(int32 Index=0;Index<Model.Rows.Num();++Index){Heads+=Index==0||Model.Rows[Index].Group!=Model.Rows[Index-1].Group?1:0;}
            const float Room=Floor-SheetLegend*U-Y-Heads*SheetHead*U;
            const bool bShape=!Model.Rows.IsEmpty()&&Ring.Stats.Num()==UE_ARRAY_COUNT(ShapeNow)&&(Room-SheetShape*U)/Model.Rows.Num()>=SheetRowLeast*U;
            const float RowH=Model.Rows.IsEmpty()?0.f:FMath::Max(1.f,FMath::Min(SheetRow*U,(Room-(bShape?SheetShape*U:0.f))/Model.Rows.Num()));
            for(int32 Index=0;Index<Model.Rows.Num();++Index)
            {
                if(Index==0||Model.Rows[Index].Group!=Model.Rows[Index-1].Group){Y+=SheetHead*U;}
                Add(EHit::Sheet,INDEX_NONE,Index,BoxAt(FVector2D(RX,Y),FVector2D(RW,RowH)));
                Y+=RowH;
            }
            Y+=SheetLegend*U;
            if(bShape){L.Shape=BoxAt(FVector2D(RX,Y),FVector2D(RW,SheetShape*U));Y+=SheetShape*U;}
        }
        else if(Tab==ETab::Recipes)
        {
            // One recipe to a line; what does not fit pages.
            TabPages.Reset();TabPages.Add(0);
            const float Step=(RecipeRow+RecipeGap)*U;
            if(Y+Ring.Recipes.Num()*Step-RecipeGap*U>Floor)
            {
                const int32 PerPage=FMath::Max(1,FMath::FloorToInt((Floor-(PageBar+4.f)*U-Y+RecipeGap*U)/Step));
                for(int32 First=PerPage;First<Ring.Recipes.Num();First+=PerPage){TabPages.Add(First);}
            }
            TabPage=FMath::Clamp(TabPage,0,TabPages.Num()-1);
            const int32 From=TabPages[TabPage],To=TabPages.IsValidIndex(TabPage+1)?TabPages[TabPage+1]:Ring.Recipes.Num();
            for(int32 Index=From;Index<To;++Index)
            {
                Add(EHit::Recipe,INDEX_NONE,Index,BoxAt(FVector2D(RX,Y),FVector2D(RW,RecipeRow*U)));
                Y+=Step;
            }
        }
        if(Tab!=ETab::Offers&&TabPages.Num()>1)
        {
            const float PY=Floor-PageBar*U;
            L.PageBar=FBox2D(FVector2D(RX,PY),FVector2D(RX+RW,PY+PageBar*U));
            Add(EHit::Page,INDEX_NONE,-1,BoxAt(FVector2D(RX+RW-120.f*U,PY),FVector2D(36.f,PageBar)*U));
            Add(EHit::Page,INDEX_NONE,1,BoxAt(FVector2D(RX+RW-36.f*U,PY),FVector2D(36.f,PageBar)*U));
            Y=PY+PageBar*U;
        }
        L.Right=FBox2D(FVector2D(RX,HeadTop*U),FVector2D(RX+RW,FMath::Max(Y,(HeadTop+TabHeight)*U)));
    }
    // The open tree hangs under its row (a delivery tree under the row's chip), over the rows below, above the HUD band.
    L.Tree=FBox2D(ForceInit);
    if(Tree.Kind==FTree::EKind::Pair&&L.Right.bIsValid)
    {
        const FVector2D Corner=L.Right.Min;
        L.Tree=BoxAt(Corner,FVector2D(WingWidth,386.f)*U);
        Add(EHit::Pair,INDEX_NONE,INDEX_NONE,L.Tree);
        const float Cell=(WingWidth-40.f)/Tree.Elements.Num();
        for(int32 Row=0;Row<2;++Row)
        {
            for(int32 I=0;I<Tree.Elements.Num();++I)
            {Add(EHit::Pair,Row,I,BoxAt(Corner+FVector2D(20.f+Cell*I,72.f+92.f*Row)*U,FVector2D(Cell-6.f,48.f)*U));}
        }
        Add(EHit::Pair,2,0,BoxAt(Corner+FVector2D(WingWidth-114.f,10.f)*U,FVector2D(94.f,36.f)*U));
    }
    else if(Tree.Kind!=FTree::EKind::None&&L.Rows.IsValidIndex(Tree.Host)&&L.Rows[Tree.Host].bIsValid)
    {
        const FBox2D Row=L.Rows[Tree.Host];
        float X0=Row.Min.X+(ContentX+18.f)*U,Y0=Row.Max.Y-6.f*U;
        int32 Count=Tree.Elements.Num();
        // A delivery tree ends with the 攻击/非攻击 node.
        bool bToggle=false;
        if(Tree.Kind==FTree::EKind::Delivery)
        {
            const LDHUD::FDeliveryPicker* Picker=PickerOf(Tree.Host);
            Count=Picker&&Picker->Options.Num()>1?Picker->Options.Num():0;
            bToggle=Picker!=nullptr;
            if(const FBoxHit* Icon=L.Boxes.FindByPredicate([this](const FBoxHit& Each){return Each.Hit==FHit{EHit::Deliveries,Tree.Host,INDEX_NONE};}))
            {X0=Icon->Box.Min.X;Y0=Icon->Box.Max.Y+4.f*U;}
        }
        const int32 Nodes=Count+(bToggle?1:0);
        if(Nodes>0)
        {
            const float TW=(bToggle?WingWidth:TreeWidth)*U;
            const float TH=(TreePad*2.f+TreeHead+Nodes*TreeNode)*U+(bToggle?104.f*F:0.f);
            if(bToggle){X0=float(L.Left.Min.X);}
            Y0=FMath::Clamp(Y0,HeadTop*U,FMath::Max(HeadTop*U,Floor-TH));
            L.Tree=FBox2D(FVector2D(X0,Y0),FVector2D(X0+TW,Y0+TH));
            // The panel itself keeps the pointer; each node is a choice.
            Add(EHit::Choice,Tree.Host,INDEX_NONE,L.Tree);
            for(int32 Index=0;Index<Nodes;++Index)
            {
                const float NY=Y0+(TreePad+TreeHead+Index*TreeNode)*U;
                const FBox2D Node(FVector2D(X0+(TreePad+TreeIndent)*U,NY),FVector2D(X0+TW-TreePad*U,NY+TreeNode*U));
                if(Index<Count){Add(EHit::Choice,Tree.Host,Index,Node);}else{Add(EHit::Toggle,Tree.Host,INDEX_NONE,Node);}
            }
        }
    }
    LayoutCard();
}
void ULDWorkshop::LayoutCard()
{
    FLayout& L=Layout;
    L.Card=FBox2D(ForceInit);
    L.RingCallout=FBox2D(ForceInit);
    const FHit Shown0=Focus();
    if(!IsOpen())
    {
        if(L.RingOuter>0.f&&Shown0.Kind==EHit::Stat&&Ring.Stats.IsValidIndex(Shown0.Index))
        {
            const float U=L.U,F=L.F;
            const FRingCallout Callout=BuildRingCallout(Shown0.Index);
            const FSlateFontInfo NameFont=Face(EFace::Bold,16.f,F);
            const FSlateFontInfo FigFont=Face(EFace::Figure,18.f,F);
            const FSlateFontInfo AmtFont=Face(EFace::Figure,23.f,F);
            const FSlateFontInfo LblFont=Face(EFace::Regular,14.f,F);
            const FSlateFontInfo KsFont=Face(EFace::Bold,13.f,F);
            const FSlateFontInfo RuleFont=Face(EFace::Regular,12.5f,F);
            float MaxW=WidthOf(Callout.StatName,NameFont)+8.f*U+WidthOf(Callout.FromPoints+Callout.ToPoints,FigFont);
            for(const FRingGainRow& Row:Callout.Gains)
            {
                MaxW=FMath::Max(MaxW,WidthOf(Row.Amount,AmtFont)+9.f*U+WidthOf(Row.Label,LblFont));
            }
            MaxW=FMath::Max(MaxW,WidthOf(Callout.MilestoneHead,KsFont));
            const TArray<FString> RuleLines=Callout.MilestoneRule.IsEmpty()?TArray<FString>():LDRingPaint::Wrap(Callout.MilestoneRule,RuleFont,CalloutRuleWrap*U,2);
            for(const FString& Line:RuleLines){MaxW=FMath::Max(MaxW,WidthOf(Line,RuleFont));}
            // The spine and its gap sit before the text: half a pad plus 12 px.
            const float W=FMath::Clamp(MaxW+(CalloutPadX*1.5f+12.f)*U,190.f*U,300.f*U);
            const float H=CalloutPadY*2.f*U+(CalloutHeadRow+Callout.Gains.Num()*CalloutGainRow+CalloutKsRow+RuleLines.Num()*CalloutRuleRow)*F
                +CalloutDivider*U;
            const int32 Count=FMath::Max(1,Ring.Stats.Num());
            const float Angle=Shown0.Index*(360.f/Count);
            const float Gap=34.f*U,Edge=12.f*U;
            const FVector2D Tip=LDRingPaint::Polar(L.RingCentre,L.RingOuter,Shown0.Index==0?24.f:Angle);
            const bool bPreferRight=Shown0.Index<=2;
            float X=bPreferRight?float(L.RingCentre.X)+L.RingOuter+Gap:float(L.RingCentre.X)-L.RingOuter-Gap-W;
            if(bPreferRight&&X+W>float(L.Size.X)-Edge){X=float(L.RingCentre.X)-L.RingOuter-Gap-W;}
            else if(!bPreferRight&&X<Edge){X=float(L.RingCentre.X)+L.RingOuter+Gap;}
            // The header row lines up with the petal it describes.
            float Y=Shown0.Index==0?float(L.RingCentre.Y)-L.RingOuter:float(Tip.Y)-(CalloutPadY*U+CalloutHeadRow*.5f*F);
            // Clear of the HUD blocks too (the ring centre stays locked): the other side, then level with the ring's foot or
            // top on either side; else the least covered of those.
            const float OtherX=X<float(L.RingCentre.X)?float(L.RingCentre.X)+L.RingOuter+Gap:float(L.RingCentre.X)-L.RingOuter-Gap-W;
            const float Foot=float(L.RingCentre.Y)+L.RingOuter-H,Head=float(L.RingCentre.Y)-L.RingOuter;
            const FVector2D Candidates[]={{X,Y},{OtherX,Y},{X,Foot},{OtherX,Foot},{X,Head},{OtherX,Head}};
            // The ring itself counts like a HUD block: a candidate clamped back on screen must not sit on its wedges.
            const FBox2D RingDisc(L.RingCentre-FVector2D(L.RingOuter),L.RingCentre+FVector2D(L.RingOuter));
            float BestArea=TNumericLimits<float>::Max();
            for(const FVector2D& Candidate:Candidates)
            {
                const float CX=FMath::Clamp(float(Candidate.X),Edge,FMath::Max(Edge,float(L.Size.X)-Edge-W));
                const float CY=FMath::Clamp(float(Candidate.Y),Edge,FMath::Max(Edge,float(L.Size.Y)-Edge-H));
                const FBox2D Box(FVector2D(CX,CY),FVector2D(CX+W,CY+H));
                float Area=0.f;
                const auto Cover=[&Box,&Area](const FBox2D& Other)
                {
                    const float OW=FMath::Min(Box.Max.X,Other.Max.X)-FMath::Max(Box.Min.X,Other.Min.X);
                    const float OH=FMath::Min(Box.Max.Y,Other.Max.Y)-FMath::Max(Box.Min.Y,Other.Min.Y);
                    if(OW>0.f&&OH>0.f){Area+=OW*OH;}
                };
                for(const FBox2D& Other:L.Avoid){Cover(Other);}
                Cover(RingDisc);
                if(Area<BestArea){BestArea=Area;L.RingCallout=Box;}
                if(Area<=0.f){break;}
            }
        }
        return;
    }
    if(Shown0.IsNone()||Tree.Kind==FTree::EKind::Pair){return;}
    const FInfo Info=InfoOf(Shown0);
    if(Info.Name.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FBoxHit* Over=L.Boxes.FindByPredicate([&Shown0](const FBoxHit& Each){return Each.Hit==Shown0;});
    if(!Over){return;}
    // Its height at a width: the name, the gain and cost lines (wrapped), the target and the numbers.
    const FSlateFontInfo Body=Face(EFace::Regular,18.f,F);
    const FSlateFontInfo Small=Face(EFace::Regular,15.f,F);
    auto HeightAt=[&](float W)
    {
    const float TextW=W-50.f*U;
    float H=14.f*U+36.f*F;
    for(const LDRecipeView::FFormed& Each:Info.Recipes){H+=LDRingPaint::Wrap(RecipeWords(Each,Info.Name),Face(EFace::Bold,17.f,F),TextW+14.f*U,FullLines).Num()*24.f*F;}
    if(!Info.Recipes.IsEmpty()){H+=8.f*U;}
    if(!Info.Elements.IsEmpty()){H+=22.f*F+Info.Elements.Num()*ElementLine*FMath::Max(U,F);}
    for(const FString& Line:Info.Gains){H+=LDRingPaint::Wrap(Line,Body,TextW,FullLines).Num()*25.f*F;}
    if(!Info.Waived.IsEmpty()){H+=25.f*F;}
    if(!Info.Costs.IsEmpty()){H+=4.f*U;}
    for(const FString& Line:Info.Costs){H+=LDRingPaint::Wrap(Line,Body,TextW,FullLines).Num()*25.f*F;}
    if(!Info.Body.IsEmpty()){H+=LDRingPaint::Wrap(Info.Body,Body,TextW+18.f*U,FullLines).Num()*25.f*F;}
    for(const FString& Line:Info.Changes){H+=LDRingPaint::Wrap(Line,Body,TextW+18.f*U,FullLines).Num()*25.f*F;}
    // The formulas under a rule, then the copies line.
    if(!Info.Formula.IsEmpty()){H+=10.f*U;}
    for(int32 Index=0;Index<Info.Formula.Num();++Index)
    {
        const FString& Line=Info.Formula[Index];
        H+=(Info.NowLines.Contains(Index)?LDRingPaint::Wrap(Line,Small,TextW+18.f*U,FullLines).Num()
            :WrapRuns(LDHUD::FormulaRuns(Line),Small,TextW+18.f*U,FullLines,U).Num())*21.f*F;
    }
    if(!Info.Inert.IsEmpty()){H+=4.f*U+LDRingPaint::Wrap(TEXT("在这个技能上不生效：")+Info.Inert,Small,TextW+18.f*U,FullLines).Num()*21.f*F;}
    if(!Info.Details.IsEmpty()){H+=4.f*U;}
    for(const FString& Line:Info.Details){H+=LDRingPaint::Wrap(Line,Small,TextW+18.f*U,FullLines).Num()*21.f*F;}
    for(const TArray<FString>* Block:{&Info.Places,&Info.Synergy})
    {
        if(!Block->IsEmpty()){H+=10.f*U;}
        for(const FString& Line:*Block){H+=WrapRuns(LDHUD::FormulaRuns(Line),Small,TextW+18.f*U,FullLines,U).Num()*21.f*F;}
    }
    if(!Info.Hint.IsEmpty()){H+=8.f*U+LDRingPaint::Wrap(Info.Hint,Small,TextW+18.f*U,FullLines).Num()*21.f*F;}
    // A 属性 row's waterfall: each step a line (a total with its rule above), then the rule.
    for(const LDHUD::FStatSheetStep& Step:Info.Steps){H+=Step.bTotal?30.f*F+4.f*U:26.f*F;}
    if(!Info.Rule.IsEmpty()){H+=4.f*U+LDRingPaint::Wrap(Info.Rule,Small,TextW+18.f*U,FullLines).Num()*21.f*F;}
    return H+14.f*U;
    };
    // Full text, no scrolling: a card taller than the room above the band widens into the centre corridor until it fits.
    const float Floor=(L.Band.bIsValid?float(L.Band.Min.Y):float(L.Size.Y))-8.f*U;
    const float Room=Floor-8.f*U;
    const float Corridor=L.Left.bIsValid&&L.Right.bIsValid?float(L.Right.Min.X-L.Left.Max.X)-20.f*U:float(L.Size.X)-16.f*U;
    float W=(Shown0.Kind==EHit::Rules?560.f:Shown0.Kind==EHit::Sheet?SheetCardWidth:HoverWidth)*U;
    if(Shown0.Kind==EHit::Option)
    {
        const float Header=WidthOf(Info.Name,Face(EFace::Heavy,22.f,F))+WidthOf(Info.Kind,Face(EFace::Bold,16.f,F))+42.f*U;
        W=FMath::Min(Corridor,FMath::Max3(W,Header,HoverWidth*F));
    }
    float H=HeightAt(W);
    while(H>Room&&W+40.f*U<=Corridor){W+=40.f*U;H=HeightAt(W);}
    // Beside the hovered part, towards the centre: left of the right wing, right of the left wing.
    const bool bLeft=Over->Box.GetCenter().X<L.Size.X*.5;
    const float X=bLeft?float(L.Left.Max.X)+12.f*U:float(L.Right.Min.X)-8.f*U-W;
    const float PreferredY=Shown0.Kind==EHit::Rules?BodyTop*U:float(Over->Box.Min.Y);
    const float Y=FMath::Clamp(PreferredY,8.f*U,FMath::Max(8.f*U,Floor-H));
    L.Card=FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+H));
}
ULDWorkshop::FHit ULDWorkshop::HitAt(FVector2D Local) const
{
    // The last laid out is on top: a tile over its row, a button over its plate.
    for(int32 Index=Layout.Boxes.Num()-1;Index>=0;--Index)
    {
        const FBoxHit& Each=Layout.Boxes[Index];
        if(!Each.Box.IsInsideOrOn(Local)||(Each.bBoard&&!IsOpen())){continue;}
        // A ring wedge takes the pointer only while the ring key is still held (a release passes through at once, before the
        // next layout drops the wedges).
        if(Each.Hit.Kind==EHit::Stat&&!Each.bBoard&&(!IsRingActive()||Layout.RingOuter<=0.f||RingStatAt(Local)!=Each.Hit.Index)){continue;}
        return Each.Hit;
    }
    return FHit();
}
int32 ULDWorkshop::RingStatAt(FVector2D Local) const
{
    const FLayout& L=Layout;
    const FVector2D Off=Local-L.RingCentre;
    const float Radius=float(Off.Size());
    if(L.RingOuter<=0.f||Ring.Stats.IsEmpty()||Radius<L.RingInner||Radius>L.RingOuter){return INDEX_NONE;}
    // Clockwise from straight up, like LDRingPaint::Polar; wedge 0 is centred on straight up.
    const int32 Count=Ring.Stats.Num();
    const float Degrees=FMath::Fmod(FMath::RadiansToDegrees(FMath::Atan2(float(Off.X),float(-Off.Y)))+360.f,360.f);
    const float Step=360.f/Count;
    const float Shifted=FMath::Fmod(Degrees+Step*.5f,360.f);
    const int32 Index=FMath::Min(int32(Shifted/Step),Count-1);
    const float LocalDeg=Shifted-Index*Step;
    // A 6-degree seam inside the 12-degree negative-space channel avoids diagonal border misclicks.
    if(LocalDeg<3.f||LocalDeg>Step-3.f){return INDEX_NONE;}
    return Index;
}
FBox2D ULDWorkshop::RingAbsoluteBounds() const
{
    const FLayout& L=Layout;
    if(!IsRingActive()||L.RingOuter<=0.f||!GetCachedWidget().IsValid()){return FBox2D(ForceInit);}
    FBox2D Local(L.RingCentre-FVector2D(L.RingOuter),L.RingCentre+FVector2D(L.RingOuter));
    if(L.RingCallout.bIsValid){Local+=L.RingCallout;}
    const FGeometry& G=GetCachedGeometry();
    return FBox2D(G.LocalToAbsolute(Local.Min),G.LocalToAbsolute(Local.Max));
}
FBox2D ULDWorkshop::ChipAbsoluteBounds() const
{
    const FBox2D& Local=Layout.Chip;
    if(!Local.bIsValid||!IsVisible()||!GetCachedWidget().IsValid()){return FBox2D(ForceInit);}
    const FGeometry& G=GetCachedGeometry();
    return FBox2D(G.LocalToAbsolute(Local.Min),G.LocalToAbsolute(Local.Max));
}
bool ULDWorkshop::IsHit(FVector2D Absolute) const
{
    if(!Ring.bValid||!Latest.bShown||Latest.bVeiled||!GetCachedWidget().IsValid()){return false;}
    return !HitAt(GetCachedGeometry().AbsoluteToLocal(Absolute)).IsNone();
}
TArray<FString> ULDWorkshop::LayoutProblems() const
{
    TArray<FString> Out;
    const FLayout& L=Layout;
    const FBox2D Screen(FVector2D::ZeroVector,L.Size);
    for(const FBoxHit& Each:L.Boxes)
    {
        if(!Screen.IsInsideOrOn(Each.Box.Min)||!Screen.IsInsideOrOn(Each.Box.Max))
        {Out.Add(FString::Printf(TEXT("part %d/%d/%d leaves the screen"),int32(Each.Hit.Kind),Each.Hit.Host,Each.Hit.Index));}
        if(IsOpen()&&L.Band.bIsValid&&Each.Hit.Kind!=EHit::Chip&&Touches(Each.Box,L.Band))
        {Out.Add(FString::Printf(TEXT("part %d/%d/%d reaches the HUD band"),int32(Each.Hit.Kind),Each.Hit.Host,Each.Hit.Index));}
    }
    if(!IsOpen()&&L.RingCallout.bIsValid)
    {
        if(!Screen.IsInsideOrOn(L.RingCallout.Min)||!Screen.IsInsideOrOn(L.RingCallout.Max))
        {Out.Add(TEXT("the ring callout leaves the screen"));}
        const FBox2D RingBounds(L.RingCentre-FVector2D(L.RingOuter,L.RingOuter),L.RingCentre+FVector2D(L.RingOuter,L.RingOuter));
        if(L.RingOuter>0.f&&Touches(L.RingCallout,RingBounds))
        {Out.Add(TEXT("the ring callout covers the ring"));}
    }
    if(IsOpen())
    {
        // The centre stays clear: the wings keep 680 design px between them.
        if(L.Left.bIsValid&&L.Right.bIsValid&&float(L.Right.Min.X-L.Left.Max.X)<600.f*L.U){Out.Add(TEXT("the wings close in on the centre"));}
        for(int32 A=0;A<L.Rows.Num();++A)
        {
            for(int32 B=A+1;B<L.Rows.Num();++B)
            {
                if(L.Rows[A].bIsValid&&L.Rows[B].bIsValid&&Touches(L.Rows[A],L.Rows[B])){Out.Add(FString::Printf(TEXT("rows %d and %d overlap"),A,B));}
            }
        }
        for(int32 A=0;A+1<L.Batches.Num();++A){if(Touches(L.Batches[A],L.Batches[A+1])){Out.Add(FString::Printf(TEXT("batches %d and %d overlap"),A,A+1));}}
        if(Tab==ETab::Offers&&BatchPages.Num()<=1&&L.Batches.Num()<Shown.Num()){Out.Add(FString::Printf(TEXT("%d batches do not fit"),Shown.Num()-L.Batches.Num()));}
        if(L.Card.bIsValid)
        {
            if(!Screen.IsInsideOrOn(L.Card.Min)||!Screen.IsInsideOrOn(L.Card.Max)){Out.Add(TEXT("the hover card leaves the screen"));}
            const FHit Shown0=Focus();
            if(const FBoxHit* Over=L.Boxes.FindByPredicate([&Shown0](const FBoxHit& Each){return Each.Hit==Shown0;}))
            {
                if(Touches(L.Card,Over->Box)){Out.Add(TEXT("the hover card covers the hovered part"));}
            }
            if(Touches(L.Card,L.Left)||Touches(L.Card,L.Right)){Out.Add(TEXT("the hover card covers a wing"));}
            if(L.Band.bIsValid&&Touches(L.Card,L.Band)){Out.Add(TEXT("the hover card reaches the HUD band"));}
        }
    }
    return Out;
}

void ULDWorkshop::NativeTick(const FGeometry& Geometry,float DeltaSeconds)
{
    Super::NativeTick(Geometry,DeltaSeconds);
    const float Dt=FMath::Clamp(DeltaSeconds,0.f,.05f);
    const bool bRing=IsRingActive();
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_Layout);
        ComputeLayout(Geometry);
    }
    // The openness advances after the layout latched the anchor, so an open from fully closed always takes the cursor.
    if(bRing){RingOpenLinear=FMath::Min(1.f,RingOpenLinear+Dt/float(RingOpenTime));}
    else if(RingOpenLinear>0.f){RingOpenLinear=FMath::Max(0.f,RingOpenLinear-Dt/float(RingCloseTime));}
    FHit Next;
    if(FSlateApplication::IsInitialized()&&Ring.bValid)
    {
        const FVector2D Pointer=Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
        PointerLocal=Pointer;
        if(Pointer.X>=0.&&Pointer.Y>=0.&&Pointer.X<=Layout.Size.X&&Pointer.Y<=Layout.Size.Y){Next=HitAt(Pointer);}
    }
    if(!(Next==Hovered))
    {
        const bool bPreviewMoved=bDragging||!Selected.IsNone()||Next.Kind==EHit::Option||Hovered.Kind==EHit::Option;
        Hovered=Next;
        if(bPreviewMoved&&IsOpen()){ComputeLayout(Geometry);}
        else{LayoutCard();}
    }
    else if(!IsOpen()&&bRing&&Focus().Kind==EHit::Stat){LayoutCard();}
    const FHit Shown0=Focus();
    const int32 FocusedRingStat=(!IsOpen()&&bRing&&Shown0.Kind==EHit::Stat)?Shown0.Index:INDEX_NONE;
    if(bRing)
    {
        if(FocusedRingStat!=LastHoveredRingStat)
        {
            const double Now=UiNow();
            if(FocusedRingStat!=INDEX_NONE&&!bPinnedRing&&(LastRingHoverCueAt<0.||Now-LastRingHoverCueAt>=.045))
            {
                LastRingHoverCueAt=Now;
                LDWidgets::PlayCue(this,ELDAudioCue::UIHover);
            }
            LastHoveredRingStat=FocusedRingStat;
        }
    }
    else{LastHoveredRingStat=INDEX_NONE;}
    if(!IsOpen()&&!Ring.Stats.IsEmpty())
    {
        const int32 Count=Ring.Stats.Num();
        RingHover.SetNumZeroed(Count);
        RingShownPoints.SetNumZeroed(Count);
        const float HoverAlpha=1.f-FMath::Exp(-Dt/.048f);
        const float PointAlpha=1.f-FMath::Exp(-Dt/.060f);
        for(int32 Stat=0;Stat<Count;++Stat)
        {
            const float TargetHover=FocusedRingStat==Stat?1.f:0.f;
            RingHover[Stat]=FMath::Lerp(RingHover[Stat],TargetHover,HoverAlpha);
            if(FMath::Abs(RingHover[Stat]-TargetHover)<.004f){RingHover[Stat]=TargetHover;}
            const float TargetPoints=float(ConfirmedStatPoints(Stat));
            RingShownPoints[Stat]=FMath::Lerp(RingShownPoints[Stat],TargetPoints,PointAlpha);
            if(FMath::Abs(RingShownPoints[Stat]-TargetPoints)<.01f){RingShownPoints[Stat]=TargetPoints;}
        }
    }
    TrackLift();
    TrackJoin();
    TickMoves();
    bTakesPointer=!Next.IsNone()||!Selected.IsNone();
    ApplyVisibility();
    // A library card looked at loses its 新 mark.
    if(Shown0.Kind==EHit::Hand&&Ring.Hand.IsValidIndex(Shown0.Index)&&Ring.Hand[Shown0.Index].bFresh&&Storage.IsValid())
    {Storage->MarkSeen(Ring.Hand[Shown0.Index].Key);}
}

// ---- input ---------------------------------------------------------------------------------------------------------------

void ULDWorkshop::PinHover(EHit Kind,int32 Host,int32 Index){Pinned=Kind==EHit::None?FHit():FHit{Kind,Host,Index};}
bool ULDWorkshop::SelectHand(int32 Index)
{
    if(!Ring.Hand.IsValidIndex(Index)){Selected=NAME_None;return false;}
    Selected=Ring.Hand[Index].Key;return true;
}
void ULDWorkshop::ShowTab(ETab Next){SetTab(Next,true);TabAt=-1.;}
void ULDWorkshop::ExpandBatch(int32 ShownIndex,bool bOpen){if(const FBatch* Batch=BatchOf(ShownIndex)){Folded.Add(Batch->Offer,bOpen);}}
void ULDWorkshop::PinDrag(int32 ShownIndex,int32 Option,int32 OverHost)
{
    if(ShownIndex==INDEX_NONE){bDragging=false;DraggedOption=FHit();PinnedOver=INDEX_NONE;return;}
    bDragging=true;DraggedOption=FHit{EHit::Option,ShownIndex,Option};PinnedOver=OverHost;
}
void ULDWorkshop::PinDragHand(int32 Index,int32 OverHost)
{
    PinDrag(INDEX_NONE,INDEX_NONE,INDEX_NONE);
    if(SelectHand(Index)){bDragging=true;PinnedOver=OverHost;}
}
const FCard* ULDWorkshop::SelectedCard() const
{
    if(Selected.IsNone()){return nullptr;}
    if(const FCard* Held=Ring.Hand.FindByPredicate([this](const FCard& Card){return Card.Key==Selected;})){return Held;}
    for(const FHost& Host:Ring.Hosts)
    {
        if(const FCard* Held=Host.Cards.FindByPredicate([this](const FCard& Card){return Card.Keys.Contains(Selected);})){return Held;}
    }
    return nullptr;
}
const LDHUD::FDeliveryPicker* ULDWorkshop::PickerOf(int32 HostIndex) const
{
    if(HostIndex<1||HostIndex>3||!Latest.Content){return nullptr;}
    if(PickerMemo!=ModelSerial||Pickers.Num()!=3)
    {
        PickerMemo=ModelSerial;Pickers.Reset();
        for(uint8 PickSlot=0;PickSlot<3;++PickSlot){Pickers.Add(LDHUD::DeliveryPicker(View0,Latest.Content,PickSlot,Latest.Keys));}
    }
    return &Pickers[HostIndex-1];
}
bool ULDWorkshop::CancelInteraction()
{
    if(!bDragging){return CloseTree();}
    Selected=NAME_None;Hovered=FHit();DraggedOption=FHit();PressHit=FHit();PinnedOver=INDEX_NONE;
    bDragging=bPressing=bDragFromRow=false;
    if(const TSharedPtr<SWidget> Widget=GetCachedWidget();Widget.IsValid()&&Widget->HasMouseCapture()
        &&FSlateApplication::IsInitialized()){FSlateApplication::Get().ReleaseAllPointerCapture();}
    return true;
}
bool ULDWorkshop::CloseTree()
{
    const bool bWas=Tree.Kind!=FTree::EKind::None;
    Tree=FTree();
    return bWas;
}
bool ULDWorkshop::AskElement(int32 Host,FName Definition,const FGuid& Offer,int32 Option,FName Key)
{
    const FLDDemoCardDefinition* Card=LDHUD::CardDefinitionOf(Latest.Content,Definition);
    if(!Card||Card->ChooseElements.Num()<2||!Ring.Hosts.IsValidIndex(Host)){return false;}
    Tree=FTree();
    Tree.Kind=FTree::EKind::Element;Tree.Host=Host;Tree.Card=Definition;Tree.Offer=Offer;Tree.Option=Option;Tree.Key=Key;
    Tree.Elements=Card->ChooseElements;
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    return true;
}
void ULDWorkshop::Choose(int32 Index)
{
    // A delivery that returns cards carrying a milestone tier asks once more; the tree stays open for the second choice.
    if(Tree.Kind==FTree::EKind::Delivery&&Latest.Content)
    {
        const LDHUD::FDeliveryPicker* Picker=PickerOf(Tree.Host);
        if(Picker&&Picker->Options.IsValidIndex(Index)&&!Picker->Options[Index].bCurrent
            &&!ConfirmChange(Picker->Options[Index].Row,LDWorkshop::DeliveryChange(View0,*Latest.Content,ChangeContext(),Picker->Slot,Picker->Options[Index].Row),
                TEXT("再选一次换投送"))){return;}
    }
    const FTree Picked=Tree;
    CloseTree();
    if(Picked.Kind==FTree::EKind::Delivery)
    {
        // The delivery: the held one does nothing.
        const LDHUD::FDeliveryPicker* Picker=PickerOf(Picked.Host);
        if(!Choices.IsValid()||!Picker||!Picker->Options.IsValidIndex(Index)){return;}
        const LDHUD::FDeliveryOption& Option=Picker->Options[Index];
        if(!Option.bCurrent){Choices->SetDelivery(Picker->Slot,Option.Row);}
        return;
    }
    if(Picked.Kind!=FTree::EKind::Element||!Picked.Elements.IsValidIndex(Index)||!Ring.Hosts.IsValidIndex(Picked.Host)){return;}
    const ELDDemoElement Element=Picked.Elements[Index];
    // A batch's option is picked and installed on the row with it; a library copy goes onto the row with it.
    if(Picked.Offer.IsValid())
    {
        if(!Choices.IsValid()){return;}
        if(Sent.Offer!=Picked.Offer||Sent.Option!=Picked.Option){NotePick(Picked.Offer,Picked.Option,FBox2D(ForceInit));}
        if(Picked.Host>=1&&Picked.Host<=3){Choices->PickCardOn(Picked.Offer,Picked.Option,uint8(Picked.Host-1),Element);}
        else if(Picked.Host==0&&SitsOnBodyIn(Latest.Content,Picked.Card)){Choices->PickCardOn(Picked.Offer,Picked.Option,ULDChoicesPanel::BodySlot,Element);}
        else{Choices->PickCard(Picked.Offer,Picked.Option,true,Element);}
        return;
    }
    if(Storage.IsValid()&&!Picked.Key.IsNone()){Storage->DropOn(Picked.Key,Ring.Hosts[Picked.Host].Column,Picked.Replacing,Element);}
}
void ULDWorkshop::PaintElementPair(FPainter& P) const
{
    const float U=Layout.U,F=Layout.F;
    const FBox2D& Box=Layout.Tree;
    const auto At=[&](float X,float Y){return Box.Min+FVector2D(X,Y)*U;};
    P.Text(TEXT("元素搭配"),At(20,26),Face(EFace::Heavy,21.f,F),Glass::Ice,FVector2D(0.,.5));
    P.Text(TEXT("目标身上已有"),At(20,55),Face(EFace::Regular,16.f,F),Glass::Mist,FVector2D(0.,.5));
    P.Text(TEXT("再打上"),At(20,146),Face(EFace::Regular,16.f,F),Glass::Mist,FVector2D(0.,.5));
    for(const FBoxHit& Each:Layout.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Pair||Each.Hit.Host==INDEX_NONE){continue;}
        const bool bBack=Each.Hit.Host==2;
        const bool bChosen=!bBack&&Each.Hit.Index==(Each.Hit.Host==0?Tree.HeldElement:Tree.IncomingElement);
        const FLinearColor Ink=bBack?Glass::Mist:ElementInk(Tree.Elements[Each.Hit.Index]);
        Glass::Panel(P,Each.Box,U,Focus()==Each.Hit?.65f:0.f);
        if(bChosen){Glass::Rim(P,Each.Box,U,2.f,Ink);}
        P.Text(bBack?FString(TEXT("返回")):LDHUD::ElementName(Tree.Elements[Each.Hit.Index]),Each.Box.GetCenter(),
            Face(EFace::Bold,bBack?15.f:19.f,F),Ink,FVector2D(.5,.5));
    }
    if(!Tree.Elements.IsValidIndex(Tree.HeldElement)||!Tree.Elements.IsValidIndex(Tree.IncomingElement)){return;}
    const auto Held=Tree.Elements[Tree.HeldElement],Incoming=Tree.Elements[Tree.IncomingElement];
    const auto Reaction=LDCombatElements::ReactionOf(LDCombatElements::FromDemo(Held),LDCombatElements::FromDemo(Incoming));
    const FString Name=LDTerms::ReactionTerm(uint8(Reaction));
    P.Text(LDHUD::ElementName(Held)+TEXT(" + ")+LDHUD::ElementName(Incoming)+TEXT("  →  ")+(Name.IsEmpty()?TEXT("没有反应"):Name),
        At(20,248),Face(EFace::Heavy,22.f,F),LDBroadcast::Gold,FVector2D(0.,.5));
    const auto Font=Face(EFace::Regular,17.f,F);
    const FString Rule=Name.IsEmpty()?TEXT("相同元素之间不会触发反应。"):LDTerms::ReactionExplanation(Name);
    float Y=282.f;
    for(const FString& Line:LDRingPaint::Wrap(Rule,Font,(WingWidth-40.f)*U,3))
    {P.Text(Line,At(20,Y),Font,Glass::Ice);Y+=26.f*F/U;}
}
void ULDWorkshop::PaintTree(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!L.Tree.bIsValid||Tree.Kind==FTree::EKind::None){return;}
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const FLDDemoContentDefinitions* Content=Latest.Content;
    const FBox2D Box=L.Tree;
    P.Fill(RoundRect(Box,6.f*U),LDBroadcast::Ink.CopyWithNewOpacity(.94f));
    Glass::Rim(P,Box,U,1.f,Glass::Ice.CopyWithNewOpacity(.25f),6.f);
    if(Tree.Kind==FTree::EKind::Pair){PaintElementPair(P);return;}
    // The root: the card going in (its tile rimmed dashed-ember like a place not yet taken) or the skill's key, then the ask.
    const float RootY=float(Box.Min.Y)+(TreePad+TreeHead*.5f)*U;
    float X=float(Box.Min.X)+TreePad*U;
    if(Tree.Kind==FTree::EKind::Element)
    {
        const FBox2D Tile=BoxAt(FVector2D(X,RootY-13.f*U),FVector2D(26.f,26.f)*U);
        PaintTile(P,Tile,LDHUD::ContentIconId(Content,Tree.Card.ToString()),LDHUD::ContentName(Content,Tree.Card.ToString()),ELDCardForm::Build,Tree.Card,ETile::Plain);
        Glass::Rim(P,Grow(Tile,2.f*U),U,1.5f,Glass::Ember,4.f);
        X=float(Tile.Max.X)+10.f*U;
        X+=float(P.Text(LDHUD::ContentName(Content,Tree.Card.ToString()),FVector2D(X,RootY),Face(EFace::Heavy,18.f,F),Glass::Ice,FVector2D(0.,.5)).X)+10.f*U;
        P.Text(TEXT("选元素"),FVector2D(X,RootY),Face(EFace::Regular,15.f,F),Glass::Ember,FVector2D(0.,.5));
    }
    else if(Ring.Hosts.IsValidIndex(Tree.Host))
    {
        X+=float(P.Text(Ring.Hosts[Tree.Host].Key,FVector2D(X,RootY),Face(EFace::Heavy,18.f,F),Glass::Ice,FVector2D(0.,.5)).X)+10.f*U;
        P.Text(TEXT("换投送"),FVector2D(X,RootY),Face(EFace::Regular,15.f,F),Glass::Ember,FVector2D(0.,.5));
    }
    // The branches: a trunk down from the root and one twig into each node.
    const float TrunkX=float(Box.Min.X)+(TreePad+12.f)*U;
    const FLinearColor Branch=Glass::Ice.CopyWithNewOpacity(.3f);
    const LDHUD::FDeliveryPicker* Picker=Tree.Kind==FTree::EKind::Delivery?PickerOf(Tree.Host):nullptr;
    float LastY=RootY;
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Choice||Each.Hit.Index==INDEX_NONE){continue;}
        const FBox2D Node=Each.Box;
        const float MidY=float(Node.GetCenter().Y);
        LastY=MidY;
        P.Stroke({FVector2D(TrunkX,MidY),FVector2D(Node.Min.X-2.f*U,MidY)},2.f*U,Branch);
        const bool bHot=Shown0==Each.Hit;
        FLinearColor Accent=Glass::Ember;
        float TX=float(Node.Min.X)+12.f*U;
        if(Tree.Kind==FTree::EKind::Element&&Tree.Elements.IsValidIndex(Each.Hit.Index))
        {
            const ELDDemoElement Element=Tree.Elements[Each.Hit.Index];
            Accent=ElementInk(Element);
            if(bHot){P.Fill(RoundRect(Node,4.f*U),FLinearColor::White.CopyWithNewOpacity(.08f));}
            P.Fill(RoundRect(BoxAt(FVector2D(TX,MidY-7.f*U),FVector2D(14.f,14.f)*U),7.f*U),Accent);
            TX+=24.f*U;
            TX+=float(P.Text(LDHUD::ElementName(Element),FVector2D(TX,MidY),Face(EFace::Heavy,17.f,F),Accent,FVector2D(0.,.5)).X)+12.f*U;
            const FString Line=GroundChoiceLine(Content,Tree.Card,Element);
            if(!Line.IsEmpty()){P.Text(Line,FVector2D(TX,MidY),Face(EFace::Regular,16.f,F),Glass::Ice,FVector2D(0.,.5));}
        }
        else if(Picker&&Picker->Options.IsValidIndex(Each.Hit.Index))
        {
            const LDHUD::FDeliveryOption& Option=Picker->Options[Each.Hit.Index];
            if(bHot){P.Fill(RoundRect(Node,4.f*U),FLinearColor::White.CopyWithNewOpacity(.08f));}
            const FBox2D Icon=BoxAt(FVector2D(TX,MidY-14.f*U),FVector2D(28.f,28.f)*U);
            if(UTexture2D* Texture=LDUIIcons::Find(Option.IconId)){P.Image(Texture,Icon);}
            else{Glass::Rim(P,Icon,U,1.f,Glass::Ice.CopyWithNewOpacity(.3f),3.f);P.Text(Option.Name.Left(1),Icon.GetCenter(),Face(EFace::Heavy,15.f,F),Glass::Ice,FVector2D(.5,.5));}
            TX=float(Icon.Max.X)+10.f*U;
            TX+=float(P.Text(Option.Name,FVector2D(TX,MidY),Face(EFace::Heavy,17.f,F),Glass::Ice,FVector2D(0.,.5)).X)+10.f*U;
            // The current one shows only its ✓.
            if(Option.bCurrent){P.Text(TEXT("✓"),FVector2D(Node.Max.X-10.f*U,MidY),Face(EFace::Heavy,17.f,F),Glass::Ember,FVector2D(1.,.5));}
            else if(!bHot)
            {
                const float Right=float(Node.Max.X)-8.f*U;
                P.Text(OneLine(Option.Line(Content),Face(EFace::Regular,14.f,F),FMath::Max(20.f*U,Right-TX)),FVector2D(TX,MidY),Face(EFace::Regular,14.f,F),Glass::Mist,FVector2D(0.,.5));
            }
        }
        if(bHot){P.Fill(RectOf(FBox2D(FVector2D(Node.Min.X,Node.Min.Y+6.f*U),FVector2D(Node.Min.X+3.f*U,Node.Max.Y-6.f*U))),Accent);}
    }
    // The 攻击/非攻击 node: the current setting; hovered, what switching does.
    if(Picker&&Ring.Hosts.IsValidIndex(Tree.Host))
    {
        if(const FBoxHit* Toggle=L.Boxes.FindByPredicate([this](const FBoxHit& Each){return Each.Hit==FHit{EHit::Toggle,Tree.Host,INDEX_NONE};}))
        {
            const FBox2D Node=Toggle->Box;
            const float MidY=float(Node.GetCenter().Y);
            LastY=MidY;
            P.Stroke({FVector2D(TrunkX,MidY),FVector2D(Node.Min.X-2.f*U,MidY)},2.f*U,Branch);
            const bool bHot=Shown0==Toggle->Hit;
            const bool bNonAttack=Ring.Hosts[Tree.Host].bNonAttack;
            if(bHot){P.Fill(RoundRect(Node,4.f*U),FLinearColor::White.CopyWithNewOpacity(.08f));}
            float TX=float(Node.Min.X)+12.f*U;
            for(const bool bOption:{false,true})
            {
                const bool bOn=bOption==bNonAttack;
                const FString Word=bOption?LDTerms::NonAttack:LDTerms::Attack;
                const FSlateFontInfo Font=Face(EFace::Heavy,17.f,F);
                const FBox2D Chip(FVector2D(TX,MidY-12.f*U),FVector2D(TX+WidthOf(Word,Font)+16.f*U,MidY+12.f*U));
                Glass::Rim(P,Chip,U,bOn?1.5f:1.f,(bOn?Glass::Ember:Glass::Ice).CopyWithNewOpacity(bOn?.9f:.3f),8.f);
                P.Text(Word,Chip.GetCenter(),Font,bOn?Glass::Ember:Glass::Mist,FVector2D(.5,.5));
                TX=float(Chip.Max.X)+8.f*U;
            }
            const bool bDelivery=Shown0.Kind==EHit::Choice&&Picker->Options.IsValidIndex(Shown0.Index)&&!Picker->Options[Shown0.Index].bCurrent;
            const FString Detail=bDelivery?Picker->Options[Shown0.Index].Line(Content):LDHUD::NonAttackToggle(View0,Content,Picker->Slot).Line(Content);
            if(bHot||bDelivery)
            {
                const FString Action=bDelivery?TEXT("换为")+Picker->Options[Shown0.Index].Name:bNonAttack?FString(TEXT("切回攻击")):FString(TEXT("切为"))+LDTerms::NonAttack;
                P.Text(Action,FVector2D(Node.Max.X-8.f*U,MidY),Face(EFace::Bold,16.f,F),Glass::Ember,FVector2D(1.,.5));
            }
            const auto Font=Face(EFace::Regular,16.f,F);
            float TY=float(Node.Max.Y)+6.f*U;
            for(const FString& Line:LDRingPaint::Wrap(Detail,Font,float(Node.GetSize().X)-20.f*U,4))
            {P.Text(Line,FVector2D(Node.Min.X+10.f*U,TY),Font,Glass::Ice);TY+=24.f*F;}
        }
    }
    P.Stroke({FVector2D(TrunkX,RootY+TreeHead*.5f*U-4.f*U),FVector2D(TrunkX,LastY)},2.f*U,Branch);
}
const LDHUD::FCraftSlotPreview* ULDWorkshop::PreviewOn(FName Card,int32 HostIndex) const
{
    if(Card.IsNone()||HostIndex<1||HostIndex>3||!Latest.Content){return nullptr;}
    if(PreviewMemoCard!=Card||PreviewMemoModel!=ModelSerial)
    {
        PreviewMemoCard=Card;PreviewMemoModel=ModelSerial;
        // The after numbers read the stats with the card's own point on (PV-01).
        LDHUD::FStatHoverPreview Point;
        const bool bPoint=CardPointPreview(Card,Point)&&!Point.AfterAttributes.IsEmpty();
        // PV-04: both on the permanent stats (CardPointPreview projects the point without temporary terms).
        const LDHUD::FCardStats& Lasting=LastingStats();
        LDHUD::FCardStats After=bPoint?LDHUD::CardStatsOf(Latest.Stats.Level,Point.AfterAttributes,Latest.Content?&Latest.Content->Parameters:nullptr):Lasting;
        After.CurrentShieldP2=Latest.Stats.CurrentShieldP2;After.DamageFactorBp=Latest.Stats.DamageFactorBp;
        After.bShowScalingFormula=Latest.Stats.bShowScalingFormula;
        FMemory::Memcpy(After.StatPoints,Lasting.StatPoints,sizeof(After.StatPoints));
        PreviewMemo=LDHUD::CraftPreview(Card,View0,Latest.Content,Lasting,Latest.Keys,ELDDemoElement::None,bPoint?&After:nullptr);
    }
    if(!PreviewMemo.bBuild){return nullptr;}
    return PreviewMemo.Slots.FindByPredicate([HostIndex](const LDHUD::FCraftSlotPreview& Row){return Row.Slot==uint8(HostIndex-1);});
}
const LDHUD::FCraftSlotPreview* ULDWorkshop::OptionPreview(int32 Batch,int32 Index) const
{
    if(!Ring.Batches.IsValidIndex(Batch)||!Ring.Batches[Batch].Options.IsValidIndex(Index)){return nullptr;}
    const FOption& Option=Ring.Batches[Batch].Options[Index];
    return Option.Form==ELDCardForm::Build?PreviewOn(Option.Id,Option.TargetHost):nullptr;
}
bool ULDWorkshop::CardPointPreview(FName Card,LDHUD::FStatHoverPreview& Out) const
{
    const FLDDemoContentDefinitions* Content=Latest.Content;
    const FString StatId=Content?LDHUD::CardStatId(Content,Card):FString();
    if(StatId.IsEmpty()||!View0.bValid){return false;}
    const TArray<const FLDDemoStatDefinition*> StatDefs=Content->StatsInDesignOrder();
    const int32 Index=Content->StatDesignIndex(StatId);
    if(!StatDefs.IsValidIndex(Index)){return false;}
    // An installed card's point counts like an allocated one (LDAttributeProjection's Cards term, LDMilestones::AddCard).
    const int32 Points=Ring.Stats.IsValidIndex(Index)?Ring.Stats[Index].Points:LDHUD::StatPointsOf(View0,FName(*StatId));
    Out=LDHUD::StatHoverPreview(*StatDefs[Index],Points,1,1,false,Latest.Attributes,*Content,SnapshotOf(),&View0,Latest.Combat,true);
    return true;
}
const FLDDemoContentSnapshot* ULDWorkshop::SnapshotOf() const
{
    return Latest.Snapshot?Latest.Snapshot:StatBar.IsValid()?StatBar->ContentSnapshot():nullptr;
}
const LDHUD::FCardStats& ULDWorkshop::LastingStats() const
{
    if(!bLastingMemo||LastingMemoModel!=ModelSerial)
    {
        bLastingMemo=true;LastingMemoModel=ModelSerial;LastingMemo=Latest.Stats;
        const FLDDemoContentSnapshot* Snapshot=SnapshotOf();
        const TArray<FLDCombatAttributeRowView> Rows=Snapshot&&View0.bValid?LDHUD::PermanentAttributes(*Snapshot,View0,Latest.Combat)
            :TArray<FLDCombatAttributeRowView>();
        if(!Rows.IsEmpty())
        {
            LastingMemo=LDHUD::CardStatsOf(Latest.Stats.Level,Rows,Latest.Content?&Latest.Content->Parameters:nullptr);
            LastingMemo.CurrentShieldP2=Latest.Stats.CurrentShieldP2;LastingMemo.DamageFactorBp=Latest.Stats.DamageFactorBp;
            LastingMemo.bShowScalingFormula=Latest.Stats.bShowScalingFormula;
            FMemory::Memcpy(LastingMemo.StatPoints,Latest.Stats.StatPoints,sizeof(LastingMemo.StatPoints));
        }
    }
    return LastingMemo;
}
const LDHUD::FStatSheet& ULDWorkshop::Sheet() const
{
    // Rebuilt with the model, a new owner view and every quarter second of the clock (the strip's seconds).
    const int64 Now=Latest.NowMs>=0?Latest.NowMs:Latest.Combat?Latest.Combat->AsOfMs:0;
    const uint64 Revision=Latest.Combat?Latest.Combat->Revision:0;
    if(!bSheetMemo||SheetMemoModel!=ModelSerial||SheetMemoRevision!=Revision||SheetMemoSecond!=Now/250)
    {
        bSheetMemo=true;SheetMemoModel=ModelSerial;SheetMemoRevision=Revision;SheetMemoSecond=Now/250;
        const FLDDemoContentSnapshot* Snapshot=SnapshotOf();
        SheetMemo=Snapshot&&View0.bValid?LDHUD::StatSheet(*Snapshot,View0,Latest.Combat,Latest.Attributes,Latest.NowMs):LDHUD::FStatSheet();
    }
    return SheetMemo;
}
bool ULDWorkshop::ShowsCountdown() const{return IsOpen()&&Tab==ETab::Stats&&!Sheet().Temporary.IsEmpty();}
uint8 ULDWorkshop::HeldTargets(FName& OutDefinition) const
{
    OutDefinition=NAME_None;
    ELDCardForm Form=ELDCardForm::Count;
    bool bNew=false;
    if(const FCard* Held=SelectedCard())
    {
        Form=Held->Form;OutDefinition=Held->Definition;
        bNew=Ring.Hand.ContainsByPredicate([this](const FCard& Card){return Card.Key==Selected;});
    }
    else if(const FOption* Option=OptionOf(bDragging?DraggedOption:Focus()))
    {
        if(Option->bToBag||Latest.bReadOnly||(!Option->bFits&&!Option->bSuggestedFits)){return 0;}
        Form=Option->Form;OutDefinition=Option->Id;bNew=true;
    }
    if(Form==ELDCardForm::Count){return 0;}
    if(HostFormOf(Form)!=ELDCardForm::Skill){return 1u<<0;}
    // A build card not yet installed lights only the rows its preview admits; an installed one moving keeps its capacity.
    if(FitMemoCard!=OutDefinition||FitMemoModel!=ModelSerial)
    {
        FitMemoCard=OutDefinition;FitMemoModel=ModelSerial;FitMemoRows=0;
        for(int32 HostIndex=1;HostIndex<=3;++HostIndex)
        {
            const LDHUD::FCraftSlotPreview* Row=PreviewOn(OutDefinition,HostIndex);
            const bool bTakes=Ring.Hosts.IsValidIndex(HostIndex)&&!Ring.Hosts[HostIndex].Active.IsNone()&&(!bNew||(Row&&Row->Fit==LDHUD::ECraftFit::Fits));
            if(bTakes){FitMemoRows|=uint8(1u<<HostIndex);}
        }
    }
    // An element card lights the body row too.
    return FitMemoRows|(SitsOnBodyIn(Latest.Content,OutDefinition)?uint8(1u<<0):uint8(0));
}
int32 ULDWorkshop::HeldOver() const
{
    if(bDragging&&PinnedOver!=INDEX_NONE){return PinnedOver;}
    if(const FHit Shown0=Focus();IsRowTarget(Shown0.Kind)){return Shown0.Host;}
    if(bDragging&&FSlateApplication::IsInitialized()&&GetCachedWidget().IsValid())
    {
        const FHit Under=HitAt(GetCachedGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
        if(IsRowTarget(Under.Kind)){return Under.Host;}
    }
    return INDEX_NONE;
}
ULDWorkshop::FRowPreview ULDWorkshop::PreviewOf() const
{
    FRowPreview Out;
    if(!IsOpen()||Latest.bVeiled||Latest.bReadOnly||Tree.Kind!=FTree::EKind::None){return Out;}
    // What is held or hovered: a dragged option, a selected library card, a hovered option or library card.
    const FHit Shown0=Focus();
    const FOption* Option=bDragging?OptionOf(DraggedOption):nullptr;
    const FCard* Card=nullptr;
    if(!Option&&!Selected.IsNone()){Card=Ring.Hand.FindByPredicate([this](const FCard& Each){return Each.Key==Selected;});}
    if(!bDragging&&!Option&&!Card&&Tab==ETab::Offers&&Shown0.Kind==EHit::Option){Option=OptionOf(Shown0);}
    if(Option&&((Choices.IsValid()&&Choices->HasPendingRequest())
        ||LDProgression::CommandGate(ELDBuildCommandKind::PickCard,ChangeContext())!=ELDGrowthReason::None)){return Out;}
    if(Option){Out.Card=Option->Id;Out.IconId=Option->IconId;Out.Name=Option->Name;Out.Form=Option->Form;}
    else if(Card){Out.Card=Card->Definition;Out.IconId=Card->IconId;Out.Name=Card->Name;Out.Form=Card->Form;}
    else{return Out;}
    if(Out.Form!=ELDCardForm::Build||!Latest.Content||LDHUD::WorkshopFull(View0,Latest.Content)){return {};}
    if(Option&&!bDragging)
    {
        if(Option->bToBag||!Option->bSuggestedFits){return {};}
        Out.Host=Option->TargetHost;
    }
    else
    {
        Out.Host=HeldOver();
    }
    Out.Slot=PreviewOn(Out.Card,Out.Host);
    if(!Out.Slot||Out.Slot->Fit!=LDHUD::ECraftFit::Fits||!Ring.Hosts.IsValidIndex(Out.Host)
        ||Ring.Hosts[Out.Host].Active!=Out.Slot->Active||Ring.Hosts[Out.Host].bLocked){return {};}
    return Out;
}
bool ULDWorkshop::HandleKey(int32 Index,bool bAlt)
{
    if(Index==INDEX_NONE||!Ring.bValid||!IsOpen()||Latest.bVeiled){return false;}
    // The first batch shown open on the batches tab's current page takes the key.
    if(Tab!=ETab::Offers){return false;}
    const int32 ShownIndex=KeyBatch();
    const FBatch* Batch=BatchOf(ShownIndex);
    if(!Batch||!Batch->Options.IsValidIndex(Index)){return false;}
    Click(FHit{EHit::Option,ShownIndex,Index},bAlt);
    return true;
}
FReply ULDWorkshop::NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FHit Hit=HitAt(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
    const bool bRight=Event.GetEffectingButton()==EKeys::RightMouseButton;
    // A press off the open tree only closes it (nothing is sent); the delivery chip toggles its own tree.
    if(Tree.Kind!=FTree::EKind::None&&!KeepsTreeOpen(Hit.Kind))
    {
        CloseTree();
        LDWidgets::PlayCue(this,ELDAudioCue::UITab);
        return Hit.IsNone()?FReply::Unhandled():FReply::Handled();
    }
    if(Hit.IsNone())
    {
        // A click on the world puts a selected card back; the click itself still reaches the world.
        if(!Selected.IsNone()){Selected=NAME_None;LDWidgets::PlayCue(this,ELDAudioCue::UITab);}
        return FReply::Unhandled();
    }
    if(Event.GetEffectingButton()!=EKeys::LeftMouseButton&&!bRight){return FReply::Unhandled();}
    // A card or an option may be dragged: the press waits for a move or a release.
    const bool bDraggable=!bRight&&!Latest.bReadOnly&&(Hit.Kind==EHit::Hand||Hit.Kind==EHit::Installed||Hit.Kind==EHit::Option);
    if(bDraggable&&GetCachedWidget().IsValid())
    {
        bPressing=true;bDragging=false;PressHit=Hit;PressAt=Event.GetScreenSpacePosition();
        return FReply::Handled().CaptureMouse(GetCachedWidget().ToSharedRef());
    }
    Click(Hit,bRight);
    return FReply::Handled();
}
FReply ULDWorkshop::NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event)
{
    if(bPressing&&!bDragging&&FVector2D::Distance(Event.GetScreenSpacePosition(),PressAt)>=8.f){BeginDrag();}
    return bPressing?FReply::Handled():Super::NativeOnMouseMove(Geometry,Event);
}
FReply ULDWorkshop::NativeOnMouseButtonUp(const FGeometry& Geometry,const FPointerEvent& Event)
{
    if(!bPressing||Latest.bVeiled||Event.GetEffectingButton()!=EKeys::LeftMouseButton){return Super::NativeOnMouseButtonUp(Geometry,Event);}
    bPressing=false;
    if(bDragging)
    {
        // The held picture flies on from where the player let go of it.
        const FVector2D Let=Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
        const FBox2D HeldBox=Grow(FBox2D(Let,Let),30.f*Layout.U);
        if(const FBatch* Batch=BatchOf(DraggedOption.Host);Batch&&DraggedOption.Kind==EHit::Option){NotePick(Batch->Offer,DraggedOption.Index,HeldBox);}
        else if(!Selected.IsNone()){Sent=FSent();Sent.Key=Selected;Sent.From=HeldBox;Sent.At=UiNow();}
        DropAt(HitAt(Let));
    }
    else{Click(PressHit,false);}
    bDragging=false;
    return FReply::Handled().ReleaseMouseCapture();
}
void ULDWorkshop::NativeOnMouseCaptureLost(const FCaptureLostEvent& Event)
{
    if(bDragging){Selected=NAME_None;Hovered=FHit();}
    bPressing=false;bDragging=false;bDragFromRow=false;DraggedOption=FHit();PressHit=FHit();
    Super::NativeOnMouseCaptureLost(Event);
}
void ULDWorkshop::BeginDrag()
{
    bDragging=true;bDragFromRow=false;
    Selected=NAME_None;DraggedOption=FHit();
    switch(PressHit.Kind)
    {
    case EHit::Hand: if(Ring.Hand.IsValidIndex(PressHit.Index)){Selected=Ring.Hand[PressHit.Index].Key;}break;
    case EHit::Installed:
        if(Ring.Hosts.IsValidIndex(PressHit.Host)&&Ring.Hosts[PressHit.Host].Cards.IsValidIndex(PressHit.Index))
        {Selected=Ring.Hosts[PressHit.Host].Cards[PressHit.Index].Keys.Last();bDragFromRow=true;}
        break;
    case EHit::Option: if(OptionOf(PressHit)){DraggedOption=PressHit;}break;
    default: break;
    }
    if(Selected.IsNone()&&DraggedOption.IsNone()){bDragging=false;bPressing=false;return;}
    LDWidgets::PlayCue(this,ELDAudioCue::UIPickup);
}
void ULDWorkshop::DropAt(const FHit& Target)
{
    bDragging=false;
    const bool bOnRow=IsRowTarget(Target.Kind);
    // An option dropped on a row: picked and installed there (a Q/W/E row through PickCardOn, the body row as a plain pick);
    // anywhere else it stays on offer.
    if(!DraggedOption.IsNone())
    {
        const FHit Dragged=DraggedOption;DraggedOption=FHit();
        const FBatch* Batch=BatchOf(Dragged.Host);
        if(!bOnRow||!Batch||!Choices.IsValid()){return;}
        const FOption* Moved=OptionOf(Dragged);
        const bool bBodyElement=Moved&&Target.Host==0&&Moved->Form==ELDCardForm::Build&&SitsOnBodyIn(Latest.Content,Moved->Id);
        if(Moved&&(Target.Host==Moved->TargetHost||(Target.Host>=1&&Target.Host<=3)||bBodyElement)
            &&AskElement(Target.Host,Moved->Id,Batch->Offer,Dragged.Index,NAME_None)){return;}
        if(Target.Host>=1&&Target.Host<=3){Choices->PickCardOn(Batch->Offer,Dragged.Index,uint8(Target.Host-1));}
        else if(bBodyElement){Choices->PickCardOn(Batch->Offer,Dragged.Index,ULDChoicesPanel::BodySlot);}
        else if(const FOption* Option=OptionOf(Dragged);Option&&Option->TargetHost==Target.Host){Choices->PickCard(Batch->Offer,Dragged.Index,true);}
        else if(Option){TellRefusal(FString::Printf(TEXT("这张牌只能%s"),*FormPlace(Option->Form)));}
        return;
    }
    if(bOnRow&&!(Target.Kind==EHit::Installed&&Ring.Hosts.IsValidIndex(Target.Host)&&Ring.Hosts[Target.Host].Cards.IsValidIndex(Target.Index)
        &&Ring.Hosts[Target.Host].Cards[Target.Index].Keys.Contains(Selected)))
    {
        // A card goes through the row's own click path; dropped on an installed card it names that card to replace.
        Click(FHit{EHit::Row,Target.Host,Target.Kind==EHit::Installed?Target.Index:INDEX_NONE},false);
    }
    else if(!bOnRow&&bDragFromRow&&Storage.IsValid())
    {
        // Dragged off its row: an uninstall, asking once more when a milestone tier goes (the cards returned with it counted).
        const FLDCardInstanceView* Owned=View0.bValid?LDHUD::FindCard(View0,Selected):nullptr;
        const LDWorkshop::FBuildChange Change=Owned&&Latest.Content?LDWorkshop::UninstallChange(View0,*Latest.Content,ChangeContext(),Owned->Serial)
            :LDWorkshop::FBuildChange();
        if(ConfirmChange(Selected,Change,TEXT("再拖出一次卸下"))){Storage->DropInStorage(Selected);}
    }
    Selected=NAME_None;bDragFromRow=false;
}
FReply ULDWorkshop::NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event)
{
    const FHit Hit=HitAt(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
    if(Hit.Kind==EHit::Stat&&StatBar.IsValid()&&Event.GetWheelDelta()!=0.f)
    {
        const bool bUp=Event.GetWheelDelta()>0.f;
        if(!IsOpen())
        {
            const bool bChanged=bUp?StatBar->StageAllocation(Hit.Index,1):StatBar->UndoStagedAllocation(Hit.Index);
            if(bChanged){Rebuild();LDWidgets::PlayCue(this,ELDAudioCue::UIClick);}
        }
        else if(bUp)
        {
            StatBar->Allocate(Hit.Index,1);
        }
        else
        {
            // A refund that loses a milestone tier asks once more, like the right click.
            const int32 Step=StatBar->RefundStep(Hit.Index);
            const LDWorkshop::FBuildChange Change=Latest.Content&&Ring.Stats.IsValidIndex(Hit.Index)
                ?LDWorkshop::RefundChange(StatBar->EffectiveView(),*Latest.Content,Ring.Stats[Hit.Index].Id,Step):LDWorkshop::FBuildChange();
            if(ConfirmChange(Ring.Stats.IsValidIndex(Hit.Index)?Ring.Stats[Hit.Index].Id:FName(),Change,TEXT("再滚一次退点")))
            {StatBar->Refund(Hit.Index,Step);}
        }
        return FReply::Handled();
    }
    return Super::NativeOnMouseWheel(Geometry,Event);
}
void ULDWorkshop::ProbeClick(EHit Kind,int32 Host,int32 Index,bool bRight)
{
#if WITH_DEV_AUTOMATION_TESTS
    Click(FHit{Kind,Host,Index},bRight);
#endif
}
bool ULDWorkshop::ProbeBox(EHit Kind,int32 Host,int32 Index,FVector2D& OutAbsolute) const
{
    const FHit Hit{Kind,Host,Index};
    const FBoxHit* Box=Layout.Boxes.FindByPredicate([&Hit](const FBoxHit& Each){return Each.Hit==Hit;});
    if(!Box||!IsOpen()||!GetCachedWidget().IsValid()){return false;}
    OutAbsolute=FVector2D(GetCachedGeometry().LocalToAbsolute(Box->Box.GetCenter()));
    return true;
}
#if WITH_DEV_AUTOMATION_TESTS
TArray<FString> ULDWorkshop::ProbeOptionLines(int32 Batch,int32 Index) const
{
    const FHit Hit{EHit::Option,Batch,Index};
    const FBoxHit* Box=Layout.Boxes.FindByPredicate([&Hit](const FBoxHit& Each){return Each.Hit==Hit;});
    const FOption* Option=OptionOf(Hit);
    if(!Box||!Option||!IsExpanded(Batch)){return {};}
    const auto Font=Face(EFace::Bold,OptionTextPx,Layout.F);
    const float Width=float(Box->Box.GetSize().X)-(OptionInsetLeft+OptionInsetRight)*Layout.U;
    TArray<FString> Lines;
    for(const auto& Runs:WrapRuns(LDHUD::CardRuns(Option->Text),Font,Width,OptionLines,Layout.U))
    {
        FString& Line=Lines.AddDefaulted_GetRef();
        for(const auto& Run:Runs){Line+=Run.Text;}
    }
    return Lines;
}
FString ULDWorkshop::ProbeOptionFoot(int32 Batch,int32 Index) const
{
    const FHit Hit{EHit::Option,Batch,Index};
    const FBoxHit* Box=Layout.Boxes.FindByPredicate([&Hit](const FBoxHit& Each){return Each.Hit==Hit;});
    const FOption* Option=OptionOf(Hit);
    if(!Box||!Option||!IsExpanded(Batch)){return FString();}
    return RadarLine(Option->Radar,float(Box->Box.GetSize().X)-(OptionInsetLeft+OptionInsetRight)*Layout.U);
}
#endif
FString ULDWorkshop::RadarLine(const FRadar& Radar,float Width) const
{
    const float Least=FMath::Max(12.f,SmallestPx*Layout.U/Layout.F);
    for(const FString& Line:Radar.Lines)
    {
        if(WidthOf(Line,FitFace(Line,EFace::Bold,SmallestPx,Least,Layout.F,Width))<=Width){return Line;}
    }
    return Radar.Lines.IsEmpty()?FString():OneLine(Radar.Lines.Last(),Face(EFace::Bold,Least,Layout.F),Width);
}
void ULDWorkshop::Click(const FHit& Hit,bool bRight)
{
    ULDComponentStorage* Cards=Storage.Get();
    ULDChoicesPanel* Tray=Choices.Get();
    const FCard* Held=SelectedCard();
    // An empty-handed click on a row only opens its damage breakdown: the read-only page allows it.
    if(Latest.bReadOnly&&ChangesBuild(Hit.Kind)&&!(Hit.Kind==EHit::Row&&!Held)){TellRefusal(TEXT("当前只读"));return;}
    const bool bRestricted=Hit.Kind==EHit::Reroll||Hit.Kind==EHit::Skip||Hit.Kind==EHit::Toggle||Hit.Kind==EHit::Sell||Hit.Kind==EHit::Trade
        ||(Hit.Kind==EHit::Choice&&Tree.Kind==FTree::EKind::Delivery);
    if(bRestricted)
    {
        const ELDGrowthReason Reason=LDProgression::LearnGate({Latest.Stage,View0.LifePhase});
        if(Reason!=ELDGrowthReason::None){TellRefusal(LDHUD::GrowthReasonText(Reason));return;}
    }
    switch(Hit.Kind)
    {
    case EHit::Rules:
        if(!bRight&&Hit.Index==1)
        {
            Tree=FTree();Tree.Kind=FTree::EKind::Pair;
            Tree.Elements={ELDDemoElement::Water,ELDDemoElement::Chill,ELDDemoElement::Fire,ELDDemoElement::Rot,ELDDemoElement::Electric};
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        }
        return;
    case EHit::Pair:
        if(Tree.Kind!=FTree::EKind::Pair||bRight){return;}
        if(Hit.Host==2){CloseTree();LDWidgets::PlayCue(this,ELDAudioCue::UITab);return;}
        if(Tree.Elements.IsValidIndex(Hit.Index))
        {
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
            if(Hit.Host==0){Tree.HeldElement=Hit.Index;}
            if(Hit.Host==1){Tree.IncomingElement=Hit.Index;}
        }
        return;
    case EHit::Tab:
        if(Hit.Index>=0&&Hit.Index<=int32(ETab::Recipes)){SetTab(ETab(Hit.Index),true);LDWidgets::PlayCue(this,ELDAudioCue::UITab);}
        return;
    case EHit::Sheet:
        // A click keeps the row's sources open (again: closes them).
        SheetPinned=SheetPinned==Hit.Index?INDEX_NONE:Hit.Index;
        LayoutCard();LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    case EHit::Recipe:
        // Marks the recipe's cards wherever they are; again, or another recipe: lets them go.
        if(!bRight&&Ring.Recipes.IsValidIndex(Hit.Index))
        {
            MarkedRecipe=MarkedRecipe==Ring.Recipes[Hit.Index].Id?FName():Ring.Recipes[Hit.Index].Id;
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        }
        return;
    case EHit::SheetMode:
        bPermanentOnly=Hit.Index==1;
        LayoutCard();LDWidgets::PlayCue(this,ELDAudioCue::UITab);
        return;
    case EHit::More:
        // The next page of the group's cards (back to the first after the last), so every card can be dragged or taken off.
        if(Layout.Strips.IsValidIndex(Hit.Host)&&Hit.Index>=0&&Hit.Index<2)
        {
            int32& From=StripFrom.FindOrAdd(Hit.Host*2+Hit.Index);
            From+=FMath::Max(1,Layout.Strips[Hit.Host].Window[Hit.Index]);
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        }
        return;
    case EHit::Page:
        if(Tab==ETab::Offers){BatchPage=FMath::Clamp(BatchPage+Hit.Index,0,FMath::Max(0,BatchPages.Num()-1));}
        else{TabPage=FMath::Clamp(TabPage+Hit.Index,0,FMath::Max(0,TabPages.Num()-1));}
        TabAt=UiNow();AnimUntil=FMath::Max(AnimUntil,TabAt+TabTime);
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    case EHit::Batch:
        // The head toggles what is shown: a batch folded for room opens (and keeps its room), an open one folds.
        if(const FBatch* Batch=BatchOf(Hit.Host))
        {
            const int32 From=BatchPages.IsValidIndex(BatchPage)?BatchPages[BatchPage]:0;
            const int32 Place=Hit.Host-From;
            const bool bShownOpen=Layout.Batches.IsValidIndex(Place)?float(Layout.Batches[Place].GetSize().Y)>FoldedBatch*Layout.U+1.f:IsExpanded(Hit.Host);
            Folded.Add(Batch->Offer,!bShownOpen);
            OpenedOffer=bShownOpen?FGuid():Batch->Offer;
            bFollowOpened=!bShownOpen;
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        }
        return;
    case EHit::Reroll: if(const FBatch* Batch=BatchOf(Hit.Host);Batch&&Tray){NotePick(FGuid(),INDEX_NONE,FBox2D(ForceInit));RerollSent=Batch->Offer;Tray->RerollCards(Batch->Offer);}return;
    case EHit::Skip: if(const FBatch* Batch=BatchOf(Hit.Host);Batch&&Tray){NotePick(FGuid(),INDEX_NONE,FBox2D(ForceInit));Tray->SkipCards(Batch->Offer);}return;
    case EHit::Stash:
        // Stash: the batch folds and goes to the end of the list; its cards wait.
        if(const FBatch* Batch=BatchOf(Hit.Host))
        {
            const FGuid Id=Batch->Offer;
            Stashed.Remove(Id);Stashed.Add(Id);Folded.Add(Id,false);
            ModelKey.bBuilt=false;Rebuild();
            LDWidgets::PlayCue(this,ELDAudioCue::UIStash);
        }
        return;
    case EHit::Option:
    {
        // A click tries the suggested place; a right click or quick pick only collects it.
        const FBatch* Batch=BatchOf(Hit.Host);
        if(!Batch||!Tray||!Batch->Options.IsValidIndex(Hit.Index)){return;}
        const FOption& Picked=Batch->Options[Hit.Index];
        NotePick(Batch->Offer,Hit.Index,FBox2D(ForceInit));
        if(!bRight&&Picked.TargetHost!=INDEX_NONE&&AskElement(Picked.TargetHost,Picked.Id,Batch->Offer,Hit.Index,NAME_None)){return;}
        // P4-C Build Pin C1: a plain pick of a pinned card goes to its pinned row (the ring model checked that the row takes it).
        if(!bRight&&Picked.bPinned&&Picked.TargetHost>=1&&Picked.TargetHost<=3)
        {Tray->PickCardOn(Batch->Offer,Hit.Index,uint8(Picked.TargetHost-1));return;}
        if(!bRight&&Picked.bPinned&&Picked.TargetHost==0&&SitsOnBodyIn(Latest.Content,Picked.Id))
        {Tray->PickCardOn(Batch->Offer,Hit.Index,ULDChoicesPanel::BodySlot);return;}
        Tray->PickCard(Batch->Offer,Hit.Index,!bRight);
        return;
    }
    case EHit::Hand:
        if(!Ring.Hand.IsValidIndex(Hit.Index)){return;}
        if(bRight)
        {
            if(!Selected.IsNone()){Selected=NAME_None;LDWidgets::PlayCue(this,ELDAudioCue::UITab);}
            return;
        }
        // A click installs it on its suggested place; with none, it stays selected for a row. On a full build nothing new
        // installs: the card stays selected, so a click on an installed card replaces that card.
        if(const FCard& Card=Ring.Hand[Hit.Index];Card.TargetHost!=INDEX_NONE&&Cards&&Ring.Capacity>0&&Ring.Installed>=Ring.Capacity)
        {
            Selected=Card.Key;
            Cards->MarkSeen(Card.Key);
            Tell(Latest.Content&&View0.bValid?LDHUD::StoredPlaceText(Card.Key,View0,Latest.Content):FString(LDTerms::ReplacePickPrompt));
            LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
            return;
        }
        if(const FCard& Card=Ring.Hand[Hit.Index];Card.TargetHost!=INDEX_NONE&&Cards)
        {
            Selected=Card.Key;
            Click(FHit{EHit::Row,Card.TargetHost,INDEX_NONE},false);
            Selected=NAME_None;
            return;
        }
        Selected=Selected==Ring.Hand[Hit.Index].Key?NAME_None:Ring.Hand[Hit.Index].Key;
        if(Cards){Cards->MarkSeen(Ring.Hand[Hit.Index].Key);}
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    case EHit::Row:
    {
        if(bRight||!Ring.Hosts.IsValidIndex(Hit.Host)){return;}
        const FHost& Host=Ring.Hosts[Hit.Host];
        if(!Held)
        {
            // Empty-handed: a locked slot names its rest; an attack skill (or the body, for the basic attack) opens or closes
            // its damage breakdown.
            if(Host.bLocked){TellRefusal(FString::Printf(TEXT("R%d 休息时解锁这个技能槽"),Host.UnlockRest));return;}
            if((Hit.Host==0||!Host.Active.IsNone())&&(BreakdownHost==Hit.Host||BreakdownOf(Hit.Host)))
            {
                BreakdownHost=BreakdownHost==Hit.Host?INDEX_NONE:Hit.Host;
                LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
            }
            return;
        }
        if(!Cards){return;}
        const bool bBodyElement=Held->Form==ELDCardForm::Build&&Host.Form==ELDCardForm::Body&&SitsOnBodyIn(Latest.Content,Held->Definition);
        if(!bBodyElement&&(HostFormOf(Held->Form)!=Host.Form||(Host.Form==ELDCardForm::Skill&&Host.Active.IsNone())))
        {
            TellRefusal(Host.bLocked?FString::Printf(TEXT("R%d 休息时解锁这个技能槽"),Host.UnlockRest):FString::Printf(TEXT("这张牌只能%s"),*FormPlace(Held->Form)));
            return;
        }
        // Put on an installed card (a click or a drop on it): that card is the one a full build replaces.
        const FName Replacing=Host.Cards.IsValidIndex(Hit.Index)&&!Host.Cards[Hit.Index].Keys.Contains(Selected)
            ?Host.Cards[Hit.Index].Keys.Last():FName();
        // A new build card on a Q/W/E skill: the preview's refusal (delivery, momentum, capacity) is told here; a full build
        // is no refusal when the card replaces one installed card.
        if(Held->Form==ELDCardForm::Build&&Ring.Hand.ContainsByPredicate([this](const FCard& Card){return Card.Key==Selected;}))
        {
            const LDHUD::FCraftSlotPreview* Row=PreviewOn(Held->Definition,Hit.Host);
            // A replace takes the named card off first (the server's InstallCard with ReplacingSerial): the install rule is
            // judged without it (LDHUD::ColumnReplaceDrops), so a full build or an exclusive card it replaces is no refusal.
            const bool bReplaces=!Replacing.IsNone()&&Latest.Content&&View0.bValid
                &&LDHUD::ColumnReplaceDrops(Selected,Host.Column,View0,Latest.Content).ContainsByPredicate(
                    [&Replacing](const LDHUD::FCardDrop& Each){return Each.Replacing==Replacing;});
            if(Row&&!bReplaces&&Row->Fit!=LDHUD::ECraftFit::Fits&&Row->Fit!=LDHUD::ECraftFit::Empty)
            {
                TellRefusal(Row->Reason);
                return;
            }
        }
        // A put that loses a milestone tier (the card it replaces, the cards a move's old skill returns) asks once more.
        const FName PutAction(*FString::Printf(TEXT("%s>%d>%s"),*Selected.ToString(),Hit.Host,*Replacing.ToString()));
        if(!ConfirmChange(PutAction,CardOnRowChange(Selected,Hit.Host,Replacing),TEXT("再放一次确认"))){return;}
        if(AskElement(Hit.Host,Held->Definition,FGuid(),INDEX_NONE,Selected)){Tree.Replacing=Replacing;Selected=NAME_None;return;}
        Cards->DropOn(Selected,Host.Column,Replacing);
        return;
    }
    case EHit::Deliveries:
    {
        // The chip opens the skill's delivery tree, or closes it.
        if(bRight){return;}
        const bool bSame=Tree.Kind==FTree::EKind::Delivery&&Tree.Host==Hit.Host;
        CloseTree();
        if(!bSame){Tree.Kind=FTree::EKind::Delivery;Tree.Host=Hit.Host;}
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    }
    case EHit::Choice:
        if(!bRight&&Hit.Index!=INDEX_NONE){Choose(Hit.Index);}
        return;
    case EHit::Toggle:
    {
        // One click flips the slot between 攻击 and 非攻击.
        const LDHUD::FDeliveryPicker* Picker=PickerOf(Hit.Host);
        if(!Tray||bRight||!Picker||!Ring.Hosts.IsValidIndex(Hit.Host)){return;}
        const bool bTo=!Ring.Hosts[Hit.Host].bNonAttack;
        // To 非攻击 the cards that need damage go back: a milestone tier they carry asks once more.
        const LDWorkshop::FBuildChange Change=Latest.Content?LDWorkshop::NonAttackChange(View0,*Latest.Content,ChangeContext(),Picker->Slot,bTo)
            :LDWorkshop::FBuildChange();
        if(!ConfirmChange(FName(TEXT("non_attack"),int32(Picker->Slot)+1),Change,TEXT("再点一次切换"))){return;}
        Tray->SetNonAttack(Picker->Slot,bTo);
        return;
    }
    case EHit::Installed:
    {
        if(!Ring.Hosts.IsValidIndex(Hit.Host)||!Ring.Hosts[Hit.Host].Cards.IsValidIndex(Hit.Index)||!Cards){return;}
        if(Held&&!bRight){Click(FHit{EHit::Row,Hit.Host,Hit.Index},false);return;}
        // Without a card in hand a click takes one copy back to the library (asking once more when a milestone tier goes).
        const FName Key=Ring.Hosts[Hit.Host].Cards[Hit.Index].Keys.Last();
        if(Latest.Content&&View0.bValid)
        {
            // Growth's uninstall rule: the cards that needed a term only this card gave go back with it, and count.
            const FLDCardInstanceView* Owned=LDHUD::FindCard(View0,Key);
            const LDWorkshop::FBuildChange Change=Owned?LDWorkshop::UninstallChange(View0,*Latest.Content,ChangeContext(),Owned->Serial)
                :LDWorkshop::FBuildChange();
            if(!ConfirmChange(Key,Change,TEXT("再点一次卸下"))){return;}
        }
        Cards->DropInStorage(Key);
        return;
    }
    case EHit::Stat:
        if(!StatBar.IsValid()){return;}
        // The marking menu previews the modifier step until release; a right click takes one point back everywhere: a point
        // staged in this hold first, else a refund under the stat page's rules (rest only, asking once more when a tier goes).
        if(!IsOpen()&&!bRight)
        {
            if(IsRingActive()&&StatBar->StageAllocation(Hit.Index,0))
            {Rebuild();LDWidgets::PlayCue(this,ELDAudioCue::UIClick);}
        }
        else if(!IsOpen()&&!IsRingActive()){return;}
        else if(!IsOpen()&&StatBar->UndoStagedAllocation(Hit.Index))
        {Rebuild();LDWidgets::PlayCue(this,ELDAudioCue::UIClick);}
        else if(bRight)
        {
            // The points this refund takes (Shift: up to 5), counted in the confirm.
            const int32 Step=StatBar->RefundStep(Hit.Index);
            if(Latest.Content&&View0.bValid&&Ring.Stats.IsValidIndex(Hit.Index))
            {
                // Judged on the points the queued and in-flight changes leave, so quick refunds cannot skip the ask.
                if(!ConfirmChange(Ring.Stats[Hit.Index].Id,LDWorkshop::RefundChange(StatBar->EffectiveView(),*Latest.Content,Ring.Stats[Hit.Index].Id,Step),
                    TEXT("再点一次退点"))){return;}
            }
            StatBar->Refund(Hit.Index,Step);
        }
        else{StatBar->Allocate(Hit.Index);}
        return;
    case EHit::Mark:
    {
        // Each click marks one more copy of the row; past the last copy the row clears.
        if(!Ring.Hand.IsValidIndex(Hit.Index)){return;}
        const FCard& Card=Ring.Hand[Hit.Index];
        if(const FName* Next=Card.Keys.FindByPredicate([this](FName Key){return !Marked.Contains(Key);})){Marked.Add(*Next);}
        else{Marked.RemoveAll([&Card](FName Key){return Card.Keys.Contains(Key);});}
        LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
        return;
    }
    case EHit::Sell:
        if(Marked.IsEmpty()){TellRefusal(TEXT("没选要卖的牌"));return;}
        if(Cards){Cards->SellCards(Marked);}
        return;
    case EHit::Trade:
        if(Marked.Num()!=LDProgression::CardTradeCount){TellRefusal(FString::Printf(TEXT("三换一要正好选 %d 张"),LDProgression::CardTradeCount));return;}
        if(Cards){Cards->TradeCards(Marked);}
        return;
    case EHit::Respec:
        if(Tray)
        {
            // A respec returns every allocated point; the installed cards' points stay.
            if(Latest.Content&&View0.bValid)
            {
                LDMilestones::FStatPoints After=LDHUD::OwnMilestonePoints(View0,*Latest.Content);
                for(const FLDStatPointsView& Row:View0.StatPoints)
                {
                    ELDMilestoneStat Stat=ELDMilestoneStat::Count;
                    if(LDMilestones::StatOf(Row.StatId.ToString(),Stat)){After.Points[int32(Stat)]-=Row.Points;}
                }
                if(!ConfirmLoss(FName(TEXT("respec")),LostMilestones(After),TEXT("再点一次洗点"))){return;}
            }
            Tray->Respec();
        }
        return;
    case EHit::Shop:
        if(!Tray||!Ring.Shop.IsValidIndex(Hit.Index)){return;}
        if(!Ring.bShopOpen){TellRefusal(LDHUD::GrowthReasonText(ELDGrowthReason::NotRestWindow));return;}
        if(!Ring.Shop[Hit.Index].bSold&&!Ring.Shop[Hit.Index].bAffordable){ShakeSlot=Ring.Shop[Hit.Index].Slot;ShakeAt=UiNow();}
        if(Ring.Shop[Hit.Index].Slot==FLDBuildCommand::ShopSkillPointSlot){Tray->BuyShopSkillPoint();}
        else{Tray->BuyShopSlot(Ring.Shop[Hit.Index].Slot);}
        return;
    case EHit::ShopRefresh:
        if(!Ring.bShopOpen){TellRefusal(LDHUD::GrowthReasonText(ELDGrowthReason::NotRestWindow));return;}
        if(Ring.Unspent<Ring.RefreshPrice){ShakeSlot=ShakeRefresh;ShakeAt=UiNow();}
        if(Tray){Tray->RefreshShopShelf();}
        return;
    case EHit::Chip:
        if(!bRight&&OpenPage){OpenPage();}
        return;
    default: return;
    }
}

// ---- hover ---------------------------------------------------------------------------------------------------------------

ULDWorkshop::FRingCallout ULDWorkshop::BuildRingCallout(int32 Stat) const
{
    FRingCallout Out;
    if(!Ring.Stats.IsValidIndex(Stat)||!Latest.Content){return Out;}
    const TArray<const FLDDemoStatDefinition*> StatDefs=Latest.Content->StatsInDesignOrder();
    if(!StatDefs.IsValidIndex(Stat)){return Out;}
    const int32 Pts=Ring.Stats[Stat].Points;
    const int32 Step=RingAllocateStep(Stat);
    Out.StatName=Ring.Stats[Stat].Name;
    Out.FromPoints=FString::FromInt(Pts);
    // The whole build projection over the points shown (allocations on their way included), as the stat bar previews it.
    FLDProgressionView Effective=View0;
    if(View0.bValid)
    {
        Effective.StatPoints.Reset();
        for(const FStat& Each:Ring.Stats){if(Each.Points>0){Effective.StatPoints.Add({Each.Id,Each.Points});}}
    }
    const bool bCanUndo=StatBar.IsValid()&&StatBar->StagedPoints(Stat)>0;
    const LDHUD::FStatHoverPreview Preview=LDHUD::StatHoverPreview(*StatDefs[Stat],Pts,Step,1,bCanUndo,Latest.Attributes,
        *Latest.Content,StatBar.IsValid()?StatBar->ContentSnapshot():nullptr,View0.bValid?&Effective:nullptr,Latest.Combat);
    if(Ring.Unspent>0)
    {
        Out.ToPoints=FString::Printf(TEXT(" → %d"),Pts+Step);
        FString Left,Right;
        if(Preview.DeltaSummary.Split(TEXT("（"),&Left,&Right))
        {
            Right.RemoveFromEnd(TEXT("）"));
            TArray<FString> Items;
            Right.ParseIntoArray(Items,TEXT(", "),true);
            for(int32 Idx=0;Idx<Items.Num();++Idx)
            {
                const FString& Item=Items[Idx];
                int32 Space=INDEX_NONE;
                if(Item.FindLastChar(TEXT(' '),Space)&&Space>0)
                {
                    // The projected change as computed (clamped at caps), not the table's per-point rate.
                    Out.Gains.Add({Item.Left(Space).TrimStartAndEnd(),Item.Mid(Space+1).TrimStartAndEnd()});
                }
                else{Out.Gains.Add({Item,FString()});}
            }
        }
    }
    else
    {
        for(const FDerived& Row:Ring.Derived)
        {
            if(Row.Source==Stat){Out.Gains.Add({Row.Value,Row.Name});}
        }
    }
    Out.Lines=Preview.AttributeLines;
    Out.Tier=Preview.Tier;
    Out.MilestoneHead=Preview.MilestoneProgress;
    // 将解锁 leads while points wait; otherwise the next (or top) tier's rule.
    Out.MilestoneRule=Ring.Unspent>0&&!Preview.UnlockNotice.IsEmpty()?Preview.UnlockNotice+TEXT(" · ")+Preview.MilestoneRule:Preview.MilestoneRule;
    if(Preview.bMilestoneLossWarning){Out.MilestoneRule=Preview.RefundWarning+TEXT(" · ")+Out.MilestoneRule;}
    return Out;
}

ULDWorkshop::FInfo ULDWorkshop::InfoOf(const FHit& Hit) const
{
    FInfo Out;
    const FLDDemoContentDefinitions* Content=Latest.Content;
    // The delivery target of a 非攻击 row (null on an attack row or no skill), for the card formulas' 非攻击 terms.
    const auto NonAttackOf=[&](int32 HostIndex)->const FLDDemoTargetDefinition*
    {
        if(!Content||!Ring.Hosts.IsValidIndex(HostIndex)||!Ring.Hosts[HostIndex].bNonAttack){return nullptr;}
        const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Ring.Hosts[HostIndex].Active);
        return Crafted?&Crafted->Target:nullptr;
    };
    // A skill host's delivery (rule A: the card's parts it has no use for are greyed).
    const auto HostModeOf=[&](int32 HostIndex)->TOptional<ELDDemoTargetMode>
    {
        if(!Content||!Ring.Hosts.IsValidIndex(HostIndex)||Ring.Hosts[HostIndex].Form!=ELDCardForm::Skill){return {};}
        const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Ring.Hosts[HostIndex].Active);
        return Crafted?TOptional<ELDDemoTargetMode>(Crafted->Target.Mode):TOptional<ELDDemoTargetMode>();
    };
    // What the host's blank and its build cards (with Adding, a card about to go on) carry for rule A (LDSkillCraft::HostShape).
    const auto HostShapeOf=[&](int32 HostIndex,FName Adding)->uint8
    {
        if(!Content||!Ring.Hosts.IsValidIndex(HostIndex)||Ring.Hosts[HostIndex].Form!=ELDCardForm::Skill){return uint8(ELDSkillHost::Any);}
        const FHost& Host=Ring.Hosts[HostIndex];
        const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Host.Active);
        uint8 Shape=Crafted?LDSkillCraft::HostShape(Crafted->Values.Effects):0;
        TArray<FName> Held=View0.bValid?LDHUD::InstalledBuildCards(View0,Host.Active,Content):TArray<FName>();
        if(!Adding.IsNone()){Held.Add(Adding);}
        for(const FName Card:Held)
        {
            if(const FLDDemoCardDefinition* Definition=LDHUD::CardDefinitionOf(Content,Card)){Shape|=LDSkillCraft::HostShape(Definition->Effects);}
        }
        return Shape;
    };
    // PV-04: the page's card numbers read the permanent stats; a formula the current stats (a temporary bonus) change gets one
    // cyan line under it with the current value, what makes it and when it returns.
    const LDHUD::FCardStats& Lasting=LastingStats();
    const auto WithNow=[&](const LDHUD::FCardFormula& Kept,const LDHUD::FCardFormula& Now)
    {
        Out.Formula=Kept.Lines;
        Out.bFolded=Kept.bFolded;
        if(Lasting==Latest.Stats||Kept.Lines.Num()!=Now.Lines.Num()){return;}
        // "上头，4 秒后" for one source, "结束后" otherwise.
        FString Clause=TEXT("结束后");
        if(Latest.Combat)
        {
            const TArray<LDHUD::FTemporaryView> Bonuses=LDHUD::TemporaryViews(Content,*Latest.Combat,Latest.NowMs);
            if(Bonuses.Num()==1){Clause=FString::Printf(TEXT("%s，%lld 秒后"),*Bonuses[0].Name,FMath::Max<int64>(1,(Bonuses[0].LeftMs+999)/1000));}
        }
        Out.Formula.Reset();
        for(int32 Index=0;Index<Kept.Lines.Num();++Index)
        {
            Out.Formula.Add(Kept.Lines[Index]);
            const FString &From=Kept.Totals[Index],&To=Now.Totals[Index];
            if(Kept.Lines[Index]==Now.Lines[Index]||From.IsEmpty()||To.IsEmpty()||From==To){continue;}
            Out.NowLines.Add(Out.Formula.Num());
            Out.Formula.Add(FString::Printf(TEXT("现在 %s（%s回 %s）"),*To,*Clause,*From));
        }
    };
    // BD-05: an element build card on the body keeps only its skill_element row (LDCombatCards' body filter); its other rows idle.
    const auto BodyElementNote=[&](FName Definition,int32 HostIndex)->bool
    {
        if(!Ring.Hosts.IsValidIndex(HostIndex)||Ring.Hosts[HostIndex].Form!=ELDCardForm::Body){return false;}
        const FLDDemoCardDefinition* Rules=LDHUD::CardDefinitionOf(Content,Definition);
        if(!Rules||Rules->Form!=ELDCardForm::Build
            ||!Rules->Effects.ContainsByPredicate([](const FLDDemoEffectDefinition& Effect){return Effect.GetOp()==ELDDemoEffectOp::SkillElement;}))
        {return false;}
        // The idle rows' formulas (damage, slow, the element's own layers ...) are dropped: only the element line stays.
        Out.Formula.RemoveAll([](const FString& Line){return !Line.StartsWith(TEXT("命中挂"));});
        Out.NowLines.Reset();
        // On the body it is a body card for CARDS.BasicScale*: its stat adds the basic's extra hit, not a skill's damage.
        const FString Scale=Latest.Content?LDHUD::CardScaleLine(Latest.Content->Parameters,*Rules,Lasting,true,ShowsFormula()):FString();
        if(!Scale.IsEmpty()){Out.Formula.Add(Scale);}
        Out.Formula.Add(TEXT("装在本体上：普攻第二拳起挂上这个元素，技能数值不生效"));
        return true;
    };
    // The number block keeps only what the sentence does not say: a " · " part of a line with no formula whose every figure
    // the sentence already states is dropped (a line left empty goes, the 现在 lines' indices follow).
    const auto DropStated=[&](const FString& Sentence)
    {
        const auto Figures=[](const FString& Text)
        {
            TArray<FString> Found;FString Run;
            for(const TCHAR Ch:Text)
            {
                if(FChar::IsDigit(Ch)||(Ch==TEXT('.')&&!Run.IsEmpty())){Run.AppendChar(Ch);continue;}
                if(!Run.IsEmpty()){Run.RemoveFromEnd(TEXT("."));Found.Add(Run);Run.Reset();}
            }
            if(!Run.IsEmpty()){Run.RemoveFromEnd(TEXT("."));Found.Add(Run);}
            return Found;
        };
        const TArray<FString> Said=Figures(Sentence);
        if(Said.IsEmpty()){return;}
        TArray<FString> Lines;TArray<int32> Now;
        for(int32 Index=0;Index<Out.Formula.Num();++Index)
        {
            const bool bNow=Out.NowLines.Contains(Index);
            FString Line=Out.Formula[Index];
            if(!bNow)
            {
                TArray<FString> Segments;Line.ParseIntoArray(Segments,TEXT(" · "),true);
                TArray<FString> Stay;
                for(const FString& Segment:Segments)
                {
                    const TArray<FString> Own=Figures(Segment);
                    const bool bStated=!Own.IsEmpty()&&!Segment.Contains(TEXT("="))&&!Segment.Contains(TEXT("("))&&!Segment.Contains(TEXT("[↑"))
                        &&!Own.ContainsByPredicate([&Said](const FString& Figure){return !Said.Contains(Figure);});
                    if(!bStated){Stay.Add(Segment);}
                }
                if(Stay.IsEmpty()){continue;}
                Line=FString::Join(Stay,TEXT(" · "));
            }
            if(bNow){Now.Add(Lines.Num());}
            Lines.Add(MoveTemp(Line));
        }
        Out.Formula=MoveTemp(Lines);Out.NowLines=MoveTemp(Now);
    };
    // A card's hover, the same wherever it is hovered (PO item 8): its name and type; its sentence's parts; one block of the
    // numbers the sentence does not state (formulas, caps, the live count, the copies, the parts its skill has no use for,
    // and, for a card not installed yet, what it does on each skill); its cost line once; the recipes it belongs to. Host: the skill row an installed card sits on and
    // Copies its copies there; INDEX_NONE for a stored or offered card, which assumes no skill (item 7).
    const auto CardInfo=[&](FName Definition,int32 HostIndex,int32 Copies,const FCard* Placed)
    {
        const LDHUD::FCardFaceView Card=LDHUD::CardFace(Definition,Content,Lasting);
        if(!Card.bKnown){return;}
        Out.Name=Card.Name;
        Out.Kind=Card.Form==ELDCardForm::Build?FString(TEXT("构筑牌")):FString(LDTerms::CardTypeName(uint8(Card.Type)));
        if(!Card.StatId.IsEmpty()){Out.Kind+=FString::Printf(TEXT(" · +1 %s"),*LDHUD::ContentName(Content,Card.StatId));}
        TArray<FString> Parts;
        Card.SentencePlain.ParseIntoArray(Parts,TEXT("；"),true);
        for(FString& Part:Parts){Part.TrimStartAndEndInline();Part.RemoveFromEnd(TEXT("。"));if(!Part.IsEmpty()){Out.Gains.Add(Part);}}
        const TOptional<ELDDemoTargetMode> HostMode=HostModeOf(HostIndex);
        const ELDDemoTargetMode* Mode=HostMode.IsSet()?&HostMode.GetValue():nullptr;
        const uint8 Shape=HostShapeOf(HostIndex,NAME_None);
        const bool bLiveRate=Definition==TEXT("card_hands_first")||Definition==TEXT("build_run_hit");
        LDHUD::FCardStats Stats=bLiveRate?Latest.Stats:Lasting;
        if(Definition==TEXT("card_hands_first"))
        {
            Stats.bHeavyMalletInstalled=View0.Cards.ContainsByPredicate([](const FLDCardInstanceView& Each)
                {return Each.Target.Kind==ELDCardTargetKind::Body&&Each.DefinitionId==TEXT("card_heavy_mallet");});
        }
        // P1-E: 千斤重锤's hover folds its conversion (the amber 折算 badge in its formula text) while 先出手 is on the body too.
        if(Definition==TEXT("card_heavy_mallet"))
        {
            Stats.bHandsFirstInstalled=View0.Cards.ContainsByPredicate([](const FLDCardInstanceView& Each)
                {return Each.Target.Kind==ELDCardTargetKind::Body&&Each.DefinitionId==TEXT("card_hands_first");});
        }
        const LDHUD::FCardFormula Formula=LDHUD::CardFormula(Content,Definition,Stats,Copies,NonAttackOf(HostIndex),Mode,Shape,ShowsFormula());
        if(bLiveRate){Out.Formula=Formula.Lines;Out.bFolded=Formula.bFolded;}
        else{WithNow(Formula,LDHUD::CardFormula(Content,Definition,Latest.Stats,Copies,NonAttackOf(HostIndex),Mode,Shape,ShowsFormula()));}
        DropStated(Card.SentencePlain);
        // BD-04: whom its growth or takedown counts; BD-05: an element card on the body.
        if(Content){Out.Formula.Append(LDWorkshop::CardTargetNotes(*Content,Definition));}
        const bool bBodyNote=BodyElementNote(Definition,HostIndex);
        // P3-D: what the short face leaves out, dim under the numbers: its foot (unless the body note just said it) and its
        // supplementary line.
        if(!Card.Foot.IsEmpty()&&!bBodyNote){Out.Details.Add(Card.Foot);}
        if(!Card.Detail.IsEmpty()){Out.Details.Add(Card.Detail);}
        if(Content){Out.Synergy=LDHUD::CardSynergyLines(*Content,Definition,View0);}
        // Not installed yet: the build page's own preview of it on every skill (PreviewOn fills the memo).
        if(!Placed&&Card.Form==ELDCardForm::Build&&HostIndex==INDEX_NONE&&!Latest.bReadOnly&&!bDragging&&Selected.IsNone()
            &&!(Ring.Capacity>0&&Ring.Installed>=Ring.Capacity))
        {
            PreviewOn(Definition,1);
            if(PreviewMemoCard==Definition&&PreviewMemoModel==ModelSerial){Out.Places=PreviewMemo.Lines();}
        }
        // An installed card: its live count, its copies (BD-03: what the last one adds by the craft merge) and rule A.
        if(Placed)
        {
            int32 Badge=INDEX_NONE;FString Line;
            if(LiveOf(*Placed,Badge,Line)){Out.Formula.Add(Line);}
            FString Stack=Formula.Stack;
            if(Content&&Mode&&Copies>1)
            {
                const FString Note=LDWorkshop::CopyStackNote(*Content,*Mode,Definition,Copies);
                if(!Note.IsEmpty()){Stack=Stack.IsEmpty()?Note:Stack+TEXT(" · ")+Note;}
            }
            if(!Stack.IsEmpty()){Out.Formula.Add(Stack);}
            Out.Inert=Formula.Inert;
        }
        // The cost: what it adds to its skill as its own rule ("劲 +6 · 前摇 +0.15 秒") on one line, then what each release
        // costs its caster.
        TArray<FString> Flat;
        for(const FString& Each:Formula.FlatCosts){Flat.Add(Each.Replace(TEXT("劲耗"),LDTerms::Momentum));}
        const bool bStatesCost=!Flat.IsEmpty();
        if(Placed&&Placed->Waived>0)
        {
            // The copies a completed recipe frees pay no momentum or windup; their cooldown stays (LDSkillCraft::WaiveCraftCost).
            const auto CostsOf=[&](int32 Of,bool bStays)
            {
                TArray<FString> Rows;
                if(Of<=0){return Rows;}
                for(const FString& Each:LDHUD::CardFormula(Content,Definition,Stats,Of,NonAttackOf(HostIndex),Mode,Shape,false).FlatCosts)
                {if(Each.StartsWith(LDTerms::WorkshopCooldown)==bStays){Rows.Add(Each.Replace(TEXT("劲耗"),LDTerms::Momentum));}}
                return Rows;
            };
            const int32 Freed=FMath::Min(Copies,Placed->Waived);
            Out.Waived=FString::Join(CostsOf(Freed,false),TEXT(" · "));
            Flat=CostsOf(Copies-Freed,false);
            Flat.Append(CostsOf(Copies,true));
        }
        if(!Flat.IsEmpty()){Out.Costs.Add(FString::Join(Flat,TEXT(" · ")));}
        Out.Costs.Append(Formula.Costs);
        // A cost clause of the sentence (windup, cooldown, 劲) is said once: by the cost line when the card has one, else it
        // moves from the gains to the costs. A part naming a cost that goes down is a gain.
        const auto IsCostClause=[](const FString& Gain)
        {
            const bool bCostTerm=Gain.StartsWith(TEXT("前摇"))||Gain.StartsWith(TEXT("冷却"))||Gain.StartsWith(TEXT("消耗"))||Gain.StartsWith(TEXT("劲耗"));
            const bool bLower=Gain.Contains(TEXT("短"))||Gain.Contains(TEXT("少"))||Gain.Contains(TEXT("减"))||Gain.Contains(TEXT("低"))||Gain.Contains(TEXT("降"));
            return bCostTerm&&!bLower;
        };
        TArray<FString> Kept;
        for(const FString& Gain:Out.Gains)
        {
            TArray<FString> Bits;Gain.ParseIntoArray(Bits,TEXT("，"),true);
            TArray<FString> Stay;
            for(FString& Bit:Bits)
            {
                Bit.TrimStartAndEndInline();
                if(!IsCostClause(Bit)){Stay.Add(Bit);}
                else if(!bStatesCost){Out.Costs.Add(Bit);}
            }
            if(Stay.Num()==Bits.Num()){Kept.Add(Gain);}
            else if(!Stay.IsEmpty()){Kept.Add(FString::Join(Stay,TEXT("，")));}
        }
        Out.Gains=MoveTemp(Kept);
    };
    // The recipes a card not installed yet completes are said in gold under its name, so the list at the foot drops them.
    const auto TellJoins=[&](const TArray<LDRecipeView::FJoin>& Joins)
    {
        Out.Recipes=JoinWords(Ring,Joins);
        Out.Synergy.RemoveAll([&Joins](const FString& Line)
            {return Joins.ContainsByPredicate([&Line](const LDRecipeView::FJoin& Each){return Line.Contains(TEXT("【")+Each.Recipe.Name+TEXT("】"));});});
    };
    switch(Hit.Kind)
    {
    case EHit::Rules:
    {
        const LDHUD::ERulesTab RulesTab=Hit.Index==0?LDHUD::ERulesTab::Elements:LDHUD::ERulesTab::Reactions;
        Out.Name=LDHUD::RulesTabName(RulesTab);
        Out.Formula=LDHUD::RulesPage(RulesTab,Content);
        if(Hit.Index==0&&Content&&!ShowsFormula())
        {
            // The five elements as a table, then what R is; Alt spells every rule out.
            Out.Elements=LDRecipeView::ElementTable(*Content);
            Out.Formula.RemoveAll([](const FString& Line){return !Line.StartsWith(TEXT("R = "));});
            Out.bFolded=true;
        }
        break;
    }
    case EHit::Option:
        if(const FOption* Option=OptionOf(Hit))
        {
            CardInfo(Option->Id,INDEX_NONE,1,nullptr);
            TellJoins(Option->Joins);
        }
        break;
    case EHit::Hand:
        if(Ring.Hand.IsValidIndex(Hit.Index))
        {
            const FCard& Card=Ring.Hand[Hit.Index];
            CardInfo(Card.Definition,INDEX_NONE,1,nullptr);
            TellJoins(Card.Joins);
        }
        break;
    case EHit::Installed:
        if(Ring.Hosts.IsValidIndex(Hit.Host)&&Ring.Hosts[Hit.Host].Cards.IsValidIndex(Hit.Index))
        {
            const FCard& Card=Ring.Hosts[Hit.Host].Cards[Hit.Index];
            CardInfo(Card.Definition,Hit.Host,Card.Copies,&Card);
            for(const LDRecipeView::FFormed& Formed:Ring.Hosts[Hit.Host].Recipes){if(Formed.Cards.Contains(Hit.Index)){Out.Recipes.Add(Formed);}}
            // Its recipe is said in gold above; the list below keeps what it could still become.
            Out.Synergy.RemoveAll([&Out](const FString& Line){return Out.Recipes.ContainsByPredicate([&Line](const LDRecipeView::FFormed& Each){return Line.Contains(Each.Name);});});
        }
        break;
    case EHit::Recipe:
        if(Ring.Recipes.IsValidIndex(Hit.Index)&&Content)
        {
            const LDRecipeView::FEntry& Entry=Ring.Recipes[Hit.Index];
            Out.Name=Entry.Name;Out.Kind=Entry.Place;
            LDRecipeView::FFormed& Told=Out.Recipes.AddDefaulted_GetRef();
            Told.Id=Entry.Id;Told.Effect=Entry.Effect;
            TArray<FString> Names;
            for(const LDRecipeView::FNeed& Need:Entry.Cards)
            {Names.Add(Need.Name+(Need.Element==ELDDemoElement::None?FString():TEXT("（")+LDHUD::ElementName(Need.Element)+TEXT("）")));}
            Out.Body=FString::Join(Names,TEXT(" + "));
            if(const FLDDemoRecipeDefinition* Recipe=Content->Recipes.FindByPredicate([&Entry](const FLDDemoRecipeDefinition& Each){return FName(*Each.Id)==Entry.Id;}))
            {
                const ELDDemoTargetMode On=Entry.Host>=1&&Entry.Host<=3?Ring.Hosts[Entry.Host].Mode:Recipe->Delivery;
                TArray<FString> Numbers=LDHUD::RecipeLines(*Content,*Recipe,Lasting,On);
                if(!Numbers.IsEmpty()){Numbers.RemoveAt(0);}
                Out.Formula=MoveTemp(Numbers);
            }
        }
        break;
    case EHit::Row:
        if(Ring.Hosts.IsValidIndex(Hit.Host))
        {
            const FHost& Host=Ring.Hosts[Hit.Host];
            if(Hit.Host==0&&!Host.Recipes.IsEmpty()){Out.Name=Host.Recipes[0].Name;Out.Kind=TEXT("本体");Out.Recipes=Host.Recipes;}
            if(const FLDDemoAbilityDefinition* Crafted=LDHUD::CraftedAbility(Content,Host.Active))
            {
                const LDHUD::FCraftDescription Craft=LDHUD::CraftDescription(*Content,*Crafted,Latest.Stats,LDHUD::InstalledBuildCards(View0,Host.Active,Content),
                    Host.bNonAttack,LDHUD::InstalledBuildElements(View0,Host.Active,Content));
                // Each completed recipe's sentence is said in gold above the numbers, so its line leaves the body.
                TArray<FString> Plain=Craft.Lines;
                Plain.RemoveAll([](const FString& Line){return Line.StartsWith(TEXT("配方 · "));});
                Out.Recipes=Host.Recipes;
                Out.Name=Craft.Name;Out.Kind=Host.Key;Out.Body=FString::Join(Plain,TEXT("\n"));
                if(const FString Budget=LDBuildRing::MomentumBudgetHint(Ring,Content->Parameters.Momentum.MaxP2);!Budget.IsEmpty()){Out.Costs.Add(Budget);}
            }
        }
        break;
    case EHit::Reroll:
        Out.Name=TEXT("重抽");
        break;
    case EHit::Skip:
        Out.Name=TEXT("跳过");Out.Body=FString::Printf(TEXT("这批不拿牌，得 %d 属性点"),Ring.SkipPoints);
        break;
    case EHit::Stash:
        Out.Name=TEXT("暂存");Out.Body=TEXT("移到最后，之后再领");
        break;
    case EHit::Sell:
        Out.Name=TEXT("卖出");
        Out.Body=Content?FString::Printf(TEXT("每张 ◆%d"),Content->Parameters.Cards.SellPoints)
            :FString(TEXT("内容未就绪，卖出价未知。"));
        break;
    case EHit::Trade:
        Out.Name=TEXT("三换一");
        Out.Body=TEXT("换一组装得上的构筑牌三选一");
        break;
    case EHit::More:
        if(Ring.Hosts.IsValidIndex(Hit.Host)&&Layout.Strips.IsValidIndex(Hit.Host)&&Hit.Index>=0&&Hit.Index<2)
        {
            // The cards the strip had no room for, by name (copies as ×N).
            const FLayout::FStrip& Strip=Layout.Strips[Hit.Host];
            Out.Name=FString::Printf(TEXT("还有 %d 张"),Strip.Hidden[Hit.Index]);
            TSet<int32> Shown1;
            for(const FBoxHit& Each:Layout.Boxes){if(Each.Hit.Kind==EHit::Installed&&Each.Hit.Host==Hit.Host){Shown1.Add(Each.Hit.Index);}}
            for(int32 Index=0;Index<Ring.Hosts[Hit.Host].Cards.Num();++Index)
            {
                const FCard& Card=Ring.Hosts[Hit.Host].Cards[Index];
                const bool bGroup=Hit.Host==0||(Card.Group==ECardGroup::Element)==(Strip.Group[Hit.Index]==ECardGroup::Element);
                if(!bGroup||Shown1.Contains(Index)){continue;}
                Out.Gains.Add(Card.Copies>1?FString::Printf(TEXT("%s ×%d"),*Card.Name,Card.Copies):Card.Name);
            }
        }
        break;
    case EHit::Stat:
        if(IsOpen()&&Ring.Stats.IsValidIndex(Hit.Index)&&Content)
        {
            // PV-02: the next point's change as before → after for every attribute (a capped one says so), with the points;
            // without points to spend the same change reads as what the next point would do.
            const FRingCallout Callout=BuildRingCallout(Hit.Index);
            Out.Name=Callout.StatName+TEXT(" ")+Callout.FromPoints+Callout.ToPoints;
            Out.Kind=Callout.MilestoneHead;
            if(Ring.Unspent<=0){Out.Changes.Add(TEXT("下 1 属性点："));}
            Out.Changes.Append(Callout.Lines);
            if(Callout.Lines.IsEmpty())
            {
                for(const FRingGainRow& Row:Callout.Gains){Out.Gains.Add(Row.Label.IsEmpty()?Row.Amount:(Row.Amount+TEXT(" ")+Row.Label));}
            }
            if(!Callout.MilestoneRule.IsEmpty()){Out.Body=Callout.MilestoneRule;}
        }
        break;
    case EHit::Shop:
        if(Ring.Shop.IsValidIndex(Hit.Index))
        {
            const FShopItem& Item=Ring.Shop[Hit.Index];
            if(Item.Kind==ELDShopItemKind::Card)
            {
                CardInfo(Item.Id,INDEX_NONE,1,nullptr);
            }
            else{Out.Name=Item.Name;Out.Body=TEXT("没有能装的白板技能时改为普通牌");}
            // FB-06: the price against the points, and whether the purchase can be taken back.
            if(!Item.bSold)
            {
                if(!Item.bAffordable){Out.Costs.Add(FString::Printf(TEXT("属性点不够：要 ◆%d，手上 ◆%lld"),Item.Price,Ring.Unspent));}
                Out.Hint=Item.bFinal?FString(TEXT("买后不能撤回")):FString(TEXT("买后可以撤回，直到下一次构筑操作"));
            }
        }
        break;
    case EHit::Sheet:
        // PV-03: the row's sources down to its value now (only the permanent ones under 只看永久), its rule and bounds.
        if(const LDHUD::FStatSheet& Model=Sheet();Model.Rows.IsValidIndex(Hit.Index))
        {
            const LDHUD::FStatSheetRow& Row=Model.Rows[Hit.Index];
            Out.Name=Row.Name;Out.Kind=Row.About;Out.Ink=Row.Ink;Out.Rule=Row.Rule;Out.Hint=Row.Note;
            for(const LDHUD::FStatSheetStep& Step:Row.Steps){if(!bPermanentOnly||Step.Source!=LDHUD::EStatSource::Temporary){Out.Steps.Add(Step);}}
        }
        break;
    case EHit::ShopRefresh:
        Out.Name=TEXT("刷新货架");
        if(Ring.bShopOpen&&Ring.Unspent<Ring.RefreshPrice){Out.Costs.Add(FString::Printf(TEXT("属性点不够：要 ◆%d，手上 ◆%lld"),Ring.RefreshPrice,Ring.Unspent));}
        Out.Hint=TEXT("不能撤回");
        break;
    default: break;
    }
    if(Latest.bReadOnly&&!Out.Hint.IsEmpty()){Out.Hint=TEXT("当前只读");}
    return Out;
}

bool ULDWorkshop::LiveOf(const FCard& Card,int32& Badge,FString& Line) const
{
    Badge=INDEX_NONE;Line.Reset();
    const FLDCombatOwnerView* Own=Latest.Combat;
    if(!Own){return false;}
    const FName Definition=Card.Definition;
    // The stack counts the authority publishes for the own installed cards (FLDCombatOwnerView::CardStacks, by serial; no
    // row is 0): the highest among this tile's copies, and the card's step from its first effect.
    int32 Stacked=0;
    if(Latest.Progression)
    {
        for(const FName& Key:Card.Keys)
        {
            const FLDCardInstanceView* Owned=LDHUD::FindCard(*Latest.Progression,Key);
            if(!Owned){continue;}
            for(const FLDCombatCardStackView& Row:Own->CardStacks){if(Row.Serial==Owned->Serial){Stacked=FMath::Max(Stacked,Row.Count);}}
        }
    }
    const FLDDemoCardDefinition* Rules=LDHUD::CardDefinitionOf(Latest.Content,Definition);
    const FLDDemoEffectDefinition* Step=Rules&&!Rules->Effects.IsEmpty()?&Rules->Effects[0]:nullptr;
    const int32 StepPercent=Step?int32(Step->RatioBp/100):0;
    // The grow cards' match growth, summed by stat, and the card's own per-step amount of a stat (its first effect's stats).
    const auto Grown=[Own](ELDDemoBonusStat Stat){int64 Sum=0;for(const FLDDemoStatBonus& Row:Own->CardGrowth){if(Row.Stat==Stat){Sum+=Row.Amount;}}return Sum;};
    const auto PerStep=[Step](ELDDemoBonusStat Stat)
    {
        const FLDDemoStatBonus* Bonus=Step?Step->Stats.FindByPredicate([Stat](const FLDDemoStatBonus& Each){return Each.Stat==Stat;}):nullptr;
        return Bonus?Bonus->Amount:int64(0);
    };
    const FString Id=Definition.ToString();
    if(Id==TEXT("card_heated_up"))
    {
        Badge=Own->PreviewFocusHits;
        Line=FString::Printf(TEXT("现在 %d / %d 层 · 攻速 +%d%%"),Own->PreviewFocusHits,Step?Step->Count:0,Own->PreviewFocusHits*StepPercent);
    }
    else if(Id==TEXT("card_kill_streak"))
    {
        // kill_growth: each takedown adds the card's AD and AP (an assist its share), so the AD follows the AP grown.
        const int64 APP2=Grown(ELDDemoBonusStat::APFlat),APStep=PerStep(ELDDemoBonusStat::APFlat),ADStep=PerStep(ELDDemoBonusStat::ADFlat);
        if(APStep<=0){return false;}
        Badge=int32(APP2/APStep);
        Line=FString::Printf(TEXT("本局已 +%lld 攻击力、+%lld 技能强度"),APP2*ADStep/APStep/100,APP2/100);
    }
    else if(Id==TEXT("card_muscle_memory"))
    {
        // hit_growth: each tier adds the card's AD and attack speed.
        const int64 Bp=Grown(ELDDemoBonusStat::AttackSpeedBonusRatio),SpeedStep=PerStep(ELDDemoBonusStat::AttackSpeedBonusRatio);
        if(SpeedStep<=0){return false;}
        const int64 Tiers=Bp/SpeedStep;
        Badge=int32(Tiers);
        Line=FString::Printf(TEXT("本局已 +%lld 攻击力、攻速 +%lld%%"),Tiers*PerStep(ELDDemoBonusStat::ADFlat)/100,Bp/100);
    }
    else if(Id==TEXT("card_thick_hide"))
    {
        const int64 Resist=Latest.Stats.ResistP2/100;
        // armor_to_hp's authored HP per resist point (LDAttributeProjection reads the same BaseP2).
        const int64 PerResistP2=Step&&Step->GetOp()==ELDDemoEffectOp::ArmorToHp?Step->BaseP2:0;
        Line=FString::Printf(TEXT("现在 %lld 抗性 → 生命上限 +%lld"),Resist,Resist*PerResistP2/100);
    }
    else if(Id==TEXT("card_charge_up")){Badge=Stacked;Line=FString::Printf(TEXT("蓄势 %d / %d 层 · 下一次伤害 +%d%%"),Stacked,Step?Step->Count:0,Stacked*StepPercent);}
    else if(Id==TEXT("card_practice")){Badge=Stacked;Line=FString::Printf(TEXT("本局命中选手 %d 次 · 伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else if(Id==TEXT("card_combo_chain")){Badge=Stacked;Line=FString::Printf(TEXT("最近放过 %d 个其他技能 · 这次伤害 +%d%%"),Stacked,Stacked*StepPercent);}
    else{return false;}
    return true;
}

// ---- paint ---------------------------------------------------------------------------------------------------------------

namespace
{
// A skill's numbers right-aligned at Right on the line centred at Y: 劲 (gold), 前摇 and the cooldown with its castability
// mark. A preview (Change) writes "old→new" with the new value in ember; Pulse (a confirmed change) flashes the figures ember
// and lifts them a little. Either way the figure rolls to its value. Returns the cluster's left edge.
float PaintNumbers(FPainter& P,const FHost& Host,const LDHUD::FCraftSlotPreview* Change,float Pulse,float Right,float Y,float U,float F,double Now,
    LDWorkshop::FFigureRoll& CostRoll,LDWorkshop::FFigureRoll& CooldownRoll,LDWorkshop::FFigureRoll& WindupRoll)
{
    const FString Cost=Host.bHealthCost?FString(TEXT("生命")):Points(Host.CostP2);
    const FString Cooldown=Seconds(Host.CooldownMs),Windup=WindupText(Host.WindupMs);
    if(Change&&Change->bChooseElement){Change=nullptr;}
    const FString CostTo=Change?(Change->bHealthCost?FString(TEXT("生命")):Points(Change->CostP2)):FString();
    const FString CooldownTo=Change?Seconds(Change->CooldownMs):FString(),WindupTo=Change?WindupText(Change->WindupMs):FString();
    const FSlateFontInfo Label=Face(EFace::Regular,15.f,F);
    float X=Right;
    const float Mark=18.f*U;
    PaintCheck(P,FVector2D(X-Mark,Y-Mark*.5f),Mark,Host.bCastable,Host.bCastable?Glass::Mist:LDBroadcast::LiveRed);
    X-=Mark+8.f*U;
    const auto Pair=[&](const FString& Word,const FString& Value,const FString& To,const FLinearColor& Ink,LDWorkshop::FFigureRoll& Roll)
    {
        const FString Figures=Roll.Shown(To.IsEmpty()?Value:To,Now);
        const FSlateFontInfo Figure=Face(EFace::Figure,22.f*(1.f+.16f*Pulse),F);
        const FLinearColor Shown=LDRingPaint::Mix(Ink,Glass::Ember,Pulse);
        if(!To.IsEmpty()&&To!=Value)
        {
            X-=float(P.Text(Figures,FVector2D(X,Y),Figure,Glass::Ember,FVector2D(1.,.5)).X);
            X-=float(P.Text(Value+TEXT("→"),FVector2D(X,Y),Face(EFace::Figure,18.f,F),Glass::Mist,FVector2D(1.,.5)).X);
        }
        else{X-=float(P.Text(Figures,FVector2D(X,Y),Figure,Shown,FVector2D(1.,.5)).X);}
        X-=4.f*U;
        X-=float(P.Text(Word,FVector2D(X,Y+1.f*U),Label,Glass::Dim,FVector2D(1.,.5)).X);
        X-=14.f*U;
    };
    // A preview reserves the name's space: only the costs that change need two figures.
    const bool bAll=!Change||(Cooldown==CooldownTo&&Windup==WindupTo&&Cost==CostTo);
    if(bAll||Cooldown!=CooldownTo){Pair(TEXT("冷却"),Cooldown,CooldownTo,Glass::Ice,CooldownRoll);}
    if(bAll||Windup!=WindupTo){Pair(TEXT("前摇"),Windup,WindupTo,Glass::Ice,WindupRoll);}
    if(bAll||Cost!=CostTo){Pair(Host.bHealthCost?TEXT("消耗"):TEXT("劲"),Cost,CostTo,LDBroadcast::Gold,CostRoll);}
    return X+14.f*U;
}
// The smoked glass a whole wing stands on, so its words never sit on the world; Above reaches over the parts above its head.
void PaintWing(FPainter& P,const FBox2D& Wing,float U,float Above=0.f)
{
    if(!Wing.bIsValid){return;}
    const FBox2D Slab(Wing.Min-FVector2D(14.f,12.f+Above)*U,Wing.Max+FVector2D(14.f,10.f)*U);
    TArray<FVector2D> Under=RoundRect(Slab,12.f*U);Under.Pop();
    P.Fill(Under,Glass::Deep.CopyWithNewOpacity(.72f));
    Glass::Rim(P,Slab,U,1.f,Glass::Ice.CopyWithNewOpacity(.1f),12.f);
    P.Stroke({FVector2D(Slab.Min.X+12.f*U,Slab.Min.Y+1.f*U),FVector2D(Slab.Max.X-12.f*U,Slab.Min.Y+1.f*U)},1.f*U,Glass::Ice.CopyWithNewOpacity(.24f));
}
// A key cap: the key in ink on ice (a locked one dim), rounded.
void PaintKeyCap(FPainter& P,const FBox2D& Box,const FString& Key,bool bBody,bool bLocked,float U,float F)
{
    TArray<FVector2D> Cap=RoundRect(Box,6.f*U);Cap.Pop();
    P.Fill(Cap,bLocked?Glass::Lift.CopyWithNewOpacity(.7f):Glass::Ice);
    const float Size=FMath::Min(float(Box.GetSize().Y)*.62f,40.f*U)/FMath::Max(F,.01f);
    P.Text(Key,Box.GetCenter(),bBody?Face(EFace::Heavy,Size*.62f,F):Face(EFace::Figure,Size,F),bLocked?Glass::Mist:LDBroadcast::Ink,FVector2D(.5,.5));
}
// A skill's icon in a rounded glass square (its name's first character when its picture is pending).
void PaintSkillIcon(FPainter& P,const FBox2D& Box,const FString& IconId,const FString& Name,float U)
{
    TArray<FVector2D> Shape=RoundRect(Box,6.f*U);Shape.Pop();
    P.Fill(Shape,Glass::Deep.CopyWithNewOpacity(.8f));
    UTexture2D* Icon=IconId.IsEmpty()||LDUIIcons::IsPendingArt(IconId)?nullptr:LDUIIcons::Find(IconId);
    if(Icon){P.Image(Icon,Box,FLinearColor::White,&Shape);}
    else if(!Name.IsEmpty()){P.Text(Name.Left(1),Box.GetCenter(),Face(EFace::Heavy,float(Box.GetSize().Y)*.5f/FMath::Max(U,.01f),U),Glass::Ice,FVector2D(.5,.5));}
    Glass::Rim(P,Box,U,1.f,Glass::Ice.CopyWithNewOpacity(.22f),6.f);
}
// A group heading (元素牌 · 3) over a hairline that fades to the right.
void PaintGroupHead(FPainter& P,const FBox2D& Head,ECardGroup Group,int32 Count,float U,float F)
{
    const float Y=float(Head.GetCenter().Y);
    const float W=float(P.Text(FString::Printf(TEXT("%s · %d"),*GroupTitle(Group),Count),FVector2D(Head.Min.X,Y),Face(EFace::Bold,15.f,F),Glass::Mist,FVector2D(0.,.5)).X);
    P.Stroke({FVector2D(Head.Min.X+W+10.f*U,Y),FVector2D(Head.Max.X,Y)},1.f*U,Glass::Ice.CopyWithNewOpacity(.14f),false,Glass::Ice.CopyWithNewOpacity(0.f));
}
}

void ULDWorkshop::PaintTile(FPainter& P,const FBox2D& Box,const FString& IconId,const FString& Name,ELDCardForm Form,FName Definition,
    ETile State,const FString& Tag,bool bBigTag) const
{
    const float U=Layout.U,F=Layout.F;
    const float Saved=P.Opacity;
    if(State==ETile::Dim){P.Opacity*=.3f;}
    const bool bBody=Form==ELDCardForm::Body;
    const float CutBy=bBody?FMath::Min(14.f*U,float(Box.GetSize().X)*.27f):0.f;
    const TArray<FVector2D> Shape=bBody?Cut(Box,CutBy):RectOf(Box);
    const bool bStrong=State==ETile::Hot||State==ETile::Ghost;
    UTexture2D* Icon=IconId.IsEmpty()||LDUIIcons::IsPendingArt(IconId)?nullptr:LDUIIcons::Find(IconId);
    if(Icon)
    {
        // A card icon carries its type's own outline (circle = element, plug square = build, shield = body): it is drawn
        // whole, with no square behind it or clip; a held or hovered one glows behind its shape.
        if(bStrong){P.Fill(RoundRect(Grow(Box,-float(Box.GetSize().X)*.06f),float(Box.GetSize().X)*.3f),Glass::Ice.CopyWithNewOpacity(.28f));}
        P.Image(Icon,Box,FLinearColor::White,nullptr);
    }
    else
    {
        if(bStrong){P.Fill(bBody?Cut(Grow(Box,3.f*U),CutBy):RectOf(Grow(Box,3.f*U)),LDBroadcast::Ink);}
        P.Fill(Shape,LDBroadcast::Panel);
        if(!Name.IsEmpty()){P.Text(Name.Left(1),Box.GetCenter(),Face(EFace::Heavy,float(Box.GetSize().Y)*.5f/FMath::Max(U,.01f),U),LDBroadcast::White,FVector2D(.5,.5));}
        // The element strip along the bottom (the pictured element cards wear their element's circle instead).
        const ELDDemoElement Element=CardElement(Latest.Content,Definition);
        if(Element!=ELDDemoElement::None){P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Max.Y-Box.GetSize().Y*.18f),Box.Max)),ElementInk(Element));}
    }
    // The card's stat (what its damage scales with) in its colour: a line under every tile, and on tiles large enough to read
    // it, a small icon on the bottom-left corner.
    if(const FString StatId=Definition.IsNone()?FString():LDHUD::CardStatId(Latest.Content,Definition);!StatId.IsEmpty())
    {
        const FLinearColor Ink=LDRingPaint::StatInk(FName(*StatId),Glass::Ice);
        P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X+2.f*U,Box.Max.Y+2.f*U),FVector2D(Box.Max.X-2.f*U,Box.Max.Y+4.5f*U))),Ink);
        if(Box.GetSize().X>=34.f*U)
        {
            // The same vector glyph as the stats panel and the nameplates.
            const float Side=FMath::Min(15.f*U,float(Box.GetSize().X)*.3f);
            const FBox2D Badge(FVector2D(Box.Min.X+2.f*U,Box.Max.Y-Side-2.f*U),FVector2D(Box.Min.X+2.f*U+Side,Box.Max.Y-2.f*U));
            P.Fill(RectOf(Grow(Badge,1.f*U)),LDBroadcast::Ink);
            LDRingPaint::StatGlyph(P,FName(*StatId),0,Badge.GetCenter(),Side*.86f,Ink);
        }
    }
    const FLinearColor Edge=bStrong?Glass::Ice:Glass::Ice.CopyWithNewOpacity(.32f);
    if(Icon){}
    else if(bBody){P.Stroke(Shape,(bStrong?2.5f:1.f)*U,Edge,true);}
    else{Frame(P,Box,(bStrong?2.5f:1.f)*U,Edge);}
    // The suggested place's tag on the top-right corner.
    if(!Tag.IsEmpty())
    {
        const bool bWord=Tag==TEXT("体");
        const FSlateFontInfo Font=bWord?Face(EFace::Heavy,bBigTag?18.f:16.f,F):Face(EFace::Figure,bBigTag?22.f:19.f,F);
        const float W=FMath::Max((bBigTag?26.f:20.f)*U,WidthOf(Tag,Font)+8.f*U);
        const float H=(bBigTag?24.f:22.f)*U;
        const FBox2D Chip(FVector2D(Box.Max.X+6.f*U-W,Box.Min.Y-8.f*U),FVector2D(Box.Max.X+6.f*U,Box.Min.Y-8.f*U+H));
        P.Fill(RectOf(Chip),LDBroadcast::White);
        P.Text(Tag,Chip.GetCenter(),Font,LDBroadcast::Ink,FVector2D(.5,.5));
    }
    P.Opacity=Saved;
}

void ULDWorkshop::PaintLeft(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const double Now=UiNow();
    const FHit Shown0=Focus();
    const FRowPreview Preview=PreviewOf();
    const bool bAdds=Preview.Slot&&Preview.Slot->Fit==LDHUD::ECraftFit::Fits;
    FName HeldDefinition;
    const bool bHolding=bDragging||!Selected.IsNone();
    // A hovered option lights the rows that take it: they rise in turn, then breathe while it stays hovered.
    const bool bOffered=!bHolding&&Shown0.Kind==EHit::Option;
    if(bOffered&&!(OfferedLit==Shown0)){OfferedLit=Shown0;OfferedLitAt=Now;}
    const uint8 Targets=bHolding||bOffered?HeldTargets(HeldDefinition):0;
    const float Breath=.5f+.5f*FMath::Sin(float(Now)*UE_TWO_PI*1.1f);
    int32 RiseOrder=0;
    // 构筑 n/cap and its ticks (ice installed, ember the previewed one); the figure pulses when a confirmed card lands.
    {
        const float Y=(HeadTop+20.f)*U;
        float X=float(L.Left.Min.X);
        X+=float(P.Text(TEXT("构筑"),FVector2D(X,Y),Face(EFace::Heavy,28.f,F),Glass::Ice,FVector2D(0.,.5)).X)+14.f*U;
        const int32 Next=Ring.Installed+(bAdds?1:0);
        const float Pulse=PulseSince(Now,InstalledAt,PulseTime);
        X+=float(P.Text(FString::FromInt(Next),FVector2D(X,Y),Face(EFace::Figure,32.f*(1.f+.18f*Pulse),F),
            bAdds?Glass::Ember:LDRingPaint::Mix(Glass::Ice,Glass::Ember,Pulse),FVector2D(0.,.5)).X);
        X+=float(P.Text(FString::Printf(TEXT("/%d"),Ring.Capacity),FVector2D(X,Y+4.f*U),Face(EFace::Figure,20.f,F),Glass::Mist,FVector2D(0.,.5)).X)+14.f*U;
        for(int32 Tick=0;Tick<Ring.Capacity;++Tick)
        {
            const TArray<FVector2D> Shape=Lean(FBox2D(FVector2D(X,Y-9.f*U),FVector2D(X+14.f*U,Y+9.f*U)),2.f*U,2.f*U);
            if(Tick<Ring.Installed){P.Fill(Shape,Glass::Ice);}
            else if(Tick<Next){P.Fill(Shape,Glass::Ember);}
            else{P.Stroke(Shape,1.5f*U,Glass::Dim,true);}
            X+=18.f*U;
        }
        // 劲 over budget: the open skills' costs together exceed the bar (gold, the cost ink), between the ticks and ◆/洗点; the
        // consequence drops first when the line is short.
        if(Latest.Content)
        {
            FString Hint=LDBuildRing::MomentumBudgetHint(Ring,Latest.Content->Parameters.Momentum.MaxP2);
            float Right=float(L.Left.Max.X);
            if(const FBoxHit* Respec=L.Boxes.FindByPredicate([](const FBoxHit& Each){return Each.Hit.Kind==EHit::Respec;}))
            {
                Right=float(Respec->Box.Min.X)-12.f*U-WidthOf(FString::Printf(TEXT("◆%lld"),Ring.Unspent),Face(EFace::Figure,26.f,F))-16.f*U;
            }
            const FSlateFontInfo Font=Face(EFace::Bold,15.f,F);
            FString Short;
            if(!Hint.IsEmpty()&&WidthOf(Hint,Font)>Right-X&&Hint.Split(TEXT(" · "),&Short,nullptr)){Hint=Short;}
            if(!Hint.IsEmpty()&&WidthOf(Hint,Font)<=Right-X){P.Text(Hint,FVector2D(X,Y),Font,LDBroadcast::Gold,FVector2D(0.,.5));}
        }
    }
    for(const int32 HostIndex:{1,2,3,0})
    {
        if(!L.Rows.IsValidIndex(HostIndex)||!L.Rows[HostIndex].bIsValid||!Ring.Hosts.IsValidIndex(HostIndex)){continue;}
        const FBox2D Row=L.Rows[HostIndex];
        const FHost& Host=Ring.Hosts[HostIndex];
        const bool bSkill=HostIndex!=0;
        const bool bLocked=bSkill&&(Host.bLocked||Host.Active.IsNone());
        const bool bHot=Preview.Host==HostIndex&&bAdds;
        const bool bTakes=bHolding&&(Targets&(1u<<HostIndex))!=0;
        const bool bRefuses=bHolding&&!bTakes;
        const bool bPointed=Shown0.Kind==EHit::Row&&Shown0.Host==HostIndex;
        const float Saved=P.Opacity;
        if(bRefuses){P.Opacity*=.35f;}
        const bool bOffers=bOffered&&(Targets&(1u<<HostIndex))!=0;
        const float Rise=bOffers?FMath::InterpEaseOut(0.f,1.f,FMath::Clamp(float((Now-OfferedLitAt-.06*RiseOrder++)/.22),0.f,1.f),2.f):0.f;
        // A legal target while holding a card stands out.
        Glass::Panel(P,Row,U,bHot?1.f:bTakes?.7f:bOffers?Rise*(.5f+.3f*Breath):bPointed?.45f:0.f);
        if(bOffers)
        {
            // The ice bar on the edge that faces the cards grows from the middle.
            const float Half=float(Row.GetSize().Y)*.5f*Rise-8.f*U,Mid=float(Row.GetCenter().Y);
            if(Half>0.f){P.Fill(RectOf(FBox2D(FVector2D(Row.Max.X-4.f*U,Mid-Half),FVector2D(Row.Max.X,Mid+Half))),Glass::Ice.CopyWithNewOpacity(.6f+.35f*Breath));}
        }
        const FBox2D KeyBox(Row.Min+FVector2D(6.f,6.f)*U,FVector2D(Row.Min.X+(6.f+KeyCap)*U,Row.Max.Y-6.f*U));
        PaintKeyCap(P,KeyBox,bSkill?Host.Key:FString(TEXT("体")),!bSkill,bLocked,U,F);
        const float X0=Row.Min.X+ContentX*U;
        if(bLocked)
        {
            P.Text(FString::Printf(TEXT("R%d 休息时解锁"),Host.UnlockRest),FVector2D(X0,Row.GetCenter().Y),Face(EFace::Bold,16.f,F),Glass::Dim,FVector2D(0.,.5));
            P.Opacity=Saved;
            continue;
        }
        if(bSkill)
        {
            // The summary: icon, name (新 when this rest opened it), delivery; the numbers on the right.
            const FBox2D Icon=BoxAt(FVector2D(X0,Row.Min.Y+8.f*U),FVector2D(44.f,44.f)*U);
            const FRecipeRun* Run=RecipeRunOf(HostIndex);
            const double RunAge=RecipeAge(HostIndex);
            const bool bTurned=RunAge>=TurnDelay+TurnHalf;
            {
                // The icon turns on its upright axis, the old face to the edge and the recipe's back.
                const bool bTurns=Run&&!Run->OldIcon.IsEmpty()&&Run->OldIcon!=Host.IconId;
                float Wide=1.f;
                if(bTurns&&!bTurned){Wide=FMath::Cos(LDTween::Progress(RunAge-TurnDelay,TurnHalf,LDTween::ECurve::EaseIn)*UE_HALF_PI);}
                else if(bTurns){Wide=FMath::Sin(LDTween::Progress(RunAge-TurnDelay-TurnHalf,TurnBack,LDTween::ECurve::EaseOut)*UE_HALF_PI);}
                const FString& Shown1=bTurns&&!bTurned?Run->OldIcon:Host.IconId;
                if(Wide<.999f)
                {
                    PaintMoved(P,Icon.GetCenter(),FWidgetTransform(FVector2D::ZeroVector,FVector2D(FMath::Max(.02f,Wide),1.),FVector2D::ZeroVector,0.f),
                        [&](FPainter& Q){PaintSkillIcon(Q,Icon,Shown1,Host.Name,U);});
                }
                else{PaintSkillIcon(P,Icon,Shown1,Host.Name,U);}
                if(!Host.Recipes.IsEmpty()&&bTurned)
                {
                    Glass::Rim(P,Icon,U,1.5f,RecipeGold.CopyWithNewOpacity(.9f),6.f);
                    if(Run)
                    {
                        const LDUIPaint::FContext Fx=FxOver(P);
                        LDFx::Sheen(Fx,Fx.Layer,Icon,RunAge-TurnDelay-TurnHalf-.12,RecipePale.CopyWithNewOpacity(.8f),.42,true);
                    }
                    // A skill that completes more than one wears the others small on its corner.
                    for(int32 Extra=1;Extra<Host.Recipes.Num()&&Extra<3;++Extra)
                    {
                        const FBox2D Small=BoxAt(FVector2D(Icon.Min.X-5.f*U,Icon.Max.Y-(16.f*Extra+1.f)*U),FVector2D(18.f,18.f)*U);
                        P.Fill(RectOf(Grow(Small,1.f*U)),LDBroadcast::Ink);
                        if(UTexture2D* Mark=LDUIIcons::Find(Host.Recipes[Extra].IconId)){P.Image(Mark,Small);}
                        Glass::Rim(P,Small,U,1.f,RecipeGold,3.f);
                    }
                }
            }
            const float Pulse=NumbersAt.IsValidIndex(HostIndex)?PulseSince(Now,NumbersAt[HostIndex],PulseTime):0.f;
            const LDHUD::FCraftSlotPreview* Change=bHot?Preview.Slot:nullptr;
            if(RowRolls.Num()!=Ring.Hosts.Num()){RowRolls.SetNum(Ring.Hosts.Num());}
            FRowRolls& Rolls=RowRolls[HostIndex];
            const float NumbersLeft=PaintNumbers(P,Host,Change,Pulse,Row.Max.X-14.f*U,Row.Min.Y+20.f*U,U,F,UiNow(),Rolls.Cost,Rolls.Cooldown,Rolls.Windup);
            const float NX=float(Icon.Max.X)+12.f*U;
            const float Available=FMath::Max(0.f,NumbersLeft-NX-(Host.bFresh?40.f:16.f)*U);
            // A recipe's name is in gold italics; while it is new the old name leaves upwards and it rises into its place.
            const bool bRecipeName=!Host.Recipes.IsEmpty()&&bTurned;
            const FString& ShownName=bRecipeName||!Run||Run->OldName.IsEmpty()?Host.Name:Run->OldName;
            const FSlateFontInfo NameFont=FitFace(ShownName,EFace::Heavy,20.f,14.f,F,Available);
            float NameShift=0.f,NameIn=1.f;
            if(Run&&!bTurned){const float Out1=LDTween::Progress(RunAge-TurnDelay,TurnHalf,LDTween::ECurve::EaseIn);NameShift=-8.f*Out1;NameIn=1.f-Out1;}
            else if(Run){NameIn=LDTween::Progress(RunAge-TurnDelay-TurnHalf,.36,LDTween::ECurve::EaseOut);NameShift=8.f*(1.f-NameIn);}
            const FVector2D NameAt(NX,Row.Min.Y+(20.f+NameShift)*U);
            const FString NameLine=OneLine(ShownName,NameFont,Available);
            const float NameW=float((bRecipeName?PaintItalic(P,NameLine,NameAt,NameFont,RecipeGold.CopyWithNewOpacity(NameIn),FVector2D(0.,.5))
                :P.Text(NameLine,NameAt,NameFont,Glass::Ice.CopyWithNewOpacity(NameIn),FVector2D(0.,.5))).X);
            if(Host.bFresh)
            {
                const FSlateFontInfo Font=Face(EFace::Heavy,15.f,F);
                const FBox2D Chip(FVector2D(NX+NameW+8.f*U,Row.Min.Y+10.f*U),FVector2D(NX+NameW+8.f*U+WidthOf(TEXT("新"),Font)+12.f*U,Row.Min.Y+30.f*U));
                TArray<FVector2D> Shape=RoundRect(Chip,4.f*U);Shape.Pop();
                P.Fill(Shape,Glass::Ember);P.Text(TEXT("新"),Chip.GetCenter(),Font,LDBroadcast::Ink,FVector2D(.5,.5));
            }
            // The icon opens the delivery tree when the slot takes one: rimmed (ember while open) with a ▼ tab on its corner (a glyph the interface font has).
            // Then the delivery as a label unless the name already says it, and 非攻击 when the slot is set so.
            const FString Delivery=LDHUD::DeliveryName(Host.Mode);
            float ChipX=NX;
            if(const FBoxHit* Picks=L.Boxes.FindByPredicate([HostIndex](const FBoxHit& Each){return Each.Hit==FHit{EHit::Deliveries,HostIndex,INDEX_NONE};}))
            {
                const bool bOpen=Tree.Kind==FTree::EKind::Delivery&&Tree.Host==HostIndex;
                const bool bOver=Shown0==Picks->Hit;
                const FLinearColor Ink=bOpen||bOver?Glass::Ember:Glass::Ice;
                Glass::Rim(P,Grow(Picks->Box,2.f*U),U,bOpen||bOver?2.f:1.f,Ink.CopyWithNewOpacity(bOpen||bOver?.95f:.45f),4.f);
                const FBox2D Corner(FVector2D(Picks->Box.Max.X-14.f*U,Picks->Box.Max.Y-12.f*U),FVector2D(Picks->Box.Max.X+2.f*U,Picks->Box.Max.Y+2.f*U));
                P.Fill(RectOf(Corner),Ink);
                P.Text(TEXT("▼"),Corner.GetCenter(),Face(EFace::Heavy,9.f,F),LDBroadcast::Ink,FVector2D(.5,.5));
            }
            if(!Delivery.IsEmpty()&&!Host.Name.Contains(Delivery))
            {
                const FSlateFontInfo Font=Face(EFace::Bold,15.f,F);
                const FBox2D Chip(FVector2D(NX,Row.Min.Y+36.f*U),FVector2D(NX+WidthOf(Delivery,Font)+14.f*U,Row.Min.Y+56.f*U));
                Glass::Rim(P,Chip,U,1.f,Glass::Ice.CopyWithNewOpacity(.24f),10.f);
                P.Text(Delivery,Chip.GetCenter(),Font,Glass::Mist,FVector2D(.5,.5));
                ChipX=float(Chip.Max.X)+6.f*U;
            }
            if(Host.bNonAttack)
            {
                const FSlateFontInfo Font=Face(EFace::Bold,15.f,F);
                const FBox2D Chip(FVector2D(ChipX,Row.Min.Y+36.f*U),FVector2D(ChipX+WidthOf(LDTerms::NonAttack,Font)+14.f*U,Row.Min.Y+56.f*U));
                Glass::Rim(P,Chip,U,1.f,Glass::Ember.CopyWithNewOpacity(.5f),10.f);
                P.Text(LDTerms::NonAttack,Chip.GetCenter(),Font,Glass::Ember,FVector2D(.5,.5));
                ChipX=float(Chip.Max.X)+6.f*U;
            }
            // After the chips: what the skill does now; a previewed card's change takes the line instead. A recipe it nears is
            // said by the card that completes it (PaintJoinMark), never here.
            if(!Change&&!Host.Behavior.IsEmpty())
            {
                const FSlateFontInfo Font=Face(EFace::Regular,14.f,F);
                const float X=ChipX+(ChipX>NX?4.f:0.f)*U,Room=float(Row.Max.X)-14.f*U-X;
                if(Room>40.f*U){P.Text(OneLine(Host.Behavior,Font,Room),FVector2D(X,Row.Min.Y+46.f*U),Font,Glass::Mist,FVector2D(0.,.5));}
            }
            if(Change)
            {
                const float X=ChipX+4.f*U;
                float End=float(Row.Max.X)-14.f*U;
                const float Mid=float(Row.Min.Y)+46.f*U;
                // P1-E: a further copy's 折算 badge (FCraftSlotPreview::Fold) takes the row's very end, in the fold amber.
                const FString FoldText=Change->Fold();
                if(!FoldText.IsEmpty())
                {
                    const FSlateFontInfo FoldFont=Face(EFace::Bold,14.f,F);
                    const FLinearColor FoldInk=CardInk(LDHUD::ECardInk::Fold);
                    const float FoldW=WidthOf(FoldText,FoldFont)+12.f*U;
                    if(End-FoldW>X)
                    {
                        const FBox2D FoldChip(FVector2D(End-FoldW,Row.Min.Y+36.f*U),FVector2D(End,Row.Min.Y+56.f*U));
                        Glass::Rim(P,FoldChip,U,1.f,FoldInk.CopyWithNewOpacity(.6f),10.f);
                        P.Text(FoldText,FoldChip.GetCenter(),FoldFont,FoldInk,FVector2D(.5,.5));
                        End-=FoldW+8.f*U;
                    }
                }
                const bool bForms=!Change->RecipeName.IsEmpty()&&!Change->RecipeChange.IsEmpty();
                if(bForms)
                {
                    // The recipe and what it saves are said whole; the numbers' change takes what is left.
                    const float Room=End-X;
                    const auto Font=FitFace(Change->RecipeChange,EFace::Bold,14.f,12.f,F,Room);
                    End-=float(P.Text(OneLine(Change->RecipeChange,Font,Room),FVector2D(End,Mid),Font,LDBroadcast::Gold,FVector2D(1.,.5)).X)+12.f*U;
                }
                if(!Change->Impact.IsEmpty()&&End-X>60.f*U&&(!bDragging||!bForms))
                {
                    const auto Font=FitFace(Change->Impact,EFace::Bold,15.f,12.f,F,End-X);
                    P.Text(OneLine(Change->Impact,Font,End-X),FVector2D(X,Mid),Font,Glass::Ember,FVector2D(0.,.5));
                }
            }
        }
        PaintRecipeEdge(P,HostIndex);
        // The strip's labels, the rule between its groups and the +N chips (the tiles paint later, over the panels).
        const FLayout::FStrip* Strip=L.Strips.IsValidIndex(HostIndex)?&L.Strips[HostIndex]:nullptr;
        if(Strip&&Strip->bShown)
        {
            const float Y=Strip->Top+StripTile*.5f*U;
            for(int32 G=0;G<Strip->Count;++G)
            {
                if(Strip->LabelX[G]<=0.f){continue;}
                const FString Word=Strip->Group[G]==ECardGroup::Body?TEXT("被动"):Strip->Group[G]==ECardGroup::Element?TEXT("元素"):TEXT("构筑");
                const float W=float(P.Text(Word,FVector2D(Strip->LabelX[G],Y+1.f*U),Face(EFace::Regular,15.f,F),Glass::Dim,FVector2D(0.,.5)).X);
                P.Text(FString::FromInt(Strip->Copies[G]),FVector2D(Strip->LabelX[G]+W+5.f*U,Y),Face(EFace::Figure,20.f,F),Glass::Ice,FVector2D(0.,.5));
                if(Strip->More[G].bIsValid)
                {
                    const bool bOver=Shown0==FHit{EHit::More,HostIndex,G};
                    Glass::Rim(P,Strip->More[G],U,bOver?1.5f:1.f,Glass::Ice.CopyWithNewOpacity(bOver?.9f:.3f),6.f);
                    P.Text(FString::Printf(TEXT("+%d"),Strip->Hidden[G]),Strip->More[G].GetCenter(),Face(EFace::Figure,18.f,F),Glass::Ice,FVector2D(.5,.5));
                }
            }
            if(Strip->RuleX>0.f){P.Stroke({FVector2D(Strip->RuleX,Strip->Top+4.f*U),FVector2D(Strip->RuleX,Strip->Top+(StripTile-4.f)*U)},1.f*U,Glass::Ice.CopyWithNewOpacity(.2f));}
        }
        P.Opacity=Saved;
    }
}

const LDHUD::FDamageBreakdown* ULDWorkshop::BreakdownOf(int32 HostIndex) const
{
    if(!Ring.Hosts.IsValidIndex(HostIndex)||(HostIndex!=0&&Ring.Hosts[HostIndex].Active.IsNone())||!Latest.Content||!View0.bValid){return nullptr;}
    const uint64 Revision=Latest.Combat?Latest.Combat->Revision:0;
    if(BreakdownMemoHost!=HostIndex||BreakdownMemoModel!=ModelSerial||BreakdownMemoRevision!=Revision)
    {
        BreakdownMemoHost=HostIndex;BreakdownMemoModel=ModelSerial;BreakdownMemoRevision=Revision;
        BreakdownMemo=HostIndex==0?LDHUD::BasicDamageBreakdown(*Latest.Content,View0,LastingStats())
            :LDHUD::SkillDamageBreakdown(*Latest.Content,View0,Ring.Hosts[HostIndex].Active,LastingStats(),Latest.Combat);
    }
    return BreakdownMemo.bValid?&BreakdownMemo:nullptr;
}

void ULDWorkshop::PaintBreakdown(FPainter& P) const
{
    const FLayout& L=Layout;
    const LDHUD::FDamageBreakdown* Open=L.Breakdown.bIsValid?BreakdownOf(BreakdownHost):nullptr;
    if(!Open){return;}
    const float U=L.U,F=L.F;
    const FBox2D Box=L.Breakdown;
    const float X0=float(Box.Min.X)+ContentX*U,X1=float(Box.Max.X)-14.f*U;
    float Y=float(Box.Min.Y)+BreakdownPad*U;
    P.Stroke({FVector2D(X0,Y),FVector2D(X1,Y)},1.f*U,Glass::Ice.CopyWithNewOpacity(.15f));
    Y+=BreakdownTitle*.5f*U;
    P.Text(TEXT("理论最高伤害"),FVector2D(X0,Y),Face(EFace::Regular,16.f,F),Glass::Mist,FVector2D(0.,.5));
    P.Text(LDHUD::DamageText(Open->TotalP2),FVector2D(X1,Y),Face(EFace::Figure,30.f,F),Glass::Ice,FVector2D(1.,.5));
    Y+=BreakdownTitle*.5f*U;
    // One fixed colour per source: the skill neutral, the card term blue, 全押 orange, every other card its own.
    static const FLinearColor Palette[]={LDInk::MakeupViolet,LDInk::Agility,
        LDHUDStyle::StatResist,LDHUDStyle::StatAttackSpeed,LDHUDStyle::StatHealth,
        LDInk::MakeupSky};
    TArray<FLinearColor> Inks;
    int32 Next=0;
    for(const LDHUD::FBreakdownRow& Row:Open->Rows)
    {
        Inks.Add(Row.Kind==LDHUD::EBreakdownKind::Skill?LDInk::MakeupSkill
            :Row.Kind==LDHUD::EBreakdownKind::CardTerm?LDInk::MakeupCard
            :Row.Kind==LDHUD::EBreakdownKind::Range?Glass::Dim
            :Row.Card==FName(TEXT("build_all_in"))?Glass::Ember:Palette[Next++%UE_ARRAY_COUNT(Palette)]);
    }
    // The bar: each positive part its share of the width.
    double Sum=0.;
    for(const LDHUD::FBreakdownRow& Row:Open->Rows){if(Row.Kind!=LDHUD::EBreakdownKind::Range&&Row.AmountP2>0){Sum+=double(Row.AmountP2);}}
    float X=X0;
    for(int32 Index=0;Index<Open->Rows.Num()&&Sum>0.;++Index)
    {
        const LDHUD::FBreakdownRow& Row=Open->Rows[Index];
        if(Row.Kind==LDHUD::EBreakdownKind::Range||Row.AmountP2<=0){continue;}
        const float W=float(double(X1-X0)*double(Row.AmountP2)/Sum);
        P.Fill(RectOf(FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+BreakdownBar*U))),Inks[Index]);
        X+=W;
    }
    Y+=(BreakdownBar+BreakdownGap)*U;
    const auto Factor=[](int64 Bp)
    {
        FString Text=FString::Printf(TEXT("%.2f"),double(Bp)/10000.);
        while(Text.EndsWith(TEXT("0"))){Text.LeftChopInline(1);}
        if(Text.EndsWith(TEXT("."))){Text.LeftChopInline(1);}
        return TEXT("×")+Text;
    };
    const FSlateFontInfo NameFont=Face(EFace::Regular,15.f,F),AmountFont=Face(EFace::Figure,18.f,F),DetailFont=Face(EFace::Regular,13.f,F);
    const float AmountX=X0+BreakdownAmount*U,DetailX=AmountX+12.f*U;
    for(int32 Index=0;Index<Open->Rows.Num();++Index)
    {
        const LDHUD::FBreakdownRow& Row=Open->Rows[Index];
        const float Mid=Y+BreakdownLine*.5f*U;
        P.Fill(RectOf(FBox2D(FVector2D(X0,Mid-5.f*U),FVector2D(X0+10.f*U,Mid+5.f*U))),Inks[Index]);
        FString Name=Row.Name;
        if(Row.Kind==LDHUD::EBreakdownKind::Multiplier){Name+=TEXT(" ")+Factor(Row.FactorBp);}
        else if(Row.Kind==LDHUD::EBreakdownKind::Range){Name+=TEXT(" ×1–")+Factor(Row.FactorBp).RightChop(1);}
        P.Text(OneLine(Name,NameFont,AmountX-X0-110.f*U),FVector2D(X0+18.f*U,Mid),NameFont,Glass::Ice,FVector2D(0.,.5));
        if(Row.Kind!=LDHUD::EBreakdownKind::Range)
        {
            const FString Amount=Row.AmountP2<0?TEXT("-")+LDHUD::DamageText(-Row.AmountP2):TEXT("+")+LDHUD::DamageText(Row.AmountP2);
            P.Text(Amount,FVector2D(AmountX,Mid),AmountFont,Inks[Index],FVector2D(1.,.5));
        }
        if(!Row.Detail.IsEmpty()){P.Text(OneLine(Row.Detail,DetailFont,X1-DetailX),FVector2D(DetailX,Mid),DetailFont,Glass::Dim,FVector2D(0.,.5));}
        Y+=BreakdownLine*U;
    }
    // The basic attack's sustained damage under its rows.
    if(Open->PerSecondP2>0)
    {
        const float Mid=Y+BreakdownLine*.5f*U;
        P.Text(TEXT("每秒"),FVector2D(X0+18.f*U,Mid),NameFont,Glass::Mist,FVector2D(0.,.5));
        P.Text(LDHUD::DamageText(Open->PerSecondP2),FVector2D(AmountX,Mid),AmountFont,Glass::Ice,FVector2D(1.,.5));
        P.Text(OneLine(Open->PerSecondDetail,DetailFont,X1-DetailX),FVector2D(DetailX,Mid),DetailFont,Glass::Dim,FVector2D(0.,.5));
    }
}

void ULDWorkshop::PaintInstalled(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const double Now=UiNow();
    const FHit Shown0=Focus();
    FName HeldDefinition;
    const bool bHolding=bDragging||!Selected.IsNone();
    const uint8 Targets=bHolding?HeldTargets(HeldDefinition):0;
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Installed){continue;}
        if(!Ring.Hosts.IsValidIndex(Each.Hit.Host)||!Ring.Hosts[Each.Hit.Host].Cards.IsValidIndex(Each.Hit.Index)){continue;}
        const FCard& Card=Ring.Hosts[Each.Hit.Host].Cards[Each.Hit.Index];
        const bool bRefuses=bHolding&&(Targets&(1u<<Each.Hit.Host))==0;
        const bool bHeld=Card.Keys.Contains(Selected);
        // A card that just landed (or gained a copy) grows in and keeps an ember rim for a moment.
        const double* Born=BornAt.Find(Card.Key);
        const float Ease=Born?EaseSince(Now,*Born,BornTime):1.f;
        const float Pulse=Born?PulseSince(Now,*Born,PulseTime):0.f;
        const FBox2D Box=Grow(Each.Box,-float(Each.Box.GetSize().X)*.12f*(1.f-Ease));
        const float Saved=P.Opacity;P.Opacity*=Ease;
        const ETile Look=bRefuses?ETile::Dim:bHeld||Shown0==Each.Hit?ETile::Hot:ETile::Plain;
        // A landed picture leaves its tile a size larger for a moment.
        const float Land=1.f-Landing(Card.Keys);
        PaintRaised(P,Box,Each.Hit,4.f,false,[&](FPainter& Q)
        {
            const auto Tile=[&](FPainter& At){PaintTile(At,Box,Card.IconId,Card.Name,Card.Form,Card.Definition,Look);};
            if(Land>0.f){PaintMoved(Q,Box.GetCenter(),ScaledBy(1.f+.28f*Land),Tile);}
            else{Tile(Q);}
        });
        if(Pulse>0.f){Glass::Rim(P,Grow(Box,2.f*U),U,1.5f,Glass::Ember.CopyWithNewOpacity(Pulse),3.f);}
        if(Card.Copies>1)
        {
            const FVector2D At(Box.Max.X+2.f*U,Box.Max.Y+3.f*U);
            P.Text(FString::Printf(TEXT("×%d"),Card.Copies),At+FVector2D(0.,1.f*U),Face(EFace::Figure,15.f,F),LDInk::Shade(.7f),FVector2D(1.,1.));
            P.Text(FString::Printf(TEXT("×%d"),Card.Copies),At,Face(EFace::Figure,15.f,F),Glass::Ice,FVector2D(1.,1.));
        }
        P.Opacity=Saved;
    }
    // The previewed card on its strip: a hypothetical, so half-clear with an ember dashed rim (a confirmed card is solid).
    const FRowPreview Preview=PreviewOf();
    if(!Preview.Slot||!L.Strips.IsValidIndex(Preview.Host)){return;}
    const FLayout::FStrip& Strip=L.Strips[Preview.Host];
    if(Strip.Preview.bIsValid)
    {
        const float Saved=P.Opacity;P.Opacity*=.55f;
        PaintTile(P,Strip.Preview,Preview.IconId,Preview.Name,Preview.Form,Preview.Card,ETile::Plain);
        P.Opacity=Saved;
        P.Dashed(RectOf(Grow(Strip.Preview,2.f*U)),1.5f*U,4.f*U,3.f*U,Glass::Ember,true);
    }
}

void ULDWorkshop::PaintTabs(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const float Glide=EaseSince(UiNow(),TabAt,TabTime);
    FBox2D From(ForceInit),To(ForceInit);
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Rules)
        {
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Focus()==Each.Hit,false);
            P.Text(Each.Hit.Index==0?TEXT("元素"):TEXT("元素反应"),Each.Box.GetCenter(),Face(EFace::Bold,15.f,F),Ink,FVector2D(.5,.5));
            continue;
        }
        if(Each.Hit.Kind!=EHit::Tab){continue;}
        const ETab Which=ETab(Each.Hit.Index);
        const bool bActive=Which==Tab,bHot=Focus()==Each.Hit;
        if(Which==PrevTab){From=Each.Box;}
        if(bActive){To=Each.Box;}
        const FLinearColor Ink=bActive||bHot?Glass::Ice:Glass::Mist;
        const float Y=float(Each.Box.GetCenter().Y)-2.f*U;
        const TCHAR* Word=Which==ETab::Offers?TEXT("待领取"):Which==ETab::Library?TEXT("背包"):Which==ETab::Shop?TEXT("商店")
            :Which==ETab::Stats?TEXT("属性"):TEXT("配方");
        // A tab too narrow for its picture, word and count keeps the word and count.
        const FString Count=Which==ETab::Offers&&!Ring.Batches.IsEmpty()?FString::FromInt(Ring.Batches.Num())
            :Which==ETab::Library&&!Ring.Hand.IsEmpty()?FString::FromInt(Ring.Hand.Num()):FString();
        const float Words=WidthOf(Word,Face(EFace::Bold,17.f,F))+(Count.IsEmpty()?0.f:8.f*U+WidthOf(Count,Face(EFace::Figure,20.f,F)));
        const bool bPictured=Words+46.f*U<=float(Each.Box.GetSize().X);
        float X=float(Each.Box.Min.X)+(bPictured?8.f:4.f)*U;
        if(bPictured)
        {
            const EIcon Icon=Which==ETab::Offers?EIcon::Stack:Which==ETab::Library?EIcon::Tray:Which==ETab::Shop?EIcon::Bag:Which==ETab::Stats?EIcon::Radar:EIcon::Recipe;
            PaintIcon(P,Icon,FVector2D(X,Y-10.f*U),20.f*U,Ink);
            X+=20.f*U*IconWidth(Icon)+8.f*U;
        }
        X+=float(P.Text(Word,FVector2D(X,Y),Face(EFace::Bold,17.f,F),Ink,FVector2D(0.,.5)).X)+8.f*U;
        // The count that matters: batches waiting (ember: something to take), cards held.
        if(Which==ETab::Offers&&!Count.IsEmpty()){P.Text(Count,FVector2D(X,Y),Face(EFace::Figure,20.f,F),Glass::Ember,FVector2D(0.,.5));}
        else if(Which==ETab::Library&&!Count.IsEmpty()){P.Text(Count,FVector2D(X,Y),Face(EFace::Figure,20.f,F),Glass::Mist,FVector2D(0.,.5));}
        P.Stroke({FVector2D(Each.Box.Min.X,Each.Box.Max.Y-1.f*U),FVector2D(Each.Box.Max.X,Each.Box.Max.Y-1.f*U)},1.f*U,Glass::Ice.CopyWithNewOpacity(bHot&&!bActive?.4f:.12f));
    }
    // A picked recipe's cards wait behind these tabs: a gold point on each.
    if(!MarkedRecipe.IsNone())
    {
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Kind!=EHit::Tab||ETab(Each.Hit.Index)==Tab){continue;}
            const ETab Which=ETab(Each.Hit.Index);
            const bool bHolds=Which==ETab::Library?Ring.Hand.ContainsByPredicate([this](const FCard& Card){return IsMarked(Card.Definition);})
                :Which==ETab::Shop?Ring.Shop.ContainsByPredicate([this](const FShopItem& Item){return !Item.bSold&&IsMarked(Item.Id);})
                :Which==ETab::Offers&&Ring.Batches.ContainsByPredicate([this](const FBatch& Batch)
                    {return Batch.Options.ContainsByPredicate([this](const FOption& Option){return IsMarked(Option.Id);});});
            if(bHolds){P.Fill(LDRingPaint::Arc(FVector2D(Each.Box.Max.X-7.f*U,Each.Box.Min.Y+7.f*U),4.f*U,0.f,345.f,23),RecipeGold);}
        }
    }
    // The active tab's thick ice line glides from the last tab.
    if(To.bIsValid)
    {
        const FBox2D Start=From.bIsValid?From:To;
        const float X0=FMath::Lerp(float(Start.Min.X),float(To.Min.X),Glide),X1=FMath::Lerp(float(Start.Max.X),float(To.Max.X),Glide);
        P.Fill(RectOf(FBox2D(FVector2D(X0,To.Max.Y-3.f*U),FVector2D(X1,To.Max.Y))),Glass::Ice);
    }
    // The field's page only looks: its state stands above the tabs, in the ember of a refusal.
    if(Latest.bReadOnly)
    {
        FBox2D Row(ForceInit);
        for(const FBoxHit& Each:L.Boxes){if(Each.Hit.Kind==EHit::Tab){Row+=Each.Box;}}
        if(Row.bIsValid)
        {
            P.Text(TEXT("当前只读"),FVector2D(Row.Max.X,Row.Min.Y-4.f*U),Face(EFace::Bold,14.f,F),Glass::Ember,FVector2D(1.,1.));
        }
    }
}

void ULDWorkshop::PaintBatches(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const double Now=UiNow();
    const int32 From=BatchPages.IsValidIndex(BatchPage)?BatchPages[BatchPage]:0;
    for(int32 Place=0;Place<L.Batches.Num();++Place)
    {
        const int32 Index=From+Place;
        const FBatch* Batch=BatchOf(Index);
        if(!Batch){continue;}
        const FBox2D Plate=L.Batches[Place];
        const bool bOpen=float(Plate.GetSize().Y)>FoldedBatch*U+1.f;
        const float HeadH=(bOpen?BatchHead:FoldedBatch)*U;
        const float Age=BatchAt<0.?1.f:FMath::Clamp(float((Now-BatchAt-Place*DealStagger)/DealTime),0.f,1.f);
        const float Saved=P.Opacity;P.Opacity*=1.f-FMath::Square(1.f-Age);
        const bool bFirst=Index==KeyBatch();
        const bool bHeadHot=Shown0==FHit{EHit::Batch,Index,INDEX_NONE};
        if(!bOpen){Glass::Panel(P,Plate,U,bHeadHot?.45f:0.f,8.f,.85f);}
        // The head: the brand slash (ember on the keyboard batch), the fold mark, the source and the kind.
        {
            const float Y=float(Plate.Min.Y)+HeadH*.5f;
            float X=float(Plate.Min.X)+(bOpen?0.f:10.f*U);
            P.Fill(Lean(FBox2D(FVector2D(X,Y-10.f*U),FVector2D(X+7.f*U,Y+10.f*U)),4.f*U,0.f),bFirst?Glass::Ember:Glass::Ice.CopyWithNewOpacity(.3f));
            X+=16.f*U;
            PaintFold(P,FVector2D(X+4.f*U,Y),8.f*U,bOpen,bHeadHot?Glass::Ice:Glass::Mist);X+=16.f*U;
            X+=float(P.Text(Batch->Source,FVector2D(X,Y),Face(EFace::Figure,22.f,F),Glass::Ice,FVector2D(0.,.5)).X)+6.f*U;
            if(bOpen){P.Text(Batch->Kind,FVector2D(X,Y+1.f*U),Face(EFace::Bold,15.f,F),Glass::Mist,FVector2D(0.,.5));}
            if(bOpen){P.Stroke({FVector2D(Plate.Min.X,Plate.Min.Y+HeadH-1.f*U),FVector2D(Plate.Max.X,Plate.Min.Y+HeadH-1.f*U)},1.f*U,Glass::Ice.CopyWithNewOpacity(.12f));}
        }
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Host!=Index){continue;}
            if(Each.Hit.Kind==EHit::Reroll)
            {
                const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,Ring.Rerolls<=0);
                float X=float(Each.Box.Min.X)+11.f*U;
                PaintIcon(P,EIcon::Reroll,FVector2D(X,Each.Box.GetCenter().Y-9.f*U),18.f*U,Ink);X+=24.f*U;
                if(bOpen){X+=float(P.Text(TEXT("重抽"),FVector2D(X,Each.Box.GetCenter().Y),Face(EFace::Bold,15.f,F),Ink,FVector2D(0.,.5)).X)+6.f*U;}
                P.Text(FString::FromInt(Ring.Rerolls),FVector2D(X,Each.Box.GetCenter().Y),Face(EFace::Figure,18.f,F),Ink,FVector2D(0.,.5));
            }
            else if(Each.Hit.Kind==EHit::Skip)
            {
                const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,false);
                P.Text(LDTerms::SkipOffer(Ring.SkipPoints),Each.Box.GetCenter(),Face(EFace::Bold,15.f,F),Ink,FVector2D(.5,.5));
            }
            else if(Each.Hit.Kind==EHit::Stash)
            {
                const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,false);
                if(bOpen)
                {
                    PaintIcon(P,EIcon::Stash,FVector2D(Each.Box.Min.X+11.f*U,Each.Box.GetCenter().Y-9.f*U),18.f*U,Ink);
                    P.Text(TEXT("暂存"),FVector2D(Each.Box.Min.X+35.f*U,Each.Box.GetCenter().Y),Face(EFace::Bold,15.f,F),Ink,FVector2D(0.,.5));
                }
                else{PaintIcon(P,EIcon::Stash,Each.Box.GetCenter()-FVector2D(9.f,9.f)*U,18.f*U,Ink);}
            }
            else if(Each.Hit.Kind==EHit::Option&&Batch->Options.IsValidIndex(Each.Hit.Index))
            {
                const FOption& Option=Batch->Options[Each.Hit.Index];
                const bool bHot=Shown0==Each.Hit||(bDragging&&DraggedOption==Each.Hit);
                // A5: a redrawn batch turns over card by card (RenderScale.X only), the old card folding shut, the new one opening.
                if(RedrawnAt>=0.&&Batch->Offer==RedrawnOffer)
                {
                    const float Turn=float((Now-RedrawnAt-Each.Hit.Index*RedrawStagger)/RedrawTime);
                    if(Turn<1.f)
                    {
                        const bool bOld=Turn<.5f&&RedrawnOld.IsValidIndex(Each.Hit.Index);
                        const float Open=FMath::Max(.02f,FMath::Abs(1.f-2.f*FMath::Max(0.f,Turn)));
                        PaintMoved(P,Each.Box.GetCenter(),FWidgetTransform(FVector2D::ZeroVector,FVector2D(Open,1.),FVector2D::ZeroVector,0.f),
                            [&](FPainter& Q){PaintOption(Q,Each.Box,bOld?RedrawnOld[Each.Hit.Index]:Option,bOpen,false);});
                        continue;
                    }
                }
                PaintRaised(P,Each.Box,Each.Hit,bOpen?LiftBy:3.f,true,[&](FPainter& Q){PaintOption(Q,Each.Box,Option,bOpen,bHot);});
                if(RedrawnAt>=0.&&Batch->Offer==RedrawnOffer&&Option.Radar.Kind==ERadar::Completes)
                {
                    const double Opened=Now-RedrawnAt-Each.Hit.Index*RedrawStagger-RedrawTime;
                    if(Opened>=0.&&Opened<RedrawSweep)
                    {
                        const LDUIPaint::FContext Fx=FxOver(P);
                        LDFx::Sheen(Fx,Fx.Layer,Each.Box,Opened,RecipeGold.CopyWithNewOpacity(.85f),RedrawSweep,true);
                    }
                }
            }
        }
        P.Opacity=Saved;
    }
}

void ULDWorkshop::PaintOption(FPainter& P,const FBox2D& Box,const FOption& Option,bool bOpen,bool bHot) const
{
    const float U=Layout.U,F=Layout.F;
    if(bOpen)
    {
        // An open batch: the left rule; the picture on its stat's colour, the name over its place and stat point; the card's
        // one sentence in bold, its elements and effects in their inks; what raises it and what it costs; the foot
        // with how it meets the build.
        Glass::Panel(P,Box,U,bHot?1.f:0.f,8.f);
        const FString OptionStat=LDHUD::CardStatId(Latest.Content,Option.Id);
        const FLinearColor StatInk=LDRingPaint::StatInk(FName(*OptionStat),Glass::Ice);
        {
            const float Top=float(Box.Min.Y)+1.f*U,Foot=float(Box.Min.Y)+OptionPicture*U;
            P.FillShaded(RectOf(FBox2D(FVector2D(Box.Min.X+1.f*U,Top),FVector2D(Box.Max.X-1.f*U,Foot))),[&](FVector2D At)
            {return StatInk.CopyWithNewOpacity(FMath::Lerp(.04f,bHot?.42f:.3f,FMath::Clamp((float(At.Y)-Top)/FMath::Max(1.f,Foot-Top),0.f,1.f)));});
        }
        P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Min.Y+8.f*U),FVector2D(Box.Min.X+4.f*U,Box.Max.Y-8.f*U))),StatInk);
        const float X0=float(Box.Min.X)+OptionInsetLeft*U,X1=float(Box.Max.X)-OptionInsetRight*U,Y0=float(Box.Min.Y);
        PaintTile(P,OptionTile(Box,true,U),Option.IconId,Option.Name,Option.Form,Option.Id,ETile::Plain);
        const float NameX=X0,Least=FMath::Max(12.f,SmallestPx*U/F);
        // The header is a fixed height, so larger text grows its two rows only as far as they stay apart.
        const FSlateFontInfo NameFont=FitFace(Option.Name,EFace::Heavy,FMath::Min(18.f,19.f*U/F),FMath::Min(Least,15.f*U/F),F,X1-NameX);
        P.Text(OneLine(Option.Name,NameFont,X1-NameX),FVector2D(NameX,Y0+(OptionPicture+12.f)*U),NameFont,Glass::Ice,FVector2D(0.,.5));
        const FSlateFontInfo PlaceFont=Face(EFace::Bold,SmallestPx*U/F,F);
        P.Text(OneLine(Option.Tags.PlaceBadge,PlaceFont,X1-NameX),FVector2D(NameX,Y0+(OptionPicture+32.f)*U),PlaceFont,StatInk,FVector2D(0.,.5));
        const FSlateFontInfo TextFont=Face(EFace::Bold,OptionTextPx,F);
        PaintCardSentence(P,Option.Text,FVector2D(X0,Y0+OptionHead*U),TextFont,X1-X0,OptionLines,OptionLineH*F,U);
        const float FootY=float(Box.Max.Y)-OptionFootH*U;
        const int32 Lines=WrapRuns(LDHUD::CardRuns(Option.Text),TextFont,X1-X0,OptionLines,U).Num();
        PaintTags(P,Option.Tags,X0,X1,FootY-2.f*U,Lines<OptionLines?2:1,U,F);
        P.Stroke({FVector2D(X0,FootY),FVector2D(X1,FootY)},1.f*U,Glass::Ice.CopyWithNewOpacity(.22f));
        if(const FString Foot=RadarLine(Option.Radar,X1-X0);!Foot.IsEmpty())
        {
            const FSlateFontInfo FootFont=FitFace(Foot,EFace::Bold,SmallestPx,Least,F,X1-X0);
            P.Text(Foot,FVector2D(X0,FootY+17.f*U),FootFont,RadarInk(Option.Radar.Kind),FVector2D(0.,.5));
        }
        PaintJoinMark(P,Box,BoxAt(FVector2D(Box.Max.X-40.f*U,Box.Min.Y+6.f*U),FVector2D(34.f,34.f)*U),8.f,Option.Joins);
        if(IsMarked(Option.Id)){Glass::Rim(P,Box,U,2.f,RecipeGold,8.f);}
    }
    else
    {
        // A folded batch: a small tile and the name.
        if(bHot){Glass::Rim(P,Box,U,1.5f,Glass::Ice.CopyWithNewOpacity(.9f),6.f);}
        PaintTile(P,OptionTile(Box,false,U),Option.IconId,Option.Name,Option.Form,Option.Id,bHot?ETile::Hot:ETile::Plain);
        PaintJoinMark(P,Box,BoxAt(FVector2D(Box.Min.X+24.f*U,Box.Max.Y-18.f*U),FVector2D(16.f,16.f)*U),6.f,Option.Joins);
        if(IsMarked(Option.Id)){Glass::Rim(P,Box,U,2.f,RecipeGold,6.f);}
        const float NameW=float(Box.Max.X)-4.f*U-(float(Box.Min.X)+44.f*U);
        const FSlateFontInfo NameFont=FitFace(Option.Name,EFace::Bold,15.f,12.f,F,NameW);
        P.Text(OneLine(Option.Name,NameFont,NameW),FVector2D(Box.Min.X+44.f*U,Box.GetCenter().Y),NameFont,Glass::Ice,FVector2D(0.,.5));
    }
}

void ULDWorkshop::PaintPageBar(FPainter& P) const
{
    // The page bar of the shown tab: where this page stands, and the steps.
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    if(L.PageBar.bIsValid)
    {
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Kind!=EHit::Page){continue;}
            const bool bOff=Each.Hit.Index<0?PageShown()<=0:PageShown()>=PageCount()-1;
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Focus()==Each.Hit,bOff);
            P.Text(Each.Hit.Index<0?TEXT("‹"):TEXT("›"),Each.Box.GetCenter(),Face(EFace::Heavy,20.f,F),Ink,FVector2D(.5,.5));
        }
        P.Text(FString::Printf(TEXT("%d / %d"),PageShown()+1,PageCount()),FVector2D(L.PageBar.Max.X-60.f*U,L.PageBar.GetCenter().Y),Face(EFace::Figure,18.f,F),Glass::Mist,FVector2D(.5,.5));
    }
}

void ULDWorkshop::PaintLibrary(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const double Now=UiNow();
    for(const FLayout::FGroupHead& Head:L.Groups){PaintGroupHead(P,Head.Box,Head.Group,Head.Count,U,F);}
    // The cells first, then the marks over them.
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Hand||!Ring.Hand.IsValidIndex(Each.Hit.Index)){continue;}
        const FCard& Card=Ring.Hand[Each.Hit.Index];
        const bool bHeld=Card.Key==Selected;
        const bool bHot=Shown0==Each.Hit;
        const double* Born=BornAt.Find(Card.Key);
        const float Ease=Born?EaseSince(Now,*Born,BornTime):1.f;
        const float Saved=P.Opacity;
        P.Opacity*=Ease*(bDragging&&bHeld?.45f:1.f);
        const FBox2D Box=Grow(Each.Box,-4.f*U*(1.f-Ease));
        PaintRaised(P,Box,Each.Hit,LiftBy,true,[&](FPainter& Q)
        {
            Glass::Panel(Q,Box,U,bHeld?1.f:bHot?.55f:0.f,7.f);
            if(IsMarked(Card.Definition)){Glass::Rim(Q,Box,U,2.f,RecipeGold,7.f);}
            if(Born){if(const float Pulse=PulseSince(Now,*Born,PulseTime);Pulse>0.f){Glass::Rim(Q,Box,U,1.5f,Glass::Ember.CopyWithNewOpacity(Pulse),7.f);}}
            const bool bNamed=float(Box.GetSize().Y)>=80.f*U;
            const FBox2D Tile=LibraryTile(Box,U);
            PaintTile(Q,Tile,Card.IconId,Card.Name,Card.Form,Card.Definition,bDragging&&bHeld?ETile::Dim:ETile::Plain);
            if(Card.Copies>1){Q.Text(FString::Printf(TEXT("×%d"),Card.Copies),FVector2D(Box.Max.X-4.f*U,Tile.Max.Y),Face(EFace::Figure,15.f,F),Glass::Mist,FVector2D(1.,1.));}
            const float BadgeSide=(bNamed?24.f:16.f)*U;
            PaintJoinMark(Q,Box,BoxAt(FVector2D(Box.Max.X-BadgeSide-4.f*U,Box.Min.Y+(Card.bFresh&&!bNamed?14.f:4.f)*U),FVector2D(BadgeSide,BadgeSide)),7.f,Card.Joins);
            if(bNamed)
            {
                const FSlateFontInfo NameFont=Face(EFace::Bold,15.f,F);
                const FString Name=OneLine(Card.Name,NameFont,float(Box.GetSize().X)-(Card.bFresh?22.f:12.f)*U);
                const FVector2D NameAt(Box.GetCenter().X+(Card.bFresh?5.f*U:0.f),Box.Max.Y-13.f*U);
                const float NameW=float(Q.Text(Name,NameAt,NameFont,Glass::Ice,FVector2D(.5,.5)).X);
                if(Card.bFresh){Q.Fill(LDRingPaint::Arc(FVector2D(NameAt.X-NameW*.5f-7.f*U,NameAt.Y),3.f*U,0.f,345.f,23),Glass::Ember);}
            }
            else if(Card.bFresh){Q.Fill(LDRingPaint::Arc(FVector2D(Box.Max.X-7.f*U,Box.Min.Y+7.f*U),3.f*U,0.f,345.f,23),Glass::Ember);}
        });
        P.Opacity=Saved;
    }
    // A mark rides on its lifted card.
    const auto CellOf=[&L](const FHit& Hit){return Hit.Kind==EHit::Hand?L.Boxes.FindByPredicate([&Hit](const FBoxHit& Each){return Each.Hit==Hit;}):nullptr;};
    const FBoxHit* Raised=CellOf(Lifted.Hit);
    const FBoxHit* Settling=CellOf(Lowered.Hit);
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Mark&&Ring.Hand.IsValidIndex(Each.Hit.Index))
        {
            const FCard& Card=Ring.Hand[Each.Hit.Index];
            const FHit Own{EHit::Hand,INDEX_NONE,Each.Hit.Index};
            const FBoxHit* Cell=Raised&&Raised->Hit==Own?Raised:Settling&&Settling->Hit==Own?Settling:nullptr;
            const auto Mark=[&](FPainter& Q)
            {
                int32 Count=0;for(const FName Key:Card.Keys){Count+=Marked.Contains(Key)?1:0;}
                // A face of copies shows how many are marked; a single card a check. Unmarked, the box stays faint until its card
                // is pointed at (or something is marked).
                if(Count>0)
                {
                    TArray<FVector2D> Box=RoundRect(Each.Box,4.f*U);Box.Pop();
                    Q.Fill(Box,Glass::Ember);
                    if(Card.Keys.Num()>1){Q.Text(FString::FromInt(Count),Each.Box.GetCenter(),Face(EFace::Figure,16.f,F),LDBroadcast::Ink,FVector2D(.5,.5));}
                    else{PaintCheck(Q,Each.Box.Min+FVector2D(3.f,3.f)*U,float(Each.Box.GetSize().X)-6.f*U,true,LDBroadcast::Ink);}
                }
                else
                {
                    const bool bNear=Shown0==Each.Hit||Shown0==Own||!Marked.IsEmpty();
                    Glass::Rim(Q,Each.Box,U,1.f,Glass::Ice.CopyWithNewOpacity(Shown0==Each.Hit?.9f:bNear?.45f:.16f),4.f);
                }
            };
            if(Cell){PaintMoved(P,Cell->Box.GetCenter(),RaisedBy(Cell->Box,Own,LiftBy,true),Mark);}
            else{Mark(P);}
        }
        else if(Each.Hit.Kind==EHit::Sell||Each.Hit.Kind==EHit::Trade)
        {
            const bool bSell=Each.Hit.Kind==EHit::Sell;
            const bool bReady=bSell?!Marked.IsEmpty():Marked.Num()==LDProgression::CardTradeCount;
            const FString Label=bSell?(Latest.Content?FString::Printf(TEXT("卖出 +◆%lld"),int64(Latest.Content->Parameters.Cards.SellPoints)*Marked.Num())
                    :FString(TEXT("卖出")))
                :FString::Printf(TEXT("三换一 %d/%d"),Marked.Num(),LDProgression::CardTradeCount);
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,!bReady,Glass::Ember,bReady);
            P.Text(Label,Each.Box.GetCenter(),Face(EFace::Bold,15.f,F),Ink,FVector2D(.5,.5));
        }
    }
}

void ULDWorkshop::PaintStatCell(FPainter& P,const FBox2D& Cell,int32 Stat,int32 CardStat) const
{
    if(!Ring.Stats.IsValidIndex(Stat)){return;}
    const float U=Layout.U,F=Layout.F;
    const FStat& Each=Ring.Stats[Stat];
    const bool bHot=Focus()==FHit{EHit::Stat,INDEX_NONE,Stat};
    // Compact: the glyph, the name and the points; the pointed cell's rim turns white. Points waiting draw an ember line
    // under every cell (allocation itself lives on the C menu; a click here still adds one).
    if(bHot){Glass::Rim(P,Cell,U,1.5f,Glass::Ice.CopyWithNewOpacity(.9f),6.f);}
    if(Ring.Unspent>0){P.Stroke({FVector2D(Cell.Min.X+8.f*U,Cell.Max.Y-1.f*U),FVector2D(Cell.Max.X-8.f*U,Cell.Max.Y-1.f*U)},1.5f*U,Glass::Ember.CopyWithNewOpacity(.55f));}
    if(RingConfirmAt.IsValidIndex(Stat)&&RingConfirmAt[Stat]>=0.)
    {
        const float T=float((UiNow()-RingConfirmAt[Stat])/RingConfirmTime);
        if(T>=0.f&&T<1.f){Glass::Rim(P,Grow(Cell,3.f*U*T),U,1.5f,Glass::Ember.CopyWithNewOpacity(1.f-T),6.f+3.f*T);}
    }
    const float Y=float(Cell.GetCenter().Y);
    LDRingPaint::StatGlyph(P,Each.Id,Stat,FVector2D(Cell.Min.X+16.f*U,Y),18.f*U,bHot?Glass::Ice:Glass::Mist);
    P.Text(OneLine(Each.Name,Face(EFace::Regular,15.f,F),float(Cell.GetSize().X)-70.f*U),FVector2D(Cell.Min.X+31.f*U,Y+1.f*U),Face(EFace::Regular,15.f,F),Glass::Mist,FVector2D(0.,.5));
    const float PointsW=float(P.Text(FString::FromInt(Each.Points),FVector2D(Cell.Max.X-8.f*U,Y),Face(EFace::Figure,22.f,F),Each.Tier>0?LDBroadcast::Gold:Glass::Ice,FVector2D(1.,.5)).X);
    // The pointed card's own point of this stat.
    if(CardStat==Stat)
    {
        Glass::Rim(P,Cell,U,1.5f,Glass::Ice.CopyWithNewOpacity(.75f),6.f);
        P.Text(TEXT("+1"),FVector2D(Cell.Max.X-11.f*U-PointsW,Y),Face(EFace::Figure,18.f,F),Glass::Ember,FVector2D(1.,.5));
    }
}

void ULDWorkshop::PaintStats(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const int32 CardStat=CardStatShown();
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::Stat&&Each.bBoard){PaintStatCell(P,Each.Box,Each.Hit.Index,CardStat);}
        else if(Each.Hit.Kind==EHit::Respec)
        {
            // Refunds do not depend on having a stocked shelf (R0).
            const bool bOff=!ModelKey.bCanShop;
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Focus()==Each.Hit,bOff);
            PaintIcon(P,EIcon::Reset,Each.Box.GetCenter()-FVector2D(10.f,10.f)*U,20.f*U,Ink);
            const float Pulse=PulseSince(UiNow(),UnspentAt,PulseTime);
            P.Text(FString::Printf(TEXT("◆%lld"),RolledUnspent()),FVector2D(Each.Box.Min.X-12.f*U,Each.Box.GetCenter().Y),Face(EFace::Figure,26.f*(1.f+.18f*Pulse),F),
                Ring.Unspent>0||Pulse>0.f?Glass::Ember:Glass::Dim,FVector2D(1.,.5));
        }
    }
}

void ULDWorkshop::PaintShop(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const double Now=UiNow();
    // The first line: the points to spend, and why the shelf is grey.
    {
        const float Y=L.BodyTop+ActionLine*.5f*U;
        float X=float(L.Right.Min.X);
        X+=float(P.Text(FString::Printf(TEXT("◆%lld"),RolledUnspent()),FVector2D(X,Y),Face(EFace::Figure,24.f,F),Ring.Unspent>0?Glass::Ember:Glass::Dim,FVector2D(0.,.5)).X)+8.f*U;
        X+=8.f*U;
        if(!Ring.bShop){P.Text(TEXT("第一段野外结束后上货"),FVector2D(X,Y+1.f*U),Face(EFace::Bold,15.f,F),Glass::Dim,FVector2D(0.,.5));}
        else if(!Ring.bShopOpen){P.Text(TEXT("休整与终局开放"),FVector2D(X,Y+1.f*U),Face(EFace::Bold,15.f,F),Glass::Dim,FVector2D(0.,.5));}
    }
    const float Saved=P.Opacity;
    if(!Ring.bShopOpen){P.Opacity*=.4f;}
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::ShopRefresh)
        {
            // Greyed when the points do not cover it (its hover says why).
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,!Ring.bShopOpen||Ring.Unspent<Ring.RefreshPrice);
            PaintIcon(P,EIcon::Reroll,FVector2D(Each.Box.Min.X+10.f*U,Each.Box.GetCenter().Y-9.f*U),18.f*U,Ink);
            P.Text(FString::Printf(TEXT("◆%d"),Ring.RefreshPrice),FVector2D(Each.Box.Min.X+32.f*U+PriceShake(ShakeRefresh),Each.Box.GetCenter().Y),Face(EFace::Figure,18.f,F),Ink,FVector2D(0.,.5));
            continue;
        }
        if(Each.Hit.Kind!=EHit::Shop||!Ring.Shop.IsValidIndex(Each.Hit.Index)){continue;}
        const FShopItem& Item=Ring.Shop[Each.Hit.Index];
        const bool bHot=Shown0==Each.Hit;
        // After a refresh the shelf turns over item by item: the old item folds shut, the new one opens.
        const float Flip=ShelfAt<0.?1.f:float((Now-ShelfAt-Each.Hit.Index*FlipStagger)/FlipTime);
        if(Flip<1.f)
        {
            const bool bOld=Flip<.5f&&OldShelf.IsValidIndex(Each.Hit.Index);
            const float Open=FMath::Max(.02f,FMath::Abs(1.f-2.f*FMath::Max(0.f,Flip)));
            PaintMoved(P,Each.Box.GetCenter(),FWidgetTransform(FVector2D::ZeroVector,FVector2D(Open,1.),FVector2D::ZeroVector,0.f),
                [&](FPainter& Q){PaintShopItem(Q,Each.Box,bOld?OldShelf[Each.Hit.Index]:Item,false);});
            continue;
        }
        PaintRaised(P,Each.Box,Each.Hit,3.f,true,[&](FPainter& Q){PaintShopItem(Q,Each.Box,Item,bHot);});
    }
    P.Opacity=Saved;
}

void ULDWorkshop::PaintShopItem(FPainter& P,const FBox2D& Box,const FShopItem& Item,bool bHot) const
{
    const float U=Layout.U,F=Layout.F;
    const double Now=UiNow();
    const double* Stamp=Item.bSold?SoldAt.Find(Item.Slot):nullptr;
    const float ItemSaved=P.Opacity;
    // Sold greys most; one the points do not cover greys too, its price in red (FB-06).
    if(Item.bSold){P.Opacity*=Stamp?FMath::Lerp(1.f,.35f,EaseSince(Now,*Stamp+StampTime,.35)):.35f;}
    else if(!Item.bAffordable){P.Opacity*=.55f;}
    Glass::Panel(P,Box,U,bHot?1.f:0.f,7.f);
    if(!Item.bSold&&IsMarked(Item.Id)){Glass::Rim(P,Box,U,2.f,RecipeGold,7.f);}
    const FBox2D Tile=ShelfTile(Box,U);
    if(Item.Slot==FLDBuildCommand::ShopSkillPointSlot)
    {
        Glass::Rim(P,Tile,U,1.f,Glass::Ice.CopyWithNewOpacity(.45f),5.f);
        P.Text(TEXT("三选"),Tile.GetCenter()-FVector2D(0.,8.f*U),Face(EFace::Heavy,15.f,F),Glass::Ice,FVector2D(.5,.5));
        P.Text(TEXT("一"),Tile.GetCenter()+FVector2D(0.,9.f*U),Face(EFace::Heavy,15.f,F),Glass::Ice,FVector2D(.5,.5));
    }
    else{PaintTile(P,Tile,Item.IconId,Item.Name,LDHUD::CardFace(Item.Id,Latest.Content,Latest.Stats).Form,Item.Id,ETile::Plain);}
    PaintJoinMark(P,Box,BoxAt(Tile.Max-FVector2D(14.f,14.f)*U,FVector2D(20.f,20.f)*U),7.f,Item.Joins);
    const float TX=Box.Min.X+62.f*U;
    const FString Price=Item.bSold?FString(TEXT("已买")):FString::Printf(TEXT("◆%d"),Item.Price);
    const FSlateFontInfo PriceFont=Face(EFace::Bold,17.f,F);
    const float TW=float(Box.Max.X)-TX-WidthOf(Price,PriceFont)-24.f*U;
    const float NameW=float(P.Text(OneLine(Item.Name,Face(EFace::Bold,17.f,F),TW),FVector2D(TX,Box.Min.Y+7.f*U),Face(EFace::Bold,17.f,F),Glass::Ice).X);
    // After the name: its place and stat point, what it costs, what raises it; then the recipe it nears, as the room allows.
    {
        float X=float(TX)+NameW+10.f*U;
        const float Right=float(TX)+TW,TagY=float(Box.Min.Y)+9.f*U;
        const auto Put=[&](const FString& Tag,const FLinearColor& Ink)
        {
            if(Tag.IsEmpty()||X+TagWidth(Tag,U,F)>Right){return false;}
            PaintTag(P,Tag,X,TagY,Ink,U,F);
            X+=TagWidth(Tag,U,F)+4.f*U;
            return true;
        };
        Put(Item.Tags.PlaceBadge,LDRingPaint::StatInk(FName(*LDHUD::CardStatId(Latest.Content,Item.Id)),Glass::Ice));
        for(const FString& Tag:Item.Tags.CostTags){Put(Tag,CostTagInk);}
        for(const FString& Tag:Item.Tags.ScaleTags){Put(Tag,ScaleTagInk);}
        if(Item.Radar.Kind==ERadar::Completes||Item.Radar.Kind==ERadar::OneAway)
        {
            for(const FString& Line:Item.Radar.Lines){if(Put(Line,RadarInk(Item.Radar.Kind))){break;}}
        }
    }
    P.Text(OneLine(Item.Note,Face(EFace::Regular,15.f,F),TW),FVector2D(TX,Box.Min.Y+32.f*U),Face(EFace::Regular,15.f,F),Glass::Mist);
    const FVector2D PriceAt(Box.Max.X-14.f*U+PriceShake(Item.Slot),Box.GetCenter().Y);
    const FLinearColor PriceInk=Item.bSold?Glass::Dim:!Item.bAffordable?LDBroadcast::LiveRed:Glass::Ice;
    if(Stamp&&Now-*Stamp<StampTime+LandTime)
    {
        // 已买 comes down like a stamp and rings where it lands.
        const double Age=Now-*Stamp;
        const float Down=LDTween::Progress(Age,StampTime,LDTween::ECurve::EaseIn);
        const FVector2D Size(LDRingPaint::Measure(Price,PriceFont));
        const FBox2D Mark(PriceAt-FVector2D(Size.X,Size.Y*.5),PriceAt+FVector2D(0.,Size.Y*.5));
        PaintMoved(P,Mark.GetCenter(),ScaledBy(FMath::Lerp(1.6f,1.f,Down),-14.f*(1.f-Down)),[&](FPainter& Q)
        {Q.Text(Price,PriceAt,PriceFont,LDRingPaint::Mix(Glass::Ice,PriceInk,EaseSince(Now,*Stamp+StampTime,.35)),FVector2D(1.,.5));});
        const LDUIPaint::FContext Fx=FxOver(P);
        LDFx::Burst(Fx,Fx.Layer,Grow(Mark,5.f*U),Glass::Ice,Age-StampTime,1.5f,LandTime,2.5f*U);
    }
    else{P.Text(Price,PriceAt,PriceFont,PriceInk,FVector2D(1.,.5));}
    P.Opacity=ItemSaved;
}

void ULDWorkshop::PaintSheet(FPainter& P) const
{
    // PV-03 属性 (the approved mock A): the switch, the temporary strip, each row's name in its ink, the source bar, the value
    // (cyan while a temporary term changes it, with its permanent value beside) and its dim line, the legend at the foot.
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    const FHit Shown0=Focus();
    const double Now=UiNow();
    const LDHUD::FStatSheet& Model=Sheet();
    const float RX=float(L.Right.Min.X),RW=float(L.Right.GetSize().X);
    const FSlateFontInfo Small=Face(EFace::Regular,15.f,F);
    if(!Model.bValid)
    {
        // Until then the rows stand as blocks of their own shape: name, bar and figure.
        bSheetWaited=true;
        const LDUIPaint::FContext Fx=FxOver(P);
        for(int32 Row=0;Row<8;++Row)
        {
            const float Mid=L.BodyTop+(ActionLine+4.f+SheetHead+SheetRow*(Row+.5f))*U;
            for(const FVector3f& Part:{FVector3f(12.f,80.f,16.f),FVector3f(140.f,220.f,12.f),FVector3f(378.f,96.f,22.f)})
            {LDFx::Waiting(Fx,Fx.Layer,BoxAt(FVector2D(RX+Part.X*U,Mid-Part.Z*.5f*U),FVector2D(Part.Y,Part.Z)*U),Now);}
        }
        return;
    }
    if(bSheetWaited){bSheetWaited=false;SheetAt=Now;}
    const float Saved=P.Opacity;
    P.Opacity*=EaseSince(Now,SheetAt,.2);
    const LDHUD::FStatSheet* Preview=PreviewSheet();
    if(SheetRolls.Num()!=Model.Rows.Num()){SheetRolls.Reset();SheetRolls.SetNum(Model.Rows.Num());}
    if(!Model.Temporary.IsEmpty())
    {
        const float Top=L.BodyTop+(ActionLine+4.f)*U;
        const FBox2D Strip(FVector2D(RX,Top),FVector2D(RX+RW,Top+SheetStrip*U));
        P.Fill(RectOf(Strip),SheetCyan.CopyWithNewOpacity(.08f));
        P.Fill(RectOf(FBox2D(Strip.Min,FVector2D(Strip.Min.X+3.f*U,Strip.Max.Y))),SheetCyan);
        float X=float(Strip.Min.X)+12.f*U;
        const float MidY=float(Strip.GetCenter().Y);
        X+=float(P.Text(TEXT("临时中"),FVector2D(X,MidY),Face(EFace::Heavy,15.f,F),SheetCyan,FVector2D(0.,.5)).X)+12.f*U;
        TArray<FString> Parts;
        for(const LDHUD::FTemporaryView& Each:Model.Temporary)
        {Parts.Add(FString::Printf(TEXT("%s %s · %lld 秒"),*Each.Name,*Each.Effect,FMath::Max<int64>(1,(Each.LeftMs+999)/1000)));}
        P.Text(OneLine(FString::Join(Parts,TEXT("  |  ")),Small,float(Strip.Max.X)-X-8.f*U),FVector2D(X,MidY),Small,Glass::Ice,FVector2D(0.,.5));
    }
    static const TCHAR* const Groups[]={TEXT("生存"),TEXT("输出"),TEXT("机动与冷却")};
    const FSlateFontInfo NameFont=Face(EFace::Heavy,18.f,F),FigureFont=Face(EFace::Figure,26.f,F);
    float Bottom=float(L.BodyTop);
    // One glass plate under the rows and the legend, like the other tabs' cards: the rows never sit on bare world.
    {
        float PlateTop=-1.f,PlateBottom=-1.f;
        for(const FBoxHit& Each:L.Boxes)
        {
            if(Each.Hit.Kind!=EHit::Sheet){continue;}
            PlateTop=PlateTop<0.f?float(Each.Box.Min.Y):FMath::Min(PlateTop,float(Each.Box.Min.Y));
            PlateBottom=FMath::Max(PlateBottom,float(Each.Box.Max.Y));
        }
        if(PlateTop>=0.f)
        {
            Glass::Panel(P,FBox2D(FVector2D(RX-8.f*U,PlateTop-SheetHead*U-6.f*U),FVector2D(RX+RW+8.f*U,PlateBottom+(SheetLegend+(L.Shape.bIsValid?SheetShape:0.f)+4.f)*U)),U,0.f,8.f);
        }
    }
    for(const FBoxHit& Each:L.Boxes)
    {
        if(Each.Hit.Kind==EHit::SheetMode)
        {
            const bool bOn=(Each.Hit.Index==1)==bPermanentOnly;
            const FLinearColor Ink=Glass::Pill(P,Each.Box,U,Shown0==Each.Hit,false,Glass::Ice,bOn);
            P.Text(Each.Hit.Index==0?TEXT("现在"):TEXT("只看永久"),Each.Box.GetCenter(),Face(EFace::Bold,15.f,F),Ink,FVector2D(.5,.5));
            continue;
        }
        if(Each.Hit.Kind!=EHit::Sheet||!Model.Rows.IsValidIndex(Each.Hit.Index)){continue;}
        const LDHUD::FStatSheetRow& Row=Model.Rows[Each.Hit.Index];
        const FBox2D& Box=Each.Box;
        Bottom=FMath::Max(Bottom,float(Box.Max.Y));
        const float MidY=float(Box.GetCenter().Y);
        const FLinearColor Ink=CardInk(Row.Ink);
        if(Each.Hit.Index==0||Model.Rows[Each.Hit.Index-1].Group!=Row.Group)
        {
            P.Text(Groups[FMath::Min<int32>(Row.Group,2)],FVector2D(RX+4.f*U,float(Box.Min.Y)-SheetHead*.5f*U),Face(EFace::Regular,14.f,F),Glass::Mist,FVector2D(0.,.5));
        }
        if(Shown0==Each.Hit)
        {
            P.Fill(RectOf(Box),Ink.CopyWithNewOpacity(.08f));
            Frame(P,Box,1.5f*U,Ink.CopyWithNewOpacity(.9f));
        }
        P.Text(OneLine(Row.Name,NameFont,120.f*U),FVector2D(RX+12.f*U,MidY),NameFont,Ink,FVector2D(0.,.5));
        // The bar: the sources in order, the temporary share striped (shown only while 现在 and only when it adds).
        const bool bNow=!bPermanentOnly&&Row.bTemporary;
        const FBox2D Bar(FVector2D(RX+140.f*U,MidY-6.f*U),FVector2D(RX+360.f*U,MidY+6.f*U));
        P.Fill(RectOf(Bar),LDInk::BarWell);
        const auto Drawn=[bNow](int32 Index,double Value){return Value>0.&&(Index!=int32(LDHUD::EStatSource::Temporary)||bNow);};
        double Total=0.;
        for(int32 Index=0;Index<int32(LDHUD::EStatSource::Count);++Index){if(Drawn(Index,Row.Segments[Index])){Total+=Row.Segments[Index];}}
        float X=float(Bar.Min.X);
        for(int32 Index=0;Total>0.&&Index<int32(LDHUD::EStatSource::Count);++Index)
        {
            if(!Drawn(Index,Row.Segments[Index])){continue;}
            const float W=float(Bar.GetSize().X*Row.Segments[Index]/Total);
            const FBox2D Part(FVector2D(X,Bar.Min.Y),FVector2D(X+W,Bar.Max.Y));
            P.Fill(RectOf(Part),SheetInk(LDHUD::EStatSource(Index)));
            if(Index==int32(LDHUD::EStatSource::Temporary)){Stripes(P,Part,8.f*U,2.5f*U,LDInk::SourceNowStripe);}
            if(X>float(Bar.Min.X)){P.Fill(RectOf(FBox2D(FVector2D(X,Bar.Min.Y),FVector2D(X+2.f*U,Bar.Max.Y))),Glass::Deep);}
            X+=W;
        }
        const float VX=RX+378.f*U;
        // A previewed point: the rows it changes roll to the previewed figure with the difference beside it.
        const LDHUD::FStatSheetRow* Next=Preview&&Preview->Rows.IsValidIndex(Each.Hit.Index)?&Preview->Rows[Each.Hit.Index]:nullptr;
        if(Next&&(Next->Attribute!=Row.Attribute||Next->Extra!=Row.Extra)){Next=nullptr;}
        const FString Change=Next?LDWorkshop::FigureDelta(bNow?Row.CurrentText:Row.PermanentText,bNow?Next->CurrentText:Next->PermanentText):FString();
        const bool bChange=!Change.IsEmpty();
        const LDHUD::FStatSheetRow& Told=bChange?*Next:Row;
        if(bChange){P.Fill(RectOf(Box),Glass::Ember.CopyWithNewOpacity(.10f));}
        const FString Figure=SheetRolls[Each.Hit.Index].Shown(bNow?Told.CurrentText:Told.PermanentText,Now);
        float FigureW=float(P.Text(Figure,FVector2D(VX,MidY),FigureFont,bChange?Glass::Ember:bNow?SheetCyan:Glass::Ice,FVector2D(0.,.5)).X);
        if(bChange){FigureW+=6.f*U+float(P.Text(Change,FVector2D(VX+FigureW+6.f*U,MidY),Face(EFace::Figure,20.f,F),Glass::Ember,FVector2D(0.,.5)).X);}
        TArray<FString> Parts;
        if(bNow){Parts.Add(TEXT("永久 ")+Told.PermanentText);}
        if(!Row.Unit.IsEmpty()){Parts.Add(Row.Unit);}
        if(const FString& Sub=bNow?Told.CurrentSub:Told.PermanentSub;!Sub.IsEmpty()){Parts.Add(Sub);}
        const float SubX=VX+FigureW+10.f*U;
        P.Text(OneLine(FString::Join(Parts,TEXT(" · ")),Small,FMath::Max(20.f*U,RX+RW-SubX-4.f*U)),FVector2D(SubX,MidY+2.f*U),Small,
            bNow?SheetCyan.CopyWithNewOpacity(.85f):Glass::Mist,FVector2D(0.,.5));
    }
    // The legend: the five sources.
    {
        const float Y=Bottom+SheetLegend*.5f*U;
        float X=RX;
        const LDHUD::EStatSource Legend[]={LDHUD::EStatSource::Base,LDHUD::EStatSource::Level,LDHUD::EStatSource::Points,LDHUD::EStatSource::Cards,
            LDHUD::EStatSource::Temporary};
        const TCHAR* const Names[]={TEXT("基础"),TEXT("等级"),TEXT("加点"),TEXT("牌"),TEXT("临时")};
        for(int32 Index=0;Index<UE_ARRAY_COUNT(Legend);++Index)
        {
            const FBox2D Swatch=BoxAt(FVector2D(X,Y-6.f*U),FVector2D(12.f,12.f)*U);
            P.Fill(RectOf(Swatch),SheetInk(Legend[Index]));
            if(Legend[Index]==LDHUD::EStatSource::Temporary){Stripes(P,Swatch,5.f*U,1.5f*U,LDInk::SourceNowStripe);}
            X+=18.f*U+float(P.Text(Names[Index],FVector2D(X+18.f*U,Y),Small,Glass::Mist,FVector2D(0.,.5)).X)+16.f*U;
        }
    }
    PaintStatShape(P,Preview);
    P.Opacity=Saved;
}

void ULDWorkshop::PaintStatShape(FPainter& P,const LDHUD::FStatSheet* Preview) const
{
    // The five attributes as one shape: how far each corner reaches is its points (the cards' included) against the highest.
    // A previewed point stretches an ember outline from the shape that stands.
    constexpr int32 Count=UE_ARRAY_COUNT(ShapeNow);
    if(!Layout.Shape.bIsValid||Ring.Stats.Num()!=Count){return;}
    const float U=Layout.U,F=Layout.F;
    const double Now=UiNow();
    int32 Have[Count],Next[Count],Most=FMath::Max(3,Ring.TierPoints[0]);
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        Have[Stat]=Ring.Stats[Stat].Points+Ring.Stats[Stat].CardPoints;
        Next[Stat]=Have[Stat]+(Preview&&PreviewSheetStat==Stat?PreviewSheetStep:0);
        Most=FMath::Max3(Most,Have[Stat],Next[Stat]);
    }
    const float Words=20.f*U,Radius=(float(Layout.Shape.GetSize().Y)-2.f*Words-6.f*U)/1.81f;
    const FVector2D Centre(Layout.Shape.GetCenter().X,Layout.Shape.Min.Y+Words+Radius);
    const auto Corner=[&Centre](int32 Stat,float Reach)
    {
        const double Angle=UE_DOUBLE_TWO_PI*Stat/Count;
        return Centre+FVector2D(FMath::Sin(Angle),-FMath::Cos(Angle))*double(Reach);
    };
    const auto Ring5=[&Corner](float Reach){TArray<FVector2D> Points;for(int32 Stat=0;Stat<Count;++Stat){Points.Add(Corner(Stat,Reach));}return Points;};
    P.Fill(Ring5(Radius),LDInk::Light(.04f));
    for(const float Part:{1.f,.66f,.33f}){P.Stroke(Ring5(Radius*Part),1.f*U,Glass::Ice.CopyWithNewOpacity(Part>=1.f?.30f:.12f),true);}
    TArray<FVector2D> Stands,Reaches;
    bool bStretched=false;
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        P.Stroke({Centre,Corner(Stat,Radius)},1.f*U,Glass::Ice.CopyWithNewOpacity(.12f));
        // A small heart remains with no points at all, so the shape never vanishes.
        const auto Reach=[Most,Radius](int32 Points){return Radius*(.08f+.92f*float(Points)/float(Most));};
        const float A=ShapeNow[Stat].To(Reach(Have[Stat]),Now,.32),B=ShapeNext[Stat].To(Reach(Next[Stat]),Now,.32);
        Stands.Add(Corner(Stat,A));Reaches.Add(Corner(Stat,B));
        bStretched|=FMath::Abs(B-A)>.5f*U;
    }
    // Triangles from the middle: the shape itself need not be convex.
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const int32 After=(Stat+1)%Count;
        if(bStretched){P.Fill({Centre,Reaches[Stat],Reaches[After]},Glass::Ember.CopyWithNewOpacity(.22f));}
        P.Fill({Centre,Stands[Stat],Stands[After]},SheetCyan.CopyWithNewOpacity(.26f));
    }
    if(bStretched){P.Stroke(Reaches,2.f*U,Glass::Ember,true);}
    P.Stroke(Stands,2.f*U,SheetCyan,true);
    const FSlateFontInfo NameFont=Face(EFace::Bold,14.f,F),PointFont=Face(EFace::Figure,18.f,F);
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const FLinearColor Ink=LDRingPaint::StatInk(Ring.Stats[Stat].Id,Glass::Ice);
        const bool bMoves=Next[Stat]!=Have[Stat];
        const FString Points=bMoves?FString::Printf(TEXT("%d → %d"),Have[Stat],Next[Stat]):FString::FromInt(Have[Stat]);
        const float NameW=float(LDRingPaint::Measure(Ring.Stats[Stat].Name,NameFont).X),PointW=float(LDRingPaint::Measure(Points,PointFont).X),Gap=6.f*U;
        // The top corner's words stand over it, the side ones beside it, the lower ones under it and outwards.
        const FVector2D Tip=Corner(Stat,Radius+8.f*U);
        const float W=NameW+Gap+PointW;
        const float X=Stat==0?float(Tip.X)-W*.5f:Stat<=2?float(Tip.X):float(Tip.X)-W;
        const float Y=Stat==0?float(Tip.Y)-4.f*U:Stat==2||Stat==3?float(Tip.Y)+2.f*U:float(Tip.Y);
        P.Text(Ring.Stats[Stat].Name,FVector2D(X,Y),NameFont,Ink,FVector2D(0.,.5));
        P.Text(Points,FVector2D(X+NameW+Gap,Y),PointFont,bMoves?Glass::Ember:Glass::Ice,FVector2D(0.,.5));
    }
}

void ULDWorkshop::PaintCard(FPainter& P) const
{
    const FLayout& L=Layout;
    if(!L.Card.bIsValid){return;}
    const FInfo Info=InfoOf(Focus());
    if(Info.Name.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FBox2D Card=L.Card;
    // Denser glass than the wings: it floats over the world and carries the most text.
    {
        TArray<FVector2D> Under=RoundRect(Card,10.f*U);Under.Pop();
        P.Fill(Under,Glass::Deep.CopyWithNewOpacity(.55f));
    }
    Glass::Panel(P,Card,U,0.f,10.f);
    if(!Info.Recipes.IsEmpty()){Glass::Rim(P,Card,U,1.25f,RecipeGold.CopyWithNewOpacity(.75f),10.f);}
    const float X=Card.Min.X+16.f*U,TextW=float(Card.GetSize().X)-50.f*U;
    float Y=Card.Min.Y+14.f*U;
    {
        const float NameW=float(P.Text(OneLine(Info.Name,Face(EFace::Heavy,22.f,F),TextW),FVector2D(X,Y),Face(EFace::Heavy,22.f,F),Glass::Ice).X);
        if(!Info.Kind.IsEmpty()){P.Text(Info.Kind,FVector2D(X+NameW+10.f*U,Y+5.f*F),Face(EFace::Bold,16.f,F),Glass::Mist);}
        Y+=36.f*F;
    }
    // What its recipes do, in gold italics: the surprise, spelled out.
    for(const LDRecipeView::FFormed& Each:Info.Recipes)
    {
        const FSlateFontInfo Gold=Face(EFace::Bold,17.f,F);
        for(const FString& Line:LDRingPaint::Wrap(RecipeWords(Each,Info.Name),Gold,TextW+14.f*U,FullLines)){PaintItalic(P,Line,FVector2D(X,Y),Gold,RecipeGold);Y+=24.f*F;}
    }
    if(!Info.Recipes.IsEmpty()){Y+=8.f*U;}
    if(!Info.Elements.IsEmpty())
    {
        // Element, effect, value, how long: a line each.
        const FSlateFontInfo Head=Face(EFace::Regular,13.f,F),Words=Face(EFace::Regular,14.f,F),Value=Face(EFace::Figure,18.f,F);
        const float EffectX=X+74.f*U,Right=float(Card.Max.X)-16.f*U,ValueX=X+(float(Card.GetSize().X)-32.f*U)*.56f,LineH=ElementLine*FMath::Max(U,F);
        P.Text(TEXT("效果"),FVector2D(EffectX,Y),Head,Glass::Dim);P.Text(TEXT("数值"),FVector2D(ValueX,Y),Head,Glass::Dim);
        P.Text(TEXT("持续"),FVector2D(Right,Y),Head,Glass::Dim,FVector2D(1.,0.));
        Y+=22.f*F;
        for(int32 Index=0;Index<Info.Elements.Num();++Index)
        {
            const LDRecipeView::FElementRow& Row=Info.Elements[Index];
            const FBox2D Line(FVector2D(Card.Min.X+8.f*U,Y),FVector2D(Card.Max.X-8.f*U,Y+LineH));
            if(Index%2==0){P.Fill(RectOf(Line),Glass::Ice.CopyWithNewOpacity(.05f));}
            const float Mid=float(Line.GetCenter().Y);
            if(UTexture2D* Mark=LDUIIcons::Find(LDUIIcons::ElementIcon(uint8(Row.Element)))){P.Image(Mark,BoxAt(FVector2D(X-2.f*U,Mid-17.f*U),FVector2D(34.f,34.f)*U));}
            P.Text(Row.Name,FVector2D(X+40.f*U,Mid),Face(EFace::Heavy,20.f,F),ElementInk(Row.Element),FVector2D(0.,.5));
            const TArray<FString> Effect=LDRingPaint::Wrap(Row.Effect,Words,ValueX-8.f*U-EffectX,2);
            for(int32 Word=0;Word<Effect.Num();++Word){P.Text(Effect[Word],FVector2D(EffectX,Mid+(Word-(Effect.Num()-1)*.5f)*18.f*F),Words,Glass::Ice,FVector2D(0.,.5));}
            const float DurationW=WidthOf(Row.Duration,Value);
            P.Text(Row.Duration,FVector2D(Right,Mid),Value,Glass::Ice,FVector2D(1.,.5));
            P.Text(Row.Value,FVector2D(ValueX,Mid),FitFace(Row.Value,EFace::Figure,18.f,12.f,F,Right-DurationW-8.f*U-ValueX),LDBroadcast::Gold,FVector2D(0.,.5));
            Y+=LineH;
        }
    }
    const FSlateFontInfo Body=Face(EFace::Regular,18.f,F);
    for(const FString& Gain:Info.Gains)
    {
        bool bFirst=true;
        for(const FString& Line:LDRingPaint::Wrap(Gain,Body,TextW,FullLines))
        {
            if(bFirst){P.Text(TEXT("+"),FVector2D(X,Y),Face(EFace::Heavy,18.f,F),Glass::Ember);}
            P.Text(Line,FVector2D(X+18.f*U,Y),Body,Glass::Ice);Y+=25.f*F;bFirst=false;
        }
    }
    for(const FString& Line:LDRingPaint::Wrap(Info.Body,Body,TextW+18.f*U,FullLines)){P.Text(Line,FVector2D(X,Y),Body,Glass::Ice.CopyWithNewOpacity(.88f));Y+=25.f*F;}
    // Every change the preview computed, one per line (PV-01, PV-02).
    for(const FString& Change:Info.Changes)
    {
        for(const FString& Line:LDRingPaint::Wrap(Change,Body,TextW+18.f*U,FullLines)){P.Text(Line,FVector2D(X,Y),Body,Glass::Ember);Y+=25.f*F;}
    }
    // The live formulas under a hairline, then the copies line in ember (the card is working ×N).
    const FSlateFontInfo Small=Face(EFace::Regular,15.f,F);
    if(!Info.Formula.IsEmpty())
    {
        Y+=4.f*U;
        P.Stroke({FVector2D(X,Y),FVector2D(Card.Max.X-16.f*U,Y)},1.f*U,Glass::Ice.CopyWithNewOpacity(.18f));
        Y+=6.f*U;
    }
    // Each attribute and its share in that attribute's colour (LDHUD::FormulaRuns, LDHUDStyle::Stat*).
    for(int32 Line=0;Line<Info.Formula.Num();++Line)
    {
        // PV-04: a line telling the current value under a permanent one reads plain cyan.
        if(Info.NowLines.Contains(Line))
        {
            for(const FString& Wrapped:LDRingPaint::Wrap(Info.Formula[Line],Small,TextW+18.f*U,FullLines)){P.Text(Wrapped,FVector2D(X,Y),Small,SheetCyan);Y+=21.f*F;}
            continue;
        }
        for(const TArray<LDHUD::FCardRun>& Wrapped:WrapRuns(LDHUD::FormulaRuns(Info.Formula[Line]),Small,TextW+18.f*U,FullLines,U))
        {PaintCardLine(P,Wrapped,FVector2D(X,Y),Small,U);Y+=21.f*F;}
    }
    // PV-03: a 属性 row's waterfall, each source with its swatch, the totals under a rule (现在 in the attribute's ink).
    if(!Info.Steps.IsEmpty())
    {
        const FLinearColor Accent=CardInk(Info.Ink);
        const float Right=float(Card.Max.X)-16.f*U;
        for(const LDHUD::FStatSheetStep& Step:Info.Steps)
        {
            const bool bNow=Step.bTotal&&Step.Source==LDHUD::EStatSource::Temporary;
            const bool bTemp=!Step.bTotal&&Step.Source==LDHUD::EStatSource::Temporary;
            if(Step.bTotal)
            {
                P.Stroke({FVector2D(X,Y+1.f*U),FVector2D(Right,Y+1.f*U)},(bNow?2.f:1.f)*U,bNow?Accent:Glass::Ice.CopyWithNewOpacity(.25f));
                Y+=4.f*U;
            }
            else
            {
                const FBox2D Swatch=BoxAt(FVector2D(X,Y+7.f*F),FVector2D(11.f,11.f)*U);
                P.Fill(RectOf(Swatch),SheetInk(Step.Source));
                if(bTemp){Stripes(P,Swatch,5.f*U,1.5f*U,Glass::Deep.CopyWithNewOpacity(.6f));}
            }
            const FLinearColor Ink=bNow?Accent:bTemp?SheetCyan:Glass::Ice;
            const FSlateFontInfo LabelFont=Step.bTotal?Face(EFace::Heavy,18.f,F):Body;
            const FSlateFontInfo ValueFont=Face(EFace::Figure,Step.bTotal?24.f:20.f,F);
            const float ValueW=WidthOf(Step.Value,ValueFont);
            P.Text(OneLine(Step.Label,LabelFont,FMath::Max(20.f*U,Right-X-20.f*U-ValueW-12.f*U)),FVector2D(X+20.f*U,Y),LabelFont,Ink);
            P.Text(Step.Value,FVector2D(Right,Y),ValueFont,Ink,FVector2D(1.,0.));
            Y+=(Step.bTotal?30.f:26.f)*F;
        }
        if(!Info.Rule.IsEmpty())
        {
            Y+=4.f*U;
            for(const FString& Line:LDRingPaint::Wrap(Info.Rule,Small,TextW+18.f*U,FullLines)){P.Text(Line,FVector2D(X,Y),Small,Glass::Dim);Y+=21.f*F;}
        }
    }
    // Rule A: the card's parts this skill has no use for, greyed.
    if(!Info.Inert.IsEmpty())
    {
        Y+=4.f*U;
        for(const FString& Line:LDRingPaint::Wrap(TEXT("在这个技能上不生效：")+Info.Inert,Small,TextW+18.f*U,FullLines))
        {P.Text(Line,FVector2D(X,Y),Small,Glass::Dim);Y+=21.f*F;}
    }
    // P3-D: the card's foot and supplementary line, dim like the rule above.
    if(!Info.Details.IsEmpty()){Y+=4.f*U;}
    for(const FString& Detail:Info.Details)
    {
        for(const FString& Line:LDRingPaint::Wrap(Detail,Small,TextW+18.f*U,FullLines)){P.Text(Line,FVector2D(X,Y),Small,Glass::Dim);Y+=21.f*F;}
    }
    if(!Info.Waived.IsEmpty())
    {
        // What the recipe frees it of, struck out.
        const float W=float(P.Text(Info.Waived,FVector2D(X+18.f*U,Y),Body,Glass::Dim).X);
        P.Stroke({FVector2D(X+16.f*U,Y+13.f*F),FVector2D(X+20.f*U+W,Y+13.f*F)},1.5f*U,Glass::Mist);
        PaintItalic(P,TEXT("已免"),FVector2D(X+28.f*U+W,Y),Face(EFace::Bold,17.f,F),RecipeGold);
        Y+=25.f*F;
    }
    // The cost line(s) in red after the numbers, then what the card does on each skill and what it goes with.
    if(!Info.Costs.IsEmpty()){Y+=4.f*U;}
    for(const FString& Cost:Info.Costs)
    {
        bool bFirst=true;
        for(const FString& Line:LDRingPaint::Wrap(Cost,Body,TextW,FullLines))
        {
            if(bFirst){P.Fill(RectOf(FBox2D(FVector2D(X+1.f*U,Y+12.f*F),FVector2D(X+12.f*U,Y+15.f*F))),LDBroadcast::LiveRed);}
            P.Text(Line,FVector2D(X+18.f*U,Y),Body,Glass::Mist);Y+=25.f*F;bFirst=false;
        }
    }
    const auto Block=[&](const TArray<FString>& Lines)
    {
        if(Lines.IsEmpty()){return;}
        Y+=4.f*U;
        P.Stroke({FVector2D(X,Y),FVector2D(Card.Max.X-16.f*U,Y)},1.f*U,Glass::Ice.CopyWithNewOpacity(.18f));
        Y+=6.f*U;
        for(const FString& Each:Lines)
        {
            const bool bRefused=Each.Contains(TEXT("] × ")),bRecipe=Each.Contains(TEXT("★"));
            for(const TArray<LDHUD::FCardRun>& Wrapped:WrapRuns(LDHUD::FormulaRuns(Each),Small,TextW+18.f*U,FullLines,U))
            {
                if(!bRefused&&!bRecipe){PaintCardLine(P,Wrapped,FVector2D(X,Y),Small,U);}
                else
                {
                    FString Whole;
                    for(const LDHUD::FCardRun& Run:Wrapped){Whole+=Run.Text;}
                    P.Text(Whole,FVector2D(X,Y),Small,bRefused?Glass::Dim:LDBroadcast::Gold);
                }
                Y+=21.f*F;
            }
        }
    };
    Block(Info.Places);
    Block(Info.Synergy);
    if(!Info.Hint.IsEmpty())
    {
        Y+=8.f*U;
        for(const FString& Line:LDRingPaint::Wrap(Info.Hint,Small,TextW+18.f*U,FullLines)){P.Text(Line,FVector2D(X,Y),Small,Glass::Dim);Y+=21.f*F;}
    }
}

void ULDWorkshop::PaintChip(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U,F=L.F;
    // The chip: ◆N on orange with the stat key outlined on it while points wait (actionable, so orange), then the banked
    // batches' count and, where the build can change (a rest, the death wait), the page key outlined, on a dark base (combat
    // HUD review §4: the hint blocks no longer outshine the bar).
    const FString BuildKey=BuildKeyChip();
    const FLinearColor DarkBase=LDBroadcast::Raised.CopyWithNewOpacity(.92f);
    const auto OutlinedKey=[&P](const FBox2D& Cell,const FString& Key,const FSlateFontInfo& Font,const FLinearColor& Ink,float Inset,float Rule)
    {
        const FBox2D Cap(Cell.Min+FVector2D(Inset*.3f,Inset),Cell.Max-FVector2D(Inset*.3f,Inset));
        Frame(P,Cap,Rule,Ink.CopyWithNewOpacity(.75f));
        P.Text(Key,Cap.GetCenter(),Font,Ink.CopyWithNewOpacity(.75f),FVector2D(.5,.5));
    };
    if(L.Chip.bIsValid&&(Ring.Unspent>0||!Ring.Batches.IsEmpty()||!BuildKey.IsEmpty()))
    {
        const bool bHot=Focus().Kind==EHit::Chip;
        float X=float(L.Chip.Min.X);
        const float Top=float(L.Chip.Min.Y),Bottom=float(L.Chip.Max.Y),Y=float(L.Chip.GetCenter().Y);
        if(Ring.Unspent>0)
        {
            const FString Points0=FString::Printf(TEXT("◆%lld"),Ring.Unspent);
            const FSlateFontInfo Big=Face(EFace::Figure,30.f,F);
            const float W=24.f*F+WidthOf(Points0,Big);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+W,Bottom))),LDBroadcast::Orange);
            P.Text(Points0,FVector2D(X+W*.5f,Y),Big,LDBroadcast::Ink,FVector2D(.5,.5));
            X+=W;
            const FString Key=RingKeyLabel(Latest.StatKey);
            const FSlateFontInfo KeyFont=Face(EFace::Bold,20.f,F);
            const float KW=16.f*F+WidthOf(Key,KeyFont);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+KW,Bottom))),LDBroadcast::Orange);
            OutlinedKey(FBox2D(FVector2D(X,Top),FVector2D(X+KW,Bottom)),Key,KeyFont,LDBroadcast::Ink,9.f*U,1.5f*U);
            X+=KW;
        }
        if(!Ring.Batches.IsEmpty())
        {
            const FString Count=FString::FromInt(Ring.Batches.Num());
            const FSlateFontInfo Big=Face(EFace::Figure,30.f,F);
            const float W=36.f*F+22.f*F+WidthOf(Count,Big);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+W,Bottom))),DarkBase);
            PaintIcon(P,EIcon::Stack,FVector2D(X+14.f*F,Y-11.f*F),22.f*F,LDBroadcast::White);
            P.Text(Count,FVector2D(X+44.f*F,Y),Big,LDBroadcast::White,FVector2D(0.,.5));
            X+=W;
        }
        if(!BuildKey.IsEmpty())
        {
            const FSlateFontInfo KeyFont=Face(EFace::Bold,20.f,F);
            const float KW=20.f*F+WidthOf(BuildKey,KeyFont);
            P.Fill(RectOf(FBox2D(FVector2D(X,Top),FVector2D(X+KW,Bottom))),DarkBase);
            OutlinedKey(FBox2D(FVector2D(X,Top),FVector2D(X+KW,Bottom)),BuildKey,KeyFont,LDBroadcast::White,9.f*U,1.5f*U);
        }
        if(bHot){P.Fill(RectOf(FBox2D(FVector2D(L.Chip.Min.X,Bottom-3.f*U),FVector2D(L.Chip.Max.X,Bottom))),LDBroadcast::White);}
    }
}
void ULDWorkshop::PaintClosed(FPainter& P) const
{
    const FLayout& L=Layout;
    const float U=L.U;
    if(L.Chip.bIsValid)
    {
        // Knocked, it pops about its point figure (so it grows away from the HUD band) and is full again for a moment.
        const double Now=UiNow();
        const float Dim=ChipDim.Value(Now,ChipDim.To>0.f?ChipDimTime:ChipWakeTime,LDTween::ECurve::EaseOut);
        const float Saved=P.Opacity;
        P.Opacity*=FMath::Max(FMath::Lerp(1.f,ChipQuietAlpha,Dim),PulseSince(Now,ChipKnockAt,.8));
        const double Age=ChipKnockAt<0.?-1.:Now-ChipKnockAt;
        if(Age>=0.&&Age<LandTime&&(Ring.Unspent>0||!Ring.Batches.IsEmpty()))
        {
            const float Pop=FMath::Lerp(ChipKnockFrom,1.f,LDTween::Progress(Age,LDHUDStyle::MotionPulse,LDTween::ECurve::EaseOut));
            PaintMoved(P,FVector2D(L.Chip.Min.X+30.f*U,L.Chip.GetCenter().Y),ScaledBy(Pop),[&](FPainter& Q){PaintChip(Q);});
            const LDUIPaint::FContext Fx=FxOver(P);
            LDFx::Burst(Fx,Fx.Layer,L.Chip,LDBroadcast::Orange,Age,1.3f,LandTime,3.f*U);
        }
        else{PaintChip(P);}
        P.Opacity=Saved;
    }
    PaintRing(P);
    PaintFlies(P);
}

void ULDWorkshop::PaintRing(FPainter& P) const
{
    const FLayout& L=Layout;
    const bool bActive=IsRingActive();
    const float RawOpen=bPinnedRing&&bActive?1.f:RingOpenLinear;
    if((!bActive&&RawOpen<=0.f)||Ring.Stats.IsEmpty()){return;}
    const float U=L.U,F=L.F;
    const FVector2D C=L.RingCentre;
    const int32 Count=Ring.Stats.Num();
    const float Step=360.f/Count;
    // 60-degree annular segments with 12-degree negative-space channels between them.
    const float HalfSpan=Step*.5f-6.f;
    const double Now=UiNow();
    const int32 PinnedStat=(!Pinned.IsNone()&&Pinned.Kind==EHit::Stat)?Pinned.Index:INDEX_NONE;
    const float OverallEase=bActive?(1.f-FMath::Pow(1.f-RawOpen,3.f)):(RawOpen*RawOpen*(3.f-2.f*RawOpen));
    if(OverallEase<=.002f){return;}
    const float SavedOpacity=P.Opacity;
    P.Opacity*=OverallEase;

    // Smoked glass lit from above: a cool deep tone that lifts toward the light, a warm accent only where the player acts.
    const FLinearColor& GlassDeep=Glass::Deep;
    const FLinearColor& GlassLift=Glass::Lift;
    const FLinearColor Shade=LDInk::GlassShade;
    const FLinearColor& Ice=Glass::Ice;
    const FLinearColor& Mist=Glass::Mist;
    const FLinearColor& Dim=Glass::Dim;
    const FLinearColor& Ember=Glass::Ember;
    const FLinearColor Flare=LDInk::GlassFlare;
    const FLinearColor Gold=LDBroadcast::Gold;
    // How much a point faces the light (straight up): 1 at the top of the ring, 0 at the bottom.
    const auto LightAt=[&C](FVector2D At)
    {
        const FVector2D D=(At-C).GetSafeNormal();
        return .5f+.5f*float(-D.Y);
    };
    // Text and glyphs carry a soft drop shadow so the glass can stay light over bright ground.
    const auto Lit=[&P,U](const FString& Text,FVector2D At,const FSlateFontInfo& Font,const FLinearColor& Ink,FVector2D Align)
    {
        P.Text(Text,At+FVector2D(0.,1.3f*U),Font,LDInk::Shade(.62f*Ink.A),Align);
        return P.Text(Text,At,Font,Ink,Align);
    };

    float AnyHover=0.f;
    int32 DominantStat=INDEX_NONE;
    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const float H=PinnedStat==Stat?1.f:(RingHover.IsValidIndex(Stat)?RingHover[Stat]:0.f);
        if(H>AnyHover){AnyHover=H;DominantStat=Stat;}
    }
    // The arc runs to the top tier; the three tiers tick it.
    const int32 Threshold=FMath::Max(1,Ring.TierPoints[LDMilestones::TopTier-1]);

    // 0. Contact shadow only under the hub lens; the channels between petals stay open to the world.
    {
        const float S=FMath::Lerp(.8f,1.f,OverallEase);
        const FLinearColor Clear=Shade.CopyWithNewOpacity(0.f);
        const float RHubShade=(RingHub+12.f)*U*S;
        P.FillShaded(LDRingPaint::Arc(C,RHubShade,0.f,355.f,48),[&](FVector2D At)
        {
            return float(FVector2D::Distance(At,C))<2.f?Shade.CopyWithNewOpacity(.30f):Clear;
        });
    }

    for(int32 Stat=0;Stat<Count;++Stat)
    {
        const FStat& Each=Ring.Stats[Stat];
        const float StaggerT=bActive?FMath::Clamp((RawOpen-Stat*.038f)/.84f,0.f,1.f):RawOpen;
        const float SectorEase=bActive?(1.f-FMath::Pow(1.f-StaggerT,3.f)):OverallEase;
        if(SectorEase<=.005f){continue;}
        const float SectorScale=FMath::Lerp(bActive?.70f:.80f,1.f,SectorEase);
        // Each petal unfurls a few degrees as it opens (drawing only; the hit test keeps the resting angles).
        const float Swirl=(bActive?-9.f:5.f)*(1.f-SectorEase);
        const float H=PinnedStat==Stat?1.f:(RingHover.IsValidIndex(Stat)?RingHover[Stat]:0.f);
        const float Lift=4.f*H*U;
        const float R0=RingInner*U*SectorScale+Lift*.5f;
        const float R1=RingOuter*U*SectorScale+Lift;
        const float CentreDeg=Stat*Step+Swirl;
        const float A0=CentreDeg-HalfSpan,A1=CentreDeg+HalfSpan;
        const int32 Confirmed=ConfirmedStatPoints(Stat);
        const int32 Tier=ConfirmedTier(Stat);
        const bool bTopTier=Tier>=LDMilestones::TopTier;
        const bool bPending=Each.Points>Confirmed;
        const int32 DisplayPts=bPending?Each.Points:Confirmed;
        const bool bQuiet=DisplayPts==0&&Tier==0;
        const float ConfirmAge=(RingConfirmAt.IsValidIndex(Stat)&&RingConfirmAt[Stat]>=0.)?float((Now-RingConfirmAt[Stat])/RingConfirmTime):-1.f;
        const float ConfirmPulse=(ConfirmAge>=0.f&&ConfirmAge<1.f)?FMath::Sin(ConfirmAge*PI)*(1.f-ConfirmAge*.35f):0.f;
        const float UnlockAge=(RingTierAt.IsValidIndex(Stat)&&RingTierAt[Stat]>=0.)?float((Now-RingTierAt[Stat])/RingTierTime):-1.f;
        const float SectorLight=LightAt(LDRingPaint::Polar(C,R1,CentreDeg));

        const float SectorSaved=P.Opacity;
        P.Opacity*=SectorEase*FMath::Lerp(1.f-.18f*AnyHover,1.f,H);

        const TArray<FVector2D> InnerArc=LDRingPaint::Arc(C,R0,A0,A1,20);
        const TArray<FVector2D> OuterArc=LDRingPaint::Arc(C,R1,A0,A1,20);

        // 1. A thin feathered shadow hugging each petal's rim, and warm light spill outside the hovered one.
        {
            const FLinearColor Dark=Shade.CopyWithNewOpacity(.16f),Clear=Shade.CopyWithNewOpacity(0.f);
            P.Band(OuterArc,LDRingPaint::Arc(C,R1+9.f*U,A0,A1,20),[&](FVector2D At)
            {
                return float(FVector2D::Distance(At,C))<R1+1.f?Dark:Clear;
            });
        }
        if(H>.01f)
        {
            const float Glow=(14.f+4.f*ConfirmPulse)*U;
            const FLinearColor Hot=Ember.CopyWithNewOpacity(.30f*H+.18f*ConfirmPulse),Cold=Ember.CopyWithNewOpacity(0.f);
            P.Band(OuterArc,LDRingPaint::Arc(C,R1+Glow,A0-1.5f,A1+1.5f,20),[&](FVector2D At)
            {
                return float(FVector2D::Distance(At,C))<R1+1.f?Hot:Cold;
            });
        }

        // 2. Smoked glass body: one clean dark tint (no grey lift that muddies over sand), lit by a faint sheen toward the
        // light and the rim; the hovered petal gathers an ember glow at its outer edge.
        P.Band(InnerArc,OuterArc,[&](FVector2D At)
        {
            const float Out=FMath::Clamp((float(FVector2D::Distance(At,C))-R0)/FMath::Max(1.f,R1-R0),0.f,1.f);
            FLinearColor Ink=LDRingPaint::Mix(GlassDeep,GlassLift,.10f+.22f*Out*LightAt(At));
            Ink.A=FMath::Lerp(.46f+.08f*Out,.64f+.06f*Out,H);
            return Ink;
        });
        if(H>.01f)
        {
            P.Band(InnerArc,OuterArc,[&](FVector2D At)
            {
                const float Out=FMath::Clamp((float(FVector2D::Distance(At,C))-R0)/FMath::Max(1.f,R1-R0),0.f,1.f);
                return Ember.CopyWithNewOpacity(.24f*H*Out*Out);
            });
        }
        if(ConfirmPulse>0.f)
        {
            P.Band(InnerArc,OuterArc,[&](FVector2D At)
            {
                const float Out=FMath::Clamp((float(FVector2D::Distance(At,C))-R0)/FMath::Max(1.f,R1-R0),0.f,1.f);
                return Flare.CopyWithNewOpacity(.16f*ConfirmPulse*Out);
            });
        }
        if(UnlockAge>=0.f&&UnlockAge<1.f)
        {
            const float Wash=(1.f-UnlockAge)*(1.f-UnlockAge)*.22f;
            P.Band(InnerArc,OuterArc,[&](FVector2D){return Gold.CopyWithNewOpacity(Wash);});
        }

        // 3. Glass edges: a light-catching outer rim (brightest where it faces the light), a faint inner bevel and hairline sides.
        {
            const float RimA=FMath::Lerp(.10f+.26f*SectorLight,.96f,H);
            const FLinearColor RimInk=bTopTier&&H<.5f?Gold.CopyWithNewOpacity(FMath::Lerp(.55f,.96f,H)):Ice.CopyWithNewOpacity(RimA);
            P.Stroke(OuterArc,FMath::Lerp(1.f,1.8f,H)*U,RimInk,false);
            P.Stroke(LDRingPaint::Arc(C,R1-2.2f*U,A0+1.f,A1-1.f,20),1.f*U,Ice.CopyWithNewOpacity((.05f+.07f*SectorLight)*(1.f-.5f*H)),false);
            P.Stroke(InnerArc,1.f*U,Ice.CopyWithNewOpacity(FMath::Lerp(.07f,.38f,H)),false);
            const FLinearColor Side=Ice.CopyWithNewOpacity(FMath::Lerp(.06f,.30f,H));
            P.Stroke({InnerArc[0],OuterArc[0]},1.f*U,Side,false);
            P.Stroke({InnerArc.Last(),OuterArc.Last()},1.f*U,Side,false);
        }

        // 4. One milestone arc per stat, floating just outside its petal (its points count the installed cards'): a dark
        // underlay keeps it legible on bright ground; a tick per tier, gold once reached, grey while locked, ember when the
        // hovered step would reach it (将解锁).
        {
            const float RArc=RingArcRadius*U*SectorScale+Lift;
            const float ArcHalf=HalfSpan-6.f;
            const float ArcA0=CentreDeg-ArcHalf,ArcSpan=ArcHalf*2.f;
            const float ArcW=FMath::Lerp(2.2f,2.8f,H)*U;
            const TArray<FVector2D> Track=LDRingPaint::Arc(C,RArc,ArcA0,ArcA0+ArcSpan,18);
            P.Stroke(Track,ArcW+1.6f*U,Shade.CopyWithNewOpacity(.20f),false);
            P.Stroke(Track,ArcW,Ice.CopyWithNewOpacity(.26f+.10f*H),false);
            const float ShownPts=(RingShownPoints.IsValidIndex(Stat)?RingShownPoints[Stat]:float(Confirmed))+float(Each.CardPoints);
            const float FillFrac=FMath::Clamp(ShownPts/float(Threshold),0.f,1.f);
            const float FillEnd=ArcA0+ArcSpan*FillFrac;
            if(FillFrac>.008f)
            {
                const FLinearColor Head=bTopTier?Gold:LDRingPaint::Mix(Ice,FLinearColor::White,ConfirmPulse);
                const FLinearColor Tail=bTopTier?Gold.CopyWithNewOpacity(.85f):Ice.CopyWithNewOpacity(.70f);
                P.Stroke(LDRingPaint::Arc(C,RArc,ArcA0,FillEnd,14),ArcW,Tail,false,Head);
            }
            const int32 PreviewExtra=(H>.05f&&Ring.Unspent>0)?RingAllocateStep(Stat):0;
            const float PreviewFrac=FMath::Clamp(float(Each.Points+Each.CardPoints+PreviewExtra)/float(Threshold),0.f,1.f);
            float TipDeg=FillEnd;
            if(PreviewFrac>FillFrac+.008f)
            {
                const float Alpha=FMath::Max(bPending?.95f:0.f,.92f*H);
                if(Alpha>.02f)
                {
                    TipDeg=ArcA0+ArcSpan*PreviewFrac;
                    P.Stroke(LDRingPaint::Arc(C,RArc,FillEnd,TipDeg,10),ArcW,Ember.CopyWithNewOpacity(Alpha),false);
                }
            }
            // A small lit bead rides the leading end of the arc.
            if((FillFrac>.008f||TipDeg>FillEnd+.1f)&&!bTopTier)
            {
                const FVector2D Bead=LDRingPaint::Polar(C,RArc,TipDeg);
                const bool bWarm=TipDeg>FillEnd+.1f;
                const FLinearColor BeadInk=bWarm?Ember:Ice;
                const float BR=(2.4f+1.f*H+1.2f*ConfirmPulse)*U;
                P.FillShaded(LDRingPaint::Arc(Bead,BR*3.2f,0.f,345.f,24),[&](FVector2D At)
                {
                    return float(FVector2D::Distance(At,Bead))<1.f?BeadInk.CopyWithNewOpacity(.42f):BeadInk.CopyWithNewOpacity(0.f);
                });
                P.Fill(LDRingPaint::Arc(Bead,BR,0.f,345.f,16),BeadInk);
            }
            for(int32 Mark=1;Mark<=LDMilestones::TopTier;++Mark)
            {
                const int32 Need=Ring.TierPoints[Mark-1];
                if(Need<=0){continue;}
                const float MarkDeg=ArcA0+ArcSpan*FMath::Clamp(float(Need)/float(Threshold),0.f,1.f);
                const bool bReached=Tier>=Mark;
                const bool bWillReach=!bReached&&Each.Points+Each.CardPoints+PreviewExtra>=Need&&(bPending||PreviewExtra>0);
                const FLinearColor MarkInk=bReached?Gold:bWillReach?Ember:Dim.CopyWithNewOpacity(.8f);
                const FVector2D Inner=LDRingPaint::Polar(C,RArc-4.5f*U,MarkDeg),Outer=LDRingPaint::Polar(C,RArc+4.5f*U,MarkDeg);
                P.Stroke({Inner,Outer},(bReached||bWillReach?2.4f:1.6f)*U,MarkInk,false);
                // Tier pips beyond the tick (one, two or three), the icon of that tier on the arc.
                for(int32 Pip=0;Pip<Mark;++Pip)
                {
                    const FVector2D Dot=LDRingPaint::Polar(C,RArc+(8.f+3.4f*float(Pip))*U,MarkDeg);
                    P.Fill(LDRingPaint::Arc(Dot,1.2f*U,0.f,345.f,8),MarkInk);
                }
            }
            if(UnlockAge>=0.f&&UnlockAge<1.f)
            {
                const float WaveEase=1.f-FMath::Pow(1.f-UnlockAge,3.f);
                const float Fade=(1.f-UnlockAge)*(1.f-UnlockAge);
                P.Stroke(LDRingPaint::Arc(C,RArc+14.f*U*WaveEase,ArcA0-4.f,ArcA0+ArcSpan+4.f,18),2.f*U,Gold.CopyWithNewOpacity(.85f*Fade),false);
            }
        }

        // 5. Content: the glyph and the figure lead, the stat name whispers below.
        {
            const FVector2D Node=LDRingPaint::Polar(C,(R0+R1)*.5f,CentreDeg);
            const float Pop=1.f+.06f*H;
            const float TopY=float(Node.Y)-8.f*U*SectorScale;
            const int32 Draft=StatBar.IsValid()?StatBar->StagedPoints(Stat):0;
            const FString SubmittedText=FString::FromInt(FMath::Max(Confirmed,Each.Points-Draft));
            const FString DraftText=Draft>0?FString::Printf(TEXT("+%d"),Draft):FString();
            FSlateFontInfo PtsFont=Face(EFace::Figure,28.f*Pop*(1.f+.20f*ConfirmPulse),F);
            const FLinearColor GlyphInk=Tier>0?Gold:(bQuiet?LDRingPaint::Mix(Dim,Ice,H*.8f):Ice);
            const float GlyphSize=22.f*U*SectorScale*Pop;
            FVector2D GlyphAt(float(Node.X)-15.f*U*SectorScale,TopY);
            float TextX=float(Node.X)+14.f*U*SectorScale;
            float DraftX=TextX;
            if(Draft>0)
            {
                float SubmittedWidth=float(LDRingPaint::Measure(SubmittedText,PtsFont).X);
                float DraftWidth=float(LDRingPaint::Measure(DraftText,PtsFont).X);
                const float MaxTextWidth=78.f*U*SectorScale;
                if(SubmittedWidth+DraftWidth>MaxTextWidth)
                {
                    PtsFont.Size*=MaxTextWidth/(SubmittedWidth+DraftWidth);
                    SubmittedWidth=float(LDRingPaint::Measure(SubmittedText,PtsFont).X);
                    DraftWidth=float(LDRingPaint::Measure(DraftText,PtsFont).X);
                }
                const float Gap=6.f*U*SectorScale;
                const float Left=float(Node.X)-(GlyphSize+Gap+SubmittedWidth+DraftWidth)*.5f;
                GlyphAt.X=Left+GlyphSize*.5f;
                TextX=Left+GlyphSize+Gap;
                DraftX=TextX+SubmittedWidth;
            }
            LDRingPaint::StatGlyph(P,Each.Id,Stat,GlyphAt+FVector2D(0.,1.3f*U),GlyphSize,LDInk::Shade(.55f));
            LDRingPaint::StatGlyph(P,Each.Id,Stat,GlyphAt,GlyphSize,GlyphInk);

            const FLinearColor PtsInk=bTopTier?Gold:bQuiet?LDRingPaint::Mix(Dim,Ice,H*.8f):Ice;
            Lit(SubmittedText,FVector2D(TextX,TopY),PtsFont,PtsInk,FVector2D(Draft>0?0.:.5,.5));
            if(Draft>0){Lit(DraftText,FVector2D(DraftX,TopY),PtsFont,Ember,FVector2D(0.,.5));}
            Lit(Each.Name,FVector2D(float(Node.X),float(Node.Y)+17.f*U*SectorScale),Face(EFace::Regular,13.5f,F),
                LDRingPaint::Mix(Mist,Ice,H).CopyWithNewOpacity(FMath::Lerp(.82f,1.f,H)),FVector2D(.5,.5));
        }

        P.Opacity=SectorSaved;
    }

    // 6. Hub: a small glass lens holding only what is left to spend, ringed in ember while points wait.
    {
        const float HubAge=RingHubConfirmAt>=0.?float((Now-RingHubConfirmAt)/RingConfirmTime):-1.f;
        const float HubPulse=(HubAge>=0.f&&HubAge<1.f)?FMath::Sin(HubAge*PI)*(1.f-HubAge*.35f):0.f;
        const float HubScale=FMath::Lerp(bActive?.72f:.82f,1.f,OverallEase)*(1.f+.05f*HubPulse);
        const float RHub=RingHub*U*HubScale;
        const bool bPoints=Ring.Unspent>0;
        P.FillShaded(LDRingPaint::Arc(C,RHub,0.f,354.f,48),[&](FVector2D At)
        {
            const float Out=FMath::Clamp(float(FVector2D::Distance(At,C))/FMath::Max(1.f,RHub),0.f,1.f);
            FLinearColor Ink=LDRingPaint::Mix(GlassLift,GlassDeep,.55f+.45f*Out);
            Ink.A=.74f;
            return Ink;
        });
        // A specular sliver across the top of the lens.
        P.Stroke(LDRingPaint::Arc(C,RHub-2.4f*U,-58.f,58.f,20),1.2f*U,Ice.CopyWithNewOpacity(.16f),false,Ice.CopyWithNewOpacity(.02f));
        const TArray<FVector2D> HubRing=LDRingPaint::Arc(C,RHub,0.f,360.f,64);
        if(bPoints)
        {
            const float GlowR=(9.f+8.f*HubPulse)*U;
            const FLinearColor Hot=Ember.CopyWithNewOpacity(.26f+.30f*HubPulse),Cold=Ember.CopyWithNewOpacity(0.f);
            P.Band(HubRing,LDRingPaint::Arc(C,RHub+GlowR,0.f,360.f,64),[&](FVector2D At)
            {
                return float(FVector2D::Distance(At,C))<RHub+1.f?Hot:Cold;
            });
            P.Stroke(HubRing,1.6f*U,LDRingPaint::Mix(Ember,Flare,HubPulse).CopyWithNewOpacity(.95f),true);
        }
        else
        {
            P.Stroke(HubRing,1.f*U,Ice.CopyWithNewOpacity(.18f),true);
        }
        if(HubAge>=0.f&&HubAge<1.f)
        {
            const float Wave=1.f-FMath::Pow(1.f-HubAge,3.f);
            P.Stroke(LDRingPaint::Arc(C,RHub+16.f*U*Wave,0.f,360.f,64),1.4f*U,Flare.CopyWithNewOpacity(.7f*(1.f-HubAge)),true);
        }
        const FString UnspentText=FString::Printf(TEXT("%lld"),Ring.Unspent);
        const FSlateFontInfo NumFont=Face(EFace::Figure,32.f*(1.f+.12f*HubPulse),F);
        const FVector2D NumSize=LDRingPaint::Measure(UnspentText,NumFont);
        const float Gem=4.4f*U*HubScale;
        const float TotalW=Gem*2.f+5.f*U+float(NumSize.X);
        const FVector2D GemAt(float(C.X)-TotalW*.5f+Gem,float(C.Y));
        P.Fill({GemAt+FVector2D(0.,-Gem),GemAt+FVector2D(Gem,0.),GemAt+FVector2D(0.,Gem),GemAt+FVector2D(-Gem,0.)},bPoints?Ember:Dim);
        Lit(UnspentText,FVector2D(float(C.X)+TotalW*.5f,float(C.Y)),NumFont,bPoints?Ice:Dim,FVector2D(1.,.5));
    }

    // 7. Hover detail: no box and no frame. A feathered shadow pool, a leader from the petal, an ember spine and the gains.
    if(bActive&&L.RingCallout.bIsValid&&DominantStat!=INDEX_NONE)
    {
        const float CalloutAlpha=PinnedStat==DominantStat?1.f:(RingHover.IsValidIndex(DominantStat)?RingHover[DominantStat]:0.f);
        if(CalloutAlpha>.04f)
        {
            const float CalloutSaved=P.Opacity;
            P.Opacity*=CalloutAlpha;
            const bool bOnRight=L.RingCallout.GetCenter().X>=C.X;
            const float Side=bOnRight?1.f:-1.f;
            const FVector2D Offset(Side*6.f*(1.f-CalloutAlpha)*U,0.f);
            const FBox2D Box(L.RingCallout.Min+Offset,L.RingCallout.Max+Offset);
            const FRingCallout Callout=BuildRingCallout(DominantStat);

            // Feathered shadow pool behind the text: soft on every side, never a panel.
            {
                const float Feather=24.f*U,Radius=14.f*U;
                const TArray<FVector2D> Core=RoundRect(Box,Radius);
                const TArray<FVector2D> Halo=RoundRect(Grow(Box,Feather),Radius+Feather);
                const FLinearColor Pool=GlassDeep.CopyWithNewOpacity(.56f),Clear=GlassDeep.CopyWithNewOpacity(0.f);
                TArray<FVector2D> Open=Core;Open.Pop(EAllowShrinking::No);
                P.Fill(Open,Pool);
                const FBox2D Inner=Grow(Box,.5f*U);
                P.Band(Core,Halo,[&](FVector2D At){return Inner.IsInsideOrOn(At)?Pool:Clear;});
            }

            // Leader: from a bead on the petal's rim, an elbow into the spine.
            const float SpineX=bOnRight?float(Box.Min.X)+CalloutPadX*.5f*U:float(Box.Max.X)-CalloutPadX*.5f*U;
            const float Top=float(Box.Min.Y)+CalloutPadY*U;
            const float HeadMid=Top+CalloutHeadRow*.5f*F;
            {
                const float AttachDeg=DominantStat==0?Side*24.f:DominantStat*Step;
                const float Lift=4.f*U;
                const FVector2D Root=LDRingPaint::Polar(C,(RingArcRadius+6.f)*U+Lift,AttachDeg);
                if((Root.X>=C.X)==bOnRight)
                {
                    const FVector2D Elbow(SpineX-Side*14.f*U,HeadMid);
                    P.Stroke({Root,Elbow,FVector2D(SpineX-Side*3.f*U,HeadMid)},1.2f*U,Ice.CopyWithNewOpacity(.55f),false);
                    P.Fill(LDRingPaint::Arc(Root,2.4f*U,0.f,345.f,14),Ice.CopyWithNewOpacity(.9f));
                }
            }
            const float GainsBottom=Top+(CalloutHeadRow+Callout.Gains.Num()*CalloutGainRow)*F;
            P.Stroke({FVector2D(SpineX,Top+2.f*U),FVector2D(SpineX,GainsBottom)},2.f*U,Ember.CopyWithNewOpacity(.95f),false,Ember.CopyWithNewOpacity(.15f));

            const float TextX=bOnRight?SpineX+12.f*U:float(Box.Min.X)+CalloutPadX*U;
            const float TextW=float(Box.Max.X)-TextX-(bOnRight?CalloutPadX*U:CalloutPadX*.5f*U+10.f*U);
            float Y=Top;
            {
                const FSlateFontInfo NameFont=Face(EFace::Bold,16.f,F);
                const FSlateFontInfo FigFont=Face(EFace::Figure,18.f,F);
                float X=TextX;
                X+=float(Lit(Callout.StatName,FVector2D(X,Y+CalloutHeadRow*.5f*F),NameFont,Ice,FVector2D(0.,.5)).X)+8.f*U;
                X+=float(Lit(Callout.FromPoints,FVector2D(X,Y+CalloutHeadRow*.5f*F),FigFont,Mist,FVector2D(0.,.5)).X);
                if(!Callout.ToPoints.IsEmpty()){Lit(Callout.ToPoints,FVector2D(X,Y+CalloutHeadRow*.5f*F),FigFont,Ember,FVector2D(0.,.5));}
                Y+=CalloutHeadRow*F;
            }
            const FSlateFontInfo AmtFont=Face(EFace::Figure,23.f,F);
            const FSlateFontInfo LblFont=Face(EFace::Regular,14.f,F);
            const bool bGain=!Callout.ToPoints.IsEmpty();
            for(const FRingGainRow& Row:Callout.Gains)
            {
                const float Mid=Y+CalloutGainRow*.5f*F;
                const float AmtW=float(Lit(Row.Amount,FVector2D(TextX,Mid),AmtFont,bGain?Ember:Ice,FVector2D(0.,.5)).X);
                if(!Row.Label.IsEmpty()){Lit(Row.Label,FVector2D(TextX+AmtW+9.f*U,Mid+1.f*F),LblFont,Mist,FVector2D(0.,.5));}
                Y+=CalloutGainRow*F;
            }
            Y+=CalloutDivider*.5f*U;
            P.Stroke({FVector2D(TextX,Y),FVector2D(TextX+FMath::Min(TextW,180.f*U),Y)},1.f*U,Ice.CopyWithNewOpacity(.18f),false,Ice.CopyWithNewOpacity(0.f));
            Y+=CalloutDivider*.5f*U;
            {
                const FSlateFontInfo KsFont=Face(EFace::Bold,13.f,F);
                Lit(OneLine(Callout.MilestoneHead,KsFont,TextW),FVector2D(TextX,Y+CalloutKsRow*.5f*F),KsFont,
                    Callout.Tier>0?Gold:Mist,FVector2D(0.,.5));
                Y+=CalloutKsRow*F;
            }
            if(!Callout.MilestoneRule.IsEmpty())
            {
                const FSlateFontInfo RuleFont=Face(EFace::Regular,12.5f,F);
                for(const FString& Line:LDRingPaint::Wrap(Callout.MilestoneRule,RuleFont,CalloutRuleWrap*U,2))
                {
                    Lit(Line,FVector2D(TextX,Y+CalloutRuleRow*.5f*F),RuleFont,Dim,FVector2D(0.,.5));
                    Y+=CalloutRuleRow*F;
                }
            }
            P.Opacity=CalloutSaved;
        }
    }

    P.Opacity=SavedOpacity;
}

void ULDWorkshop::PaintFlies(FPainter& P) const
{
    const FLayout& L=Layout;
    if(Flies.IsEmpty()||!L.Chip.bIsValid){return;}
    const float U=L.U,F=L.F;
    const double Now=UiNow();
    const FVector2D To(L.Chip.Min.X+30.f*U,L.Chip.GetCenter().Y);
    const FSlateFontInfo Font=Face(EFace::Heavy,34.f,F);
    for(const FFly& Each:Flies)
    {
        const float T=float((Now-Each.At)/FlyTime);
        if(T<0.f||T>=1.f){continue;}
        // A rising arc from above the own character, slow at first; it shrinks and fades on the way in.
        const FVector2D From=(Each.From.X>=0.?Each.From/L.K:L.Size*.5)-FVector2D(0.,90.f*U);
        const FVector2D Control(From.X+(To.X-From.X)*.25,FMath::Min(From.Y,To.Y)-180.f*U);
        const double E=double(T)*T;
        const FVector2D At=From*((1.-E)*(1.-E))+Control*(2.*(1.-E)*E)+To*(E*E);
        const float Saved=P.Opacity;
        P.Opacity*=T<.6f?1.f:1.f-(T-.6f)/.4f;
        const FString Text=FString::Printf(TEXT("+%lld 属性点"),Each.Gain);
        PaintMoved(P,At,ScaledBy(1.f-.45f*float(E)),[&](FPainter& Q)
        {
            Q.Text(Text,At+FVector2D(2.f,2.f)*U,Font,LDBroadcast::Ink,FVector2D(.5,.5));
            Q.Text(Text,At,Font,LDBroadcast::Gold,FVector2D(.5,.5));
        });
        P.Opacity=Saved;
    }
}

// ---- motion of cards and confirmed changes ---------------------------------------------------------------------------------

void ULDWorkshop::KnockFieldChip(float From){ChipKnockAt=UiNow();ChipKnockFrom=From;}
float ULDWorkshop::LiftOf(const FHit& Hit) const
{
    if(Hit.IsNone()){return 0.f;}
    const double Now=UiNow();
    if(Hit==Lifted.Hit){return FMath::Lerp(Lifted.From,1.f,LDTween::Progress(Now-Lifted.At,LiftTime,LDTween::ECurve::EaseOut));}
    if(Hit==Lowered.Hit){return Lowered.From*(1.f-LDTween::Progress(Now-Lowered.At,LiftTime,LDTween::ECurve::EaseOut));}
    return 0.f;
}
void ULDWorkshop::TrackLift()
{
    FHit Card=Focus();
    // The mark in a library card's corner is part of the card.
    if(Card.Kind==EHit::Mark){Card=FHit{EHit::Hand,INDEX_NONE,Card.Index};}
    if(!IsOpen()||bDragging||Tree.Kind!=FTree::EKind::None||!IsLiftedKind(Card.Kind)){Card=FHit();}
    if(Card==Lifted.Hit){return;}
    const double Now=UiNow();
    const float Was=LiftOf(Lifted.Hit),Start=LiftOf(Card);
    Lowered={Lifted.Hit,Now,Was};
    Lifted={Card,Now,Start};
    if(Card.IsNone()||!Pinned.IsNone()||Card==LastCardCue||IsOpening()||Now-LastCardCueAt<HoverCueGap){return;}
    LastCardCue=Card;LastCardCueAt=Now;
    LDWidgets::PlayCue(this,ELDAudioCue::UIHover);
}
FWidgetTransform ULDWorkshop::RaisedBy(const FBox2D& Box,const FHit& Hit,float Rise,bool bFace) const
{
    const float U=Layout.U,Lift=LiftOf(Hit);
    const double Toward=Pinned.IsNone()?FMath::Clamp((PointerLocal.X-Box.GetCenter().X)/FMath::Max(1.,Box.GetExtent().X),-1.,1.):0.;
    // A small tile turns more than a wide card, so both lean visibly.
    const double Most=FMath::Clamp(320.*U/FMath::Max(1.,Box.GetSize().X),.4,6.);
    const double Scale=1.+(bFace?.015:.16)*Lift;
    return FWidgetTransform(FVector2D(Toward*2.,-Rise)*double(U*Lift),FVector2D(Scale,Scale),FVector2D::ZeroVector,float(Toward*Most)*Lift);
}
void ULDWorkshop::PaintRaised(FPainter& P,const FBox2D& Box,const FHit& Hit,float Rise,bool bFace,TFunctionRef<void(FPainter&)> Body) const
{
    const float Lift=LiftOf(Hit);
    if(Lift<=.001f){Body(P);return;}
    const float U=Layout.U;
    if(bFace)
    {
        // The ground it left.
        TArray<FVector2D> Shade=RoundRect(FBox2D(Box.Min+FVector2D(2.f,6.f)*U,Box.Max+FVector2D(2.f,6.f)*U),8.f*U);
        P.Fill(Shade,LDBroadcast::Ink.CopyWithNewOpacity(.45f*Lift));
    }
    PaintMoved(P,Box.GetCenter(),RaisedBy(Box,Hit,Rise,bFace),[&](FPainter& Q)
    {
        Body(Q);
        if(!bFace){return;}
        Glass::Rim(Q,Box,U,3.f,LDBroadcast::White.CopyWithNewOpacity(Lift),8.f);
        if(Hit==Lifted.Hit)
        {
            const LDUIPaint::FContext Fx=FxOver(Q);
            LDFx::Sheen(Fx,Fx.Layer,Grow(Box,-2.f*U),UiNow()-Lifted.At,LDInk::Light(.32f),.4,true);
        }
    });
}
void ULDWorkshop::NotePick(const FGuid& Offer,int32 Option,const FBox2D& From)
{
    // A press while a request is in flight is refused: the card on its way keeps its place.
    if(Choices.IsValid()&&Choices->HasPendingRequest()){return;}
    Sent=FSent();
    Sent.Offer=Offer;Sent.Option=Option;Sent.From=From;Sent.At=UiNow();
}
FBox2D ULDWorkshop::HomeOf(int32 Host) const
{
    const float U=Layout.U;
    if(Host==INDEX_NONE)
    {
        // The library's tab.
        const FBoxHit* Library=Layout.Boxes.FindByPredicate([](const FBoxHit& Each){return Each.Hit==FHit{EHit::Tab,INDEX_NONE,int32(ETab::Library)};});
        if(!Library){return FBox2D(ForceInit);}
        const FVector2D At(Library->Box.Min.X+20.f*U,Library->Box.GetCenter().Y);
        return Grow(FBox2D(At,At),13.f*U);
    }
    if(!Layout.Rows.IsValidIndex(Host)||!Layout.Rows[Host].bIsValid){return FBox2D(ForceInit);}
    const FBox2D& Row=Layout.Rows[Host];
    return BoxAt(Row.Min+FVector2D(ContentX,8.f)*U,FVector2D(StripTile,StripTile)*U);
}
FBox2D ULDWorkshop::PlaceOf(FName Key,int32 Host) const
{
    for(const FBoxHit& Each:Layout.Boxes)
    {
        if(Host==INDEX_NONE)
        {
            if(Each.Hit.Kind==EHit::Hand&&Ring.Hand.IsValidIndex(Each.Hit.Index)&&Ring.Hand[Each.Hit.Index].Keys.Contains(Key)){return LibraryTile(Each.Box,Layout.U);}
        }
        else if(Each.Hit.Kind==EHit::Installed&&Each.Hit.Host==Host&&Ring.Hosts.IsValidIndex(Host)&&Ring.Hosts[Host].Cards.IsValidIndex(Each.Hit.Index)
            &&Ring.Hosts[Host].Cards[Each.Hit.Index].Keys.Contains(Key)){return Each.Box;}
    }
    return HomeOf(Host);
}
float ULDWorkshop::Landing(const TArray<FName>& Keys) const
{
    const double Now=UiNow();
    for(const FFlight& Each:Flights)
    {
        if(Now-Each.At>=FlightTime&&Keys.Contains(Each.Key)){return LDTween::Progress(Now-Each.At-FlightTime,LDHUDStyle::MotionPulse,LDTween::ECurve::EaseOut);}
    }
    return 1.f;
}
void ULDWorkshop::TrackMoves(const FView& Before)
{
    const double Now=UiNow();
    const float U=Layout.U;
    const auto BoxOf=[this](const FHit& Hit)
    {
        const FBoxHit* Found=Layout.Boxes.FindByPredicate([&Hit](const FBoxHit& Each){return Each.Hit==Hit;});
        return Found?Found->Box:FBox2D(ForceInit);
    };
    // Where every owned copy was: its tile, or its row or the library's tab when it was not on screen.
    struct FWas{int32 Host;FBox2D Box;};
    TMap<FName,FWas> Was;
    for(int32 Host=0;Host<Before.Hosts.Num();++Host)
    {
        for(int32 Index=0;Index<Before.Hosts[Host].Cards.Num();++Index)
        {
            const FBox2D Box=BoxOf(FHit{EHit::Installed,Host,Index});
            for(const FName Key:Before.Hosts[Host].Cards[Index].Keys){Was.Add(Key,FWas{Host,Box.bIsValid?Box:HomeOf(Host)});}
        }
    }
    for(int32 Index=0;Index<Before.Hand.Num();++Index)
    {
        const FBox2D Box=BoxOf(FHit{EHit::Hand,INDEX_NONE,Index});
        for(const FName Key:Before.Hand[Index].Keys){Was.Add(Key,FWas{INDEX_NONE,Box.bIsValid?LibraryTile(Box,U):HomeOf(INDEX_NONE)});}
    }
    // The batches that left, and the new card's starting place: the option taken or the item bought.
    FName Gained;
    FBox2D GainedFrom(ForceInit);
    for(const FBoxHit& Each:Layout.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Option||!Shown.IsValidIndex(Each.Hit.Host)||!Before.Batches.IsValidIndex(Shown[Each.Hit.Host])){continue;}
        const FBatch& Batch=Before.Batches[Shown[Each.Hit.Host]];
        if(!Batch.Options.IsValidIndex(Each.Hit.Index)||Ring.Batches.ContainsByPredicate([&Batch](const FBatch& Live){return Live.Offer==Batch.Offer;})){continue;}
        FGhost& Ghost=Ghosts.AddDefaulted_GetRef();
        Ghost.Option=Batch.Options[Each.Hit.Index];Ghost.Box=Each.Box;Ghost.At=Now;
        const int32 Place=Each.Hit.Host-(BatchPages.IsValidIndex(BatchPage)?BatchPages[BatchPage]:0);
        Ghost.bOpen=Layout.Batches.IsValidIndex(Place)&&float(Layout.Batches[Place].GetSize().Y)>FoldedBatch*U+1.f;
        Ghost.bTaken=Sent.Offer==Batch.Offer&&Sent.Option==Each.Hit.Index;
        if(Ghost.bTaken)
        {
            Gained=Ghost.Option.Id;
            GainedFrom=Sent.From.bIsValid?Sent.From:OptionTile(Each.Box,Ghost.bOpen,U);
        }
    }
    bool bRestocked=false;
    for(const FShopItem& Item:Ring.Shop)
    {
        const int32 Old=Before.Shop.IndexOfByPredicate([&Item](const FShopItem& Each){return Each.Slot==Item.Slot;});
        if(!Item.bSold){SoldAt.Remove(Item.Slot);}
        if(Old==INDEX_NONE){continue;}
        if(Before.Shop[Old].Id!=Item.Id){bRestocked=true;continue;}
        if(!Item.bSold||Before.Shop[Old].bSold){continue;}
        SoldAt.Add(Item.Slot,Now);
        if(const FBox2D Box=BoxOf(FHit{EHit::Shop,INDEX_NONE,Old});Box.bIsValid&&!Item.Id.IsNone()){Gained=Item.Id;GainedFrom=ShelfTile(Box,U);}
    }
    if(bRestocked&&Tab==ETab::Shop){OldShelf=Before.Shop;ShelfAt=Now;}
    // A5: the rerolled batch left and one batch no earlier view held took its place: that one is the redraw.
    if(RerollSent.IsValid())
    {
        const auto Holds=[](const FView& View,const FGuid& Offer){return View.Batches.ContainsByPredicate([&Offer](const FBatch& Each){return Each.Offer==Offer;});};
        const int32 OldAt=Before.Batches.IndexOfByPredicate([this](const FBatch& Each){return Each.Offer==RerollSent;});
        if(OldAt!=INDEX_NONE&&!Holds(Ring,RerollSent))
        {
            for(const FBatch& Live:Ring.Batches)
            {
                if(Holds(Before,Live.Offer)){continue;}
                RedrawnOffer=Live.Offer;RedrawnOld=Before.Batches[OldAt].Options;RedrawnAt=Now;
                if(Live.Options.ContainsByPredicate([](const FOption& Each){return Each.Radar.Kind==ERadar::Completes;}))
                {LDWidgets::PlayCue(this,ELDAudioCue::UIRecipe);}
                break;
            }
            RerollSent.Invalidate();
        }
        else if(OldAt==INDEX_NONE){RerollSent.Invalidate();}
    }
    const auto Fly=[&](const FCard& Card,int32 Host)
    {
        for(const FName Key:Card.Keys)
        {
            FBox2D From(ForceInit);
            if(const FWas* Old=Was.Find(Key))
            {
                if(Old->Host==Host){continue;}
                From=Sent.Key==Key&&Sent.From.bIsValid&&Now-Sent.At<SentMemory?Sent.From:Old->Box;
            }
            else if(!Gained.IsNone()&&Card.Definition==Gained){From=GainedFrom;Gained=NAME_None;}
            if(!From.bIsValid||Flights.Num()>=MostFlights){continue;}
            FFlight& Flight=Flights.AddDefaulted_GetRef();
            Flight.Key=Key;Flight.Definition=Card.Definition;Flight.IconId=Card.IconId;Flight.Name=Card.Name;Flight.Form=Card.Form;
            Flight.Host=Host;Flight.From=From;Flight.At=Now;
        }
    };
    for(int32 Host=0;Host<Ring.Hosts.Num();++Host){for(const FCard& Card:Ring.Hosts[Host].Cards){Fly(Card,Host);}}
    for(const FCard& Card:Ring.Hand){Fly(Card,INDEX_NONE);}
}
void ULDWorkshop::TickMoves()
{
    const double Now=UiNow();
    // Arriving points knock the chip as they land.
    for(FFly& Each:Flies)
    {
        if(Now-Each.At<FlyTime){continue;}
        Each.bLanded=true;
        if(!IsOpen()){KnockFieldChip();}
    }
    Flies.RemoveAll([](const FFly& Each){return Each.bLanded;});
    const float Quiet=bChipQuiet&&Focus().Kind!=EHit::Chip?1.f:0.f;
    if(ChipDim.To!=Quiet){ChipDim.Retarget(Quiet,Now,Quiet>0.f?ChipWakeTime:ChipDimTime,LDTween::ECurve::EaseOut);}
    Flights.RemoveAll([Now](const FFlight& Each){return Now-Each.At>=FlightTime+LandTime;});
    Ghosts.RemoveAll([Now](const FGhost& Each){return Now-Each.At>=GhostTime;});
    if(ShelfAt>=0.&&Now-ShelfAt>=FlipTime+FlipStagger*Ring.Shop.Num()){ShelfAt=-1.;OldShelf.Reset();}
    if(RedrawnAt>=0.&&Now-RedrawnAt>=RedrawTime+RedrawStagger*RedrawnOld.Num()+RedrawSweep+.1){RedrawnAt=-1.;RedrawnOld.Reset();}
    for(FRecipeRun& Each:RecipeRuns)
    {
        if(Each.bCued||(IsOpen()&&Now<Each.At+TurnDelay)){continue;}
        Each.bCued=true;
        LDWidgets::PlayCue(this,ELDAudioCue::UIRecipe);
    }
    RecipeRuns.RemoveAll([this,Now](const FRecipeRun& Each)
    {return Each.bCued&&Each.Held<0.&&(!IsOpen()||Now>=Each.At+RecipeTime);});
}
float ULDWorkshop::PriceShake(int32 ShopSlot) const
{return ShakeAt>=0.&&ShakeSlot==ShopSlot?LDMotion::ShakeOffset(UiNow()-ShakeAt,ShakeTime,7.f*Layout.U):0.f;}
int64 ULDWorkshop::RolledUnspent() const{return FMath::RoundToInt64(UnspentRoll.Advance(double(Ring.Unspent),UiNow(),16.));}
int32 ULDWorkshop::CardStatShown() const
{
    if(!IsOpen()||!Latest.Content||Latest.bReadOnly){return INDEX_NONE;}
    const FHit Over=bDragging?DraggedOption:Focus();
    FName Card;
    if(const FOption* Option=OptionOf(Over)){Card=Option->Id;}
    // A held installed card already counts; only a library copy would add its point.
    else if(const FCard* Held=Ring.Hand.FindByPredicate([this](const FCard& Each){return !Selected.IsNone()&&Each.Keys.Contains(Selected);})){Card=Held->Definition;}
    else if(Over.Kind==EHit::Hand&&Ring.Hand.IsValidIndex(Over.Index)){Card=Ring.Hand[Over.Index].Definition;}
    else if(Over.Kind==EHit::Shop&&Ring.Shop.IsValidIndex(Over.Index)&&!Ring.Shop[Over.Index].bSold){Card=Ring.Shop[Over.Index].Id;}
    if(Card.IsNone()){return INDEX_NONE;}
    const FString StatId=LDHUD::CardStatId(Latest.Content,Card);
    return StatId.IsEmpty()?INDEX_NONE:Latest.Content->StatsInDesignOrder().IndexOfByPredicate([&StatId](const FLDDemoStatDefinition* Each){return Each&&Each->Id==StatId;});
}
const LDHUD::FStatSheet* ULDWorkshop::PreviewSheet() const
{
    const FLDDemoContentSnapshot* Snapshot=SnapshotOf();
    if(!Snapshot||!Latest.Content||!View0.bValid||!IsOpen()){return nullptr;}
    const FHit Over=Focus();
    const bool bCell=Over.Kind==EHit::Stat;
    const int32 Stat=bCell?Over.Index:CardStatShown();
    const TArray<const FLDDemoStatDefinition*> StatDefs=Latest.Content->StatsInDesignOrder();
    if(!StatDefs.IsValidIndex(Stat)||!StatDefs[Stat]){return nullptr;}
    const int32 Step=bCell?RingAllocateStep(Stat):1;
    // Kept like the sheet itself (Sheet), for one stat and step.
    const int64 Second=(Latest.NowMs>=0?Latest.NowMs:Latest.Combat?Latest.Combat->AsOfMs:0)/250;
    const uint64 Revision=Latest.Combat?uint64(Latest.Combat->Revision):0;
    if(PreviewSheetStat!=Stat||PreviewSheetStep!=Step||PreviewSheetModel!=ModelSerial||PreviewSheetRevision!=Revision||PreviewSheetSecond!=Second)
    {
        PreviewSheetStat=Stat;PreviewSheetStep=Step;PreviewSheetModel=ModelSerial;PreviewSheetRevision=Revision;PreviewSheetSecond=Second;
        PreviewSheetMemo=LDHUD::FStatSheet();
        const FName Id(*StatDefs[Stat]->Id);
        const int32 Owned=LDHUD::StatPointsOf(View0,Id);
        const auto After=LDHUD::StatHoverPreview(*StatDefs[Stat],Owned,Step,1,false,Latest.Attributes,*Latest.Content,Snapshot,&View0,Latest.Combat);
        if(!After.AfterAttributes.IsEmpty())
        {
            FLDProgressionView With=View0;
            With.StatPoints.RemoveAll([Id](const auto& Each){return Each.StatId==Id;});
            auto& Added=With.StatPoints.AddDefaulted_GetRef();
            Added.StatId=Id;Added.Points=Owned+Step;
            PreviewSheetMemo=LDHUD::StatSheet(*Snapshot,With,Latest.Combat,After.AfterAttributes,Latest.NowMs);
        }
    }
    return PreviewSheetMemo.bValid?&PreviewSheetMemo:nullptr;
}
void ULDWorkshop::PaintMoves(FPainter& P) const
{
    const float U=Layout.U,F=Layout.F;
    const double Now=UiNow();
    for(const FGhost& Each:Ghosts)
    {
        const float T=float((Now-Each.At)/GhostTime);
        if(T<0.f||T>=1.f){continue;}
        const float Saved=P.Opacity;
        // The taken one fades where it was; the others fall away.
        P.Opacity*=Each.bTaken?FMath::Square(1.f-T):1.f-T;
        const double Swell=Each.bTaken?1.+.05*T:1.;
        const FWidgetTransform By(FVector2D(0.,Each.bTaken?0.:54.*U*T*T),FVector2D(Swell,Swell),FVector2D::ZeroVector,0.f);
        PaintMoved(P,Each.Box.GetCenter(),By,[&](FPainter& Q){PaintOption(Q,Each.Box,Each.Option,Each.bOpen,Each.bTaken);});
        P.Opacity=Saved;
    }
    for(const FFlight& Each:Flights)
    {
        const FBox2D To=PlaceOf(Each.Key,Each.Host);
        if(!To.bIsValid){continue;}
        const double Age=Now-Each.At;
        if(Age>=FlightTime)
        {
            const LDUIPaint::FContext Fx=FxOver(P);
            LDFx::Burst(Fx,Fx.Layer,To,LDBroadcast::White,Age-FlightTime,1.7f,LandTime,3.f*U);
            continue;
        }
        const float T=FMath::SmoothStep(0.f,1.f,float(Age/FlightTime));
        const FVector2D A=Each.From.GetCenter(),B=To.GetCenter();
        const float Lift=FMath::Clamp(float(FVector2D::Distance(A,B))*.16f,16.f*U,90.f*U);
        // A white line draws out behind it, from the place it left.
        TArray<FVector2D> Trail;
        for(int32 Point=0;Point<=10;++Point){Trail.Add(LDFx::Flight(A,B,T*.1f*Point,Lift));}
        P.Stroke(Trail,3.f*U,LDBroadcast::White.CopyWithNewOpacity(.85f*(1.f-T*T)));
        const FVector2D At=Trail.Last();
        const FBox2D Picture(At-Each.From.GetExtent(),At+Each.From.GetExtent());
        const float Scale=float(FMath::Lerp(1.,To.GetSize().X/FMath::Max(1.,Each.From.GetSize().X),double(T)))*(1.f+.22f*FMath::Sin(T*UE_PI));
        PaintMoved(P,At,ScaledBy(Scale),[&](FPainter& Q){PaintTile(Q,Picture,Each.IconId,Each.Name,Each.Form,Each.Definition,ETile::Hot);});
    }
}
const ULDWorkshop::FRecipeRun* ULDWorkshop::RecipeRunOf(int32 Host) const
{return RecipeRuns.FindByPredicate([Host](const FRecipeRun& Each){return Each.Host==Host;});}
double ULDWorkshop::RecipeAge(int32 Host) const
{
    const FRecipeRun* Run=RecipeRunOf(Host);
    return !Run?RecipeTime:Run->Held>=0.?Run->Held:UiNow()-Run->At;
}
void ULDWorkshop::PinRecipe(int32 Host,double Age)
{
    RecipeRuns.RemoveAll([Host](const FRecipeRun& Each){return Each.Host==Host;});
    if(Age<0.||!Ring.Hosts.IsValidIndex(Host)){return;}
    FRecipeRun& Run=RecipeRuns.AddDefaulted_GetRef();
    Run.Host=Host;Run.At=UiNow()-Age;Run.Held=Age;Run.bCued=true;
    Run.OldIcon=LDHUD::DeliveryPlaceholderIcon(Ring.Hosts[Host].Mode);Run.OldName=LDHUD::DeliveryName(Ring.Hosts[Host].Mode);
}
bool ULDWorkshop::IsMarked(FName Card) const
{
    if(MarkedRecipe.IsNone()){return false;}
    const LDRecipeView::FEntry* Entry=Ring.Recipes.FindByPredicate([this](const LDRecipeView::FEntry& Each){return Each.Id==MarkedRecipe;});
    return Entry&&Entry->Cards.ContainsByPredicate([Card](const LDRecipeView::FNeed& Need){return Need.Card==Card;});
}
void ULDWorkshop::PaintRecipes(FPainter& P) const
{
    const float U=Layout.U,F=Layout.F;
    for(const FBoxHit& Each:Layout.Boxes)
    {
        if(Each.Hit.Kind!=EHit::Recipe||!Ring.Recipes.IsValidIndex(Each.Hit.Index)){continue;}
        const LDRecipeView::FEntry& Entry=Ring.Recipes[Each.Hit.Index];
        const FBox2D& Box=Each.Box;
        const bool bFormed=Entry.Host!=INDEX_NONE,bNear=!bFormed&&Entry.Missing<=1,bPicked=Entry.Id==MarkedRecipe;
        const FLinearColor Ink=bFormed?RecipeGold:bNear?Glass::Ember:Glass::Dim;
        Glass::Panel(P,Box,U,Focus()==Each.Hit?.6f:0.f,6.f);
        if(bFormed){P.Fill(RectOf(Grow(Box,-1.f*U)),RecipeGold.CopyWithNewOpacity(.08f));}
        P.Fill(RectOf(FBox2D(FVector2D(Box.Min.X,Box.Min.Y+6.f*U),FVector2D(Box.Min.X+4.f*U,Box.Max.Y-6.f*U))),Ink);
        if(bPicked){Glass::Rim(P,Box,U,2.f,RecipeGold,6.f);}
        const FBox2D Icon=BoxAt(Box.Min+FVector2D(14.f,10.f)*U,FVector2D(58.f,58.f)*U);
        const float Saved=P.Opacity;
        if(!bFormed&&!bNear){P.Opacity*=.5f;}
        PaintSkillIcon(P,Icon,Entry.IconId,Entry.Name,U);
        P.Opacity=Saved;
        if(bFormed){Glass::Rim(P,Icon,U,1.5f,RecipeGold,6.f);}
        // The cards it asks for, the missing ones in dashed squares, right-aligned under the state.
        const float CardStep=(RecipeCard+6.f)*U,Right=float(Box.Max.X)-12.f*U;
        const float CardsX=Right-Entry.Cards.Num()*CardStep+6.f*U;
        for(int32 Index=0;Index<Entry.Cards.Num();++Index)
        {
            const LDRecipeView::FNeed& Need=Entry.Cards[Index];
            const FBox2D Square=BoxAt(FVector2D(CardsX+Index*CardStep,Box.Max.Y-(RecipeCard+8.f)*U),FVector2D(RecipeCard,RecipeCard)*U);
            UTexture2D* Picture=LDUIIcons::IsPendingArt(Need.IconId)?nullptr:LDUIIcons::Find(Need.IconId);
            if(!Need.bHeld){P.Opacity=Saved*.4f;}
            if(Picture){P.Image(Picture,Need.bHeld?Square:Grow(Square,-4.f*U));}
            else{P.Text(Need.Name.Left(1),Square.GetCenter(),Face(EFace::Heavy,20.f,F),Glass::Ice,FVector2D(.5,.5));}
            P.Opacity=Saved;
            if(!Need.bHeld){P.Dashed(RectOf(Square),1.5f*U,5.f*U,4.f*U,bNear?Glass::Ember:Glass::Dim,true);}
            // A card that must hold one element wears it; one on the shelf says so.
            if(Need.Element!=ELDDemoElement::None)
            {
                if(UTexture2D* Mark=LDUIIcons::Find(LDUIIcons::ElementIcon(uint8(Need.Element)))){P.Image(Mark,BoxAt(Square.Max-FVector2D(17.f,17.f)*U,FVector2D(18.f,18.f)*U));}
            }
            if(Need.bOnSale)
            {
                const FSlateFontInfo Font=Face(EFace::Bold,12.f,F);
                const FBox2D Chip=BoxAt(FVector2D(Square.GetCenter().X-(WidthOf(TEXT("在售"),Font)+8.f*U)*.5f,Square.Min.Y-7.f*U),FVector2D(WidthOf(TEXT("在售"),Font)+8.f*U,16.f*U));
                P.Fill(RectOf(Chip),Glass::Ember);
                P.Text(TEXT("在售"),Chip.GetCenter(),Font,LDBroadcast::Ink,FVector2D(.5,.5));
            }
        }
        // The state on the first line's right end, then the name and the sentence on two lines.
        const FString HostKey=Ring.Hosts.IsValidIndex(Entry.Host)?(Entry.Host==0?FString(TEXT("本体")):Ring.Hosts[Entry.Host].Key):FString();
        const FString State=bFormed?TEXT("已成 · ")+HostKey:Entry.Missing==0?FString(TEXT("牌齐了")):FString::Printf(TEXT("差 %d 张"),Entry.Missing);
        const FSlateFontInfo StateFont=Face(EFace::Bold,15.f,F);
        P.Text(State,FVector2D(Right,Box.Min.Y+13.f*U),StateFont,Ink,FVector2D(1.,.5));
        const float X=float(Icon.Max.X)+12.f*U,Mid=float(Box.Min.Y)+17.f*U;
        const FSlateFontInfo NameFont=Face(EFace::Heavy,20.f,F);
        const float NameW=float((bFormed?PaintItalic(P,Entry.Name,FVector2D(X,Mid),NameFont,RecipeGold,FVector2D(0.,.5))
            :P.Text(Entry.Name,FVector2D(X,Mid),NameFont,bNear?Glass::Ice:Glass::Mist,FVector2D(0.,.5))).X);
        if(!Entry.Place.IsEmpty()){P.Text(Entry.Place,FVector2D(X+NameW+8.f*U,Mid+1.f*U),Face(EFace::Regular,14.f,F),Glass::Dim,FVector2D(0.,.5));}
        const FSlateFontInfo EffectFont=Face(EFace::Regular,14.f,F);
        const TArray<FString> Lines=LDRingPaint::Wrap(Entry.Effect,EffectFont,CardsX-12.f*U-X,2);
        for(int32 Line=0;Line<Lines.Num();++Line){P.Text(Lines[Line],FVector2D(X,Box.Min.Y+(34.f+Line*19.f)*U),EffectFont,Glass::Mist);}
    }
}
void ULDWorkshop::PaintRecipeEdge(FPainter& P,int32 Host) const
{
    if(!Ring.Hosts.IsValidIndex(Host)||Ring.Hosts[Host].Recipes.IsEmpty()||!Layout.Rows.IsValidIndex(Host)||!Layout.Rows[Host].bIsValid){return;}
    const float U=Layout.U;
    const double Age=RecipeAge(Host);
    if(Age<0.){return;}
    const float Drawn=FMath::SmoothStep(0.f,1.f,float(Age/TraceTime));
    const TArray<FVector2D> Edge=PathTo(RoundRect(Layout.Rows[Host],8.f*U),Drawn);
    // Bright while it draws, then it settles to the quiet edge a recipe keeps.
    const float Bright=1.f-LDTween::Progress(Age-TraceTime,RecipeTime-TraceTime,LDTween::ECurve::EaseOut);
    if(Bright>0.f){P.Stroke(Edge,6.f*U,RecipeGold.CopyWithNewOpacity(.22f*Bright));}
    P.Stroke(Edge,FMath::Lerp(1.25f,2.f,Bright)*U,RecipeGold.CopyWithNewOpacity(FMath::Lerp(.5f,1.f,Bright)));
    if(Drawn>0.f&&Drawn<1.f&&!Edge.IsEmpty())
    {
        const LDUIPaint::FContext Fx=FxOver(P);
        LDFx::Orb(Fx,Fx.Layer,Edge.Last(),RecipeGold,3.f*U);
    }
}
void ULDWorkshop::PaintRecipeLinks(FPainter& P) const
{
    const float U=Layout.U;
    const double Now=UiNow();
    const bool bHolding=bDragging||!Selected.IsNone();
    for(int32 Host=0;Host<Ring.Hosts.Num();++Host)
    {
        const double Lit=RecipeRunOf(Host)?RecipeAge(Host)-LinkDelay:RecipeTime;
        if(Lit<0.){continue;}
        for(int32 Formed=0;Formed<Ring.Hosts[Host].Recipes.Num();++Formed)
        {
            TArray<FBox2D> Tiles;
            for(const FBoxHit& Each:Layout.Boxes)
            {
                if(Each.Hit.Kind==EHit::Installed&&Each.Hit.Host==Host&&Ring.Hosts[Host].Recipes[Formed].Cards.Contains(Each.Hit.Index)){Tiles.Add(Each.Box);}
            }
            if(Tiles.IsEmpty()){continue;}
            Tiles.Sort([](const FBox2D& A,const FBox2D& B){return A.Min.X<B.Min.X;});
            // A new shape every 70 ms; it flares as it lights and for a fifth of a second now and then, and idles thin between.
            const int64 Beat=int64(Now/LinkBeat)+Host*7+Formed*13;
            const bool bHot=Lit<.5||Beat%24<3;
            FRandomStream Shape(int32(Beat&0x7fffffff)*31+Host*131+Formed*17);
            const float Alpha=(bHolding?.35f:1.f)*(bHot?1.f:.62f+.3f*Shape.FRand());
            for(const FBox2D& Tile:Tiles)
            {
                Glass::Rim(P,Grow(Tile,1.5f*U),U,1.5f,RecipeGold.CopyWithNewOpacity(.85f*(bHolding?.35f:1.f)),4.f);
                // A spark that crawls round the tile's edge.
                const TArray<FVector2D> Round=RoundRect(Grow(Tile,2.f*U),5.f*U);
                const int32 From=Shape.RandRange(0,Round.Num()-1),Count=bHot?9:6;
                TArray<FVector2D> Crawl;
                for(int32 Point=0;Point<Count;++Point)
                {Crawl.Add(Round[(From+Point)%Round.Num()]+FVector2D(Shape.FRandRange(-2.f,2.f),Shape.FRandRange(-2.f,2.f))*U);}
                P.Stroke(Crawl,(bHot?2.f:1.4f)*U,RecipePale.CopyWithNewOpacity(Alpha));
            }
            // From the top of one card to the next, arching over the gap and any card between.
            for(int32 Index=0;Index+1<Tiles.Num();++Index)
            {
                const FVector2D A(Tiles[Index].GetCenter().X,Tiles[Index].Min.Y+3.f*U),B(Tiles[Index+1].GetCenter().X,Tiles[Index+1].Min.Y+3.f*U);
                const int32 Steps=FMath::Clamp(int32((B.X-A.X)/(7.f*U)),6,16);
                TArray<FVector2D> Path;
                for(int32 Point=0;Point<=Steps;++Point)
                {
                    const float T=float(Point)/Steps,Swell=FMath::Sin(T*UE_PI);
                    Path.Add(FMath::Lerp(A,B,double(T))+FVector2D(0.,(-7.f*Swell+Shape.FRandRange(-1.f,1.f)*(bHot?4.5f:2.8f)*Swell)*U));
                }
                PaintBolt(P,Path,bHot,Alpha,U);
                // A short branch that jumps off it.
                if(bHot||Shape.FRand()<.3f)
                {
                    const FVector2D Root=Path[Shape.RandRange(1,Steps-1)];
                    const float Side=Shape.FRand()<.5f?-1.f:1.f;
                    P.Stroke({Root,Root+FVector2D(4.f*Side,-4.f)*U,Root+FVector2D(6.f*Side,-(bHot?11.f:7.f))*U},1.2f*U,RecipePale.CopyWithNewOpacity(Alpha));
                }
                const LDUIPaint::FContext Fx=FxOver(P);
                LDFx::Orb(Fx,Fx.Layer,A,RecipeGold,(bHot?3.4f:2.2f)*U);
                LDFx::Orb(Fx,Fx.Layer,B,RecipeGold,(bHot?3.4f:2.2f)*U);
            }
        }
    }
}

const TArray<LDRecipeView::FJoin>* ULDWorkshop::ShownJoins(bool& bOutHeld) const
{
    bOutHeld=bDragging||!Selected.IsNone();
    if(!IsOpen()||Latest.bReadOnly||Latest.bVeiled){return nullptr;}
    if(const FOption* Option=bDragging?OptionOf(DraggedOption):nullptr){return &Option->Joins;}
    if(const FCard* Held=SelectedCard()){return &Held->Joins;}
    if(bOutHeld){return nullptr;}
    const FHit Over=Focus();
    if(const FOption* Option=Over.Kind==EHit::Option?OptionOf(Over):nullptr){return &Option->Joins;}
    if(Over.Kind==EHit::Hand&&Ring.Hand.IsValidIndex(Over.Index)){return &Ring.Hand[Over.Index].Joins;}
    if(Over.Kind==EHit::Shop&&Ring.Shop.IsValidIndex(Over.Index)){return &Ring.Shop[Over.Index].Joins;}
    return nullptr;
}
void ULDWorkshop::TrackJoin()
{
    bool bHeld=false;
    const TArray<LDRecipeView::FJoin>* Joins=ShownJoins(bHeld);
    const int32 Over=bHeld&&Joins&&!Joins->IsEmpty()?HeldOver():INDEX_NONE;
    FName Definition;
    const bool bForms=Over>=0&&(HeldTargets(Definition)&(1u<<Over))!=0
        &&Joins->ContainsByPredicate([Over](const LDRecipeView::FJoin& Each){return Each.Host==Over;});
    const int32 Next=bForms?Over:INDEX_NONE;
    if(Next==JoinOver){return;}
    JoinOver=Next;JoinOverAt=UiNow();
    if(Next!=INDEX_NONE){LDWidgets::PlayCue(this,ELDAudioCue::UIHover);}
}
void ULDWorkshop::PaintJoinMark(FPainter& P,const FBox2D& Box,const FBox2D& Badge,float Radius,const TArray<LDRecipeView::FJoin>& Joins) const
{
    if(Joins.IsEmpty()){return;}
    const float U=Layout.U;
    const float Lap=float(FMath::Fmod(UiNow(),JoinLap)/JoinLap);
    const float Breath=.5f+.5f*FMath::Sin(Lap*UE_TWO_PI);
    const TArray<FVector2D> Edge=RoundRect(Box,Radius*U);
    P.Stroke(Edge,6.f*U,RecipeGold.CopyWithNewOpacity(.12f+.14f*Breath));
    P.Stroke(Edge,1.75f*U,RecipeGold.CopyWithNewOpacity(.85f));
    // The light that runs round it, its tail fading behind.
    constexpr int32 Tail=10;
    const auto At=[&](int32 Step){return PathTo(Edge,FMath::Frac(Lap+.8f+.2f*float(Step)/Tail)).Last();};
    FVector2D Last=At(0);
    for(int32 Step=1;Step<=Tail;++Step)
    {
        const FVector2D Next=At(Step);
        P.Stroke({Last,Next},3.f*U,RecipePale.CopyWithNewOpacity(float(Step)/Tail));
        Last=Next;
    }
    {
        const LDUIPaint::FContext Fx=FxOver(P);
        LDFx::Orb(Fx,Fx.Layer,Last,RecipeGold,3.f*U);
    }
    TArray<FVector2D> Back=RoundRect(Grow(Badge,1.5f*U),4.f*U);Back.Pop();
    P.Fill(Back,LDBroadcast::Ink);
    if(UTexture2D* Picture=LDUIIcons::Find(Joins[0].Recipe.IconId)){P.Image(Picture,Badge);}
    Glass::Rim(P,Grow(Badge,1.5f*U),U,1.25f,RecipeGold,4.f);
}
void ULDWorkshop::PaintJoins(FPainter& P,FVector2D From) const
{
    bool bHeld=false;
    const TArray<LDRecipeView::FJoin>* Joins=ShownJoins(bHeld);
    if(!Joins||Joins->IsEmpty()){return;}
    const float U=Layout.U;
    const double Now=UiNow();
    const float Breath=.5f+.5f*FMath::Sin(float(FMath::Frac(Now))*UE_TWO_PI);
    for(int32 Host=0;Host<Ring.Hosts.Num();++Host)
    {
        TSet<int32> Faces;
        for(const LDRecipeView::FJoin& Each:*Joins){if(Each.Host==Host){Faces.Append(Each.Recipe.Cards);}}
        if(Faces.IsEmpty()||!Layout.Rows.IsValidIndex(Host)||!Layout.Rows[Host].bIsValid){continue;}
        const FBox2D& Row=Layout.Rows[Host];
        TArray<FBox2D> Tiles;
        for(const FBoxHit& Each:Layout.Boxes)
        {
            if(Each.Hit.Kind==EHit::Installed&&Each.Hit.Host==Host&&Faces.Contains(Each.Hit.Index)){Tiles.Add(Each.Box);}
        }
        for(const FBox2D& Tile:Tiles)
        {
            P.Stroke(RoundRect(Grow(Tile,2.f*U),5.f*U),7.f*U,RecipeGold.CopyWithNewOpacity(.16f+.2f*Breath));
            Glass::Rim(P,Grow(Tile,1.5f*U),U,2.f,RecipeGold,4.f);
        }
        if(!bHeld||JoinOver!=Host){continue;}
        // Over the row: its edge is drawn in gold, a wash rises with it, and lightning strikes from the card to its partners.
        const double Age=Now-JoinOverAt;
        const float Rise=FMath::SmoothStep(0.f,1.f,float(Age/JoinTrace));
        TArray<FVector2D> Wash=RoundRect(Row,8.f*U);
        const TArray<FVector2D> Edge=PathTo(Wash,Rise);
        Wash.Pop();
        P.Fill(Wash,RecipeGold.CopyWithNewOpacity((.07f+.06f*Breath)*Rise));
        P.Stroke(Edge,8.f*U,RecipeGold.CopyWithNewOpacity(.2f+.12f*Breath));
        P.Stroke(Edge,2.5f*U,RecipeGold);
        // A partner folded behind +N: the strike goes to the skill's icon.
        if(Tiles.IsEmpty()){Tiles.Add(BoxAt(FVector2D(Row.Min.X+ContentX*U,Row.Min.Y+8.f*U),FVector2D(44.f,44.f)*U));}
        const int64 Beat=int64(Now/LinkBeat)+Host*7;
        const bool bHot=Age<.45||Beat%12<3;
        FRandomStream Shape(int32(Beat&0x7ffffff)*31+Host*131);
        for(const FBox2D& Tile:Tiles)
        {
            const FVector2D To=Tile.GetCenter();
            const double Length=FVector2D::Distance(From,To);
            if(Length<1.){continue;}
            const FVector2D Side=FVector2D(-(To-From).Y,(To-From).X)/Length;
            const int32 Steps=FMath::Clamp(int32(Length/(16.f*U)),5,26);
            for(int32 Strand=0;Strand<(bHot?2:1);++Strand)
            {
                TArray<FVector2D> Path;
                for(int32 Point=0;Point<=Steps;++Point)
                {
                    const float T=float(Point)/Steps,Swell=FMath::Sin(T*UE_PI);
                    Path.Add(FMath::Lerp(From,To,double(T))+Side*double(Shape.FRandRange(-1.f,1.f)*(bHot?11.f:7.f)*Swell*U));
                }
                PaintBolt(P,Path,bHot&&Strand==0,Strand==0?1.f:.5f,U);
            }
            const LDUIPaint::FContext Fx=FxOver(P);
            LDFx::Orb(Fx,Fx.Layer,To,RecipeGold,(bHot?5.f:3.5f)*U);
            LDFx::Burst(Fx,Fx.Layer,Grow(Tile,4.f*U),RecipeGold,Age-.06,1.4f,.5f,2.5f*U);
        }
    }
}

int32 ULDWorkshop::PaintGround(const FGeometry& Geometry,FSlateWindowElementList& Elements,int32 Layer) const
{
    if(!Ring.bValid||!Latest.bShown){return Layer;}
    const float Open=OpenAmount();
    if(Open<=0.f){return Layer;}
    // Side scrims (56% at the edge, 34% at 600 design px, clear by 720) and the bottom scrim (58% at the edge, clear by 320),
    // combined as layers of ink: enough to seat the glass, light enough to keep the world in view; never over a HUD surface
    // (this layer is under them).
    FPainter P(Elements,Geometry,Layer);
    P.Opacity=Open;
    const float U=Layout.U;
    const FVector2D Size=Geometry.GetLocalSize();
    const auto Side=[](float X){return X<600.f?FMath::Lerp(.56f,.34f,X/600.f):X<720.f?FMath::Lerp(.34f,0.f,(X-600.f)/120.f):0.f;};
    const int32 Columns=48;
    TArray<FVector2D> Top,Bottom;
    const int32 Rows=8;
    for(int32 Row=0;Row<Rows;++Row)
    {
        Top.Reset();Bottom.Reset();
        for(int32 Column=0;Column<=Columns;++Column)
        {
            const float X=float(Size.X)*Column/Columns;
            Top.Add(FVector2D(X,float(Size.Y)*Row/Rows));Bottom.Add(FVector2D(X,float(Size.Y)*(Row+1)/Rows));
        }
        P.Band(Top,Bottom,[&](FVector2D At)
        {
            const float Edge0=FMath::Max(Side(float(At.X)/U),Side(float(Size.X-At.X)/U));
            const float Low=FMath::Clamp(.58f*(1.f-float(Size.Y-At.Y)/(320.f*U)),0.f,.58f);
            return LDBroadcast::Ink.CopyWithNewOpacity(1.f-(1.f-Edge0)*(1.f-Low));
        });
    }
    return P.Layer;
}

int32 ULDWorkshop::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    Layer=Super::NativePaint(Args,Geometry,Culling,Elements,Layer,Style,bEnabled);
    if(!Ring.bValid||!Latest.bShown){return Layer;}
    const float Open=OpenAmount();
    if(Open>0.f&&Layout.Left.bIsValid)
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_PaintOpen);
        // Each wing slides from (and back to) its own edge; the tab body slides a little and fades in on a change. Only the
        // drawing moves: the parts keep their places, so a click lands where the part settles.
        const float U=Layout.U;
        const float Slide=(1.f-Open)*SlideBy*U;
        const float TabIn=EaseSince(UiNow(),TabAt,TabTime);
        const FVector2f Size(Geometry.GetLocalSize());
        const FGeometry LeftWing=Geometry.MakeChild(Size,FSlateLayoutTransform(1.f,FVector2f(-Slide,0.f)));
        const FGeometry RightWing=Geometry.MakeChild(Size,FSlateLayoutTransform(1.f,FVector2f(Slide,0.f)));
        const FGeometry TabBody=Geometry.MakeChild(Size,FSlateLayoutTransform(1.f,FVector2f(Slide+(1.f-TabIn)*14.f*U,0.f)));
        int32 Next=Layer;
        {
            FPainter P(Elements,LeftWing,Next);
            P.Opacity=Open;
            PaintWing(P,Layout.Left,U);PaintLeft(P);PaintBreakdown(P);PaintStats(P);PaintInstalled(P);PaintRecipeLinks(P);
            P.Flush();Next=P.Layer;
        }
        {
            FPainter P(Elements,RightWing,Next);
            P.Opacity=Open;
            PaintWing(P,Layout.Right,U,34.f);PaintTabs(P);
            P.Flush();Next=P.Layer;
        }
        {
            FPainter P(Elements,TabBody,Next);
            P.Opacity=Open*TabIn;
            switch(Tab)
            {
            case ETab::Offers: PaintBatches(P);break;
            case ETab::Library: PaintLibrary(P);break;
            case ETab::Shop: PaintShop(P);break;
            case ETab::Stats: PaintSheet(P);break;
            case ETab::Recipes: PaintRecipes(P);break;
            }
            PaintPageBar(P);
            P.Flush();Next=P.Layer;
        }
        FPainter P(Elements,Geometry,Next);
        P.Opacity=Open;
        PaintMoves(P);
        // The held card's place: under the pointer, or on the row a probe pins it over.
        const bool bPinnedAt=bDragging&&Layout.Rows.IsValidIndex(PinnedOver)&&Layout.Rows[PinnedOver].bIsValid;
        const FVector2D HeldAt=bPinnedAt?FVector2D(Layout.Rows[PinnedOver].Max.X-70.f*U,Layout.Rows[PinnedOver].GetCenter().Y)
            :FSlateApplication::IsInitialized()?FVector2D(GetCachedGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos())):PointerLocal;
        PaintJoins(P,HeldAt);
        // The dragged card or option under the pointer.
        if(bDragging&&FSlateApplication::IsInitialized())
        {
            const FCard* Held=SelectedCard();
            const FOption* Option=OptionOf(DraggedOption);
            if(Held||Option)
            {
                const float Z=60.f*U;
                const FBox2D Ghost=BoxAt(HeldAt-FVector2D(Z*.5f,Z*.5f),FVector2D(Z,Z));
                PaintTile(P,Ghost,Held?Held->IconId:Option->IconId,Held?Held->Name:Option->Name,
                    Held?Held->Form:Option->Form,Held?Held->Definition:Option->Id,ETile::Ghost);
                PaintJoinMark(P,Grow(Ghost,3.f*U),BoxAt(Ghost.Max-FVector2D(18.f,18.f)*U,FVector2D(28.f,28.f)*U),6.f,Held?Held->Joins:Option->Joins);
            }
        }
        PaintTree(P);
        if(IsOpen()){PaintCard(P);}
        if(!IsOpen())
        {
            P.Opacity=1.f;
            PaintClosed(P);
        }
        P.Flush();
        return P.Layer;
    }
    FPainter P(Elements,Geometry,Layer);
    if(!IsOpen())
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(LDWorkshop_PaintClosed);
        P.Opacity=1.f;
        PaintClosed(P);
    }
    P.Flush();
    return P.Layer;
}

// ---- the ground layer ----------------------------------------------------------------------------------------------------

TSharedRef<SWidget> ULDWorkshopGround::RebuildWidget()
{
    if(!WidgetTree->RootWidget)
    {
        UCanvasPanel* Root=WidgetTree->ConstructWidget<UCanvasPanel>();
        Root->SetVisibility(ESlateVisibility::HitTestInvisible);
        WidgetTree->RootWidget=Root;
        SetVisibility(ESlateVisibility::HitTestInvisible);
    }
    return Super::RebuildWidget();
}
int32 ULDWorkshopGround::NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const
{
    Layer=Super::NativePaint(Args,Geometry,Culling,Elements,Layer,Style,bEnabled);
    const ULDWorkshop* Owner=Page.Get();
    return Owner?Owner->PaintGround(Geometry,Elements,Layer):Layer;
}
