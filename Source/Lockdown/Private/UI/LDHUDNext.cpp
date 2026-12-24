#include "UI/LDHUDNext.h"
#include "AI/LDCampThreat.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDCastLook.h"
#include "Character/LDCharacter.h"
#include "Character/LDHumanoidVisualComponent.h"
#include "Character/LDHitFeel.h"
#include "Character/LDHitVfx.h"
#include "Combat/LDCombatCues.h"
#include "Combat/LDMilestones.h"
#include "Combat/LDCombatSourceRules.h"
#include "Components/Border.h"
#include "Components/SizeBox.h"
#include "Slate/WidgetTransform.h"
#include "Core/LDLog.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDDemoContentIds.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/LDGameState.h"
#include "Framework/LDMatchTimeline.h"
#include "Framework/LDPlayerController.h"
#include "Region/LDMapGeometry.h"
#include "Framework/LDRuleset.h"
#include "Region/LDMapRegistry.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDChoicesPanel.h"
#include "UI/LDControlSettings.h"
#include "UI/LDFxPaint.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDMinimapRaster.h"
#include "UI/LDMotion.h"
#include "UI/LDStatBar.h"
#include "UI/LDTerms.h"
#include "UI/LDTween.h"
#include "UI/LDUIIcons.h"
#include "UI/LDUIInks.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorkshop.h"
#include "UI/LDWorldProject.h"
#include "Vision/LDViewTypes.h"
#include "Vision/LDWorldViewRelay.h"
#include "World/LDCampLifecycle.h"

namespace
{
// A figure of points (P2: hundredths) or basis points without empty decimals.
FString NextFigure(int64 Hundredths)
{
    return Hundredths%100==0?FString::Printf(TEXT("%lld"),Hundredths/100):FString::Printf(TEXT("%.1f"),double(Hundredths)/100.);
}
int32 NextControlRank(uint8 StatusId)
{
    switch(ELDDemoStatusId(StatusId))
    {
    case ELDDemoStatusId::Stun: return 5;
    case ELDDemoStatusId::Taunt: return 4;
    case ELDDemoStatusId::Knockback: return 3;
    case ELDDemoStatusId::Silence: case ELDDemoStatusId::Root: return 2;
    case ELDDemoStatusId::Disarm: return 1;
    default: return 0;
    }
}
FBox2D NextBox(FVector2D Centre,double Half){return FBox2D(Centre-FVector2D(Half,Half),Centre+FVector2D(Half,Half));}
// Words with a dark edge all round, for a place over the open world.
void NextOutlined(const LDUIPaint::FContext& P,int32 Layer,const FString& Words,const FSlateFontInfo& Font,FVector2D At,const FLinearColor& Ink,FVector2D Align)
{
    for(const FVector2D& Off:{FVector2D(-2.,0.),FVector2D(2.,0.),FVector2D(0.,-2.),FVector2D(0.,2.)})
    {LDBroadcastPaint::Text(P,Layer,Words,Font,At+Off,LDHUDStyle::Rim,Align);}
    LDBroadcastPaint::Text(P,Layer+1,Words,Font,At,Ink,Align);
}
bool NextIsSkill(ELDCombatEntry Entry)
{return Entry==ELDCombatEntry::Q||Entry==ELDCombatEntry::W||Entry==ELDCombatEntry::E;}
}

int32 LDHudNext::FKillStreak::Kill(uint32 InMatch,uint32 InLife,double Now)
{
    const bool bRuns=Count>0&&Match==InMatch&&Life==InLife&&Now-LastAt<=WindowSeconds;
    Count=bRuns?Count+1:1;
    Match=InMatch;Life=InLife;LastAt=Now;
    return Count;
}
float LDHudNext::StreakPitch(int32 Count)
{
    return float(FMath::Min(2.,FMath::Pow(2.,double(FMath::Max(Count,1)-1)*3./12.)));
}
LDHudNext::FKillPay LDHudNext::FinalKillPay(const FLDDemoContentParameters& Parameters,bool bMaxLevel)
{
    FKillPay Pay;
    if(Parameters.ShowdownKillHealMaxHPBp>0){Pay.Heal=NextFigure(Parameters.ShowdownKillHealMaxHPBp)+TEXT("%");}
    if(Parameters.ShowdownKillMomentumP2>0){Pay.Momentum=TEXT("+")+NextFigure(Parameters.ShowdownKillMomentumP2);}
    if(bMaxLevel){if(Parameters.ShowdownKillPoints>0){Pay.Points=FString::Printf(TEXT("+%lld"),Parameters.ShowdownKillPoints);}}
    else{Pay.XP=TEXT("+");}
    return Pay;
}

LDHudNext::FControl LDHudNext::StrongestControl(TConstArrayView<FLDCombatStatusView> Statuses,int64 NowMs)
{
    FControl Best;
    for(const FLDCombatStatusView& Status:Statuses)
    {
        const int32 Rank=NextControlRank(Status.StatusId);
        if(Rank==0||Status.ExpiresAtMs<=NowMs){continue;}
        const int32 BestRank=NextControlRank(Best.StatusId);
        if(Rank>BestRank||(Rank==BestRank&&Status.ExpiresAtMs>Best.ExpiresAtMs)){Best.StatusId=Status.StatusId;Best.ExpiresAtMs=Status.ExpiresAtMs;}
    }
    return Best;
}
void LDHudNext::FControlWatch::Observe(uint32 InMatch,uint32 InLife,const FControl& Next,int64 NowMs,double Seconds)
{
    if(Match!=InMatch||Life!=InLife){*this=FControlWatch();Match=InMatch;Life=InLife;}
    if(!Next.IsSet())
    {
        if(Now.IsSet()){EndedId=Now.StatusId;EndedAt=Seconds;}
        Now=FControl();SpanMs=0;
        return;
    }
    // A new kind lands again; the same one lengthened runs its ring from the new length.
    if(Now.StatusId!=Next.StatusId){LandedAt=Seconds;SpanMs=0;EndedAt=-1.;}
    if(!Now.IsSet()){LongestMs=0;}
    if(Now.ExpiresAtMs!=Next.ExpiresAtMs||SpanMs==0){SpanMs=FMath::Max<int64>(SpanMs,Next.ExpiresAtMs-NowMs);}
    LongestMs=FMath::Max(LongestMs,SpanMs);
    Now=Next;
}
float LDHudNext::FControlWatch::Left(int64 NowMs) const
{
    return Now.IsSet()&&SpanMs>0?float(FMath::Clamp(double(Now.ExpiresAtMs-NowMs)/double(SpanMs),0.,1.)):0.f;
}
FVector2D LDHudNext::ControlCentre(const FVector2D& Size,float Floor)
{
    return FVector2D(Size.X*.5,FMath::Min(Size.Y*.66,double(Floor)-double(ControlDown)));
}
void LDHudNext::PaintControl(const LDUIPaint::FContext& P,int32 Layer,FVector2D Centre,UTexture2D* Picture,const FString& Glyph,
    const FString& Name,float Left,double LeftSeconds,double Age,float TextScale)
{
    // It lands from nearly twice its size, dips under it and settles.
    const float Land=LDTween::Progress(Age,.2,LDTween::ECurve::EaseOut);
    const float Grow=Land<.75f?FMath::Lerp(1.8f,.94f,Land/.75f):FMath::Lerp(.94f,1.f,(Land-.75f)/.25f);
    const LDUIPaint::FContext In=P.WithOpacity(LDTween::Progress(Age,.12,LDTween::ECurve::EaseOut));
    const double Disc=70.*Grow;
    In.Halo(Layer,LDUIPaint::EShape::Circle,NextBox(Centre,Disc),float(Disc),LDInk::CardControl.CopyWithNewOpacity(.55f),16.f);
    In.Shape(Layer+1,LDUIPaint::EShape::Circle,NextBox(Centre,Disc),float(Disc),LDUIPaint::FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(.72f)));
    const FBox2D Art=NextBox(Centre,48.*Grow);
    if(Picture){LDUIPaint::Picture(In.Elements,Layer+2,In.Geometry,LDUIPaint::EShape::Circle,Art,float(48.*Grow),Picture,FLinearColor::White.CopyWithNewOpacity(In.Opacity));}
    else{LDBroadcastPaint::Text(In,Layer+2,Glyph,LDBroadcastPaint::LabelFont(52.f,true),Centre,LDBroadcast::White,FVector2D(.5,.5));}
    // The time left as a white ring running out over a dim one.
    const float Ring=62.f*Grow;
    In.Arc(Layer+3,Centre,Ring,1.f,LDBroadcast::White.CopyWithNewOpacity(.16f),9.f);
    if(Left>0.f){In.Arc(Layer+4,Centre,Ring,FMath::Min(Left,1.f),LDBroadcast::White,9.f);}
    const FSlateFontInfo NameFont=LDBroadcastPaint::LabelFont(34.f,true,TextScale),SecondsFont=LDBroadcastPaint::FigureFont(40.f,TextScale);
    const FString Seconds=FString::Printf(TEXT("%.1f"),FMath::Max(LeftSeconds,0.));
    const double NameW=LDBroadcastPaint::Measure(Name,NameFont).X,SecondsW=LDBroadcastPaint::Measure(Seconds,SecondsFont).X;
    const double X=Centre.X-(NameW+10.+SecondsW)*.5,Y=Centre.Y+98.;
    NextOutlined(In,Layer+5,Name,NameFont,FVector2D(X,Y),LDBroadcast::White,FVector2D(0.,.5));
    NextOutlined(In,Layer+5,Seconds,SecondsFont,FVector2D(X+NameW+10.,Y),LDBroadcast::White,FVector2D(0.,.5));
}
void LDHudNext::PaintControlShatter(const LDUIPaint::FContext& P,int32 Layer,FVector2D Centre,UTexture2D* Picture,double Age)
{
    if(Age<0.||Age>=ControlShatterSeconds){return;}
    const float Out=LDTween::Progress(Age,.26,LDTween::ECurve::EaseOut),Fly=LDTween::Progress(Age,ControlShatterSeconds,LDTween::ECurve::EaseOut);
    const float Fade=1.f-float(Age/ControlShatterSeconds);
    if(Picture&&Out<1.f)
    {
        const double Half=48.*FMath::Lerp(1.f,1.7f,Out);
        LDUIPaint::Picture(P.Elements,Layer,P.Geometry,LDUIPaint::EShape::Circle,NextBox(Centre,Half),float(Half),Picture,
            FLinearColor::White.CopyWithNewOpacity(P.Opacity*(1.f-Out)));
    }
    // The ring breaks into eight white shards flying out.
    for(int32 Shard=0;Shard<8;++Shard)
    {
        const double Angle=UE_DOUBLE_TWO_PI*(double(Shard)+.5)/8.;
        const FVector2D Way(FMath::Cos(Angle),FMath::Sin(Angle)),Side(-Way.Y,Way.X);
        const FVector2D Root=Centre+Way*FMath::Lerp(60.,150.,double(Fly));
        const double Long=26.*(1.-.5*double(Fly));
        P.Polygon(Layer+1,{Root+Way*Long,Root+Side*7.,Root-Side*7.},LDUIPaint::FFill::Solid(LDBroadcast::White.CopyWithNewOpacity(Fade)));
    }
}

