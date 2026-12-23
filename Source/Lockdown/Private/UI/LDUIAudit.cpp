#include "UI/LDUIAudit.h"

#include "Core/LDLog.h"
#include "Debugging/SlateDebugging.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"

#if WITH_SLATE_DEBUGGING
#include "Blueprint/UserWidget.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Slate/SObjectWidget.h"
#include "Styling/CoreStyle.h"
#include "UnrealClient.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Widgets/Text/STextBlock.h"
#endif

namespace
{
    // Shared lines of tightly stacked text touch by a pixel or two of line padding; an overlap must cut into a glyph row.
    constexpr double MinOverlapPx=3.;
    constexpr double MinOverlapShare=0.3;
    constexpr double ShadowPx=4.;
    constexpr double EdgeTolerancePx=1.;
    constexpr float MinAlpha=0.05f;
    constexpr float CoverAlpha=0.85f;
    // A painted mesh whose opaque triangles fill this share of their bounds is a filled panel (a 12° slab as tall as it is
    // wide fills 0.83); a stroke or ring fills far less.
    constexpr double AuditFilledShare=0.75;
    // A picture both of whose sides fit this is an icon; a larger one is art a text may sit on.
    constexpr double AuditIconMaxPx=160.;
    constexpr float AuditIconAlpha=0.5f;
    constexpr double AuditBadgeShare=0.6;
    // A panel covering this share of the window is a page or modal, not a block in the way.
    constexpr double AuditModalShare=0.25;

    double Width(const FBox2D& Box){return Box.bIsValid?FMath::Max(0.,Box.Max.X-Box.Min.X):0.;}
    double Height(const FBox2D& Box){return Box.bIsValid?FMath::Max(0.,Box.Max.Y-Box.Min.Y):0.;}
    FBox2D Intersect(const FBox2D& A,const FBox2D& B)
    {
        if(!A.bIsValid||!B.bIsValid){return FBox2D(ForceInit);}
        const FVector2D Min(FMath::Max(A.Min.X,B.Min.X),FMath::Max(A.Min.Y,B.Min.Y));
        const FVector2D Max(FMath::Min(A.Max.X,B.Max.X),FMath::Min(A.Max.Y,B.Max.Y));
        return Min.X<Max.X&&Min.Y<Max.Y?FBox2D(Min,Max):FBox2D(ForceInit);
    }
    bool Shows(const LDUIAudit::FTextItem& Item){return Width(Item.Visible)>EdgeTolerancePx&&Height(Item.Visible)>EdgeTolerancePx;}
    FString Normalized(const FString& Text)
    {
        FString Out;
        bool bDigits=false;
        for(const TCHAR C:Text)
        {
            if(FChar::IsDigit(C)){if(!bDigits){Out.AppendChar(TEXT('#'));}bDigits=true;continue;}
            bDigits=false;
            Out.AppendChar(C);
        }
        return Out;
    }
}

const TCHAR* LDUIAudit::KindName(EKind Kind)
{
    switch(Kind)
    {
    case EKind::Overlap:return TEXT("overlap");
    case EKind::Clipped:return TEXT("clipped");
    case EKind::Offscreen:return TEXT("offscreen");
    case EKind::OverIcon:return TEXT("over_icon");
    case EKind::OverButton:return TEXT("over_button");
    case EKind::UnderPanel:return TEXT("under_panel");
    }
    return TEXT("?");
}

bool LDUIAudit::IsWorldAnchored(const FString& Surface)
{
    return Surface==TEXT("LDWorldLabels")||Surface==TEXT("LDWorldFeedback")||Surface==TEXT("LDMinimap");
}

bool LDUIAudit::IsCrowdedByDesign(const FString& A,const FString& B)
{
    const auto Floating=[](const FString& S){return S==TEXT("LDWorldFeedback");};
    const auto Plate=[](const FString& S){return S==TEXT("LDWorldFeedback")||S==TEXT("LDWorldLabels");};
    return (Floating(A)&&Plate(B))||(Floating(B)&&Plate(A));
}

namespace
{
    // Fully under an opaque box painted above Layer (and below UpTo).
    bool AuditCovered(const FBox2D& Region,int32 Layer,int32 UpTo,TConstArrayView<LDUIAudit::FCover> Covers)
    {
        if(!Region.bIsValid){return false;}
        const FBox2D Seen=Region.ExpandBy(-EdgeTolerancePx);
        if(Seen.Min.X>Seen.Max.X||Seen.Min.Y>Seen.Max.Y){return false;}
        for(const LDUIAudit::FCover& Cover:Covers)
        {
            if(Cover.Layer>Layer&&Cover.Layer<UpTo&&Cover.Rect.bIsValid&&Cover.Rect.IsInside(Seen.Min)&&Cover.Rect.IsInside(Seen.Max)){return true;}
        }
        return false;
    }
    double AuditArea(const FBox2D& Box){return Width(Box)*Height(Box);}
    // Two rects crossing deep enough to cut into a glyph row of the text (of height TextHeight).
    bool AuditCrosses(const FBox2D& Both,double TextHeight)
    {
        return Width(Both)>=MinOverlapPx&&Height(Both)>=FMath::Max(MinOverlapPx,MinOverlapShare*TextHeight);
    }
    // The shared region of two things painted on different layers is out of sight when a panel between them covers it.
    bool AuditSeparatedByPanel(const FBox2D& Both,int32 LayerA,int32 LayerB,TConstArrayView<LDUIAudit::FCover> Covers)
    {
        return AuditCovered(Both,FMath::Min(LayerA,LayerB),FMath::Max(LayerA,LayerB),Covers);
    }
}

