#include "UI/LDBroadcastPaint.h"
#include "Character/LDBrawlPortraits.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Core/LDLog.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDFxPaint.h"
#include "UI/LDUIBackgrounds.h"
#include "UI/LDUIFonts.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"

float LDBroadcastPaint::Lean(float Height)
{
    return Height*FMath::Tan(FMath::DegreesToRadians(LDBroadcast::SkewDegrees));
}
TArray<FVector2D> LDBroadcastPaint::Slab(const FBox2D& Box,bool bFlatLeft,bool bFlatRight)
{
    const double Half=Lean(float(Box.Max.Y-Box.Min.Y))*.5;
    const double TopShift=Half,BottomShift=-Half;
    const FVector2D TopLeft(Box.Min.X+(bFlatLeft?0.:TopShift),Box.Min.Y);
    const FVector2D TopRight(Box.Max.X+(bFlatRight?0.:TopShift),Box.Min.Y);
    const FVector2D BottomRight(Box.Max.X+(bFlatRight?0.:BottomShift),Box.Max.Y);
    const FVector2D BottomLeft(Box.Min.X+(bFlatLeft?0.:BottomShift),Box.Max.Y);
    return {TopLeft,TopRight,BottomRight,BottomLeft};
}
void LDBroadcastPaint::FillSlab(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Color,bool bFlatLeft,bool bFlatRight)
{
    if(Color.A<=0.f||Box.Max.X<=Box.Min.X||Box.Max.Y<=Box.Min.Y){return;}
    P.Polygon(Layer,Slab(Box,bFlatLeft,bFlatRight),LDUIPaint::FFill::Solid(Color));
}
void LDBroadcastPaint::Block(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Color)
{
    if(Color.A<=0.f||Box.Max.X<=Box.Min.X||Box.Max.Y<=Box.Min.Y){return;}
    FSlateDrawElement::MakeBox(P.Elements,Layer,P.Geometry.ToPaintGeometry(FVector2f(Box.GetSize()),FSlateLayoutTransform(FVector2f(Box.Min))),
        FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")),ESlateDrawEffect::None,P.Fade(Color));
}
void LDBroadcastPaint::Rule(const LDUIPaint::FContext& P,int32 Layer,FVector2D From,FVector2D To,const FLinearColor& Color,float Width)
{
    if(FMath::IsNearlyEqual(From.Y,To.Y))
    {Block(P,Layer,FBox2D(FVector2D(FMath::Min(From.X,To.X),From.Y-Width*.5f),FVector2D(FMath::Max(From.X,To.X),From.Y+Width*.5f)),Color);return;}
    if(FMath::IsNearlyEqual(From.X,To.X))
    {Block(P,Layer,FBox2D(FVector2D(From.X-Width*.5f,FMath::Min(From.Y,To.Y)),FVector2D(From.X+Width*.5f,FMath::Max(From.Y,To.Y))),Color);return;}
    P.Line(Layer,From,To,Color,Width);
}
void LDBroadcastPaint::Frame(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Color,float Width)
{
    const FVector2D A=Box.Min,B=Box.Max;
    Block(P,Layer,FBox2D(A,FVector2D(B.X,A.Y+Width)),Color);
    Block(P,Layer,FBox2D(FVector2D(A.X,B.Y-Width),B),Color);
    Block(P,Layer,FBox2D(FVector2D(A.X,A.Y+Width),FVector2D(A.X+Width,B.Y-Width)),Color);
    Block(P,Layer,FBox2D(FVector2D(B.X-Width,A.Y+Width),FVector2D(B.X,B.Y-Width)),Color);
}
float LDBroadcastPaint::PointsOf(float Px)
{
    return FMath::Max(1.f,FMath::RoundToFloat(Px*.75f));
}
FSlateFontInfo LDBroadcastPaint::FigureFont(float Px,float TextScale)
{
    return LDUIFonts::Font(LDUIFonts::ERole::Figure,PointsOf(Px*TextScale));
}
FSlateFontInfo LDBroadcastPaint::LabelFont(float Px,bool bHeavy,float TextScale)
{
    FSlateFontInfo Font=LDUIFonts::Font(LDUIFonts::ERole::Strong,PointsOf(Px*TextScale));
    if(bHeavy){Font.TypefaceFontName=FName(TEXT("Heavy"));}
    return Font;
}
FVector2D LDBroadcastPaint::Measure(const FString& Text,const FSlateFontInfo& Font)
{
    if(Text.IsEmpty()||!FSlateApplication::IsInitialized()||!FSlateApplication::Get().GetRenderer()){return FVector2D::ZeroVector;}
    return FVector2D(FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text,Font));
}
FBox2D LDBroadcastPaint::Text(const LDUIPaint::FContext& P,int32 Layer,const FString& Text,const FSlateFontInfo& Font,FVector2D At,
    const FLinearColor& Color,FVector2D Align)
{
    const FVector2D Size=Measure(Text,Font);
    const FVector2D TopLeft(FMath::RoundToDouble(At.X-Size.X*Align.X),FMath::RoundToDouble(At.Y-Size.Y*Align.Y));
    if(!Text.IsEmpty()&&Color.A>0.f)
    {
        FSlateDrawElement::MakeText(P.Elements,Layer,P.Geometry.ToPaintGeometry(FVector2f(Size),FSlateLayoutTransform(FVector2f(TopLeft))),
            Text,Font,ESlateDrawEffect::None,P.Fade(Color));
    }
    return FBox2D(TopLeft,TopLeft+Size);
}
void LDBroadcastPaint::SeatPlate(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,int32 Seat,UTexture2D* Bust)
{
    const bool bKnown=Seat>=0&&Seat<LDMatchLifecycle::VFXMaxContenders;
    const float Height=float(Box.Max.Y-Box.Min.Y);
    if(!bKnown)
    {
        FillSlab(P,Layer,Box,LDBroadcast::Raised);
        Text(P,Layer+1,TEXT("?"),FigureFont(Height*.82f),Box.GetCenter(),LDBroadcast::White,FVector2D(.5,.5));
        return;
    }
    const FLinearColor Ink=LDBroadcast::SeatInk(uint8(Seat));
    FillSlab(P,Layer,Box,Ink);
    const float Rim=FMath::Max(1.5f,FMath::RoundToFloat(Height*.08f));
    const FBox2D Inner(Box.Min+FVector2D(Rim,Rim),Box.Max-FVector2D(Rim,Rim));
    if(Inner.Max.X<=Inner.Min.X||Inner.Max.Y<=Inner.Min.Y){return;}
    FillSlab(P,Layer+1,Inner,FLinearColor(Ink.R*.62f,Ink.G*.62f,Ink.B*.62f,1.f));
    if(Seat>=LDMatchLifecycle::MaxContenders)
    {
        Text(P,Layer+2,TEXT("AI"),FigureFont(Height*.64f),Box.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
    }
    else if(Bust)
    {
        P.PicturePolygon(Layer+1,Slab(Inner),LDBrawlPortraits::PlateBox(Inner),Bust);
    }
    else if(UTexture2D* Avatar=SeatAvatar(Seat))
    {
        // Cover the slanted slab's own bounds, so its leaning corners still sample inside the picture.
        const TArray<FVector2D> Clip=Slab(Inner);
        P.PicturePolygon(Layer+1,Clip,FBox2D(Clip),Avatar);
    }
    if(Seat<LDMatchLifecycle::MaxContenders)
    {
        // Every human seat wears the same face: the seat number on a tab in the seat's colour, in the plate's lower right
        // corner (its slanted side follows the plate's), tells them apart at any size.
        const FString Number=FString::FromInt(Seat+1);
        const float TabH=FMath::Min(Height,FMath::Max(10.f,FMath::RoundToFloat(Height*.46f)));
        const FSlateFontInfo Font=FigureFont(TabH*.9f);
        const float TabW=FMath::Max(TabH*.9f,float(Measure(Number,Font).X)+TabH*.4f);
        const float Half=Lean(Height)*.5f;
        const float Right=float(Box.Max.X)-Half+Half*TabH/FMath::Max(Height,1.f);
        const FBox2D Tab(FVector2D(Right-TabW,Box.Max.Y-TabH),FVector2D(Right,Box.Max.Y));
        FillSlab(P,Layer+2,Tab,Ink);
        Text(P,Layer+3,Number,Font,Tab.GetCenter(),LDBroadcast::Ink,FVector2D(.5,.5));
    }
}
UTexture2D* LDBroadcastPaint::SeatAvatar(int32 Seat)
{
    if(Seat<0||Seat>=8){return nullptr;}
    static TStrongObjectPtr<UTexture2D> Loaded[8];
    static bool bTried[8]={};
    if(!bTried[Seat])
    {
        bTried[Seat]=true;
        Loaded[Seat].Reset(LoadObject<UTexture2D>(nullptr,*LDUIBackgrounds::AvatarAsset(Seat)));
        if(!Loaded[Seat]){UE_LOG(LogLDUI,Error,TEXT("LD_UI_BACKGROUND_MISSING %s is not imported; run ImportDemoArt.ps1 -Mode ImportUI."),*LDUIBackgrounds::AvatarAsset(Seat));}
    }
    return Loaded[Seat].Get();
}
float LDBroadcastPaint::BarX(const FBox2D& Box,float Fraction)
{
    return float(Box.Min.X+(Box.Max.X-Box.Min.X)*FMath::Clamp(Fraction,0.f,1.f));
}
void LDBroadcastPaint::Bar(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FBar& In)
{
    const auto Run=[&](float From,float To,const FLinearColor& Color,int32 At)
    {
        From=FMath::Clamp(From,0.f,1.f);To=FMath::Clamp(To,0.f,1.f);
        if(To<=From+.0005f){return;}
        const FBox2D Part(FVector2D(BarX(Box,From),Box.Min.Y),FVector2D(BarX(Box,To),Box.Max.Y));
        if(In.bLean){FillSlab(P,At,Part,Color);}else{Block(P,At,Part,Color);}
    };
    Run(0.f,1.f,In.Track,Layer);
    if(In.Trail>In.Fraction){Run(In.Fraction,In.Trail,LDBroadcast::White.CopyWithNewOpacity(.85f),Layer+1);}
    if(In.Lead>In.Fraction){Run(In.Fraction,In.Lead,FMath::Lerp(In.Fill,LDBroadcast::White,.65f).CopyWithNewOpacity(.9f),Layer+1);}
    Run(0.f,In.Fraction,In.Fill,Layer+2);
    if(In.Shield>0.f)
    {
        Run(In.Fraction,In.Fraction+In.Shield,In.ShieldInk,Layer+2);
        // A dark cut where health ends and the shield begins, so the two never read as one run.
        if(In.Fraction>.002f&&In.Fraction<.998f)
        {
            const float X=BarX(Box,In.Fraction);
            P.Line(Layer+3,FVector2D(X,Box.Min.Y),FVector2D(X,Box.Max.Y),LDBroadcast::Ink,2.f);
        }
    }
    const float FillEnd=FMath::Clamp(In.Fraction+FMath::Max(0.f,In.Shield),0.f,1.f);
    if(In.Time>=0.){LDFx::Gloss(P,Layer+3,FBox2D(Box.Min,FVector2D(BarX(Box,FillEnd),Box.Max.Y)),In.Time,In.bLean);}
    if(In.Segment>.01f)
    {
        // Cuts in the track colour: the bar reads as countable blocks of health.
        const float Height=float(Box.Max.Y-Box.Min.Y);
        const float Shift=In.bLean?Lean(Height)*.5f:0.f;
        const int32 HeavyEvery=In.HeavySegment>In.Segment?FMath::RoundToInt(In.HeavySegment/In.Segment):0;
        int32 Count=0;
        for(float Cut=In.Segment;Cut<.999f;Cut+=In.Segment)
        {
            ++Count;
            const bool bHeavy=HeavyEvery>0&&Count%HeavyEvery==0;
            const float X=BarX(Box,Cut);
            P.Line(Layer+3,FVector2D(X+Shift,Box.Min.Y),FVector2D(X-Shift,Box.Max.Y),LDBroadcast::Ink.CopyWithNewOpacity(bHeavy?.95f:.75f),bHeavy?3.f:1.5f);
        }
    }
    for(const float At:In.Thresholds)
    {
        if(At<=0.f||At>=1.f){continue;}
        const float Height=float(Box.Max.Y-Box.Min.Y);
        const float Shift=In.bLean?Lean(Height)*.5f:0.f;
        const float X=BarX(Box,At);
        const FLinearColor Ink=In.Fraction>=At?LDBroadcast::Ink.CopyWithNewOpacity(.75f):LDBroadcast::White.CopyWithNewOpacity(.7f);
        P.Line(Layer+4,FVector2D(X+Shift,Box.Min.Y),FVector2D(X-Shift,Box.Max.Y),Ink,2.f);
    }
    if(In.CutAge>=0.){LDFx::Cut(P,Layer+4,Box,FillEnd,In.CutAge);}
    if(In.Notch>=0.f&&In.Notch<=1.f)
    {
        const float Height=float(Box.Max.Y-Box.Min.Y);
        const float X=BarX(Box,In.Notch);
        Block(P,Layer+4,FBox2D(FVector2D(X-1.f,Box.Min.Y-Height*.45f),FVector2D(X+1.f,Box.Max.Y+Height*.45f)),In.NotchInk);
    }
}