LDHudNext::EEdge LDHudNext::EdgeOf(const FVector2D& To,const FVector2D& Size)
{
    if(To.IsNearlyZero()||Size.X<=0.||Size.Y<=0.){return EEdge::None;}
    const double Across=FMath::Abs(To.X)/Size.X,Along=FMath::Abs(To.Y)/Size.Y;
    if(Across>=Along){return To.X<0.?EEdge::Left:EEdge::Right;}
    return To.Y<0.?EEdge::Top:EEdge::Bottom;
}
void LDHudNext::PaintIncoming(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,const FIncoming& Cast,double Now,double Age)
{
    if(Cast.Edge==EEdge::None){return;}
    const float Slide=LDTween::Progress(Age,.16,LDTween::ECurve::EaseOut);
    const FVector2D Shift=Cast.Dir*(70.*(1.-double(Slide)));
    const LDUIPaint::FContext In=P.WithOpacity(Slide);
    const float Pulse=.62f+.38f*float(FMath::Abs(FMath::Sin(Now*UE_DOUBLE_PI/.5)));
    {
        // The wedge: red gathered at the edge round the caster's bearing, gone towards the screen's middle.
        const FVector2D Side(-Cast.Dir.Y,Cast.Dir.X),Foot=Cast.Tip+Cast.Dir*22.;
        const FLinearColor Red=LDBroadcast::LiveRed.CopyWithNewOpacity(.8f*Pulse);
        const FVector2D Deep=Foot-Cast.Dir*180.;
        // Two triangles whose gradient runs along the bearing, widest at the edge.
        for(const double Wide:{1.,.55})
        {
            TArray<FVector2D> Wedge{Foot+Side*140.*Wide,Foot-Side*140.*Wide,Deep};
            const float Angle=float(FMath::RadiansToDegrees(FMath::Atan2(Cast.Dir.X,-Cast.Dir.Y)));
            In.Polygon(Layer,Wedge,LDUIPaint::FFill::Linear(Angle,{{0.f,Red.CopyWithNewOpacity(0.f)},{1.f,Red.CopyWithNewOpacity(Red.A*(Wide<1.?.6f:.7f))}}));
        }
    }
    const FVector2D At=Cast.Centre+Shift;
    const FBox2D Face(At+FVector2D(-27.,-40.),At+FVector2D(27.,14.));
    LDBroadcastPaint::FillSlab(In,Layer+2,LDUIPaint::Grow(Face,3.f),LDBroadcast::LiveRed);
    // A contender by his plate (its seat number tells the faces apart), a creature by its name's first character.
    if(Cast.Seat!=INDEX_NONE){LDBroadcastPaint::SeatPlate(In,Layer+3,Face,Cast.Seat);}
    else
    {
        LDBroadcastPaint::FillSlab(In,Layer+3,Face,LDBroadcast::Ink);
        LDBroadcastPaint::Text(In,Layer+4,Cast.Glyph,LDBroadcastPaint::LabelFont(30.f,true),Face.GetCenter(),LDBroadcast::White,FVector2D(.5,.5));
    }
    // The cast fills under the face; full is the release.
    const FBox2D Track(At+FVector2D(-33.,24.),At+FVector2D(33.,32.));
    LDBroadcastPaint::Block(In,Layer+6,LDUIPaint::Grow(Track,1.5f),LDBroadcast::Ink);
    const float Filled=FMath::Clamp(Cast.Progress,0.f,1.f);
    LDBroadcastPaint::Block(In,Layer+7,FBox2D(Track.Min,FVector2D(FMath::Lerp(Track.Min.X,Track.Max.X,double(Filled)),Track.Max.Y)),
        FMath::Lerp(LDBroadcast::LiveRed,LDBroadcast::White,.6f*Filled*Filled));
    // A white chevron at the edge points out to the caster.
    const FVector2D Tip=Cast.Tip+Shift+Cast.Dir*12.,Side(-Cast.Dir.Y,Cast.Dir.X);
    In.Stroke(Layer+4,{Tip-Cast.Dir*20.+Side*20.,Tip,Tip-Cast.Dir*20.-Side*20.},LDBroadcast::Ink.CopyWithNewOpacity(.8f),9.f);
    In.Stroke(Layer+5,{Tip-Cast.Dir*20.+Side*20.,Tip,Tip-Cast.Dir*20.-Side*20.},LDBroadcast::White,5.f);
}
void LDHudNext::PaintEdgeHit(const LDUIPaint::FContext& P,int32 Layer,const FVector2D& Size,EEdge Edge,double Age)
{
    if(Edge==EEdge::None||Age<0.||Age>=EdgeHitSeconds){return;}
    const float Left=1.f-LDTween::Progress(Age,EdgeHitSeconds,LDTween::ECurve::EaseIn);
    const FLinearColor Red=LDBroadcast::LiveRed.CopyWithNewOpacity(.85f*Left),Clear=Red.CopyWithNewOpacity(0.f);
    const bool bSide=Edge==EEdge::Left||Edge==EEdge::Right,bFirst=Edge==EEdge::Left||Edge==EEdge::Top;
    const double Deep=bSide?220.:150.;
    FBox2D Strip(FVector2D::ZeroVector,Size);
    if(Edge==EEdge::Left){Strip.Max.X=Deep;}
    else if(Edge==EEdge::Right){Strip.Min.X=Size.X-Deep;}
    else if(Edge==EEdge::Top){Strip.Max.Y=Deep;}
    else{Strip.Min.Y=Size.Y-Deep;}
    P.Polygon(Layer,{Strip.Min,FVector2D(Strip.Max.X,Strip.Min.Y),Strip.Max,FVector2D(Strip.Min.X,Strip.Max.Y)},
        LDUIPaint::FFill::Linear(bSide?90.f:180.f,{{0.f,bFirst?Red:Clear},{1.f,bFirst?Clear:Red}}));
}

int32 LDHudNext::PickFieldSite(TConstArrayView<FFieldSite> Sites,const FVector& FeetCm,FName Current)
{
    int32 Best=INDEX_NONE,Kept=INDEX_NONE;
    double BestCm=0.,KeptCm=0.;
    for(int32 Index=0;Index<Sites.Num();++Index)
    {
        const double Cm=FVector::Dist2D(Sites[Index].AtCm,FeetCm);
        if(Best==INDEX_NONE||Cm<BestCm){Best=Index;BestCm=Cm;}
        if(!Current.IsNone()&&Sites[Index].Key==Current){Kept=Index;KeptCm=Cm;}
    }
    return Kept!=INDEX_NONE&&BestCm>KeptCm*SwitchShare?Kept:Best;
}

bool LDHudNext::FDeliveryJump::Observe(float Progress,int64 TotalMs,int64 AdvanceMs,int64 NowMs,double Seconds)
{
    const float Was=Last;
    const int64 WasMs=LastMs;
    Last=Progress;LastMs=NowMs;
    if(Progress<0.f||Was<0.f||TotalMs<=0||AdvanceMs<=0){return false;}
    const double Gained=double(Progress-Was)*double(TotalMs)-double(FMath::Max<int64>(NowMs-WasMs,0));
    if(Gained<double(AdvanceMs)*.6){return false;}
    At=Seconds;To=Progress;From=FMath::Max(0.f,Progress-float(double(AdvanceMs)/double(TotalMs)));
    return true;
}