bool LDUIAudit::IsHidden(const FTextItem& Text,TConstArrayView<FCover> Covers)
{
    return AuditCovered(Text.Visible,Text.Layer,MAX_int32,Covers);
}

TArray<LDUIAudit::FProblem> LDUIAudit::FindProblems(TConstArrayView<FTextItem> Texts,TConstArrayView<FTarget> Targets,TConstArrayView<FCover> Covers,FVector2D Window)
{
    TArray<FProblem> Problems;
    TArray<int32> Live;
    const FBox2D Screen(FVector2D::ZeroVector,Window);
    for(int32 Index=0;Index<Texts.Num();++Index)
    {
        const FTextItem& Item=Texts[Index];
        if(!Item.Rect.bIsValid||!Shows(Item)||IsHidden(Item,Covers)){continue;}
        Live.Add(Index);
        if(IsWorldAnchored(Item.Surface)){continue;}
        const FBox2D Inside=Screen.ExpandBy(EdgeTolerancePx);
        if(!Inside.IsInside(Item.Rect.Min)||!Inside.IsInside(Item.Rect.Max)){Problems.Add({EKind::Offscreen,Index});}
        // Vertical clipping is how lists scroll; a run cut across its width has lost characters.
        else if(Width(Item.Visible)<Width(Item.Rect)-2.*EdgeTolerancePx){Problems.Add({EKind::Clipped,Index});}
    }
    for(int32 I=0;I<Live.Num();++I)
    {
        const FTextItem& A=Texts[Live[I]];
        for(int32 J=I+1;J<Live.Num();++J)
        {
            const FTextItem& B=Texts[Live[J]];
            if(A.Owner==B.Owner&&A.bTextWidget){continue;}
            if(IsCrowdedByDesign(A.Surface,B.Surface)){continue;}
            // A drop shadow repeats the text a few pixels off; a big figure's shadow is offset further.
            const double Shadow=FMath::Max(ShadowPx,.05*FMath::Min(Height(A.Rect),Height(B.Rect)));
            if(A.Text==B.Text&&FMath::Abs(A.Rect.Min.X-B.Rect.Min.X)<=Shadow&&FMath::Abs(A.Rect.Min.Y-B.Rect.Min.Y)<=Shadow){continue;}
            const FBox2D Both=Intersect(A.Visible,B.Visible);
            // A flash that restates a line of its own surface over it (LV and 16 under a lit "LV 16") is one reading.
            if(A.Surface==B.Surface&&!A.Text.IsEmpty()&&!B.Text.IsEmpty()&&(A.Text.Contains(B.Text)||B.Text.Contains(A.Text))
                &&AuditArea(Both)>=AuditBadgeShare*FMath::Min(AuditArea(A.Visible),AuditArea(B.Visible))){continue;}
            if(AuditCrosses(Both,FMath::Min(Height(A.Visible),Height(B.Visible)))&&!AuditSeparatedByPanel(Both,A.Layer,B.Layer,Covers))
            {Problems.Add({EKind::Overlap,Live[I],Live[J]});}
        }
    }
    TSet<int32> OverButton;
    TSet<TPair<int32,FString>> UnderPanel;
    for(const bool bPanels:{false,true})
    {
        for(int32 T=0;T<Targets.Num();++T)
        {
            const FTarget& Target=Targets[T];
            if((Target.Kind==ETarget::Panel)!=bPanels){continue;}
            if(!Target.Visible.bIsValid||AuditArea(Target.Visible)<=0.||AuditCovered(Target.Visible,Target.Layer,MAX_int32,Covers)){continue;}
            for(const int32 Index:Live)
            {
                const FTextItem& Text=Texts[Index];
                if(Target.Kind==ETarget::Button&&Text.Button==Target.Owner){continue;}
                if(IsCrowdedByDesign(Text.Surface,Target.Surface)){continue;}
                // A surface's own panels lie under and around its texts by design; a panel of another surface painted over a
                // text is in the way. Floating numbers drift under the HUD by design. A text already over a button is that
                // button's face.
                if(Target.Kind==ETarget::Panel&&(Target.Layer<=Text.Layer||Target.Surface==Text.Surface||Text.Surface==TEXT("LDWorldFeedback")
                    ||OverButton.Contains(Index)||UnderPanel.Contains({Index,Target.Surface}))){continue;}
                const FBox2D Both=Intersect(Text.Visible,Target.Visible);
                if(!AuditCrosses(Both,Height(Text.Visible))||AuditSeparatedByPanel(Both,Text.Layer,Target.Layer,Covers)){continue;}
                // A page-sized panel over a page is a modal: the page's lines may peek out at its edge by design.
                if(Target.Kind==ETarget::Panel&&AuditArea(Target.Visible)>=AuditModalShare*Window.X*Window.Y){continue;}
                if(Target.Kind==ETarget::Icon)
                {
                    // A count or a glyph set on the icon, or an inline icon inside a run, sits there by design; a run crossing
                    // the icon's edge does not.
                    if(AuditArea(Both)>=AuditBadgeShare*AuditArea(Text.Visible)||AuditArea(Both)>=AuditBadgeShare*AuditArea(Target.Visible)){continue;}
                }
                if(Target.Kind==ETarget::Button){OverButton.Add(Index);}
                if(Target.Kind==ETarget::Panel){UnderPanel.Add({Index,Target.Surface});}
                Problems.Add({Target.Kind==ETarget::Button?EKind::OverButton:Target.Kind==ETarget::Panel?EKind::UnderPanel:EKind::OverIcon,Index,T});
            }
        }
    }
    return Problems;
}

FString LDUIAudit::FTracker::KeyOf(const FProblem& Problem,TConstArrayView<FTextItem> Texts,TConstArrayView<FTarget> Targets)
{
    const FTextItem& A=Texts[Problem.A];
    FString First=A.Surface+TEXT("|")+Normalized(A.Text);
    if(Problem.B==INDEX_NONE){return FString(KindName(Problem.Kind))+TEXT("|")+First;}
    if(Problem.Kind==EKind::OverIcon||Problem.Kind==EKind::OverButton||Problem.Kind==EKind::UnderPanel)
    {
        const FTarget& B=Targets[Problem.B];
        return FString(KindName(Problem.Kind))+TEXT("|")+First+TEXT("|")+B.Surface+TEXT("|")+Normalized(B.Name);
    }
    const FTextItem& B=Texts[Problem.B];
    FString Second=B.Surface+TEXT("|")+Normalized(B.Text);
    if(Second<First){Swap(First,Second);}
    return FString(KindName(Problem.Kind))+TEXT("|")+First+TEXT("|")+Second;
}

TArray<LDUIAudit::FReport> LDUIAudit::FTracker::Update(TConstArrayView<FTextItem> Texts,TConstArrayView<FTarget> Targets,TConstArrayView<FProblem> Problems,double Now)
{
    TArray<FReport> Reports;
    TSet<FString> ThisFrame;
    for(const FProblem& Problem:Problems)
    {
        const FString Key=KeyOf(Problem,Texts,Targets);
        if(ThisFrame.Contains(Key)){continue;}
        ThisFrame.Add(Key);
        FSeen& Entry=Seen.FindOrAdd(Key,FSeen{Now,Now,false});
        if(Now-Entry.Last>GapSec){Entry.First=Now;}
        Entry.Last=Now;
        if(!Entry.bReported&&Now-Entry.First>=PersistSec)
        {
            Entry.bReported=true;
            FReport& Report=Reports.AddDefaulted_GetRef();
            Report.Kind=Problem.Kind;
            Report.A=Texts[Problem.A];
            if(Problem.Kind==EKind::OverIcon||Problem.Kind==EKind::OverButton||Problem.Kind==EKind::UnderPanel){Report.Target=Targets[Problem.B];}
            else if(Problem.B!=INDEX_NONE){Report.B=Texts[Problem.B];}
        }
    }
    return Reports;
}

#if WITH_SLATE_DEBUGGING
namespace
{
    const FName ObjectWidgetType(TEXT("SObjectWidget"));
    const FName TextBlockType(TEXT("STextBlock"));
    const FName RichTextType(TEXT("SRichTextBlock"));

    struct FPaintFrame
    {
        const SWidget* Widget=nullptr;
        const SWidget* Button=nullptr;
        FString Surface;
    };
    struct FPending
    {
        EElementType Type=EElementType::ET_NonMapped;
        int32 Index=INDEX_NONE;
        const SWidget* Owner=nullptr;
        const SWidget* Button=nullptr;
        FString Surface;
        FString WidgetText;
        bool bTextWidget=false;
    };
    bool AuditIsButton(const SWidget& Widget)
    {
        const FName Type=Widget.GetType();
        return Type==TEXT("SCheckBox")||Type.ToString().EndsWith(TEXT("Button"));
    }
    FBox2D Bounds(const FSlateDrawElement& Element)
    {
        const FSlateRenderTransform& ToWindow=Element.GetRenderTransform();
        const FVector2f Size=Element.GetLocalSize();
        FBox2D Box(ForceInit);
        for(const FVector2f Corner:{FVector2f::ZeroVector,FVector2f(Size.X,0.f),FVector2f(0.f,Size.Y),Size})
        {
            const FVector2f At=ToWindow.TransformPoint(Corner);
            Box+=FVector2D(At);
        }
        return Box;
    }
    FBox2D Clip(const FSlateWindowElementList& List,const FSlateDrawElement& Element)
    {
        const int32 Index=Element.GetPrecachedClippingIndex();
        const TArray<FSlateClippingState>& States=List.GetClippingManager().GetClippingStates();
        if(!States.IsValidIndex(Index)){return FBox2D(ForceInit);}
        const FSlateClippingState& State=States[Index];
        auto ToBox=[](const FSlateClippingZone& Zone)
        {
            const FSlateRect Rect=Zone.GetBoundingBox();
            return FBox2D(FVector2D(Rect.Left,Rect.Top),FVector2D(Rect.Right,Rect.Bottom));
        };
        if(State.ScissorRect.IsSet()){return ToBox(State.ScissorRect.GetValue());}
        FBox2D Box(ForceInit);
        for(const FSlateClippingZone& Zone:State.StencilQuads){Box=Box.bIsValid?Intersect(Box,ToBox(Zone)):ToBox(Zone);}
        return Box;
    }
}