bool LDHudNext::FDashCancelWatch::Observe(const FLDCombatOwnerView& View,double Seconds)
{
    if(Last.bKnown&&Last.Generation==View.Generation&&Last.Life==View.Life&&Last.Revision==View.Revision){return false;}
    const auto EntryOf=[&View](ELDCombatEntry Wanted)
    {return View.Entries.FindByPredicate([Wanted](const FLDCombatEntryView& Each){return Each.Entry==Wanted;});};
    const FSeen Was=Last;
    const bool bSameLife=Was.bKnown&&Was.Generation==View.Generation&&Was.Life==View.Life;
    if(!bSameLife){*this=FDashCancelWatch();}
    const FLDCombatEntryView* Dash=EntryOf(ELDCombatEntry::Dash);
    bool bCancelled=false;
    if(bSameLife&&View.bHasBody&&NextIsSkill(Was.Winding)&&View.ActionToken!=Was.Token&&View.AsOfMs<Was.ReleaseMs&&Dash
        &&(Dash->ReadyAtMs>Was.DashReadyMs
            ||(View.ActionEntry==ELDCombatEntry::Dash&&View.ActionPhase==ELDCombatPhase::Accepted)))
    {
        bCancelled=true;
        At=Seconds;Entry=Was.Winding;ReadyAtMs=0;RecastMs=0;
        const FLDCombatEntryView* Skill=EntryOf(Was.Winding);
        if(Skill&&Skill->ReadyAtMs>Was.SkillReadyMs&&Skill->ReadyAtMs>View.AsOfMs){ReadyAtMs=Skill->ReadyAtMs;RecastMs=Skill->ReadyAtMs-View.AsOfMs;}
        Share=Was.ReleaseMs>Was.StartedMs?float(FMath::Clamp(double(View.AsOfMs-Was.StartedMs)/double(Was.ReleaseMs-Was.StartedMs),0.,1.)):1.f;
    }
    Last.Generation=View.Generation;Last.Life=View.Life;Last.Revision=View.Revision;Last.bKnown=true;
    Last.DashReadyMs=Dash?Dash->ReadyAtMs:0;
    const bool bWinding=View.bHasBody&&NextIsSkill(View.ActionEntry)&&View.ActionPhase==ELDCombatPhase::Accepted&&View.ActionReleaseAtMs>View.AsOfMs;
    if(!bWinding){Last.Winding=ELDCombatEntry::None;Last.Token=View.ActionToken;Last.StartedMs=Last.ReleaseMs=0;}
    else if(Last.Winding!=View.ActionEntry||Last.Token!=View.ActionToken)
    {
        // The windup's own start on the authority clock (the acting cue of this same action), not the view that first showed it.
        const bool bCueStart=View.Cues.bActing&&!View.Cues.bActingBasic&&View.Cues.ActingStartedAtMs>0
            &&View.Cues.ActingReleaseAtMs==View.ActionReleaseAtMs&&View.Cues.ActingStartedAtMs<=View.AsOfMs;
        Last.Winding=View.ActionEntry;Last.Token=View.ActionToken;Last.StartedMs=bCueStart?View.Cues.ActingStartedAtMs:View.AsOfMs;
        Last.ReleaseMs=View.ActionReleaseAtMs;
    }
    else{Last.ReleaseMs=View.ActionReleaseAtMs;}
    const FLDCombatEntryView* Winding=bWinding?EntryOf(View.ActionEntry):nullptr;
    Last.SkillReadyMs=Winding?Winding->ReadyAtMs:0;
    return bCancelled;
}
float LDHudNext::FDashCancelWatch::Windup(int64 NowMs) const
{
    if(Last.Winding==ELDCombatEntry::None||Last.ReleaseMs-Last.StartedMs<MinShownMs||NowMs>=Last.ReleaseMs){return -1.f;}
    return float(FMath::Clamp(double(NowMs-Last.StartedMs)/double(Last.ReleaseMs-Last.StartedMs),0.,1.));
}
void LDHudNext::PaintCastSnap(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Bar,double Age)
{
    if(Age<0.||Age>=CastSnapSeconds){return;}
    const double T=Age/CastSnapSeconds;
    const FVector2D Size=Bar.GetSize();
    // A slanted seam a little left of centre: the two halves are trapezoids that share it.
    const double SeamX=Bar.Min.X+Size.X*.46,Lean=FMath::Min(Size.Y*.9,5.);
    const FVector2D SeamTop(SeamX+Lean,Bar.Min.Y),SeamBottom(SeamX-Lean,Bar.Max.Y);
    const TArray<FVector2D> Halves[2]={
        {Bar.Min,SeamTop,SeamBottom,FVector2D(Bar.Min.X,Bar.Max.Y)},
        {SeamTop,FVector2D(Bar.Max.X,Bar.Min.Y),Bar.Max,SeamBottom}};
    const float Fade=float(1.-T*T);
    for(int32 Side=0;Side<2;++Side)
    {
        const double Way=Side==0?-1.:1.;
        FVector2D Pivot=FVector2D::ZeroVector;
        for(const FVector2D& Corner:Halves[Side]){Pivot+=Corner*.25;}
        const FVector2D Shift(Way*(6.+18.*T),(Side==0?28.:38.)*T*T);
        const double Turn=FMath::DegreesToRadians((Side==0?-20.:28.)*T);
        const FVector2D X(FMath::Cos(Turn),FMath::Sin(Turn)),Y(-X.Y,X.X);
        const auto Moved=[&](double Grow)
        {
            TArray<FVector2D> Out;
            for(const FVector2D& Corner:Halves[Side])
            {
                FVector2D Local=Corner-Pivot;
                Local+=Local.GetSafeNormal()*Grow;
                Out.Add(Pivot+Shift+X*Local.X+Y*Local.Y);
            }
            return Out;
        };
        P.Polygon(Layer,Moved(1.6),LDUIPaint::FFill::Solid(LDBroadcast::Ink.CopyWithNewOpacity(Fade)));
        P.Polygon(Layer+1,Moved(0.),LDUIPaint::FFill::Linear(180.f,{{0.f,FMath::Lerp(LDBroadcast::LiveRed,FLinearColor::White,.3f).CopyWithNewOpacity(Fade)},
            {1.f,(LDBroadcast::LiveRed*.62f).CopyWithNewOpacity(Fade)}}));
    }
    // The seam flares white for the first third and throws three sparks.
    if(T<.34)
    {
        const float Flare=float(1.-T/.34);
        P.Line(Layer+2,SeamTop+FVector2D(0.,-2.),SeamBottom+FVector2D(0.,2.),FLinearColor::White.CopyWithNewOpacity(Flare),2.f);
        P.Halo(Layer+1,LDUIPaint::EShape::Rounded,FBox2D(SeamBottom-FVector2D(1.,Size.Y+2.),SeamTop+FVector2D(1.,Size.Y+2.)),1.f,
            LDBroadcast::LiveRed.CopyWithNewOpacity(.55f*Flare),5.f);
    }
    const FVector2D SeamMid=(SeamTop+SeamBottom)*.5;
    for(const FVector2D Way:{FVector2D(-.8,-1.),FVector2D(.9,-.7),FVector2D(.2,1.)})
    {
        const FVector2D At=SeamMid+Way*(30.*T)+FVector2D(0.,20.*T*T);
        const FVector2D Tail=At-Way.GetSafeNormal()*(3.+4.*(1.-T));
        P.Line(Layer+2,Tail,At,FLinearColor::White.CopyWithNewOpacity(Fade),1.5f,LDBroadcast::LiveRed.CopyWithNewOpacity(0.f));
    }
}
void LDHudNext::PaintCastBar(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Bar,float Share,const FLinearColor& Ink,double Now,bool bHeavy)
{
    const FVector2D Size=Bar.GetSize();
    if(Size.X<8.||Size.Y<2.){return;}
    const float Wound=FMath::Clamp(Share,0.f,1.f);
    const FLinearColor Lit=FMath::Lerp(Ink,FLinearColor::White,.38f).CopyWithNewOpacity(1.f);
    const FLinearColor Deep=FLinearColor(Ink.R*.32f,Ink.G*.32f,Ink.B*.36f,1.f);
    // Two-tone metal: a sunlit outer rim over a dark well, then the track's own soft top light.
    P.Shape(Layer,LDUIPaint::EShape::Octagon,LDUIPaint::Grow(Bar,2.f),0.f,LDUIPaint::FFill::Linear(180.f,{{0.f,FLinearColor(.30f,.32f,.36f,.96f)},
        {.45f,FLinearColor(.09f,.10f,.12f,.96f)},{1.f,FLinearColor(.02f,.02f,.03f,.96f)}}));
    P.Shape(Layer+1,LDUIPaint::EShape::Octagon,LDUIPaint::Grow(Bar,.8f),0.f,LDUIPaint::FFill::Solid(FLinearColor(.012f,.014f,.02f,.95f)));
    P.Shape(Layer+1,LDUIPaint::EShape::Octagon,Bar,0.f,LDUIPaint::FFill::Linear(180.f,{{0.f,FLinearColor(.09f,.10f,.13f,.92f)},{1.f,FLinearColor(.03f,.035f,.05f,.92f)}}));
    const double Edge=Size.X*Wound;
    if(Edge>1.)
    {
        const FBox2D Filled(Bar.Min,FVector2D(Bar.Min.X+Edge,Bar.Max.Y));
        // The fill grades along its own length: dark at the start, the ink through its body, lit toward the front.
        P.Shape(Layer+2,LDUIPaint::EShape::Octagon,Filled,0.f,LDUIPaint::FFill::Linear(90.f,{{0.f,Deep},{.62f,Ink.CopyWithNewOpacity(1.f)},{1.f,Lit}}));
        // A quiet lower shade keeps the inside low-contrast and gives the bar depth.
        P.Line(Layer+3,FVector2D(Bar.Min.X+1.,Bar.Max.Y-.75),FVector2D(Bar.Min.X+Edge-1.,Bar.Max.Y-.75),FLinearColor(0.f,0.f,0.f,.32f),1.f);
        // Two slanted sheen bands sweep the fill toward its front, clipped to it.
        const double Lean=Size.Y*.8;
        for(const double Lag:{0.,.38})
        {
            const double Cycle=FMath::Fmod(Now*(bHeavy?1.35:.95)+Lag,1.);
            const double Width=Lag==0.?7.:3.;
            const double Left=Bar.Min.X-Width-Lean+Cycle*(Edge+Width+2.*Lean);
            const auto Clip=[&](double X){return FMath::Clamp(X,Bar.Min.X+.5,Bar.Min.X+Edge-.5);};
            TArray<FVector2D> Band{
                FVector2D(Clip(Left+Lean),Bar.Min.Y+.5),FVector2D(Clip(Left+Lean+Width),Bar.Min.Y+.5),
                FVector2D(Clip(Left+Width),Bar.Max.Y-.5),FVector2D(Clip(Left),Bar.Max.Y-.5)};
            if(Band[1].X-Band[0].X>.5||Band[2].X-Band[3].X>.5)
            {
                P.Polygon(Layer+3,Band,LDUIPaint::FFill::Linear(90.f,{{0.f,FLinearColor::White.CopyWithNewOpacity(0.f)},
                    {.5f,FLinearColor::White.CopyWithNewOpacity(Lag==0.?.30f:.18f)},{1.f,FLinearColor::White.CopyWithNewOpacity(0.f)}}));
            }
        }
    }
    // Engraved quarter notches: a dark cut with a faint lit lip, brighter once the fill passed them.
    for(const double Quarter:{.25,.5,.75})
    {
        const double X=FMath::RoundToDouble(Bar.Min.X+Size.X*Quarter);
        const bool bPassed=Edge>=X-Bar.Min.X;
        P.Line(Layer+4,FVector2D(X,Bar.Min.Y+.5),FVector2D(X,Bar.Max.Y-.5),FLinearColor(0.f,0.f,0.f,bPassed?.5f:.7f),1.f);
        P.Line(Layer+4,FVector2D(X+1.,Bar.Min.Y+1.),FVector2D(X+1.,Bar.Max.Y-1.),FLinearColor::White.CopyWithNewOpacity(bPassed?.22f:.07f),.8f);
    }
    // A glass top edge across the whole bar, brighter over the fill.
    P.Line(Layer+4,FVector2D(Bar.Min.X+1.5,Bar.Min.Y+.6),FVector2D(Bar.Max.X-1.5,Bar.Min.Y+.6),
        FLinearColor::White.CopyWithNewOpacity(.10f+.16f*Wound),.8f,FLinearColor::White.CopyWithNewOpacity(.04f));
    // Precision corner clips: lit L marks on the frame's four corners, the leading pair brightening as it nears release.
    const float ClipAlpha=.55f+.35f*Wound;
    const double Arm=FMath::Min(5.,Size.X*.08);
    for(const double Way:{-1.,1.})
    {
        const double X=Way<0.?Bar.Min.X-1.5:Bar.Max.X+1.5;
        const FLinearColor ClipInk=(Way<0.?Lit:FMath::Lerp(Lit,FLinearColor::White,Wound*.6f)).CopyWithNewOpacity(Way<0.?ClipAlpha:ClipAlpha*(.6f+.4f*Wound));
        P.Stroke(Layer+5,{FVector2D(X-Way*Arm,Bar.Min.Y-1.5),FVector2D(X,Bar.Min.Y-1.5),FVector2D(X,Bar.Min.Y+Size.Y*.45)},ClipInk,1.2f);
        P.Stroke(Layer+5,{FVector2D(X-Way*Arm,Bar.Max.Y+1.5),FVector2D(X,Bar.Max.Y+1.5),FVector2D(X,Bar.Max.Y-Size.Y*.45)},ClipInk,1.2f);
    }
    // The breathing blade front: a soft glow, a lit blade a little taller than the bar and its white core.
    if(Edge>2.)
    {
        const float Rate=bHeavy?3.6f:2.4f;
        const float Breath=.5f+.5f*FMath::Sin(float(Now*UE_DOUBLE_TWO_PI*Rate));
        const double FrontX=Bar.Min.X+Edge;
        const FBox2D Blade(FVector2D(FrontX-2.,Bar.Min.Y-1.5),FVector2D(FrontX+.5,Bar.Max.Y+1.5));
        P.Halo(Layer+4,LDUIPaint::EShape::Rounded,Blade,1.f,Lit.CopyWithNewOpacity(.25f+.3f*Breath+.35f*Wound*Wound+(bHeavy?.1f:0.f)),3.f+2.f*Breath);
        P.Shape(Layer+5,LDUIPaint::EShape::Rounded,Blade,1.f,LDUIPaint::FFill::Linear(180.f,{{0.f,FLinearColor::White},{.5f,Lit},{1.f,FLinearColor::White}}));
        P.Line(Layer+6,FVector2D(FrontX-.75,Bar.Min.Y-1.),FVector2D(FrontX-.75,Bar.Max.Y+1.),FLinearColor::White,1.f);
    }
}
void LDHudNext::PaintCastRelease(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Bar,double Age,const FLinearColor& Ink)
{
    if(Age<0.||Age>=CastReleaseSeconds){return;}
    const double T=Age/CastReleaseSeconds;
    const float Flash=float((1.-T)*(1.-T));
    const FBox2D Frame=LDUIPaint::Grow(Bar,2.f*float(T));
    P.Shape(Layer,LDUIPaint::EShape::Octagon,Frame,0.f,LDUIPaint::FFill::Linear(90.f,{
        {0.f,FMath::Lerp(Ink,FLinearColor::White,.5f).CopyWithNewOpacity(.55f*Flash)},{1.f,FLinearColor::White.CopyWithNewOpacity(.95f*Flash)}}));
    P.Edge(Layer+1,LDUIPaint::EShape::Octagon,LDUIPaint::Grow(Bar,2.f),0.f,FLinearColor::White.CopyWithNewOpacity(Flash),1.2f);
    P.Halo(Layer,LDUIPaint::EShape::Rounded,Bar,2.f,FMath::Lerp(Ink,FLinearColor::White,.4f).CopyWithNewOpacity(.6f*Flash),2.f+4.f*float(T));
}
FLinearColor LDHudNext::CastBarInk(const FLDObservedCastView& Cast)
{
    const FLinearColor Read=LDHUDStyle::CastRead;
    const uint8 Main=LDObservation::MainElementOf(Cast.Elements);
    return Main!=0?FMath::Lerp(Read,LDHitVfx::ElementTint(Main),.65f).CopyWithNewOpacity(1.f):Read;
}
FLinearColor LDHudNext::OwnSkillInk(uint8 Element)
{
    switch(Element)
    {
    case 1: return LDInk::AimFire.CopyWithNewOpacity(1.f);
    case 2: return LDInk::AimWater.CopyWithNewOpacity(1.f);
    case 3: return LDInk::AimShock.CopyWithNewOpacity(1.f);
    case 4: return LDInk::AimChill.CopyWithNewOpacity(1.f);
    case 5: return LDInk::AimRot.CopyWithNewOpacity(1.f);
    default: return LDInk::AimPlain.CopyWithNewOpacity(1.f);
    }
}
FLinearColor LDHudNext::OwnSkillInkOfPacked(uint8 Packed)
{
    return OwnSkillInk(LDObservation::MainElementOf(Packed));
}
int64 LDHudNext::HeartBeat(double Now,double Period)
{
    return Period>0.?FMath::FloorToInt64(FMath::Max(0.,Now)/Period):0;
}