struct LDUIAudit::FCollector::FImpl
{
    const FSlateWindowElementList* Active=nullptr;
    TArray<FPaintFrame> Stack;
    TArray<FPending> Pending;
    TArray<LDUIAudit::FTarget> Buttons;
    FDelegateHandle Begin,End,Added;

    void OnBegin(const SWidget* Widget,const FGeometry& Geometry,const FSlateRect& Culling,int32 Layer,const FSlateWindowElementList& List)
    {
        if(&List!=Active){return;}
        FPaintFrame& Frame=Stack.AddDefaulted_GetRef();
        Frame.Widget=Widget;
        const FPaintFrame* Parent=Stack.Num()>1?&Stack[Stack.Num()-2]:nullptr;
        Frame.Surface=Parent?Parent->Surface:FString(TEXT("Window"));
        Frame.Button=Parent?Parent->Button:nullptr;
        if(Widget&&Widget->GetType()==ObjectWidgetType)
        {
            if(const UUserWidget* Object=static_cast<const SObjectWidget*>(Widget)->GetWidgetObject()){Frame.Surface=Object->GetClass()->GetName();}
        }
        if(Widget&&AuditIsButton(*Widget))
        {
            Frame.Button=Widget;
            const FSlateRect Rect=Geometry.GetRenderBoundingRect();
            LDUIAudit::FTarget& Button=Buttons.AddDefaulted_GetRef();
            Button.Rect=FBox2D(FVector2D(Rect.Left,Rect.Top),FVector2D(Rect.Right,Rect.Bottom));
            Button.Visible=Intersect(Button.Rect,FBox2D(FVector2D(Culling.Left,Culling.Top),FVector2D(Culling.Right,Culling.Bottom)));
            Button.Surface=Frame.Surface;
            Button.Owner=Widget;
            Button.Kind=LDUIAudit::ETarget::Button;
            Button.Layer=Layer;
        }
    }
    void OnEnd(const FSlateWindowElementList& List)
    {
        if(&List==Active&&Stack.Num()>0){Stack.Pop(EAllowShrinking::No);}
    }
    void OnAdded(const FSlateDebuggingElementTypeAddedEventArgs& Args)
    {
        if(&Args.ElementList!=Active){return;}
        const EElementType Type=Args.ElementType;
        if(Type!=EElementType::ET_Text&&Type!=EElementType::ET_ShapedText&&Type!=EElementType::ET_Box&&Type!=EElementType::ET_RoundedBox
            &&Type!=EElementType::ET_CustomVerts){return;}
        FPending& Entry=Pending.AddDefaulted_GetRef();
        Entry.Type=Type;
        Entry.Index=Args.ElementIndex;
        if(Stack.Num()==0){Entry.Surface=TEXT("Window");return;}
        const FPaintFrame& Top=Stack.Last();
        Entry.Owner=Top.Widget;
        Entry.Button=Top.Button;
        Entry.Surface=Top.Surface;
        if(Type==EElementType::ET_ShapedText&&Top.Widget)
        {
            const FName WidgetType=Top.Widget->GetType();
            if(WidgetType==TextBlockType){Entry.WidgetText=static_cast<const STextBlock*>(Top.Widget)->GetText().ToString();Entry.bTextWidget=true;}
            else if(WidgetType==RichTextType){Entry.WidgetText=static_cast<const SRichTextBlock*>(Top.Widget)->GetText().ToString();Entry.bTextWidget=true;}
            else{Entry.WidgetText=FString::Printf(TEXT("<%s>"),*WidgetType.ToString());}
        }
    }
};