LDHudNext::FHitmark LDHudNext::HitmarkOf(uint8 DealtFlags)
{
    FHitmark Mark;
    if(DealtFlags&LDCombatCues::DealtLethal)
    {
        Mark.Kind=EHitmark::Kill;Mark.Ink=LDBroadcast::LiveRed;Mark.Seconds=.22;
    }
    else if(DealtFlags&LDObservation::Critical)
    {
        Mark.Kind=EHitmark::Critical;Mark.Ink=LDBroadcast::Gold;Mark.Seconds=.15;Mark.Layers=2;
    }
    else if(DealtFlags&LDObservation::ShieldBroken)
    {
        Mark.Kind=EHitmark::Shield;Mark.Ink=LDInk::QuickWit;Mark.Seconds=.13;
    }
    else
    {
        Mark.Kind=EHitmark::Hit;Mark.Ink=FLinearColor(FColor(0xFF,0xF4,0xE0));Mark.Seconds=.09;
    }
    return Mark;
}
float LDHudNext::HitmarkAlpha(const FHitmark& Mark,double Age)
{
    if(!Mark.IsSet()||Age<0.||Age>=Mark.Seconds){return 0.f;}
    const double T=Age/Mark.Seconds;
    return float(T<.45?1.:1.-(T-.45)/.55);
}
void LDHudNext::PaintHitmark(const LDUIPaint::FContext& P,int32 Layer,FVector2D Pointer,const FHitmark& Mark,double Age)
{
    const float Alpha=HitmarkAlpha(Mark,Age);
    if(Alpha<=0.f){return;}
    const double T=Age/Mark.Seconds;
    // A shield's frame and a kill's shards leave outwards; a hit and a critical pop in and settle.
    const double Out=Mark.Kind==EHitmark::Shield||Mark.Kind==EHitmark::Kill?8.*T:-2.*T;
    const LDUIPaint::FContext Shown=P.WithOpacity(Alpha);
    for(int32 Corner=0;Corner<4;++Corner)
    {
        const double Turn=FMath::DegreesToRadians(45.+90.*Corner);
        const FVector2D Way(FMath::Cos(Turn),FMath::Sin(Turn));
        for(int32 Ring=0;Ring<Mark.Layers;++Ring)
        {
            const double Near=9.+Out+5.*Ring,Far=Near+(Mark.Kind==EHitmark::Kill?5.:7.);
            Shown.Line(Layer,Pointer+Way*(Near-1.),Pointer+Way*(Far+1.),LDBroadcast::Ink.CopyWithNewOpacity(.7f),4.5f);
            Shown.Line(Layer+1,Pointer+Way*Near,Pointer+Way*Far,Mark.Ink,Ring==0?2.5f:1.6f);
            if(Mark.Kind==EHitmark::Kill)
            {
                // Shards: two splinters beside each mark fly off its sides.
                const FVector2D Side(-Way.Y,Way.X);
                for(const double Sign:{-1.,1.})
                {
                    const FVector2D From=Pointer+Way*(Far+2.+6.*T)+Side*(Sign*(3.+7.*T));
                    Shown.Line(Layer+1,From,From+Way*3.+Side*(Sign*2.),Mark.Ink,1.6f);
                }
            }
        }
    }
    if(Mark.Kind==EHitmark::Shield)
    {
        const double Half=13.+10.*T;
        LDFx::Brackets(Shown,Layer+1,FBox2D(Pointer-FVector2D(Half,Half),Pointer+FVector2D(Half,Half)),0.f,Mark.Ink,5.f,1.6f);
    }
}
LDHudNext::FPointerArcs LDHudNext::PointerArcsOf(int64 DashReadyAtMs,int32 Charges,int64 CooldownMs,int64 BlinkUntilMs,int64 BlinkSpanMs,int64 NowMs)
{
    FPointerArcs Arcs;
    if(Charges>1)
    {
        // A single charge already shows on the slot; the arc tells the spare ones.
        Arcs.DashCharges=Charges;
        Arcs.DashReady=LDCombatSourceRules::ChargesReady(DashReadyAtMs,NowMs,Charges,CooldownMs);
        if(Arcs.DashReady<Charges&&CooldownMs>0)
        {
            const int64 Left=(DashReadyAtMs-NowMs)%CooldownMs;
            Arcs.DashRefill=FMath::Clamp(1.f-float(double(Left>0?Left:CooldownMs)/double(CooldownMs)),0.f,1.f);
        }
    }
    if(BlinkUntilMs>NowMs&&BlinkSpanMs>0)
    {
        Arcs.BlinkLeft=FMath::Clamp(float(double(BlinkUntilMs-NowMs)/double(BlinkSpanMs)),0.f,1.f);
    }
    return Arcs;
}
void LDHudNext::PaintPointerArcs(const LDUIPaint::FContext& P,int32 Layer,FVector2D Pointer,const FPointerArcs& Arcs,double Now)
{
    if(Arcs.IsEmpty()){return;}
    // Each side spans a third of the round, centred on 9 and 3 o'clock.
    constexpr float Span=1.f/3.f,Gap=.012f;
    if(Arcs.DashCharges>0)
    {
        const float Piece=Span/float(Arcs.DashCharges);
        for(int32 Index=0;Index<Arcs.DashCharges;++Index)
        {
            // Bottom up: the ready ones first.
            const float Start=.75f+Span*.5f-Piece*float(Index+1)+Gap;
            const float Length=Piece-2.f*Gap;
            P.Arc(Layer,Pointer,PointerArcRadius,Length,LDBroadcast::Ink.CopyWithNewOpacity(.55f),3.5f,Start);
            if(Index<Arcs.DashReady)
            {
                // HUD motion 11: the piece of a charge that just came back thickens and turns from white to cyan.
                const float White=Index==Arcs.FlashPiece&&Arcs.FlashAt>=0.?LDHudBeats::ArcFlashWhite(Now-Arcs.FlashAt):0.f;
                P.Arc(Layer+1,Pointer,PointerArcRadius,Length,FMath::Lerp(LDInk::QuickWit,LDBroadcast::White,White),FMath::Lerp(2.f,LDHudBeats::ArcFlashWidth,White),Start);
            }
            else if(Index==Arcs.DashReady&&Arcs.DashRefill>0.f)
            {
                P.Arc(Layer+1,Pointer,PointerArcRadius,Length*Arcs.DashRefill,LDInk::QuickWit.CopyWithNewOpacity(.45f),2.f,Start+Length*(1.f-Arcs.DashRefill));
            }
        }
    }
    if(Arcs.BlinkLeft>0.f)
    {
        const float Start=.25f-Span*.5f;
        P.Arc(Layer,Pointer,PointerArcRadius,Span,LDBroadcast::Ink.CopyWithNewOpacity(.55f),3.5f,Start);
        P.Arc(Layer+1,Pointer,PointerArcRadius,Span*Arcs.BlinkLeft,LDBroadcast::Gold,2.f,Start+Span*(1.f-Arcs.BlinkLeft));
    }
}
LDHudNext::FCaliper LDHudNext::CaliperOf(bool bDangerFrame,float WindupSeconds,float Progress)
{
    FCaliper Caliper;
    if(!bDangerFrame||WindupSeconds<CaliperMinSeconds){return Caliper;}
    Caliper.bShown=true;
    Caliper.Share=FMath::Clamp(Progress,0.f,1.f);
    Caliper.Flash=FMath::Clamp((Caliper.Share-.9f)/.1f,0.f,1.f);
    return Caliper;
}
void LDHudNext::FPerfectDodgeWatch::Tell(const FGuid& Key,double ReleaseAt,bool bInside,double Now)
{
    FSeen& Seen=Tells.FindOrAdd(Key);
    Seen.ReleaseAt=ReleaseAt;
    Seen.bInside=bInside;
    Seen.SeenAt=Now;
}
void LDHudNext::FPerfectDodgeWatch::Dash(double Now)
{
    for(TPair<FGuid,FSeen>& Pair:Tells)
    {
        const double Left=Pair.Value.ReleaseAt-Now;
        if(Pair.Value.bInside&&Left>=0.&&Left<=WindowSeconds){Pair.Value.bArmed=true;}
    }
}
bool LDHudNext::FPerfectDodgeWatch::Settle(double Now)
{
    bool bDodged=false;
    for(auto It=Tells.CreateIterator();It;++It)
    {
        const FSeen& Seen=It.Value();
        // A tell not told this sample has landed (its windup ended) or left sight; one past its release has landed.
        if(Seen.SeenAt<Now||Now>=Seen.ReleaseAt)
        {
            bDodged|=Seen.bArmed&&!Seen.bInside;
            It.RemoveCurrent();
        }
    }
    if(bDodged){At=Now;}
    return bDodged;
}
void LDHudNext::PaintPerfectDodge(const LDUIPaint::FContext& P,int32 Layer,FVector2D Above,double Age,float TextScale)
{
    if(Age<0.||Age>=PerfectDodgeSeconds){return;}
    const float In=LDTween::Progress(Age,.12,LDTween::ECurve::Back);
    const float Gone=float(FMath::Clamp((Age-PerfectDodgeSeconds*.7)/(PerfectDodgeSeconds*.3),0.,1.));
    const LDUIPaint::FContext Shown=P.WithOpacity(FMath::Clamp(In,0.f,1.f)*(1.f-Gone));
    const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(20.f*FMath::Lerp(.7f,1.f,FMath::Clamp(In,0.f,1.2f)),true,TextScale);
    const FString Words=LDTerms::PerfectDodge;
    const FVector2D Size=LDBroadcastPaint::Measure(Words,Font);
    const FVector2D At=Above+FVector2D(46.,-18.-14.*Age);
    const FBox2D Plate(At-FVector2D(10.,Size.Y*.5+3.),At+FVector2D(Size.X+14.,Size.Y*.5+3.));
    LDBroadcastPaint::FillSlab(Shown,Layer,Plate,LDBroadcast::Ink.CopyWithNewOpacity(.82f));
    LDBroadcastPaint::Rule(Shown,Layer+1,FVector2D(Plate.Min.X+4.,Plate.Max.Y),FVector2D(Plate.Max.X,Plate.Max.Y),LDInk::QuickWit,2.f);
    LDBroadcastPaint::Text(Shown,Layer+2,Words,Font,FVector2D(At.X,At.Y),LDBroadcast::Gold,FVector2D(0.,.5));
    LDFx::Sheen(Shown,Layer+3,Plate,Age,LDInk::QuickWit.CopyWithNewOpacity(.6f));
}

namespace
{
// A 12 degree lean about Pivot: the imported CJK faces ignore a font's skew, so the drawing itself is sheared.
FGeometry NextLeaned(const FGeometry& Geometry,FVector2D Pivot)
{
    const FVector2f Size(Geometry.GetLocalSize());
    const FVector2f At(float(Pivot.X)/FMath::Max(1.f,Size.X),float(Pivot.Y)/FMath::Max(1.f,Size.Y));
    return Geometry.MakeChild(Size,FSlateLayoutTransform(),
        FWidgetTransform(FVector2D::ZeroVector,FVector2D(1.,1.),FVector2D(-12.,0.),0.f).ToSlateRenderTransform(),At);
}
}

bool LDHudNext::FRecipeDebuts::Take(uint32 Match,const FString& RecipeId,const FString& InName,double Now)
{
    if(Match!=SeenMatch){SeenMatch=Match;Seen.Reset();}
    if(RecipeId.IsEmpty()||Seen.Contains(RecipeId)){return false;}
    Seen.Add(RecipeId);
    Name=InName.IsEmpty()?RecipeId:InName;
    At=Now;
    return true;
}
void LDHudNext::PaintRecipeDebut(const LDUIPaint::FContext& P,int32 Layer,FVector2D Above,const FString& Name,double Age,float TextScale)
{
    if(Age<0.||Age>=RecipeDebutSeconds||Name.IsEmpty()){return;}
    // It slides in from the left over the first fifth, holds, and fades over the last fifth.
    const float In=LDTween::Progress(Age,RecipeDebutSeconds*.2,LDTween::ECurve::EaseOut);
    const float Gone=float(FMath::Clamp((Age-RecipeDebutSeconds*.8)/(RecipeDebutSeconds*.2),0.,1.));
    const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(19.f,true,TextScale);
    const FString Words=FString(TEXT("★ "))+Name;
    const FVector2D Size=LDBroadcastPaint::Measure(Words,Font);
    const FVector2D At=Above+FVector2D(-Size.X*.5-40.*(1.-In),-36.);
    const LDUIPaint::FContext Leaned(P.Elements,P.Layer,NextLeaned(P.Geometry,At+Size*.5),P.Opacity*FMath::Clamp(In,0.f,1.f)*(1.f-Gone));
    const FBox2D Plate(At-FVector2D(12.,4.),At+Size+FVector2D(12.,4.));
    LDBroadcastPaint::FillSlab(Leaned,Layer,Plate,LDBroadcast::Ink.CopyWithNewOpacity(.88f));
    LDBroadcastPaint::Frame(Leaned,Layer+1,Plate,LDBroadcast::Gold,2.f);
    LDBroadcastPaint::Text(Leaned,Layer+2,Words,Font,At,LDBroadcast::Gold,FVector2D::ZeroVector);
    LDFx::Sheen(Leaned,Layer+3,Plate,Age-.08,LDBroadcast::Gold.CopyWithNewOpacity(.7f),.4);
}