LDUIAudit::FCollector::FCollector():Impl(MakeUnique<FImpl>())
{
    FImpl* Self=Impl.Get();
    Self->Begin=FSlateDebugging::BeginWidgetPaint.AddLambda([Self](const SWidget* Widget,const FPaintArgs&,const FGeometry& Geometry,const FSlateRect& Culling,
        const FSlateWindowElementList& List,int32 Layer){Self->OnBegin(Widget,Geometry,Culling,Layer,List);});
    Self->End=FSlateDebugging::EndWidgetPaint.AddLambda([Self](const SWidget*,const FSlateWindowElementList& List,int32){Self->OnEnd(List);});
    Self->Added=FSlateDebugging::ElementTypeAdded.AddLambda([Self](const FSlateDebuggingElementTypeAddedEventArgs& Args){Self->OnAdded(Args);});
}

LDUIAudit::FCollector::~FCollector()
{
    FSlateDebugging::BeginWidgetPaint.Remove(Impl->Begin);
    FSlateDebugging::EndWidgetPaint.Remove(Impl->End);
    FSlateDebugging::ElementTypeAdded.Remove(Impl->Added);
}

bool LDUIAudit::FCollector::IsAvailable(){return true;}

void LDUIAudit::FCollector::BeginList(const FSlateWindowElementList& List)
{
    Impl->Active=&List;
    Impl->Stack.Reset();
    Impl->Pending.Reset();
    Impl->Buttons.Reset();
}

bool LDUIAudit::FCollector::IsCollecting(const FSlateWindowElementList& List) const{return Impl->Active==&List;}

void LDUIAudit::FCollector::Gather(const FSlateWindowElementList& List,TArray<FTextItem>& OutTexts,TArray<FTarget>& OutTargets,TArray<FCover>& OutCovers)
{
    OutTexts.Reset();
    OutTargets.Reset();
    OutCovers.Reset();
    if(Impl->Active!=&List){return;}
    // Untextured boxes and meshes paint with these: a panel or a bar, never a picture.
    TSet<const FSlateShaderResourceProxy*> AuditPlain{nullptr};
    if(FSlateApplication::IsInitialized())
    {
        if(FSlateRenderer* Renderer=FSlateApplication::Get().GetRenderer())
        {
            for(const TCHAR* Name:{TEXT("WhiteBrush"),TEXT("GenericWhiteBox")})
            {AuditPlain.Add(Renderer->GetResourceHandle(*FCoreStyle::Get().GetBrush(Name)).GetResourceProxy());}
        }
    }
    const FSlateDrawElementMap& Elements=List.GetUncachedDrawElements();
    const FVector2f WindowSize=List.GetWindowSize();
    const FBox2D Screen(FVector2D::ZeroVector,FVector2D(WindowSize));
    auto Visible=[&List,&Screen](const FSlateDrawElement& Element,const FBox2D& Rect)
    {
        const FBox2D Clipped=Clip(List,Element);
        return Intersect(Clipped.bIsValid?Intersect(Rect,Clipped):Rect,Screen);
    };
    auto AddText=[&](const FSlateDrawElement& Element,const FPending& Entry,FString Text,float Alpha)
    {
        if(Alpha<MinAlpha||Text.TrimStartAndEnd().IsEmpty()){return;}
        FTextItem& Item=OutTexts.AddDefaulted_GetRef();
        Item.Rect=Bounds(Element);
        Item.Visible=Visible(Element,Item.Rect);
        Item.Text=MoveTemp(Text);
        Item.Surface=Entry.Surface;
        Item.Owner=Entry.Owner;
        Item.Button=Entry.Button;
        Item.bTextWidget=Entry.bTextWidget;
        Item.Layer=Element.GetLayer();
    };
    auto AddCover=[&](const FSlateDrawElement& Element,const FPending& Entry,const FBox2D& Rect)
    {
        const FBox2D Seen=Visible(Element,Rect);
        if(!Seen.bIsValid){return;}
        OutCovers.Add({Seen,Element.GetLayer()});
        FTarget& Panel=OutTargets.AddDefaulted_GetRef();
        Panel.Rect=Rect;
        Panel.Visible=Seen;
        Panel.Name=FString::Printf(TEXT("<panel %dx%d>"),int32(FMath::RoundToInt(Width(Rect))),int32(FMath::RoundToInt(Height(Rect))));
        Panel.Surface=Entry.Surface;
        Panel.Owner=Entry.Owner;
        Panel.Kind=ETarget::Panel;
        Panel.Layer=Element.GetLayer();
    };
    auto AuditAddIcon=[&](const FSlateDrawElement& Element,const FPending& Entry,const FBox2D& Rect)
    {
        if(Width(Rect)>AuditIconMaxPx||Height(Rect)>AuditIconMaxPx){return;}
        const FBox2D Seen=Visible(Element,Rect);
        if(!Seen.bIsValid){return;}
        FTarget& Icon=OutTargets.AddDefaulted_GetRef();
        Icon.Rect=Rect;
        Icon.Visible=Seen;
        Icon.Name=FString::Printf(TEXT("<icon %dx%d>"),int32(FMath::RoundToInt(Width(Rect))),int32(FMath::RoundToInt(Height(Rect))));
        Icon.Surface=Entry.Surface;
        Icon.Owner=Entry.Owner;
        Icon.Layer=Element.GetLayer();
    };
    auto AuditIsPicture=[&AuditPlain](const FSlateBoxElement& E){return E.GetBrushDrawType()==ESlateBrushDrawType::Image&&!AuditPlain.Contains(E.GetResourceProxy());};
    const auto& Texts=Elements.Get<(uint8)EElementType::ET_Text>();
    const auto& Shaped=Elements.Get<(uint8)EElementType::ET_ShapedText>();
    const auto& Boxes=Elements.Get<(uint8)EElementType::ET_Box>();
    const auto& Rounded=Elements.Get<(uint8)EElementType::ET_RoundedBox>();
    const auto& Verts=Elements.Get<(uint8)EElementType::ET_CustomVerts>();
    for(const FPending& Entry:Impl->Pending)
    {
        switch(Entry.Type)
        {
        case EElementType::ET_Text:
            if(Texts.IsValidIndex(Entry.Index)){const FSlateTextElement& E=Texts[Entry.Index];AddText(E,Entry,E.GetText(),E.GetTint().A);}
            break;
        case EElementType::ET_ShapedText:
            if(Shaped.IsValidIndex(Entry.Index)){const FSlateShapedTextElement& E=Shaped[Entry.Index];AddText(E,Entry,Entry.WidgetText,E.GetTint().A);}
            break;
        case EElementType::ET_Box:
            if(Boxes.IsValidIndex(Entry.Index))
            {
                const FSlateBoxElement& E=Boxes[Entry.Index];
                // A picture's transparent parts show what lies below it, so it hides nothing.
                if(AuditIsPicture(E)){if(E.GetTint().A>=AuditIconAlpha){AuditAddIcon(E,Entry,Bounds(E));}}
                else if(E.GetTint().A>=CoverAlpha){AddCover(E,Entry,Bounds(E));}
            }
            break;
        case EElementType::ET_RoundedBox:
            if(Rounded.IsValidIndex(Entry.Index)&&Rounded[Entry.Index].GetTint().A>=CoverAlpha){AddCover(Rounded[Entry.Index],Entry,Bounds(Rounded[Entry.Index]));}
            break;
        case EElementType::ET_CustomVerts:
            // A single painted shape (a panel, a card, a textured icon): a batched mesh of many shapes would claim the space
            // between them.
            if(Verts.IsValidIndex(Entry.Index)&&Verts[Entry.Index].Vertices.Num()>0&&Verts[Entry.Index].Vertices.Num()<=64)
            {
                const FSlateCustomVertsElement& E=Verts[Entry.Index];
                FBox2D Rect(ForceInit);
                uint8 MaxAlpha=0;
                for(const FSlateVertex& V:E.Vertices){Rect+=FVector2D(V.Position);MaxAlpha=FMath::Max(MaxAlpha,V.Color.A);}
                if(!AuditPlain.Contains(E.ResourceProxy)){if(MaxAlpha>=uint8(AuditIconAlpha*255.f)){AuditAddIcon(E,Entry,Rect);}}
                else
                {
                    // A filled shape's opaque interior (its feathered rim fades to nothing) covers most of its own bounds; a
                    // stroke's opaque band does not.
                    const uint8 Opaque=uint8(CoverAlpha*255.f);
                    FBox2D Interior(ForceInit);
                    double Area=0.;
                    for(int32 I=0;I+2<E.Indices.Num();I+=3)
                    {
                        const FSlateVertex* T[3];
                        bool bTri=true;
                        for(int32 K=0;K<3;++K)
                        {
                            const int32 At=int32(E.Indices[I+K]);
                            bTri&=E.Vertices.IsValidIndex(At);
                            if(!bTri){break;}
                            T[K]=&E.Vertices[At];
                            bTri&=T[K]->Color.A>=Opaque;
                        }
                        if(!bTri){continue;}
                        const FVector2D A(T[0]->Position),B(T[1]->Position),C(T[2]->Position);
                        Area+=FMath::Abs(FVector2D::CrossProduct(B-A,C-A))*.5;
                        Interior+=A;Interior+=B;Interior+=C;
                    }
                    if(Interior.bIsValid&&Area>=AuditFilledShare*Width(Interior)*Height(Interior)){AddCover(E,Entry,Interior);}
                }
            }
            break;
        default:
            break;
        }
    }
    // A button is named by the first text its content paints.
    for(FTarget& Button:Impl->Buttons)
    {
        const FTextItem* Label=OutTexts.FindByPredicate([&Button](const FTextItem& Text){return Text.Button==Button.Owner;});
        Button.Name=Label?FString::Printf(TEXT("<button %s>"),*Label->Text):FString(TEXT("<button>"));
        Button.Visible=Intersect(Button.Visible,FBox2D(FVector2D::ZeroVector,FVector2D(WindowSize)));
        if(Button.Visible.bIsValid){OutTargets.Add(MoveTemp(Button));}
    }
    Impl->Buttons.Reset();
    Impl->Pending.Reset();
    Impl->Active=nullptr;
}