bool LDHudNext::FChainBadge::Observe(int32 InSteps,bool bInRecord,double Now)
{
    if(InSteps<ChainBadgeMinSteps){return false;}
    Steps=InSteps;
    bRecord=bInRecord;
    At=Now;
    return true;
}
int32 LDHudNext::DeliverUrgeBeat(float Progress,int64 DeliverMs)
{
    if(DeliverMs<=0||Progress<0.f||Progress>=1.f){return -1;}
    const double LeftMs=double(1.f-Progress)*double(DeliverMs);
    if(LeftMs>1000.){return -1;}
    return FMath::Clamp(int32((1000.-LeftMs)/250.),0,3);
}
float LDHudNext::DeliverUrgePitch(int32 Beat)
{
    return FMath::Pow(2.f,1.5f*float(FMath::Clamp(Beat,0,3))/12.f);
}
float LDHudNext::ChainPitch(int32 Steps)
{
    return float(FMath::Pow(2.,double(FMath::Clamp(Steps-ChainBadgeMinSteps,0,12))/12.));
}
ELDDemoElement LDHudNext::ChainStepElement(FName StepKey)
{
    const FString Key=StepKey.ToString();
    struct FRow{const TCHAR* Suffix;ELDDemoElement Element;};
    static const FRow Rows[]={
        {TEXT("shatter"),ELDDemoElement::Chill},{TEXT("freeze"),ELDDemoElement::Chill},{TEXT("frostbite"),ELDDemoElement::Chill},
        {TEXT("ice"),ELDDemoElement::Chill},
        {TEXT("overload"),ELDDemoElement::Electric},{TEXT("conduct"),ELDDemoElement::Electric},{TEXT("field"),ELDDemoElement::Electric},
        {TEXT("melt"),ELDDemoElement::Fire},{TEXT("methane"),ELDDemoElement::Fire},{TEXT("fire"),ELDDemoElement::Fire},
        {TEXT("fog"),ELDDemoElement::Water},{TEXT("puddle"),ELDDemoElement::Water},
        {TEXT("ferment"),ELDDemoElement::Rot},{TEXT("corrode"),ELDDemoElement::Rot},{TEXT("miasma"),ELDDemoElement::Rot}};
    FString Kind;
    if(Key.StartsWith(TEXT("reaction_"))){Kind=Key.RightChop(9);}
    else if(Key.StartsWith(TEXT("ground_"))){Kind=Key.RightChop(7);}
    else{return ELDDemoElement::None;}
    for(const FRow& Row:Rows){if(Kind.Equals(Row.Suffix,ESearchCase::IgnoreCase)){return Row.Element;}}
    return ELDDemoElement::None;
}
ELDDemoElement LDHudNext::ChainEndElement(TConstArrayView<FName> Key)
{
    for(int32 Index=Key.Num()-1;Index>=0;--Index)
    {
        if(const ELDDemoElement Element=ChainStepElement(Key[Index]);Element!=ELDDemoElement::None){return Element;}
    }
    return ELDDemoElement::None;
}
namespace
{
FLinearColor ChainInk(ELDDemoElement Element)
{
    switch(Element)
    {
    case ELDDemoElement::Chill: return LDBroadcast::Chill;
    case ELDDemoElement::Electric: return LDBroadcast::Shock;
    case ELDDemoElement::Fire: return LDBroadcast::Fire;
    case ELDDemoElement::Water: return LDBroadcast::Water;
    case ELDDemoElement::Rot: return LDBroadcast::Rot;
    default: return LDInk::QuickWit;
    }
}
}
FLinearColor LDHudNext::ChainStepInk(FName StepKey)
{
    if(const ELDDemoElement Element=ChainStepElement(StepKey);Element!=ELDDemoElement::None){return ChainInk(Element);}
    return StepKey==FName(TEXT("kill"))?LDBroadcast::LiveRed:LDBroadcast::Grey;
}
LDHudNext::FSelfMove LDHudNext::SelfMoveOf(TConstArrayView<FLDDemoEffectDefinition> Effects)
{
    const auto Cm=[](const FLDDemoRational& Value){return Value.Denominator>0?double(Value.Numerator)/double(Value.Denominator):0.;};
    FSelfMove Out;
    for(const FLDDemoEffectDefinition& Effect:Effects)
    {
        if(Effect.GetOp()!=ELDDemoEffectOp::Dash||Cm(Effect.DistanceCm)<=0.){continue;}
        Out.Cm=FMath::Max(Out.Cm,Cm(Effect.DistanceCm));
        Out.bBackward=Out.bBackward||Effect.bReverse;
    }
    if(Out.Cm>0.){return Out;}
    for(const FLDDemoEffectDefinition& Effect:Effects)
    {
        if(Effect.GetOp()!=ELDDemoEffectOp::DashBack||Cm(Effect.DistanceCm)<=0.){continue;}
        Out.Cm=FMath::Max(Out.Cm,Cm(Effect.DistanceCm));
        Out.bBackward=true;
        Out.bOnHit=true;
    }
    return Out;
}
void LDHudNext::PaintChainBadge(const LDUIPaint::FContext& P,int32 Layer,FVector2D Anchor,const FChainBadge& Badge,double Now,float TextScale)
{
    const double Age=Now-Badge.At;
    if(Badge.At<0.||Age<0.||Age>=ChainBadgeSeconds||Badge.Steps<ChainBadgeMinSteps){return;}
    // Pop(1.28): it lands large and settles; it fades over its last third.
    const float Pop=1.f+.28f*float(FMath::Clamp(1.-Age/.22,0.,1.));
    const float Gone=float(FMath::Clamp((Age-ChainBadgeSeconds*.67)/(ChainBadgeSeconds*.33),0.,1.));
    const FSlateFontInfo Figure=LDBroadcastPaint::LabelFont(24.f*Pop,true,TextScale);
    const FSlateFontInfo Word=LDBroadcastPaint::LabelFont(14.f*Pop,true,TextScale);
    const FString Steps=FString::FromInt(Badge.Steps);
    const FVector2D FigureSize=LDBroadcastPaint::Measure(Steps,Figure);
    const FVector2D WordSize=LDBroadcastPaint::Measure(LDTerms::ChainBadge,Word);
    const FVector2D Size(FigureSize.X+6.+WordSize.X,FMath::Max(FigureSize.Y,WordSize.Y));
    // Its bottom-left stands on Anchor (the action bar's top right).
    const FVector2D At=Anchor+FVector2D(8.,-Size.Y-10.);
    const LDUIPaint::FContext Leaned(P.Elements,P.Layer,NextLeaned(P.Geometry,At+Size*.5),P.Opacity*(1.f-Gone));
    const FBox2D Plate(At-FVector2D(10.,4.),At+Size+FVector2D(12.,4.));
    LDBroadcastPaint::FillSlab(Leaned,Layer,Plate,LDBroadcast::Ink.CopyWithNewOpacity(.86f));
    const FLinearColor Tint=ChainInk(Badge.Element);
    LDBroadcastPaint::Rule(Leaned,Layer+1,FVector2D(Plate.Min.X+4.,Plate.Max.Y),FVector2D(Plate.Max.X,Plate.Max.Y),Tint,2.f);
    LDBroadcastPaint::Text(Leaned,Layer+2,Steps,Figure,FVector2D(At.X,At.Y+Size.Y*.5),Tint,FVector2D(0.,.5));
    LDBroadcastPaint::Text(Leaned,Layer+2,LDTerms::ChainBadge,Word,FVector2D(At.X+FigureSize.X+6.,At.Y+Size.Y*.5),FLinearColor::White,FVector2D(0.,.5));
    LDFx::Burst(Leaned,Layer+3,Plate,Tint,Age,1.3f,.3);
    if(Badge.bRecord)
    {
        const FSlateFontInfo Stamp=LDBroadcastPaint::LabelFont(13.f,true,TextScale);
        const FVector2D StampSize=LDBroadcastPaint::Measure(LDTerms::ChainNewRecord,Stamp);
        const FVector2D StampAt(Plate.Max.X+8.,Plate.Min.Y-StampSize.Y*.35);
        const float Land=LDTween::Progress(Age-.12,.16,LDTween::ECurve::Back);
        const LDUIPaint::FContext Stamped=Leaned.WithOpacity(FMath::Clamp(Land,0.f,1.f));
        const FBox2D StampBox(StampAt-FVector2D(6.,3.),StampAt+StampSize+FVector2D(6.,3.));
        LDBroadcastPaint::FillSlab(Stamped,Layer+4,StampBox,LDBroadcast::Gold);
        LDBroadcastPaint::Text(Stamped,Layer+5,LDTerms::ChainNewRecord,Stamp,StampAt,LDBroadcast::Ink,FVector2D::ZeroVector);
        LDFx::Burst(Stamped,Layer+6,StampBox,LDBroadcast::Gold,Age-.12,1.5f,.36);
    }
}

// ---- ULDHUD: what feeds and paints the above ----
namespace
{
// Points along a circle about Centre from Heading-Half to Heading+Half (radians, screen space: +X right, +Y down).
TArray<FVector2D> NextArcPoints(FVector2D Centre,float Radius,float Heading,float Half,int32 Steps=16)
{
    TArray<FVector2D> Out;
    Out.Reserve(Steps+1);
    for(int32 Step=0;Step<=Steps;++Step)
    {
        const float Angle=Heading-Half+2.f*Half*float(Step)/float(Steps);
        Out.Add(Centre+FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*Radius);
    }
    return Out;
}
}

int32 LDHudNext::InstallSlotOf(uint8 Kind,FName Active,TConstArrayView<TPair<FName,int32>> Actives)
{
    switch(Kind)
    {
    case 3: return 3;
    case 4: return BodyInstallSlot;
    case 2:
        for(const TPair<FName,int32>& Each:Actives){if(Each.Key==Active&&Each.Value>=0&&Each.Value<=2){return Each.Value;}}
        return INDEX_NONE;
    default: return INDEX_NONE;
    }
}
TArray<int32> LDHudNext::FInstallWatch::Observe(uint32 Match,TConstArrayView<TPair<int32,int32>> Installed)
{
    TArray<int32> Out;
    const bool bFresh=!bSeeded||Match!=SeenMatch;
    TMap<int32,int32> Now;
    for(const TPair<int32,int32>& Each:Installed)
    {
        Now.Add(Each.Key,Each.Value);
        if(bFresh){continue;}
        // A new serial, or one moved to another slot, flies in.
        const int32* Was=Seen.Find(Each.Key);
        if(!Was||*Was!=Each.Value){Out.AddUnique(Each.Value);}
    }
    Seen=MoveTemp(Now);
    SeenMatch=Match;
    bSeeded=true;
    return Out;
}
FVector2D LDHudNext::SlotFlightOrigin(FVector2D Centre,int32 Index,int32 Options,double Pitch)
{
    if(Options<=0||Index<0||Index>=Options){return Centre;}
    return Centre+FVector2D((double(Index)-double(Options-1)*.5)*Pitch,0.);
}
FLinearColor LDHudNext::PickInk(ELDDemoElement Element,FName StatId)
{
    if(Element!=ELDDemoElement::None){return ChainInk(Element);}
    return StatId.IsNone()?LDBroadcast::Gold:LDRingPaint::StatInk(StatId,LDBroadcast::Gold);
}
void LDHudNext::PaintSlotFlight(const LDUIPaint::FContext& P,int32 Layer,FVector2D From,FVector2D To,const FLinearColor& Ink,double Age)
{
    if(Age<0.||Age>=SlotFlightSeconds){return;}
    const float T=LDTween::Progress(Age,SlotFlightSeconds,LDTween::ECurve::EaseIn);
    const float Lift=float(FMath::Min(220.,FVector2D::Distance(From,To)*.35));
    // The trail: five fading orbs behind the head along the same arc.
    for(int32 Step=4;Step>=1;--Step)
    {
        const float Back=FMath::Max(0.f,T-.06f*float(Step));
        LDFx::Orb(P.WithOpacity(.55f-.1f*float(Step)),Layer,LDFx::Flight(From,To,Back,Lift),Ink,7.f-float(Step));
    }
    LDFx::Orb(P,Layer+1,LDFx::Flight(From,To,T,Lift),Ink,9.f);
    LDFx::Orb(P,Layer+2,LDFx::Flight(From,To,T,Lift),FLinearColor::White,4.f);
}
uint8 LDHudNext::RisenTiers(TConstArrayView<uint8> Before,TConstArrayView<uint8> After)
{
    uint8 Out=0;
    for(int32 Index=0;Index<FMath::Min3(Before.Num(),After.Num(),8);++Index){if(After[Index]>Before[Index]){Out|=uint8(1u<<Index);}}
    return Out;
}
void LDHudNext::PaintTierHalo(const LDUIPaint::FContext& P,int32 Layer,FVector2D Chest,const FLinearColor& Ink,double Age)
{
    if(Age<0.||Age>=TierRiseSeconds){return;}
    // Two rings leave the chest one after the other and fade as they widen.
    for(int32 Ring=0;Ring<2;++Ring)
    {
        const double RingAge=Age-.14*double(Ring);
        if(RingAge<0.){continue;}
        const float T=LDTween::Progress(RingAge,TierRiseSeconds-.14,LDTween::ECurve::EaseOut);
        const float Radius=18.f+90.f*T;
        P.WithOpacity(1.f-T).Stroke(Layer+Ring,NextArcPoints(Chest,Radius,0.f,UE_PI,40),Ink,4.f*(1.f-.6f*T));
    }
    const float Core=1.f-LDTween::Progress(Age,.3,LDTween::ECurve::EaseOut);
    LDFx::Orb(P.WithOpacity(Core),Layer+2,Chest,Ink,16.f);
}
void LDHudNext::PaintSonarWave(const LDUIPaint::FContext& P,int32 Layer,FVector2D Body,float Heading,double Age)
{
    if(Age<0.||Age>=SonarWaveSeconds){return;}
    const float T=LDTween::Progress(Age,SonarWaveSeconds,LDTween::ECurve::EaseOut);
    // It comes in from the pulse's side: from far out towards the body, a 60 degree front that fades as it lands.
    const float Radius=FMath::Lerp(260.f,90.f,T);
    const float Fade=FMath::Min(1.f,4.f*T)*(1.f-T);
    P.WithOpacity(Fade).Stroke(Layer,NextArcPoints(Body,Radius,Heading,UE_PI/6.f),LDBroadcast::Gold,3.f);
    P.WithOpacity(.4f*Fade).Stroke(Layer,NextArcPoints(Body,Radius+10.f,Heading,UE_PI/7.f),LDBroadcast::Gold,1.5f);
}

namespace
{
// From the strip's foot up to the notices' top (LDHUD.cpp: the safe margin, the strip, the lane's gap and refusal room), and
// one notice row: the control's mark stands above all of them.
constexpr float NextLaneFoot=149.f,NextLaneRow=34.f;
// The heart holds the ambience at this share.
constexpr float NextHeartDuck=.35f;
constexpr int32 NextMaxIncoming=3;
// How near its own camp the field guide's arrow stops pointing.
constexpr float NextCampReachCm=700.f;

const TCHAR* NextCampName(ELDDemoCampTier Tier)
{
    switch(Tier)
    {
    case ELDDemoCampTier::Mid: return LDTerms::CampMid;
    case ELDDemoCampTier::High: return LDTerms::CampHigh;
    case ELDDemoCampTier::Upper: return LDTerms::CampUpper;
    case ELDDemoCampTier::Elite: return LDTerms::CampElite;
    case ELDDemoCampTier::Ancient: return LDTerms::CampAncient;
    default: return LDTerms::CampLow;
    }
}
}