namespace
{
    constexpr int32 MaxReports=300;
    constexpr int32 MaxShots=20;
    constexpr double ShotGapSec=1.;
    constexpr double HighlightSec=1.5;
    constexpr double StatsEverySec=30.;

    FString Quoted(const FString& Text)
    {
        FString Out=Text.Replace(TEXT("\\"),TEXT("\\\\")).Replace(TEXT("\""),TEXT("\\\"")).Replace(TEXT("\r"),TEXT("")).Replace(TEXT("\n"),TEXT("\\n"));
        return TEXT("\"")+Out+TEXT("\"");
    }
    FString RectText(const FBox2D& Box)
    {
        return FString::Printf(TEXT("%d,%d,%d,%d"),int32(FMath::RoundToInt(Box.Min.X)),int32(FMath::RoundToInt(Box.Min.Y)),
            int32(FMath::RoundToInt(Box.Max.X-Box.Min.X)),int32(FMath::RoundToInt(Box.Max.Y-Box.Min.Y)));
    }

    class FRuntime
    {
    public:
        FRuntime()
        {
            BeginWindow=FSlateDebugging::BeginWindow.AddRaw(this,&FRuntime::OnBeginWindow);
            EndWindow=FSlateDebugging::EndWindow.AddRaw(this,&FRuntime::OnEndWindow);
            Debug=FSlateDebugging::PaintDebugElements.AddRaw(this,&FRuntime::OnPaintDebug);
            UE_LOG(LogLDUI,Display,TEXT("LD_UI_AUDIT_ON persist_ms=%d max_reports=%d max_shots=%d shots=%s"),
                int32(FMath::RoundToInt(LDUIAudit::FTracker::PersistSec*1000.)),MaxReports,MaxShots,*Quoted(FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir())));
        }
        ~FRuntime()
        {
            LogStats();
            FSlateDebugging::BeginWindow.Remove(BeginWindow);
            FSlateDebugging::EndWindow.Remove(EndWindow);
            FSlateDebugging::PaintDebugElements.Remove(Debug);
        }
    private:
        LDUIAudit::FCollector Collector;
        LDUIAudit::FTracker Tracker;
        TArray<LDUIAudit::FTextItem> Texts;
        TArray<LDUIAudit::FTarget> Targets;
        TArray<LDUIAudit::FCover> Covers;
        TArray<TPair<FBox2D,double>> Highlights;
        FDelegateHandle BeginWindow,EndWindow,Debug;
        int32 Reports=0,Shots=0;
        double LastShot=-1000.,LastStats=0.;
        uint64 Frames=0,TextsSeen=0,IconsSeen=0,ButtonsSeen=0,PanelsSeen=0,ProblemFrames=0;
        FVector2D LastWindow=FVector2D::ZeroVector;

        // Every StatsEverySec and once at exit, so a short run still records what it saw.
        void LogStats() const
        {
            const auto PerFrame=[this](uint64 Seen){return Frames?double(Seen)/double(Frames):0.;};
            UE_LOG(LogLDUI,Display,TEXT("LD_UI_AUDIT frames=%llu texts_per_frame=%.1f icons_per_frame=%.1f buttons_per_frame=%.1f panels_per_frame=%.1f problem_frames=%llu reports=%d shots=%d res=%dx%d"),
                Frames,PerFrame(TextsSeen),PerFrame(IconsSeen),PerFrame(ButtonsSeen),PerFrame(PanelsSeen),ProblemFrames,Reports,Shots,
                int32(FMath::RoundToInt(LastWindow.X)),int32(FMath::RoundToInt(LastWindow.Y)));
        }
        static bool IsGameWindow(const FSlateWindowElementList& List)
        {
            const UGameViewportClient* Viewport=GEngine?GEngine->GameViewport.Get():nullptr;
            const TSharedPtr<SWindow> Window=Viewport?Viewport->GetWindow():nullptr;
            return Window.IsValid()&&Window.Get()==List.GetPaintWindow();
        }
        void OnBeginWindow(const FSlateWindowElementList& List)
        {
            if(IsGameWindow(List)){Collector.BeginList(List);}
        }
        void OnPaintDebug(const FPaintArgs&,const FGeometry& Geometry,FSlateWindowElementList& List,int32& Layer)
        {
            if(!Collector.IsCollecting(List)||Highlights.Num()==0){return;}
            const double Now=FPlatformTime::Seconds();
            Highlights.RemoveAll([Now](const TPair<FBox2D,double>& Entry){return Entry.Value<Now;});
            ++Layer;
            for(const TPair<FBox2D,double>& Entry:Highlights)
            {
                const FBox2D& B=Entry.Key;
                const TArray<FVector2f> Points{FVector2f(B.Min),FVector2f(B.Max.X,B.Min.Y),FVector2f(B.Max),FVector2f(B.Min.X,B.Max.Y),FVector2f(B.Min)};
                FSlateDrawElement::MakeLines(List,Layer,Geometry.ToPaintGeometry(),Points,ESlateDrawEffect::None,FLinearColor(1.f,0.1f,0.6f),true,2.f);
            }
        }
        void OnEndWindow(const FSlateWindowElementList& List)
        {
            if(!Collector.IsCollecting(List)){return;}
            Collector.Gather(List,Texts,Targets,Covers);
            const FVector2f WindowSize=List.GetWindowSize();
            const FVector2D Window(WindowSize.X,WindowSize.Y);
            const TArray<LDUIAudit::FProblem> Problems=LDUIAudit::FindProblems(Texts,Targets,Covers,Window);
            const double Now=FPlatformTime::Seconds();
            ++Frames;
            TextsSeen+=Texts.Num();
            for(const LDUIAudit::FTarget& Target:Targets){++(Target.Kind==LDUIAudit::ETarget::Button?ButtonsSeen:Target.Kind==LDUIAudit::ETarget::Icon?IconsSeen:PanelsSeen);}
            ProblemFrames+=Problems.Num()>0?1:0;
            LastWindow=Window;
            if(Now-LastStats>=StatsEverySec){LastStats=Now;LogStats();}
            for(const LDUIAudit::FReport& Report:Tracker.Update(Texts,Targets,Problems,Now))
            {
                if(Reports>=MaxReports){break;}
                ++Reports;
                FString Shot=TEXT("-");
                // Another capture (the UI coverage walk) owns the pending request; replacing it would lose that page's shot.
                if(Shots<MaxShots&&Now-LastShot>=ShotGapSec&&!FScreenshotRequest::IsScreenshotRequested())
                {
                    ++Shots;
                    LastShot=Now;
                    Shot=FPaths::ConvertRelativePathToFull(FPaths::ScreenShotDir()/FString::Printf(TEXT("UIAudit_%s_%02d.png"),*FDateTime::Now().ToString(TEXT("%H%M%S")),Shots));
                    FScreenshotRequest::RequestScreenshot(Shot,true,false);
                }
                Highlights.Add({Report.A.Rect,Now+HighlightSec});
                if(Report.B.IsSet()){Highlights.Add({Report.B->Rect,Now+HighlightSec});}
                if(Report.Target.IsSet()){Highlights.Add({Report.Target->Rect,Now+HighlightSec});}
                const LDUIAudit::FTextItem* B=Report.B.GetPtrOrNull();
                const LDUIAudit::FTarget* Target=Report.Target.GetPtrOrNull();
                const FString BSurface=B?B->Surface:Target?Target->Surface:FString(TEXT("-"));
                const FString BName=B?Quoted(B->Text):Target?Quoted(Target->Name):FString(TEXT("-"));
                const FString BRect=B?RectText(B->Rect):Target?RectText(Target->Rect):FString(TEXT("-"));
                UE_LOG(LogLDUI,Display,TEXT("LD_UI_OVERLAP kind=%s frame=%llu res=%dx%d a_surface=%s a=%s a_rect=%s a_visible=%s b_surface=%s b=%s b_rect=%s shot=%s"),
                    LDUIAudit::KindName(Report.Kind),GFrameCounter,int32(FMath::RoundToInt(Window.X)),int32(FMath::RoundToInt(Window.Y)),*Report.A.Surface,*Quoted(Report.A.Text),
                    *RectText(Report.A.Rect),*RectText(Report.A.Visible),*BSurface,*BName,*BRect,*Quoted(Shot));
            }
        }
    };

    TUniquePtr<FRuntime> GRuntime;
}

static FDelayedAutoRegisterHelper GLDUIAuditRegister(EDelayedRegisterRunPhase::EndOfEngineInit,[]
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("LDUIAudit"))||IsRunningCommandlet()){return;}
    GRuntime=MakeUnique<FRuntime>();
    // Unbind while Slate's debugging delegates still exist; static destruction order is not theirs to rely on.
    FCoreDelegates::OnPreExit.AddLambda([]{GRuntime.Reset();});
});

#else

struct LDUIAudit::FCollector::FImpl {};
LDUIAudit::FCollector::FCollector()=default;
LDUIAudit::FCollector::~FCollector()=default;
bool LDUIAudit::FCollector::IsAvailable(){return false;}
void LDUIAudit::FCollector::BeginList(const FSlateWindowElementList&){}
bool LDUIAudit::FCollector::IsCollecting(const FSlateWindowElementList&) const{return false;}
void LDUIAudit::FCollector::Gather(const FSlateWindowElementList&,TArray<FTextItem>& OutTexts,TArray<FTarget>& OutTargets,TArray<FCover>& OutCovers)
{OutTexts.Reset();OutTargets.Reset();OutCovers.Reset();}

static FDelayedAutoRegisterHelper GLDUIAuditRegister(EDelayedRegisterRunPhase::EndOfEngineInit,[]
{
    if(FParse::Param(FCommandLine::Get(),TEXT("LDUIAudit"))){UE_LOG(LogLDUI,Warning,TEXT("LD_UI_AUDIT_UNAVAILABLE reason=no_slate_debugging"));}
});

#endif