void ULDHUD::SetHeart(bool bBeats)
{
    if(bHeartBeats==bBeats){return;}
    bHeartBeats=bBeats;
    HeartBeatSeen=LDHudNext::HeartBeat(FPlatformTime::Seconds());
    UGameInstance* Instance=GetGameInstance();
    if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){Audio->SetAmbienceDuck(bBeats?NextHeartDuck:1.f);}
}
void ULDHUD::ObserveNext(ALDPlayerController& PC)
{
    const double Now=FPlatformTime::Seconds();
    const FLDOwnerState& Own=PC.OwnerState;
    int64 NowMs=0;
    const bool bClock=PC.ReadDemoAuthorityTimeMs(NowMs);
    const bool bAlive=Own.LifePhase==ELDLifePhase::Alive&&Own.Life!=0&&PC.CombatView.Generation==Own.Match&&PC.CombatView.Life==Own.Life&&PC.CombatView.bHasBody;
    if(bClock||!bAlive)
    {
        const uint8 Held=ControlWatch.Now.StatusId;
        ControlWatch.Observe(Own.Match,Own.Life,bAlive?LDHudNext::StrongestControl(PC.CombatView.Statuses,NowMs):LDHudNext::FControl(),NowMs,Now);
        if(ControlWatch.Now.IsSet()&&ControlWatch.Now.StatusId!=Held){ControlName=LDHUD::StatusName(DisplayDefinitions(),ControlWatch.Now.StatusId);}
    }
    DashCancel.Observe(PC.CombatView,Now);
    // S5: a new own hit receipt marks round the pointer; the dash charges and a blink window arc round it.
    PointerArcs=LDHudNext::FPointerArcs();
    if(bAlive&&bClock)
    {
        const FLDCombatCueFacts& Cues=PC.CombatView.Cues;
        if(Cues.LastDealtAtMs>0&&LDHitFeel::TakeFreshReceipt(HitmarkSeenMs,Cues.LastDealtAtMs,NowMs))
        {
            HitmarkAt=Now;
            HitmarkFlags=Cues.LastDealtFlags;
            ObserveRecipeDebut(PC,Cues.bReleasedBasic?NAME_None:Cues.CastDefinitionId,Now);
        }
        int64 DashReadyAtMs=0,DashCooldownMs=0,BlinkUntilMs=0;
        int32 DashCharges=0;
        for(const FLDCombatEntryView& Entry:PC.CombatView.Entries)
        {
            if(Entry.Entry==ELDCombatEntry::Dash){DashReadyAtMs=Entry.ReadyAtMs;DashCooldownMs=Entry.CooldownMs;DashCharges=Entry.Charges;}
            else if(Entry.BlinkUntilMs>NowMs){BlinkUntilMs=FMath::Max(BlinkUntilMs,Entry.BlinkUntilMs);}
        }
        if(BlinkUntilMs!=BlinkSeenUntilMs)
        {
            BlinkSeenUntilMs=BlinkUntilMs;
            BlinkSpanMs=BlinkUntilMs>NowMs?BlinkUntilMs-NowMs:0;
        }
        PointerArcs=LDHudNext::PointerArcsOf(DashReadyAtMs,DashCharges,DashCooldownMs,BlinkUntilMs,BlinkSpanMs,NowMs);
        if(ActionSlots.IsValidIndex(3)){PointerArcs.FlashPiece=ActionSlots[3].ChargeWatch.BackPip;PointerArcs.FlashAt=ActionSlots[3].ChargeWatch.BackAt;}
    }
    if(bAlive){ObservePerfectDodge(PC,Now);}
    else{PerfectDodge.Reset();}
    ObserveInstalls(PC,Now);
    // Below the strip's low threshold the heart is heard on each beat the screen's edges show.
    SetHeart(bOwnLowHealth&&bAlive&&!bFrozenForTeardown&&Band&&Band->IsVisible());
    if(bHeartBeats)
    {
        if(const int64 Beat=LDHudNext::HeartBeat(Now);Beat!=HeartBeatSeen)
        {
            HeartBeatSeen=Beat;
            LDWidgets::PlayCue(this,ELDAudioCue::LowHealthHeart);
        }
    }
}

UWidget* ULDHUD::InstallSlotWidget(int32 SlotIndex) const
{
    if(SlotIndex==LDHudNext::BodyInstallSlot){return BodySlot;}
    return ActionSlots.IsValidIndex(SlotIndex)?ActionSlots[SlotIndex].Box.Get():nullptr;
}

void ULDHUD::ObserveInstalls(const ALDPlayerController& PC,double Now)
{
    const FLDProgressionView* Progression=PC.ReadOwnProgression();
    if(Progression&&Progression->bValid)
    {
        TArray<TPair<FName,int32>> Actives;
        for(const FLDActiveSlotView& Active:Progression->Actives){Actives.Emplace(Active.DefinitionId,int32(Active.Slot));}
        TArray<TPair<int32,int32>> Installed;
        for(const FLDCardInstanceView& Card:Progression->Cards)
        {
            const int32 Into=LDHudNext::InstallSlotOf(uint8(Card.Target.Kind),Card.Target.Active,Actives);
            if(Into!=INDEX_NONE){Installed.Emplace(int32(Card.Serial),Into);}
        }
        // A4: from the picked card's place (its left, middle or right seat about the offer's middle; with the panel shut, the
        // screen's) in its element's or stat's colour.
        const FGeometry& Around=ChoicesPanel&&ChoicesPanel->IsVisible()?ChoicesPanel->GetCachedGeometry():GetCachedGeometry();
        FVector2D From=Around.LocalToAbsolute(Around.GetLocalSize()*.5);
        FLinearColor Ink=LDBroadcast::Gold;
        if(ChoicesPanel)
        {
            const ULDChoicesPanel::FPickNote& Pick=ChoicesPanel->LastPick();
            if(Pick.At>=0.&&FPlatformTime::Seconds()-Pick.At<LDHudNext::PickFlightMemorySeconds)
            {
                From=LDHudNext::SlotFlightOrigin(From,Pick.Index,Pick.Options,double(LDHudNext::PickCardPitch)*FMath::Max(Around.Scale,.25f));
                const FLDDemoContentDefinitions* PickContent=DisplayContent?&DisplayContent->Get():nullptr;
                const FString StatId=PickContent?LDHUD::CardStatId(PickContent,Pick.Card):FString();
                Ink=LDHudNext::PickInk(Pick.Element,StatId.IsEmpty()?NAME_None:FName(*StatId));
            }
        }
        for(const int32 Into:InstallWatch.Observe(PC.OwnerState.Match,Installed))
        {
            SlotFlights.RemoveAll([Into](const FSlotFlight& Flight){return Flight.Slot==Into;});
            SlotFlights.Add({Into,From,Now,false,Ink});
        }
    }
    for(int32 Index=SlotFlights.Num()-1;Index>=0;--Index)
    {
        FSlotFlight& Flight=SlotFlights[Index];
        if(Now-Flight.At<LDHudNext::SlotFlightSeconds){continue;}
        if(!Flight.bLanded)
        {
            Flight.bLanded=true;
            if(UWidget* Target=InstallSlotWidget(Flight.Slot)){LDMotion::Pop(Target,1.16f);}
            if(Flight.Slot>=0&&Flight.Slot<5){SlotLandedAt[Flight.Slot]=Now;}
        }
        SlotFlights.RemoveAt(Index);
    }
}

void ULDHUD::ObserveRecipeDebut(const ALDPlayerController& PC,FName DefinitionId,double Now)
{
    if(DefinitionId.IsNone()){return;}
    const FLDDemoContentDefinitions* Content=DisplayDefinitions();
    const FLDDemoRecipeDefinition* Recipe=LDHUD::SlotRecipe(Content,PC.ReadOwnProgression(),DefinitionId);
    if(!Recipe||!RecipeDebut.Take(PC.OwnerState.Match,Recipe->Id,LDHUD::ContentName(Content,Recipe->Id),Now)){return;}
    UE_LOG(LogLDUI,Log,TEXT("LD_RECIPE_DEBUT recipe=%s skill=%s"),*Recipe->Id,*DefinitionId.ToString());
    LDWidgets::PlayCue(this,ELDAudioCue::UIRecipe);
}

void ULDHUD::ObservePerfectDodge(const ALDPlayerController& PC,double Now)
{
    const ALDWorldViewRelay* Relay=PC.LocalView();
    const ALDCharacter* Body=Cast<ALDCharacter>(PC.GetPawn());
    const ULDHumanoidVisualComponent* Own=Body?Body->FindComponentByClass<ULDHumanoidVisualComponent>():nullptr;
    const FLDWorldView* Frame=Relay&&Body?LDMinimapRaster::AuthorizedFrame(true,PC.OwnerState.Match,PC.OwnerState.Life,Relay->ReadObservedFrame()):nullptr;
    if(!Frame||!DisplayContent||!Own){PerfectDodge.Reset();return;}
    const LDCastLook::FDangerTerms Terms=LDCastLook::DangerTermsOf(DisplayContent->Get().Parameters);
    const FVector OwnAt=Body->GetActorLocation();
    for(const FLDObservedUnitView& Unit:Frame->Units)
    {
        if(Unit.Kind==ELDObservedUnitKind::Contender&&Unit.ContenderId==PC.OwnerState.ContenderId){continue;}
        const ULDHumanoidVisualComponent* Caster=Relay->ReadPresentedBody(Unit.Handle,Unit.ObservationEpoch);
        ULDHumanoidVisualComponent::FGroundWindup Tell;
        if(!Caster||!Caster->ReadGroundWindup(Tell)||Tell.ComboStep!=0){continue;}
        const LDCastLook::FDangerShape Shape=LDCastLook::DangerShapeOf(Tell.Cast,Tell.Feet,Tell.Forward,nullptr,Caster->LocksLocalObserver());
        LDCastLook::FDangerProbe Probe;
        Probe.CasterCm=FVector::Dist2D(OwnAt,Tell.Feet);
        Probe.ClearanceCm=LDCastLook::DangerClearanceCm(Shape,OwnAt,LDCastLook::LocalBodyRadiusCm);
        // Only a heavy release (its danger frame, as if the body stood inside) counts.
        LDCastLook::FDangerProbe Inside=Probe;
        Inside.ClearanceCm=0.;
        if(!LDCastLook::DangerFrameOf(Tell.Cast,false,Inside,Terms).bFrame){continue;}
        PerfectDodge.Tell(Unit.Handle,Now+double(1.f-Tell.Progress)*double(Tell.WindupSeconds),Probe.ClearanceCm<=0.,Now);
    }
    if(const double Launch=Own->DashLaunchedAt();Launch>=0.&&Launch!=PerfectDodgeLaunchSeen)
    {
        PerfectDodgeLaunchSeen=Launch;
        PerfectDodge.Dash(Now);
    }
    if(PerfectDodge.Settle(Now))
    {
        UE_LOG(LogLDUI,Log,TEXT("LD_PERFECT_DODGE at=%.2f"),Now);
        UGameInstance* Instance=GetGameInstance();
        if(auto* Audio=Instance?Instance->GetSubsystem<ULDAudioSubsystem>():nullptr){Audio->Play(ELDAudioCue::SelfDash,.8f,1.5f);}
    }
}

void ULDHUD::RefreshFieldGuide(const ALDPlayerController& PC,const FLDPublicMatchView& Public,bool bOwnMatch,bool bClock,int64 NowMs)
{
    GuideBarView=LDHUD::FTurfBarView();
    const FLDOwnerState& Own=PC.OwnerState;
    if(FieldGoalMatch!=Own.Match){FieldGoalMatch=Own.Match;FieldGoal=NAME_None;}
    const ALDCharacter* Body=Cast<ALDCharacter>(PC.GetPawn());
    const FLDTimelineView& Timeline=Public.Timeline;
    if(!bOwnMatch||!bClock||!Body||!DisplayContent||Own.LifePhase!=ELDLifePhase::Alive||Public.Phase!=ELDMatchPhase::Development||Public.Showdown.bStarted
        ||Timeline.Stage!=ELDMatchStage::Field||Timeline.FieldEndT<0||!PC.Controls||!PC.Controls->FieldGuideShown()){return;}
    const FLDDemoContentDefinitions& Content=DisplayContent->Get();
    const FVector Feet=Body->PresentedLocation();
    TArray<LDHudNext::FFieldSite> Sites;
    TArray<int64> ClosesAt;
    // First what everyone may fight over now: the flags, the arena, the black box (its carrier's goal is the dock).
    for(const FLDObjectiveView& Goal:Public.Objectives)
    {
        if(Goal.Phase!=ELDObjectivePhase::Open||Goal.Kind==ELDObjectiveKind::None){continue;}
        LDHudNext::FFieldSite& Site=Sites.AddDefaulted_GetRef();
        Site.Key=FName(*FString::Printf(TEXT("goal_%d_%d"),int32(Goal.Serial),int32(Goal.Slot)));
        const bool bOwnBox=Goal.Kind==ELDObjectiveKind::Escort&&Goal.Carrier.IsValid()&&Goal.Carrier==Own.ContenderId;
        Site.AtCm=bOwnBox?Goal.CentreCm:Goal.GoalCm();
        const bool bLooseBox=Goal.Kind==ELDObjectiveKind::Escort&&!bOwnBox;
        Site.RadiusCm=bLooseBox?200.f:Goal.RadiusCm;
        const FLDDemoObjectiveParameters& Terms=Content.Parameters.Objective;
        switch(Goal.Kind)
        {
        case ELDObjectiveKind::MiniFlag: Site.Name=LDTerms::SitePoints(LDTerms::MiniFlag,Terms.FlagPoints);Site.Glyph=LDTerms::FlagGlyph;break;
        case ELDObjectiveKind::Arena: Site.Name=Terms.ArenaPointsMin>0?FString(LDTerms::Arena):LDTerms::SitePoints(LDTerms::Arena,Terms.ArenaPoints);Site.Glyph=LDTerms::ArenaGlyph;break;
        default: Site.Name=bOwnBox?FString(LDTerms::EscortDock):LDTerms::SitePoints(LDTerms::EscortBox,Terms.EscortPoints);Site.Glyph=LDTerms::EscortGlyph;break;
        }
        ClosesAt.Add(Goal.ClosesAtT);
    }
    if(Sites.IsEmpty())
    {
        // Else the camps that stand this segment and that the own build beats (the same verdict their map marks wear).
        const ULDMapRegistry* Registry=GetWorld()?GetWorld()->GetSubsystem<ULDMapRegistry>():nullptr;
        const FLDDemoWorldGeometry* Geometry=Registry?Registry->GetGeometry():nullptr;
        if(!Geometry){return;}
        const FString Key=FString::Printf(TEXT("%s/%u/%u/%d/%p"),*Registry->Revision().MapId.ToString(),Registry->Revision().LayoutRevision,
            Registry->Revision().GeometryRevision,int32(Timeline.FieldSegment),static_cast<const void*>(DisplayContent.Get()));
        if(FieldCampsKey!=Key)
        {
            FieldCampsKey=Key;FieldCamps.Reset();
            FLDCampRoster Roster;FString Error;
            if(LDCamp::BuildRoster(Content,*Geometry,Roster,Error))
            {
                for(const FLDCampSpec& Camp:Roster.Segments.IsValidIndex(Timeline.FieldSegment)?Roster.Segments[Timeline.FieldSegment]:Roster.Camps)
                {
                    FFieldCamp& Kept=FieldCamps.AddDefaulted_GetRef();
                    Kept.Id=Camp.CampId;Kept.AtCm=Camp.AnchorCm;Kept.Tier=Camp.Tier;
                }
            }
            else{UE_LOG(LogLDUI,Error,TEXT("LD_HUD_FIELD_GUIDE_CAMPS_UNAVAILABLE %s"),*Error);}
        }
        const FLDProgressionView* Progression=PC.ReadOwnProgression();
        const int32 Stage=LDHUD::StandingCampStage(&Content.Parameters,Timeline);
        if(!Progression||Stage==INDEX_NONE||PC.CombatView.Generation!=Own.Match||!FieldThreat.Observe(*Progression,PC.CombatView,*DisplayContent)){return;}
        const ALDWorldViewRelay* Relay=PC.LocalView();
        const FLDWorldView* Frame=Relay?LDMinimapRaster::AuthorizedFrame(true,Own.Match,Own.Life,Relay->ReadObservedFrame()):nullptr;
        for(const FFieldCamp& Camp:FieldCamps)
        {
            if(Public.CampActivation.IsDormant(Camp.Id)||(Frame&&Frame->WitnessedEmptyCamps.Contains(Camp.Id))
                ||FieldThreat.TierVerdict(Camp.Tier,uint8(Stage))!=ELDCampThreat::Can){continue;}
            LDHudNext::FFieldSite& Site=Sites.AddDefaulted_GetRef();
            Site.Key=Camp.Id;Site.AtCm=Camp.AtCm;Site.RadiusCm=NextCampReachCm;
            const FLDFieldMarkerView* Marker=Public.Markers.FindByPredicate([&Camp](const FLDFieldMarkerView& Each)
            {return Each.Phase==ELDFieldMarkerPhase::Revealed&&Each.CampId==Camp.Id;});
            Site.Name=Marker?LDHUD::MarkerPlateName(*Marker,&Content.Parameters):FString(NextCampName(Camp.Tier));
            Site.Glyph=LDTerms::FieldCampGlyph;
        }
    }
    const int32 Picked=LDHudNext::PickFieldSite(Sites,Feet,FieldGoal);
    if(Picked==INDEX_NONE){FieldGoal=NAME_None;return;}
    const LDHudNext::FFieldSite& Site=Sites[Picked];
    FieldGoal=Site.Key;
    GuideBarView.bShown=true;
    GuideBarView.Head=Site.Name;GuideBarView.Glyph=Site.Glyph;
    GuideBarView.bHasGoal=true;GuideBarView.GoalCm=Site.AtCm;GuideBarView.GoalRadiusCm=Site.RadiusCm;
    if(const double Far=FVector::Dist2D(Feet,Site.AtCm);Far>double(Site.RadiusCm))
    {GuideBarView.Distance=LDHUD::CompassWord(Feet,Site.AtCm)+TEXT(" ")+LDHUD::CompactMetres(Far);}
    if(ClosesAt.IsValidIndex(Picked))
    {
        const int64 LeftMs=ClosesAt[Picked]-LDMatchTimeline::FieldNowFromView(Timeline,NowMs);
        if(LeftMs>0){GuideBarView.Countdown=LDHUD::Clock(LeftMs);}
    }
}

void ULDHUD::PaintSlotFace(const LDUIPaint::FContext& P,int32 Index) const
{
    if(!ActionSlots.IsValidIndex(Index)){return;}
    const FLDHUDActionSlot& Entry=ActionSlots[Index];
    // No element: the constant ink backing stays as it is.
    if(Entry.FaceElement==0&&!Entry.bFaceRecipe){return;}
    const FBox2D Face(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));
    const FLinearColor Ink=Entry.FaceElement!=0?Entry.FxInk:LDBroadcast::Gold;
    const LDUIPaint::FContext In=P.WithOpacity(Entry.AppliedDim);
    const auto Shaded=[&Ink](float Share){return FLinearColor(Ink.R*Share,Ink.G*Share,Ink.B*Share,1.f);};
    // Full colour at the top, dark at the foot where the key, the cost and the emblem stand; the white line art reads on both.
    In.Polygon(P.Layer,{Face.Min,FVector2D(Face.Max.X,Face.Min.Y),Face.Max,FVector2D(Face.Min.X,Face.Max.Y)},
        LDUIPaint::FFill::Linear(180.f,{{0.f,Shaded(.62f)},{.55f,Shaded(.34f)},{1.f,Shaded(.10f)}}));
}
void ULDHUD::PaintSlotOver(const LDUIPaint::FContext& P,int32 Index,const FBox2D& Capsule) const
{
    const FLDHUDActionSlot& Entry=ActionSlots[Index];
    const FBox2D Box(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));
    if(Entry.bFaceRecipe)
    {
        // A completed recipe: a gold rim inside the state's own rule, lit at the top; dim while the slot cools or is short.
        const float Lit=Entry.CooldownFraction>0.f?.45f:FMath::Max(Entry.AppliedDim,.45f);
        const FBox2D Rim=LDUIPaint::Grow(Box,-LDBroadcast::RuleWidth);
        P.Edge(P.Layer,LDUIPaint::EShape::Rounded,Rim,0.f,LDBroadcast::Gold.CopyWithNewOpacity(Lit),3.f);
        P.InnerHalo(P.Layer,LDUIPaint::EShape::Rounded,Rim,0.f,LDBroadcast::Gold.CopyWithNewOpacity(.35f*Lit),9.f);
    }
    // D cancelled a windup: the D slot flashes and says so; the cancelled skill's own slot runs its real recast.
    const double Now=FPlatformTime::Seconds(),Age=DashCancel.At>=0.?Now-DashCancel.At:-1.;
    // S6: a perfect dodge sweeps the D slot.
    if(Index==3&&PerfectDodge.At>=0.&&Now-PerfectDodge.At<.5)
    {LDFx::Sheen(P,P.Layer+1,Box,Now-PerfectDodge.At,LDInk::QuickWit.CopyWithNewOpacity(.85f),.5);}
    // 10 (HUD motion batch 3): after the confirmed respawn the slots come back from dark one after another, each with a sweep.
    if(const double Back=OwnFx.RespawnAt>=0.?Now-OwnFx.RespawnAt:-1.;Back>=0.&&Back<LDHudBeats::RespawnSeconds())
    {
        if(const float Dark=LDHudBeats::SlotDark(Index,Back);Dark>0.f){P.Fill(P.Layer+1,Box,LDBroadcast::Ink.CopyWithNewOpacity(.75f*Dark),0.f);}
        LDFx::Sheen(P,P.Layer+1,Box,Back-double(Index)*LDHudBeats::SlotStagger-.08,LDInk::Light(.8f),.34);
    }
    // A4: a card just flown into this slot sweeps it once.
    if(Index>=0&&Index<4&&SlotLandedAt[Index]>=0.&&Now-SlotLandedAt[Index]<LDHudNext::SlotLandSheenSeconds)
    {LDFx::Sheen(P,P.Layer+1,Box,Now-SlotLandedAt[Index],LDBroadcast::Gold.CopyWithNewOpacity(.9f),LDHudNext::SlotLandSheenSeconds);}
    if(Age<0.){return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(Index==3)
    {
        if(Age<LDHudNext::CancelFlashSeconds)
        {
            const float Flash=1.f-LDTween::Progress(Age,LDHudNext::CancelFlashSeconds,LDTween::ECurve::EaseOut);
            LDBroadcastPaint::Block(P,P.Layer,Box,LDInk::QuickWit.CopyWithNewOpacity(.75f*Flash));
        }
        if(Age<LDHudNext::CancelWordSeconds)
        {
            const float In=LDTween::Progress(Age,.14,LDTween::ECurve::Back),Out=1.f-LDTween::Progress(Age-(LDHudNext::CancelWordSeconds-.2),.2,LDTween::ECurve::EaseIn);
            const FSlateFontInfo Font=LDBroadcastPaint::LabelFont(18.f,true);
            const FVector2D Centre=Capsule.GetCenter()+FVector2D(0.,-4.+10.*(1.-double(In)));
            const FVector2D Half(FMath::Max(Capsule.GetSize().X,LDBroadcastPaint::Measure(LDTerms::DashCancelled,Font).X+20.)*.5,13.);
            const LDUIPaint::FContext Word=P.WithOpacity(FMath::Clamp(FMath::Min(In,Out),0.f,1.f));
            Word.Fill(P.Layer+2,FBox2D(Centre-Half,Centre+Half),LDInk::QuickWit,float(Half.Y));
            LDBroadcastPaint::Text(Word,P.Layer+3,LDTerms::DashCancelled,Font,Centre,LDBroadcast::Ink,FVector2D(.5,.5));
        }
        return;
    }
    int64 NowMs=0;
    if(!PC||Index>2||DashCancel.RecastMs<=0||PC->SkillAtKey[Index]!=DashCancel.Entry||!PC->ReadDemoAuthorityTimeMs(NowMs)||NowMs>=DashCancel.ReadyAtMs
        ||Entry.CooldownFraction<=0.f){return;}
    const float Left=float(FMath::Clamp(double(DashCancel.ReadyAtMs-NowMs)/double(DashCancel.RecastMs),0.,1.));
    const FBox2D Ring=LDUIPaint::Grow(Box,5.f);
    LDFx::FrameProgress(P,P.Layer+1,Ring,1.f,LDBroadcast::Ink.CopyWithNewOpacity(.7f),5.f);
    LDFx::FrameProgress(P,P.Layer+2,Ring,Left,LDInk::QuickWit,5.f);
}

void ULDHUD::PaintOffscreenThreats(const LDUIPaint::FContext& P,const FVector2D& Size,double Now) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ALDWorldViewRelay* Relay=PC?PC->LocalView():nullptr;
    const ALDCharacter* Body=PC?Cast<ALDCharacter>(PC->GetPawn()):nullptr;
    const FLDWorldView* Frame=Relay&&Body?LDMinimapRaster::AuthorizedFrame(PC->OwnerState.LifePhase==ELDLifePhase::Alive,PC->OwnerState.Match,
        PC->OwnerState.Life,Relay->ReadObservedFrame()):nullptr;
    int32 ViewW=0,ViewH=0;
    if(PC){PC->GetViewportSize(ViewW,ViewH);}
    if(!Frame||!DisplayContent||ViewW<=0||ViewH<=0){IncomingSince.Reset();return;}
    const FLDWorldProjector Projector(PC);
    const FVector2D Fit=Size/FVector2D(ViewW,ViewH);
    // The direction from the screen's middle to a place off the screen; false while it is on it.
    const auto Beyond=[&](const FVector& At,FVector2D& To)
    {
        FVector2D Screen;
        const bool bFront=Projector.Project(At,Screen);
        Screen*=Fit;
        if(bFront&&Screen.X>=0.&&Screen.Y>=0.&&Screen.X<=Size.X&&Screen.Y<=Size.Y){return false;}
        To=bFront?Screen-Size*.5:Size*.5-Screen;
        return !To.IsNearlyZero();
    };
    {
        // A blow from beyond the screen lights that side's edge, the newest one of each side.
        double Newest[5]={-1.,-1.,-1.,-1.,-1.};
        for(const auto& Blow:Relay->ReadIncomingBlows())
        {
            FVector2D To;
            if(Now-Blow.AtSeconds>=LDHudNext::EdgeHitSeconds||!Beyond(Blow.FromCm,To)){continue;}
            double& At=Newest[uint8(LDHudNext::EdgeOf(To,Size))];
            At=FMath::Max(At,Blow.AtSeconds);
        }
        for(int32 Edge=1;Edge<5;++Edge)
        {if(Newest[Edge]>=0.){LDHudNext::PaintEdgeHit(P,P.Layer,Size,LDHudNext::EEdge(Edge),Now-Newest[Edge]);}}
    }
    // Only a unit of the own current frame has a shown body, so nothing the fog hides is ever told here.
    const FLDDemoContentDefinitions& Content=DisplayContent->Get();
    const LDCastLook::FDangerTerms Terms=LDCastLook::DangerTermsOf(Content.Parameters);
    const FVector OwnAt=Body->GetActorLocation();
    const auto* GS=GetWorld()?GetWorld()->GetGameState<ALDGameState>():nullptr;
    TArray<FBox2D> Avoid;
    TArray<FGuid,TInlineAllocator<NextMaxIncoming>> Shown;
    for(const FLDObservedUnitView& Unit:Frame->Units)
    {
        if(Shown.Num()>=NextMaxIncoming){break;}
        if(Unit.Kind==ELDObservedUnitKind::Contender&&Unit.ContenderId==PC->OwnerState.ContenderId){continue;}
        const ULDHumanoidVisualComponent* Caster=Relay->ReadPresentedBody(Unit.Handle,Unit.ObservationEpoch);
        ULDHumanoidVisualComponent::FGroundWindup Tell;
        if(!Caster||!Caster->ReadGroundWindup(Tell)||Tell.ComboStep!=0){continue;}
        LDCastLook::FDangerProbe Probe;
        Probe.CasterCm=FVector::Dist2D(OwnAt,Tell.Feet);
        Probe.ClearanceCm=LDCastLook::DangerClearanceCm(LDCastLook::DangerShapeOf(Tell.Cast,Tell.Feet,Tell.Forward,nullptr,Caster->LocksLocalObserver()),
            OwnAt,LDCastLook::LocalBodyRadiusCm);
        if(Probe.ClearanceCm<0.||Probe.ClearanceCm>LDCastLook::DangerNearCm||!LDCastLook::DangerFrameOf(Tell.Cast,false,Probe,Terms).bFrame){continue;}
        FVector2D To;
        if(!Beyond(Tell.Feet+FVector(0.,0.,90.),To)){continue;}
        if(Shown.IsEmpty())
        {
            for(const FSlateRect& Area:WorldLabelReservedAreas(P.Geometry)){Avoid.Emplace(FVector2D(Area.Left,Area.Top),FVector2D(Area.Right,Area.Bottom));}
        }
        const LDHUD::FEdgeMarkPlace Place=LDHUD::EdgeMarkPlace(To,Size,LDHudNext::IncomingChip,Avoid,34.f,26.f);
        LDHudNext::FIncoming Cast;
        Cast.Edge=LDHudNext::EdgeOf(To,Size);Cast.Tip=Place.Tip;Cast.Dir=Place.Dir;Cast.Centre=Place.ChipCentre;Cast.Progress=Tell.Progress;
        if(Unit.Kind==ELDObservedUnitKind::Contender){Cast.Seat=GS?LDHUD::SeatOf(GS->DemoLobby,Unit.ContenderId):INDEX_NONE;}
        if(Cast.Seat==INDEX_NONE){Cast.Glyph=LDHUD::IconGlyph(LDHUD::CreatureName(&Content,Unit.CreatureId));}
        Avoid.Emplace(Place.ChipCentre-LDHudNext::IncomingChip*.5,Place.ChipCentre+LDHudNext::IncomingChip*.5);
        const double Since=IncomingSince.FindOrAdd(Unit.Handle,Now);
        Shown.Add(Unit.Handle);
        LDHudNext::PaintIncoming(P,P.Layer+1,Size,Cast,Now,Now-Since);
    }
    for(auto It=IncomingSince.CreateIterator();It;++It){if(!Shown.Contains(It.Key())){It.RemoveCurrent();}}
}
void ULDHUD::PaintNext(const LDUIPaint::FContext& P,const FVector2D& Size,double Now) const
{
    PaintOffscreenThreats(P,Size,Now);
    const float TextScale=AppliedScale>0.f?AppliedScale:1.f;
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!Workshop||!Workshop->IsOpen())
    {
        // 淫人王: the disc stands left of the own life panel, off both fighters, and a control too short to answer shows none.
        const bool bDuel=LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl;
        const FVector2D Centre=bDuel?FVector2D(Size.X*.5-LDHudNext::DuelControlLeft,Size.Y-LDHudNext::DuelControlUp)
            :LDHudNext::ControlCentre(Size,float(Size.Y)-NextLaneFoot-float(PersonalLaneRows)*NextLaneRow*TextScale);
        const bool bWorth=!bDuel||ControlWatch.LongestMs>=LDHudNext::DuelControlMinMs;
        const auto PictureOf=[this](uint8 StatusId)->UTexture2D*
        {
            const FString IconId=LDHUD::StatusIconId(DisplayContent?&DisplayContent->Get():nullptr,StatusId);
            return IconId.IsEmpty()?nullptr:LDUIIcons::Find(IconId);
        };
        int64 NowMs=0;
        if(bWorth&&ControlWatch.Now.IsSet()&&PC&&PC->ReadDemoAuthorityTimeMs(NowMs)&&NowMs<ControlWatch.Now.ExpiresAtMs)
        {
            const double Age=Now-ControlWatch.LandedAt;
            const float Breath=.42f+.16f*float(FMath::Sin(Now*UE_DOUBLE_PI*2.2));
            LDFx::Vignette(P,P.Layer,Size,LDInk::CardControl.CopyWithNewOpacity(Breath*LDTween::Progress(Age,.12,LDTween::ECurve::EaseOut)));
            LDHudNext::PaintControl(P,P.Layer+4,Centre,PictureOf(ControlWatch.Now.StatusId),LDHUD::IconGlyph(ControlName),ControlName,
                ControlWatch.Left(NowMs),double(ControlWatch.Now.ExpiresAtMs-NowMs)/1000.,Age,TextScale);
        }
        else if(bWorth&&ControlWatch.EndedAt>=0.&&Now-ControlWatch.EndedAt<LDHudNext::ControlShatterSeconds)
        {LDHudNext::PaintControlShatter(P,P.Layer+4,Centre,PictureOf(ControlWatch.EndedId),Now-ControlWatch.EndedAt);}
    }
    const bool bWorkshop=Workshop&&Workshop->IsOpen();
    if(!bWorkshop&&FSlateApplication::IsInitialized())
    {
        const FVector2D Pointer(P.Geometry.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
        LDHudNext::PaintPointerArcs(P,P.Layer+12,Pointer,PointerArcs,GetWorld()?GetWorld()->GetRealTimeSeconds():-1.);
        if(HitmarkAt>=0.){LDHudNext::PaintHitmark(P,P.Layer+12,Pointer,LDHudNext::HitmarkOf(HitmarkFlags),Now-HitmarkAt);}
    }
    if(!bWorkshop&&PC&&PerfectDodge.At>=0.&&Now-PerfectDodge.At<LDHudNext::PerfectDodgeSeconds)
    {
        if(const APawn* Body=PC->GetPawn())
        {
            int32 ViewW=0,ViewH=0;
            PC->GetViewportSize(ViewW,ViewH);
            FVector2D Screen;
            if(ViewW>0&&ViewH>0&&FLDWorldProjector(PC).Project(Body->GetActorLocation()+FVector(0.,0.,120.),Screen))
            {
                LDHudNext::PaintPerfectDodge(P,P.Layer+13,Screen*(Size/FVector2D(ViewW,ViewH)),Now-PerfectDodge.At,TextScale);
            }
        }
    }
    if(!bWorkshop&&PC&&RecipeDebut.At>=0.&&Now-RecipeDebut.At<LDHudNext::RecipeDebutSeconds)
    {
        if(const APawn* Body=PC->GetPawn())
        {
            int32 ViewW=0,ViewH=0;
            PC->GetViewportSize(ViewW,ViewH);
            FVector2D Screen;
            if(ViewW>0&&ViewH>0&&FLDWorldProjector(PC).Project(Body->GetActorLocation()+FVector(0.,0.,150.),Screen))
            {
                LDHudNext::PaintRecipeDebut(P,P.Layer+13,Screen*(Size/FVector2D(ViewW,ViewH)),RecipeDebut.Name,Now-RecipeDebut.At,TextScale);
            }
        }
    }
    if(!bWorkshop&&ChainBadge.At>=0.&&Now-ChainBadge.At<LDHudNext::ChainBadgeSeconds&&!ActionSlots.IsEmpty()&&ActionSlots.Last().Box)
    {
        const UWidget* Last=ActionSlots.Last().Box;
        if(Last->IsVisible())
        {
            const FGeometry& Geometry=Last->GetCachedGeometry();
            const FVector2D TopRight=P.Geometry.AbsoluteToLocal(Geometry.LocalToAbsolute(FVector2D(Geometry.GetLocalSize().X,0.)));
            LDHudNext::PaintChainBadge(P,P.Layer+12,TopRight,ChainBadge,Now,TextScale);
        }
    }
    // A4: the picked cards' orbs on their way into the slots.
    for(const FSlotFlight& Flight:SlotFlights)
    {
        const UWidget* Target=InstallSlotWidget(Flight.Slot);
        if(!Target||!Target->IsVisible()){continue;}
        const FGeometry& Geometry=Target->GetCachedGeometry();
        const FVector2D To=P.Geometry.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize()*.5));
        LDHudNext::PaintSlotFlight(P,P.Layer+14,P.Geometry.AbsoluteToLocal(Flight.FromAbs),To,Flight.Ink,Now-Flight.At);
    }
    const double BodyLanded=SlotLandedAt[LDHudNext::BodyInstallSlot];
    if(BodySlot&&BodySlot->IsVisible()&&BodyLanded>=0.&&Now-BodyLanded<LDHudNext::SlotLandSheenSeconds)
    {
        const FGeometry& Geometry=BodySlot->GetCachedGeometry();
        const FBox2D Box(P.Geometry.AbsoluteToLocal(Geometry.LocalToAbsolute(FVector2D::ZeroVector)),
            P.Geometry.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize())));
        LDFx::Sheen(P,P.Layer+12,Box,Now-BodyLanded,LDBroadcast::Gold.CopyWithNewOpacity(.9f),LDHudNext::SlotLandSheenSeconds);
    }
    if(bWorkshop||!PC){return;}
    const APawn* Body=PC->GetPawn();
    int32 ViewW=0,ViewH=0;
    PC->GetViewportSize(ViewW,ViewH);
    if(!Body||ViewW<=0||ViewH<=0){return;}
    const FLDWorldProjector Projector(PC);
    const FVector2D Fit=Size/FVector2D(ViewW,ViewH);
    // A6: a stat tier opened: its colour rings out from the chest and sweeps the health strip; its cell bursts.
    if(TierRiseAt>=0.&&Now-TierRiseAt<LDHudNext::TierRiseSeconds&&TierRiseStat!=INDEX_NONE)
    {
        const FLinearColor Ink=LDRingPaint::StatInk(FName(*LDMilestones::StatIdOf(ELDMilestoneStat(TierRiseStat))),LDBroadcast::Gold);
        FVector2D Screen;
        if(Projector.Project(Body->GetActorLocation()+FVector(0.,0.,90.),Screen)){LDHudNext::PaintTierHalo(P,P.Layer+13,Screen*Fit,Ink,Now-TierRiseAt);}
        const auto BoxOf=[&P](const UWidget* W)
        {
            const FGeometry& Geometry=W->GetCachedGeometry();
            return FBox2D(P.Geometry.AbsoluteToLocal(Geometry.LocalToAbsolute(FVector2D::ZeroVector)),
                P.Geometry.AbsoluteToLocal(Geometry.LocalToAbsolute(Geometry.GetLocalSize())));
        };
        if(HealthBarSpot&&HealthBarSpot->IsVisible()){LDFx::Sheen(P,P.Layer+12,BoxOf(HealthBarSpot),Now-TierRiseAt,Ink.CopyWithNewOpacity(.85f),.6);}
        if(StatBar)
        {
            if(const UWidget* Cell=StatBar->MilestoneCell(TierRiseStat);Cell&&Cell->IsVisible())
            {LDFx::Burst(P,P.Layer+12,BoxOf(Cell),Ink,Now-TierRiseAt);}
        }
    }
    // B2: a carried marker's pulse sweeps a gold front in from its side (only at the pulse; nothing between pulses).
    if(SonarWaveAt>=0.&&Now-SonarWaveAt<LDHudNext::SonarWaveSeconds)
    {
        FVector2D Screen;
        const FVector2D Flat(SonarWaveFrom-Body->GetActorLocation());
        if(!Flat.IsNearlyZero()&&Projector.Project(Body->GetActorLocation(),Screen))
        {
            FVector2D Far;
            const FVector Toward=Body->GetActorLocation()+FVector(Flat.GetSafeNormal()*400.,0.);
            if(Projector.Project(Toward,Far))
            {
                const FVector2D Dir=(Far-Screen)*Fit;
                if(!Dir.IsNearlyZero()){LDHudNext::PaintSonarWave(P,P.Layer+11,Screen*Fit,float(FMath::Atan2(Dir.Y,Dir.X)),Now-SonarWaveAt);}
            }
        }
    }
}
