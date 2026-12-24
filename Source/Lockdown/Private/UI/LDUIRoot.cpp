#include "UI/LDUIRoot.h"
#include "Character/LDBrawlPortraits.h"
#include "Core/LDLog.h"
#include "Framework/LDCaptureTypes.h"
#include "Framework/LDBuildBlueprintComponent.h"
#include "Framework/LDDemoEntry.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "Framework/LDPlayerController.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDBuildBlueprintStore.h"
#include "Navigation/LDNavigationComponent.h"
#include "UI/LDControlSettings.h"
#include "UI/LDControlsPanel.h"
#include "UI/LDFxPaint.h"
#include "UI/LDBigMap.h"
#include "UI/LDWorldMoments.h"
#include "UI/LDWorkshop.h"
#include "Framework/LDPracticeRoom.h"
#include "Framework/LDVFXTestGameMode.h"
#include "Framework/LDBrawlBoard.h"
#include "UI/LDBrawlHud.h"
#include "Vision/LDWorldViewRelay.h"
#include "Framework/LDRuleset.h"
#include "Character/LDBrawlStage.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Audio/LDAudioSubsystem.h"
#include "UI/LDHUDFx.h"
#include "UI/LDMotion.h"
#include "UI/LDChainCodex.h"
#include "UI/LDHUDNext.h"
#include "HAL/PlatformApplicationMisc.h"
#include "IPAddress.h"
#include "Misc/App.h"
#include "Misc/ConfigCacheIni.h"
#include "SocketSubsystem.h"
#include "UI/LDHUD.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDPopup.h"
#include "LDAstraStyle.h"
#include "UI/LDBroadcastStyle.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDResultBuild.h"
#include "UI/LDTerms.h"
#include "UI/LDUIBackgrounds.h"
#include "UI/LDUIInks.h"
#include "UI/LDWidgets.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDWorldLabels.h"
#include "Blueprint/WidgetTree.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SCompoundWidget.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ScaleBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RichTextBlock.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/PanelWidget.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "UI/LDTween.h"
#include "UI/LDUIPaint.h"
#include "UI/LDUIShapes.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/PendingNetGame.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Styling/CoreStyle.h"

namespace
{
    constexpr int32 MainPanelCount=2;

    // The rules tables' number text (the HUD's formatting: two decimals without trailing zeros); display only.
    FString RulesDecimal(double Value)
    {
        FString Out=FString::Printf(TEXT("%.2f"),Value);
        while(Out.EndsWith(TEXT("0"))){Out.LeftChopInline(1);}
        if(Out.EndsWith(TEXT("."))){Out.LeftChopInline(1);}
        return Out==TEXT("-0")?FString(TEXT("0")):Out;
    }
    FString RulesPoints(int64 P2){return RulesDecimal(double(P2)/100.);}
    FString RulesPercent(int64 Bp){return RulesDecimal(double(Bp)/100.)+TEXT("%");}
    FString RulesSeconds(int64 Ms){return RulesDecimal(double(Ms)/1000.)+TEXT(" 秒");}
    FString RulesMeters(const FLDDemoRational& Cm){return Cm.Denominator>0?RulesDecimal(double(Cm.Numerator)/double(Cm.Denominator)/100.):FString(TEXT("?"));}
    // The five elements in the rules' order (烫 湿 麻 冻 馊): their term and the HUD's element ink.
    const TCHAR* RulesElementTerm(int32 Element)
    {
        const TCHAR* Terms[]={LDTerms::ElementFire,LDTerms::ElementWater,LDTerms::ElementElectric,LDTerms::ElementChill,LDTerms::ElementRot};
        return Terms[FMath::Clamp(Element,0,4)];
    }
    FLinearColor RulesElementInk(int32 Element)
    {
        const ELDDemoStatusId Ids[]={ELDDemoStatusId::Burn,ELDDemoStatusId::Wet,ELDDemoStatusId::Electrified,ELDDemoStatusId::Chilled,ELDDemoStatusId::Rotten};
        FString Glyph;
        FLinearColor Ink=LDPopup::TextInk;
        LDWorldLabels::ElementDisc(uint8(Ids[FMath::Clamp(Element,0,4)]),Glyph,Ink);
        return Ink;
    }

    int32 MainPanelIndex(ELDUIMainPanel Panel)
    {
        const int32 Index=int32(Panel)-int32(ELDUIMainPanel::Choices);
        return Index>=0&&Index<MainPanelCount?Index:INDEX_NONE;
    }

    bool PanelOpen(const ULDPanel* Panel){return Panel&&Panel->IsPanelOpen();}

    // The configured default port ([URL] Port or -Port=) that a listen Host binds.
    bool ConfiguredListenPort(int32& Out)
    {
        Out=FURL::UrlConfig.DefaultPort;
        return Out>=1&&Out<=65535;
    }

    bool ParsePort(const FString& Text,int32& Out)
    {
        Out=0;
        if(Text.IsEmpty()||Text.Len()>5){return false;}
        for(const TCHAR Character:Text){if(Character<TEXT('0')||Character>TEXT('9')){return false;}}
        Out=FCString::Atoi(*Text);
        return Out>=1&&Out<=65535;
    }

    // PublicMatch is the single phase source; DemoLobby.Phase only mirrors it for the roster.
    const FLDPublicMatchView* CurrentMatch(const ALDGameState* Public)
    {
        return Public&&Public->PublicMatch.Generation?&Public->PublicMatch:nullptr;
    }

    FBox2D BoxOf(const LDUIPaint::FContext& Paint){return FBox2D(FVector2D::ZeroVector,FVector2D(Paint.Geometry.GetLocalSize()));}

    // A failure notice for the player is one plain sentence: every （…） that holds only ASCII (an engine enum, a config key,
    // a refusal code) moves out of the sentence into the detail behind 详情.
    void SplitNotice(const FString& In,FString& Plain,FString& Detail)
    {
        Plain.Reset();Detail.Reset();
        int32 From=0;
        while(From<In.Len())
        {
            const int32 Open=In.Find(TEXT("（"),ESearchCase::CaseSensitive,ESearchDir::FromStart,From);
            const int32 Close=Open==INDEX_NONE?INDEX_NONE:In.Find(TEXT("）"),ESearchCase::CaseSensitive,ESearchDir::FromStart,Open+1);
            if(Close==INDEX_NONE){Plain+=In.Mid(From);break;}
            const FString Inner=In.Mid(Open+1,Close-Open-1);
            bool bCode=!Inner.IsEmpty();
            for(const TCHAR Character:Inner){if(Character>127){bCode=false;break;}}
            if(bCode)
            {
                Plain+=In.Mid(From,Open-From);
                if(!Detail.IsEmpty()){Detail+=TEXT(" · ");}
                Detail+=Inner;
            }
            else{Plain+=In.Mid(From,Close+1-From);}
            From=Close+1;
        }
    }

    // A small count as the word a line of copy uses (三段野外); larger counts stay figures.
    FString CountWord(int32 Count)
    {
        static const TCHAR* const Spoken[]={TEXT("零"),TEXT("一"),TEXT("两"),TEXT("三"),TEXT("四"),TEXT("五"),TEXT("六"),TEXT("七"),TEXT("八"),TEXT("九")};
        return Count>=0&&Count<10?FString(Spoken[Count]):FString::FromInt(Count);
    }

    // Minutes of a content duration: whole minutes as an integer, otherwise one decimal.
    FString MinutesText(int64 Ms)
    {
        return Ms%60000==0?FString::Printf(TEXT("%lld"),Ms/60000):FString::Printf(TEXT("%.1f"),double(Ms)/60000.);
    }

    constexpr double BumperMinHoldSec=1.2;
    // The line-up's own motion (AnimateLobby): a neighbour making room, a newcomer landing, its plate following, a leaver fading.
    constexpr double LobbySlideSec=.24,LobbyLandSec=.28,LobbyPlateSec=.2,LobbyLeaveSec=.22;
    // The start button's light comes back this often while a ready room waits.
    constexpr double StartSheenEverySec=4.;

    // Empty lines collapse, so a cleared message never keeps its space or reads as stale text.
    void SetLine(UTextBlock* Text,const FString& Value)
    {
        if(!Text){return;}
        if(!Text->GetText().ToString().Equals(Value,ESearchCase::CaseSensitive)){Text->SetText(FText::FromString(Value));}
        Text->SetVisibility(Value.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
    }
    using FRootPainter=TFunction<void(const LDUIPaint::FContext&)>;

    void FrontAction(ULDCommandButton* Button,bool bPrimary,float Size,FMargin Pad)
    {
        auto* Caption=CastChecked<UTextBlock>(Button->GetContent());
        Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,Size));
        Caption->SetColorAndOpacity(bPrimary?LDAstra::Ink:LDAstra::Linen);
        FButtonStyle Style=Button->GetStyle();
        Style.Normal=FSlateRoundedBoxBrush(bPrimary?LDAstra::Hot:LDAstra::Deep.CopyWithNewOpacity(.85f),5.f);
        Style.Hovered=FSlateRoundedBoxBrush(bPrimary?LDAstra::Hit:LDAstra::Dim,5.f,LDAstra::Hit,1.5f);
        Style.Pressed=FSlateRoundedBoxBrush(bPrimary?LDAstra::Hot:LDAstra::Ink,5.f,LDAstra::Linen,2.f);
        Style.Disabled=FSlateRoundedBoxBrush(LDAstra::Muted.CopyWithNewOpacity(.45f),5.f);
        Style.NormalPadding=Pad;Style.PressedPadding=Pad+FMargin(0,2,0,-2);Button->SetStyle(Style);
    }

    ULDPaintLayer* PaintLayer(UWidgetTree* Tree,FRootPainter Painter)
    {
        auto* Layer=Tree->ConstructWidget<ULDPaintLayer>();Layer->Painter=MoveTemp(Painter);
        return Layer;
    }

    // Child inset over a painted surface that fills the overlay.
    UOverlay* RootPainted(UWidgetTree* Tree,UWidget* Child,const FMargin& Inset,FRootPainter Painter)
    {
        auto* Surface=Tree->ConstructWidget<UOverlay>();
        UOverlaySlot* LayerSlot=Surface->AddChildToOverlay(PaintLayer(Tree,MoveTemp(Painter)));
        LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);
        UOverlaySlot* ChildSlot=Surface->AddChildToOverlay(Child);
        ChildSlot->SetHorizontalAlignment(HAlign_Fill);ChildSlot->SetVerticalAlignment(VAlign_Fill);ChildSlot->SetPadding(Inset);
        return Surface;
    }

    // How this root's pages move (LDMotion): from which side, how far, how they take input once there, in and out seconds.
    LDMotion::FPresence UIRootHow(LDMotion::EFrom From,float Travel,ESlateVisibility Shown=ESlateVisibility::SelfHitTestInvisible,double In=.17,double Out=.10)
    {
        LDMotion::FPresence How;
        How.From=From;How.Travel=Travel;How.Shown=Shown;How.In=In;How.Out=Out;
        return How;
    }

    // W's box in the space of Frame, a widget that fills the same box as the paint layer drawing there. Both geometries are
    // the desktop ones of the same frame, so the window's place and a page's own motion cancel out.
    FBox2D UIRootPlace(const UWidget* Frame,const UWidget* W)
    {
        if(!Frame||!W){return FBox2D(ForceInit);}
        const FGeometry& Own=Frame->GetCachedGeometry();
        const FGeometry& Theirs=W->GetCachedGeometry();
        const FVector2D Min(Own.AbsoluteToLocal(Theirs.LocalToAbsolute(FVector2D::ZeroVector)));
        const FVector2D Max(Own.AbsoluteToLocal(Theirs.LocalToAbsolute(Theirs.GetLocalSize())));
        return FBox2D(Min,Max);
    }

    // Child with a paint layer filling the same box under it, or over it with bOver; the painter also gets Child as the frame
    // for UIRootPlace.
    using FRootLayerPainter=TFunction<void(const LDUIPaint::FContext&,const UWidget*)>;
    UOverlay* UIRootLayered(UWidgetTree* Tree,UWidget* Child,bool bOver,FRootLayerPainter Painter)
    {
        auto* Surface=Tree->ConstructWidget<UOverlay>();
        auto* Painted=Tree->ConstructWidget<ULDPaintLayer>();
        TWeakObjectPtr<UWidget> Weak(Child);
        Painted->Painter=[Weak,Painter=MoveTemp(Painter)](const LDUIPaint::FContext& Paint){Painter(Paint,Weak.Get());};
        Painted->SetVisibility(ESlateVisibility::HitTestInvisible);
        const auto Add=[Surface](UWidget* Each)
        {
            UOverlaySlot* EachSlot=Surface->AddChildToOverlay(Each);
            EachSlot->SetHorizontalAlignment(HAlign_Fill);EachSlot->SetVerticalAlignment(VAlign_Fill);
        };
        if(!bOver){Add(Painted);}
        Add(Child);
        if(bOver){Add(Painted);}
        return Surface;
    }

    // The open tab's block behind a rail of LDPopup::RailTab buttons built without one of their own, travelling from the tab
    // that was open before.
    void UIRootGlide(const LDUIPaint::FContext& Paint,const UWidget* Rail,const TArray<TObjectPtr<ULDCommandButton>>& Tabs,const FLDTabGlide& Glide,int32 Open)
    {
        if(!Tabs.IsValidIndex(Open)){return;}
        const FBox2D New=UIRootPlace(Rail,Tabs[Open].Get());
        const bool bMoving=Glide.IsMoving()&&Tabs.IsValidIndex(Glide.From);
        const FBox2D Old=bMoving?UIRootPlace(Rail,Tabs[Glide.From].Get()):New;
        if(New.GetSize().X<=0.){return;}
        const double T=bMoving?double(LDTween::Progress(FPlatformTime::Seconds()-Glide.At,FLDTabGlide::Seconds,LDTween::ECurve::EaseOut)):1.;
        LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FMath::Lerp(Old.Min,New.Min,T),FMath::Lerp(Old.Max,New.Max,T)),LDPopup::SlabFill);
    }

    // The join port when the typed address names none: the configured default ([URL] Port), else 7777.
    int32 DefaultJoinPort()
    {
        int32 Port=0;
        return ConfiguredListenPort(Port)?Port:7777;
    }

    // A kit slab whose colour follows the room (the leave dialog: red when it ends the room, orange otherwise). The kit's
    // slab fixes its kind when built; this swaps its painter for one that asks each frame. Same look as LDPopup::Slab.
    void FollowDanger(ULDCommandButton* Button,TFunction<bool()> IsDanger)
    {
        auto* Surface=Button?Cast<UOverlay>(Button->GetContent()):nullptr;
        auto* Layer=Surface&&Surface->GetChildrenCount()>0?Cast<ULDPaintLayer>(Surface->GetChildAt(0)):nullptr;
        if(!Layer){return;}
        TWeakObjectPtr<ULDCommandButton> Weak(Button);
        Layer->Painter=[Weak,IsDanger](const LDUIPaint::FContext& Paint)
        {
            if(!Weak.IsValid()){return;}
            const bool bOff=!Weak->GetIsEnabled();
            const bool bHot=!bOff&&Weak->IsHovered();
            const bool bDown=!bOff&&Weak->IsPressed();
            const FBox2D Box=BoxOf(Paint).ShiftBy(bDown?FVector2D(2.,2.):FVector2D::ZeroVector);
            if(Weak->HasKeyboardFocus()){LDBroadcastPaint::FillSlab(Paint,Paint.Layer,LDUIPaint::Grow(Box,3.f),LDBroadcast::White);}
            const FLinearColor Ink=bOff?LDPopup::Faint:IsDanger()?(bHot?LDInk::DangerHot:LDPopup::Danger)
                :(bHot?LDPopup::SlabFillHot:LDPopup::SlabFill);
            LDBroadcastPaint::FillSlab(Paint,Paint.Layer+1,Box,Ink);
        };
    }

    // A 怎么玩 card's sentence as lines of keys and words: it splits at ；and 。, and every bound key a clause names becomes a
    // keycap before its words. The glue around a key goes with it: a bare 按 before it, the spaces and the / between keys.
    struct FKeyLine{TArray<FString> Keys;FString Words;};
    TArray<FKeyLine> KeyLines(const FString& Body,const LDTerms::FHowToKeys& Bound)
    {
        TArray<FString> Names;
        for(const FString* Each:{&Bound.Move,&Bound.Q,&Bound.W,&Bound.E,&Bound.Build,&Bound.Stats}){if(!Each->IsEmpty()){Names.AddUnique(*Each);}}
        Names.Sort([](const FString& A,const FString& B){return A.Len()>B.Len();});
        TArray<FKeyLine> Out;
        FString Clause;
        const auto Flush=[&Out,&Clause,&Names]()
        {
            const FString Rest=Clause.TrimStartAndEnd();
            Clause.Reset();
            if(Rest.IsEmpty()){return;}
            FKeyLine Each;
            int32 At=0;
            while(At<Rest.Len())
            {
                const FString* Hit=Names.FindByPredicate([&Rest,At](const FString& Name){return Rest.Mid(At,Name.Len()).Equals(Name,ESearchCase::CaseSensitive);});
                if(!Hit){Each.Words.AppendChar(Rest[At]);++At;continue;}
                Each.Keys.AddUnique(*Hit);
                At+=Hit->Len();
                Each.Words.TrimEndInline();
                if(Each.Words.EndsWith(TEXT("按"))){Each.Words.LeftChopInline(1);}
                while(At<Rest.Len()&&(Rest[At]==TEXT(' ')||Rest[At]==TEXT('/'))){++At;}
            }
            Each.Words.TrimStartAndEndInline();
            Out.Add(MoveTemp(Each));
        };
        for(const TCHAR Character:Body)
        {
            if(Character==TEXT('；')||Character==TEXT('。')){Flush();continue;}
            Clause.AppendChar(Character);
        }
        Flush();
        return Out;
    }
}

namespace
{
    // Slate's draw pass starts at the first batch of the window's lowest layer even when that batch was dropped as empty
    // (a whitespace-only text, a mesh without triangles), and drawing it fails RenderBatch.NumIndices > 0 (UE 5.8
    // FSlateBatchData::MergeRenderBatches). The root paints under every widget of the game, so it opens its layer with
    // one drawable, invisible triangle before any child paints.
    class SLDFirstBatchAnchor final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SLDFirstBatchAnchor){}
            SLATE_DEFAULT_SLOT(FArguments,Content)
        SLATE_END_ARGS()
        void Construct(const FArguments& Args)
        {
            SetVisibility(EVisibility::SelfHitTestInvisible);
            ChildSlot[Args._Content.Widget];
        }
        virtual int32 OnPaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,
            int32 LayerId,const FWidgetStyle& Style,bool bParentEnabled) const override
        {
            if(FSlateApplication::IsInitialized()&&FSlateApplication::Get().GetRenderer())
            {
                const FSlateResourceHandle White=FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush(TEXT("WhiteBrush")));
                const FSlateVertex Point=FSlateVertex::Make<ESlateVertexRounding::Disabled>(Geometry.GetAccumulatedRenderTransform(),FVector2f::ZeroVector,
                    FVector2f::ZeroVector,FColor::Transparent);
                FSlateDrawElement::MakeCustomVerts(Elements,LayerId,White,TArray<FSlateVertex>({Point,Point,Point}),TArray<SlateIndex>({0,1,2}),nullptr,0,0);
            }
            return SCompoundWidget::OnPaint(Args,Geometry,Culling,Elements,LayerId,Style,bParentEnabled);
        }
    };
}

TSharedRef<SWidget> ULDUIRoot::RebuildWidget()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&WidgetTree&&!ConfirmLayer)
    {
        SetIsFocusable(true);
        auto* Canvas=WidgetTree->ConstructWidget<UCanvasPanel>();
        WidgetTree->RootWidget=Canvas;
        ConfirmRows.SetNum(int32(ELDRootConfirm::Notice)+1);
        ConfirmCancels.SetNum(int32(ELDRootConfirm::Notice)+1);
        const bool bFrontend=PC->IsFrontend();
        if(bFrontend){BuildFrontend(*PC,*Canvas);}else{BuildWorld(*Canvas);}
        BuildConfirm(*Canvas,bFrontend);
    }
    return SNew(SLDFirstBatchAnchor)[Super::RebuildWidget()];
}

void ULDUIRoot::BuildFrontend(ALDPlayerController& PC,UCanvasPanel& Canvas)
{
    const ULDStartPageDraft* Draft=StartDraft();
    // The title screen is this root over its picture; the frontend map itself renders nothing.
    FrontendBackground=AddBackground(Canvas,LDUIBackgrounds::TitleAsset);
    if(FrontendBackground){FrontendBackground->SetRenderTransformPivot(FVector2D(.5f,.5f));}
    // The sloping fabric and its seam stay inside the left edge of the original title artwork.
    const auto Cover=[&Canvas](UWidget* Layer,const FMargin& Offsets)
    {
        UCanvasPanelSlot* LayerSlot=Canvas.AddChildToCanvas(Layer);LayerSlot->SetAnchors(FAnchors(0,0,1,1));LayerSlot->SetOffsets(Offsets);
        LayerSlot->SetZOrder(-1);
    };
    Cover(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
    {
        const double H=BoxOf(Paint).Max.Y;
        Paint.Polygon(Paint.Layer,{{0,0},{810,0},{672,H},{0,H}},LDUIPaint::FFill::Linear(93.f,
            {{0,LDAstra::Deep},{.64f,LDAstra::Ink},{1,LDAstra::Ink.CopyWithNewOpacity(.94f)}}));
        Paint.Line(Paint.Layer+1,{801,0},{663,H},LDAstra::Hot,2.f);
        for(double Y=0;Y<H;Y+=13.)
        {
            const double X=793.-138.*Y/H;
            Paint.Line(Paint.Layer+1,{X,Y},{X-1.,Y+7.},LDAstra::Muted.CopyWithNewOpacity(.32f),1.5f);
        }
    }),FMargin(0));
    FrontendShownAt=FPlatformTime::Seconds();
    const float Scale=AppliedTextScale;
    const auto PlaceCorner=[this,&Canvas](UWidget* Widget,float X,float Y)
    {
        auto* Slot0=Canvas.AddChildToCanvas(Widget);
        Slot0->SetAnchors(FAnchors(X<0?1.f:0.f,Y<0?1.f:0.f));Slot0->SetAlignment({X<0?1.:0.,Y<0?1.:0.});
        Slot0->SetPosition({X,Y});Slot0->SetAutoSize(true);
        FrontendCorners.Add(Widget);
    };
    auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();Column->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    FrontendPage=WidgetTree->ConstructWidget<USizeBox>();FrontendPage->SetContent(Column);
    FrontendPage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    {
        UCanvasPanelSlot* ColumnSlot=Canvas.AddChildToCanvas(FrontendPage);ColumnSlot->SetAnchors(FAnchors(0,0));ColumnSlot->SetAlignment(FVector2D(0,0));
        ColumnSlot->SetPosition(FVector2D(96.f,175.f));ColumnSlot->SetAutoSize(true);
    }
    // The title with its menu and the start content share one place, so one can leave while the other comes in without either
    // moving the other; the title stands 95 lower.
    auto* Places=WidgetTree->ConstructWidget<UOverlay>();
    Column->AddChildToVerticalBox(Places);
    HomePage=WidgetTree->ConstructWidget<UVerticalBox>();HomePage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Places->AddChildToOverlay(HomePage)->SetPadding(FMargin(0,95,0,0));
    {
        auto* Brand=WidgetTree->ConstructWidget<UVerticalBox>();
        Brand->AddChildToVerticalBox(DesignText(TEXT("雾 港"),32.f,LDAstra::Linen,LDUIFonts::ERole::Title));
        Brand->AddChildToVerticalBox(DesignText(TEXT("FOGPORT"),16.f,LDAstra::Muted,LDUIFonts::ERole::Strong));
        PlaceCorner(Brand,96,68);
        const auto Logo=[this](const FString& Value,float Size,const FLinearColor& Ink)
        {
            // The title is the logo: it keeps its size under the text-size preference (ApplyTextScale skips TitleLogo*).
            UTextBlock* Line=LDWidgets::Text(WidgetTree,Value,FMath::RoundToInt(LDBroadcastPaint::PointsOf(Size)),
                MakeUniqueObjectName(WidgetTree,UTextBlock::StaticClass(),TEXT("TitleLogo")),LDUIFonts::ERole::Title);
            FSlateFontInfo Font=Line->GetFont();Font.SkewAmount=.12f;Line->SetFont(Font);Line->SetColorAndOpacity(Ink);Line->SetAutoWrapText(false);
            return Line;
        };
        auto* LogoLines=WidgetTree->ConstructWidget<UVerticalBox>();LogoLines->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        FString Lead=LDTerms::Title;Lead.RemoveFromEnd(LDTerms::Winner);
        LogoLines->AddChildToVerticalBox(Logo(Lead,56.f,LDAstra::Linen))->SetPadding(FMargin(22,0,0,0));
        LogoLines->AddChildToVerticalBox(Logo(LDTerms::Winner,163.f,LDAstra::Linen))->SetPadding(FMargin(0,-8,0,0));
        LogoLines->AddChildToVerticalBox(DesignText(TEXT("大 学 城 后 街"),21.f,LDAstra::Muted,LDUIFonts::ERole::Strong))
            ->SetPadding(FMargin(64,14,0,0));
        HomePage->AddChildToVerticalBox(LogoLines);
        FrontendLogo=LogoLines;
    }
    MainMenu=WidgetTree->ConstructWidget<UVerticalBox>();MainMenu->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    HomePage->AddChildToVerticalBox(MainMenu)->SetPadding(FMargin(0,64,0,0));
    StartButton=MakeButton(TEXT("开始游戏　　　→"),TEXT("Start"),[this](){ShowStartPage(true);});
    FrontAction(StartButton,true,DesignPx(32),FMargin(30,14));
    auto* StartSize=WidgetTree->ConstructWidget<USizeBox>();StartSize->SetWidthOverride(414);StartSize->SetHeightOverride(92);
    StartSize->SetContent(StartButton);MainMenu->AddChildToVerticalBox(StartSize)->SetHorizontalAlignment(HAlign_Left);
    FrontLinks=WidgetTree->ConstructWidget<UHorizontalBox>();
    PlaceCorner(FrontLinks,84,-64);
    auto* TopLinks=WidgetTree->ConstructWidget<UHorizontalBox>();PlaceCorner(TopLinks,-66,48);
    HomeItems.Add(StartButton);
    const auto Link=[this](UHorizontalBox* Bar,ULDCommandButton* Button)
    {
        (Bar==FrontLinks.Get()?HomeItems:CornerItems).Add(Button);
        FrontAction(Button,false,DesignPx(21),FMargin(18,13));
        Bar->AddChildToHorizontalBox(Button)->SetPadding(FMargin(0,0,14,0));
    };
    Link(FrontLinks,MakeButton(LDTerms::HowTo,TEXT("HowTo"),[this](){OpenHowTo();}));
    Link(FrontLinks,MakeButton(LDTerms::PracticeField,TEXT("PracticeField"),[this](){EnterPracticeField();}));
    Link(FrontLinks,MakeButton(LDTerms::ChainCodex,TEXT("ChainCodex"),[this](){OpenCodex();}));
    Link(FrontLinks,MakeButton(LDTerms::BuildBlueprint,TEXT("MenuBuildBlueprint"),[this]()
    {
        // The read-only list of saved blueprints (*.ldbuild.json); on the main menu the panel has no match record to show.
        CloseHowTo();
        if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer())){if(Owner->BuildBlueprints){Owner->BuildBlueprints->ToggleViewer();}}
    }));
    Link(TopLinks,MakeButton(TEXT("设置"),TEXT("Settings"),[this](){ToggleMainPanel(ELDUIMainPanel::Settings);}));
    Link(TopLinks,MakeButton(TEXT("退出"),TEXT("Exit"),[this](){OpenConfirm(ELDRootConfirm::Exit);}));
    // A match this computer can rejoin: one card in the top right corner, only while the instance holds a reconnect ticket.
    if(const auto* Instance=GetGameInstance<ULDGameInstance>();Instance&&Instance->CanReconnect())
    {
        ULDCommandButton* Reconnect=MakeButton(TEXT("重新连接本局"),TEXT("Reconnect"),[this]()
        {
            if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer()))
            {
                auto* State=GetGameInstance<ULDGameInstance>();
                // A refused rejoin answers the player's own click: the line under the page, not the "returned" dialog.
                if(State&&!State->ReconnectRoom(*Owner))
                {if(ULDStartPageDraft* Draft=StartDraft()){Draft->SeenConnection=State->ConnectionMessage;Draft->Notice=State->ConnectionMessage;Draft->NoticeFor=ELDFrontendAttempt::None;}}
            }
        });
        LDWidgets::SetLook(Reconnect,LDUIPaint::EButton::Ghost);
        UTextBlock* Caption=CastChecked<UTextBlock>(Reconnect->GetContent());
        Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Title,DesignPx(30.f)));Caption->SetJustification(ETextJustify::Left);
        Caption->SetColorAndOpacity(LDBroadcast::White);Caption->SetAutoWrapText(false);
        FButtonStyle Style=Reconnect->GetStyle();
        Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
        Style.NormalPadding=Style.PressedPadding=FMargin(0);Reconnect->SetStyle(Style);
        Caption->RemoveFromParent();
        auto* Card=WidgetTree->ConstructWidget<UVerticalBox>();
        Card->AddChildToVerticalBox(Caption);
        TWeakObjectPtr<ULDCommandButton> Weak(Reconnect);
        auto* Face=RootPainted(WidgetTree,Card,FMargin(36,22,28,22),[Weak](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Box=BoxOf(Paint);
            LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Ink.CopyWithNewOpacity(.88f));
            LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(Box.Min,FVector2D(Box.Min.X+8.,Box.Max.Y)),LDBroadcast::Orange);
            // The frame breathes while the match still waits; under the pointer it stands full.
            const bool bHot=Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus());
            const float Breath=.5f-.5f*float(FMath::Cos(FPlatformTime::Seconds()*UE_DOUBLE_PI));
            LDBroadcastPaint::Frame(Paint,Paint.Layer+2,Box,LDBroadcast::White.CopyWithNewOpacity(bHot?1.f:.15f+.75f*Breath),3.f);
        });
        auto* Width=WidgetTree->ConstructWidget<USizeBox>();Width->SetWidthOverride(600.f);Width->SetContent(Face);
        Reconnect->SetContent(Width);
        UCanvasPanelSlot* CardSlot=Canvas.AddChildToCanvas(Reconnect);CardSlot->SetAnchors(FAnchors(1,0));CardSlot->SetAlignment(FVector2D(1,0));
        CardSlot->SetPosition(FVector2D(-80.f,140.f));CardSlot->SetAutoSize(true);
        FrontendCorners.Add(Reconnect);
        ReconnectCard=Reconnect;
    }
    // Keep the existing rename shortcut on the home patch.
    {
        auto* Corner=WidgetTree->ConstructWidget<UHorizontalBox>();Corner->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        Corner->AddChildToHorizontalBox(DesignText(TEXT("雾港后街\n街头联赛"),18.f,LDAstra::Linen,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
        ULDCommandButton* Rename=MakeButton(TEXT("改昵称"),TEXT("EditName"),[this]()
        {
            ShowStartPage(true);
            if(bStartPage&&NameBox){NameBox->SetKeyboardFocus();}
        });
        LDWidgets::SetLook(Rename,LDUIPaint::EButton::Ghost);
        if(UTextBlock* RenameCaption=Cast<UTextBlock>(Rename->GetContent()))
        {RenameCaption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,DesignPx(24.f)));RenameCaption->SetColorAndOpacity(LDBroadcast::Grey);}
        UHorizontalBoxSlot* RenameSlot=Corner->AddChildToHorizontalBox(Rename);RenameSlot->SetVerticalAlignment(VAlign_Center);RenameSlot->SetPadding(FMargin(24,0,0,0));
        auto* Patch=RootPainted(WidgetTree,Corner,FMargin(20,12),[](const LDUIPaint::FContext& Paint)
        {
            LDBroadcastPaint::Block(Paint,Paint.Layer,BoxOf(Paint),LDAstra::Dim);
            LDBroadcastPaint::Frame(Paint,Paint.Layer+1,LDUIPaint::Grow(BoxOf(Paint),-5.f),LDAstra::Muted,.8f);
        });
        Patch->SetRenderTransformAngle(-6.f);
        HomePatch=Patch;
        PlaceCorner(Patch,-84,-96);
    }
    // The hover rule over the menu's items, under every page that covers them.
    {
        auto* Rule=WidgetTree->ConstructWidget<ULDPaintLayer>();
        TWeakObjectPtr<ULDPaintLayer> Weak(Rule);
        Rule->Painter=[this,Weak](const LDUIPaint::FContext& Paint){PaintItemRule(Paint,Weak.Get());};
        Rule->SetVisibility(ESlateVisibility::HitTestInvisible);
        UCanvasPanelSlot* RuleSlot=Canvas.AddChildToCanvas(Rule);RuleSlot->SetAnchors(FAnchors(0,0,1,1));RuleSlot->SetOffsets(FMargin(0));RuleSlot->SetZOrder(1);
    }
    {
        // Spec §6.5 连锁图鉴 (popup kit, a full page over a shade): the count beside the title; found chains are tile rows,
        // the kinds still to find dashed holes (OpenCodex fills both).
        LDPopup::FFrameArgs Args;
        Args.Title=LDTerms::ChainCodex;Args.Sub=TEXT("已发现");Args.Width=LDPopup::PageWidth;Args.Height=840.f;Args.bFoot=false;
        Args.Surface=LDPopup::FFrameArgs::ESurface::Guide;
        Args.OnClose=[this](){CloseCodex();};Args.CloseName=TEXT("ChainCodexBack");Args.BodyPad=FMargin(36.f,0.f,36.f,30.f);
        const LDPopup::FFrame Page=LDPopup::Frame(WidgetTree,Args,Scale);
        CodexBack=Page.Close;
        if(UTextBlock* Cap=LDPopup::CaptionOf(CodexBack)){Cap->SetText(FText::FromString(BackKey()));}
        CodexCount=LDPopup::Line(WidgetTree,TEXT("0"),24.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Figure);
        if(auto* Head=Cast<UHorizontalBox>(Page.Sub->GetParent()))
        {
            if(auto* CountSlot=Cast<UHorizontalBoxSlot>(Head->InsertChildAt(2,CodexCount))){CountSlot->SetVerticalAlignment(VAlign_Center);CountSlot->SetPadding(FMargin(8,4,0,0));}
        }
        auto* Scroll=WidgetTree->ConstructWidget<UScrollBox>();
        CodexRows=WidgetTree->ConstructWidget<UVerticalBox>();
        Scroll->AddChild(CodexRows);
        Page.Body->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CodexPage=LDPopup::ShadeLayer(WidgetTree);
        CodexPage->SetContent(Page.Root);
        CodexCard=Page.Root;
        UCanvasPanelSlot* PageSlot=Canvas.AddChildToCanvas(CodexPage);PageSlot->SetAnchors(FAnchors(0,0,1,1));PageSlot->SetOffsets(FMargin(0));PageSlot->SetZOrder(6);
        CodexPage->SetVisibility(ESlateVisibility::Collapsed);
    }
    {
        // 怎么玩 (popup kit, today's form): a small card at the bottom right of the main menu, one card at a time. The big
        // index over the total, the Esc keycap, the title and the card's lines with their keys as keycaps; the foot pages
        // with 上一张, six pips and the 下一张 slab.
        auto* Guide=WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* Nav=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* NavSlot=Guide->AddChildToHorizontalBox(UIRootLayered(WidgetTree,Nav,false,[this](const LDUIPaint::FContext& Paint,const UWidget* Rail)
        {UIRootGlide(Paint,Rail,LessonTabs,LessonGlide,HowToIndex);}));
        NavSlot->SetPadding(FMargin(0,0,40,0));
        Nav->AddChildToVerticalBox(DesignText(LDTerms::HowTo,38,LDAstra::Linen,LDUIFonts::ERole::Title))->SetPadding(FMargin(22,0,0,38));
        for(int32 Index=0;Index<LDTerms::HowToCards;++Index)
        {
            const FString Name=FString::Printf(TEXT("%02d    %s"),Index+1,LDTerms::HowToTitle((Index+5)%6));
            auto* Tab=LDPopup::RailTab(WidgetTree,Name,[this,Index](){ShowHowTo(Index);},
                FName(*FString::Printf(TEXT("Lesson%d"),Index)),[](){return false;},Scale,23,FMargin(22,17));
            Nav->AddChildToVerticalBox(Tab);LessonTabs.Add(Tab);
        }
        auto* Card=WidgetTree->ConstructWidget<UVerticalBox>();
        Guide->AddChildToHorizontalBox(Card)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* Head=WidgetTree->ConstructWidget<UHorizontalBox>();
        HowToCount=LDPopup::Line(WidgetTree,TEXT("01"),60.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Figure);
        Head->AddChildToHorizontalBox(HowToCount)->SetVerticalAlignment(VAlign_Bottom);
        UHorizontalBoxSlot* TotalSlot=Head->AddChildToHorizontalBox(LDPopup::Line(WidgetTree,FString::Printf(TEXT("/ %02d"),LDTerms::HowToCards),30.f,
            LDPopup::Faint,Scale,LDUIFonts::ERole::Figure));
        TotalSlot->SetVerticalAlignment(VAlign_Bottom);TotalSlot->SetPadding(FMargin(14,0,0,4));
        Head->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        HowToBack=LDPopup::KeyButton(WidgetTree,BackKey(),[this](){CloseHowTo();},TEXT("HowToBack"),Scale);
        Head->AddChildToHorizontalBox(HowToBack)->SetVerticalAlignment(VAlign_Center);
        Card->AddChildToVerticalBox(Head)->SetPadding(FMargin(30,22,30,0));
        HowToTitle=LDPopup::Line(WidgetTree,FString(),32.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Title);
        Card->AddChildToVerticalBox(HowToTitle)->SetPadding(FMargin(30,8,30,0));
        LessonImage=WidgetTree->ConstructWidget<UImage>();
        LessonImage->SetVisibility(ESlateVisibility::HitTestInvisible);
        auto* Fit=WidgetTree->ConstructWidget<UScaleBox>();Fit->SetStretch(EStretch::ScaleToFit);Fit->SetContent(LessonImage);
        auto* Photo=WidgetTree->ConstructWidget<USizeBox>();Photo->SetHeightOverride(316.f);Photo->SetContent(Fit);LessonPhoto=Photo;
        Card->AddChildToVerticalBox(Photo)->SetPadding(FMargin(30,12));
        HowToLines=WidgetTree->ConstructWidget<UVerticalBox>();
        Card->AddChildToVerticalBox(HowToLines)->SetPadding(FMargin(30,4,30,0));
        Card->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* Foot=WidgetTree->ConstructWidget<UVerticalBox>();
        Foot->AddChildToVerticalBox(LDPopup::Hairline(WidgetTree));
        auto* Pager=WidgetTree->ConstructWidget<UHorizontalBox>();
        LessonPrevious=LDPopup::Ghost(WidgetTree,TEXT("上一页"),[this](){ShowHowTo(HowToIndex-1);},TEXT("HowToPrevious"),Scale);
        Pager->AddChildToHorizontalBox(LessonPrevious)->SetVerticalAlignment(VAlign_Center);
        // One pip per card, the current one orange.
        auto* Pips=WidgetTree->ConstructWidget<USizeBox>();
        Pips->SetWidthOverride(34.f*LDTerms::HowToCards+6.f*(LDTerms::HowToCards-1));Pips->SetHeightOverride(5.f);
        Pips->SetContent(PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint)
        {
            const double Bottom=Paint.Geometry.GetLocalSize().Y;
            for(int32 Pip=0;Pip<LDTerms::HowToCards;++Pip)
            {
                const double Left=40.*Pip;
                LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FVector2D(Left,0.),FVector2D(Left+34.,Bottom)),Pip==HowToIndex?LDPopup::SlabFill:LDPopup::FieldEdge);
            }
        }));
        Pips->SetVisibility(ESlateVisibility::HitTestInvisible);
        UHorizontalBoxSlot* PipSlot=Pager->AddChildToHorizontalBox(Pips);PipSlot->SetVerticalAlignment(VAlign_Center);PipSlot->SetPadding(FMargin(24,0,0,0));
        Pager->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        LessonNext=MakeButton(TEXT("下一页"),TEXT("HowToNext"),[this]()
            {if(HowToIndex+1<LDTerms::HowToCards){ShowHowTo(HowToIndex+1);}else{CloseHowTo();ShowStartPage(true);}});
        FrontAction(LessonNext,true,DesignPx(22),FMargin(24,15));
        Pager->AddChildToHorizontalBox(LessonNext)->SetVerticalAlignment(VAlign_Center);
        Foot->AddChildToVerticalBox(Pager)->SetPadding(FMargin(30,16,30,16));
        Card->AddChildToVerticalBox(Foot)->SetPadding(FMargin(0,18,0,0));
        HowToPage=WidgetTree->ConstructWidget<USizeBox>();
        HowToPage->SetWidthOverride(1430.f);HowToPage->SetMinDesiredHeight(760.f);
        HowToPage->SetContent(RootPainted(WidgetTree,Guide,FMargin(40),[](const LDUIPaint::FContext& Paint)
        {Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,BoxOf(Paint),12,LDUIPaint::FFill::Solid(LDAstra::Ink));}));
        UCanvasPanelSlot* CardSlot=Canvas.AddChildToCanvas(HowToPage);CardSlot->SetAnchors(FAnchors(.5f,.5f));CardSlot->SetAlignment(FVector2D(.5f,.5f));
        CardSlot->SetPosition(FVector2D::ZeroVector);CardSlot->SetAutoSize(true);CardSlot->SetZOrder(5);
        HowToPage->SetVisibility(ESlateVisibility::Collapsed);
    }

    // The start content (approved start candidate A): in the menu's place in the left column, no dialog. The name, the
    // large 我开房 slab, then 加入别人的房 with the Host's IP and 加入, and 返回. Each action's progress
    // ring, notice and 详情 sit under it. The port is never asked for: hosting binds the configured listen port and joining
    // uses the default one unless the typed address names its own (host:port).
    int32 ListenPort=0;
    bListenPortValid=ConfiguredListenPort(ListenPort);
    const auto Status=[this,Scale](UVerticalBox* Holder,TObjectPtr<UWidget>& Ring,TObjectPtr<UTextBlock>& Notice)
    {
        auto* Ringed=WidgetTree->ConstructWidget<USizeBox>();Ringed->SetWidthOverride(26);Ringed->SetHeightOverride(26);
        Ringed->SetContent(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
        {
            const FVector2D Size(Paint.Geometry.GetLocalSize());const float Radius=float(FMath::Min(Size.X,Size.Y))*.5f-2.f;
            Paint.Arc(Paint.Layer,Size*.5,Radius,1.f,LDBroadcast::White.CopyWithNewOpacity(.14f),3.f);
            Paint.Arc(Paint.Layer+1,Size*.5,Radius,.3f,LDBroadcast::Orange,3.f,float(FMath::Fmod(FPlatformTime::Seconds()*1.2,1.)));
        }));
        Ringed->SetVisibility(ESlateVisibility::Collapsed);Ring=Ringed;
        auto* Row=WidgetTree->ConstructWidget<UHorizontalBox>();
        UHorizontalBoxSlot* RingSlot=Row->AddChildToHorizontalBox(Ringed);RingSlot->SetVerticalAlignment(VAlign_Center);RingSlot->SetPadding(FMargin(0,0,10,0));
        Notice=LDPopup::Line(WidgetTree,FString(),18.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Body,true);
        UHorizontalBoxSlot* NoticeSlot=Row->AddChildToHorizontalBox(Notice);NoticeSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));NoticeSlot->SetVerticalAlignment(VAlign_Center);
        Holder->AddChildToVerticalBox(Row);
        return Row;
    };
    {
        auto* Start=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* StartWidth=WidgetTree->ConstructWidget<USizeBox>();StartWidth->SetWidthOverride(560.f);StartWidth->SetContent(Start);
        StartWidth->SetVisibility(ESlateVisibility::Collapsed);
        Places->AddChildToOverlay(StartWidth)->SetPadding(FMargin(0,22,0,0));
        StartPage=StartWidth;
        Start->AddChildToVerticalBox(DesignText(TEXT("开始游戏"),54.f,LDAstra::Linen,LDUIFonts::ERole::Title));
        auto* Tabs=WidgetTree->ConstructWidget<UHorizontalBox>();
        HostTab=MakeButton(TEXT("我开房"),TEXT("HostTab"),[this](){SelectStartTab(false);});
        JoinTab=MakeButton(TEXT("加入房间"),TEXT("JoinTab"),[this](){SelectStartTab(true);});
        for(auto* Tab:{HostTab.Get(),JoinTab.Get()})
        {
            FrontAction(Tab,false,DesignPx(26),FMargin(16,14));
            Tabs->AddChildToHorizontalBox(Tab)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        }
        Start->AddChildToVerticalBox(Tabs)->SetPadding(FMargin(0,24,0,0));
        Start->AddChildToVerticalBox(DesignText(TEXT("昵称"),20.f,LDAstra::Muted,LDUIFonts::ERole::Body))->SetPadding(FMargin(0,26,0,0));
        NameField=UIRootLayered(WidgetTree,MakeTextBox(FString(),TEXT("PlayerName"),NameBox),true,
            [this](const LDUIPaint::FContext& Paint,const UWidget*){if(bStartFaultName){PaintStartFault(Paint);}});
        Start->AddChildToVerticalBox(NameField)->SetPadding(FMargin(0,8,0,0));
        if(PC.Controls){NameBox->SetText(FText::FromString(PC.Controls->PlayerName));}
        // 我开房: the large slab. The new room starts with the default AI opponents (ULDStartPageDraft::AICount); the Host
        // changes them in the lobby.
        HostFields=WidgetTree->ConstructWidget<UVerticalBox>();Start->AddChildToVerticalBox(HostFields);
        JoinFields=WidgetTree->ConstructWidget<UVerticalBox>();Start->AddChildToVerticalBox(JoinFields);
        HostButton=MakeButton(TEXT("创建房间"),TEXT("Host"),[this](){Host();});
        FrontAction(HostButton,true,DesignPx(27),FMargin(30,18));
        HostFields->AddChildToVerticalBox(UIRootLayered(WidgetTree,HostButton,true,[this](const LDUIPaint::FContext& Paint,const UWidget*)
        {PaintStartAction(Paint,ELDFrontendAttempt::Host);}))->SetPadding(FMargin(0,36,0,0));
        HostStatus=WidgetTree->ConstructWidget<UVerticalBox>();
        HostFields->AddChildToVerticalBox(HostStatus)->SetPadding(FMargin(0,10,0,0));
        // Only a broken configuration names the port at all.
        if(!bListenPortValid){HostStatus->AddChildToVerticalBox(LDPopup::Line(WidgetTree,TEXT("本机端口没配好，开不了房。"),18.f,LDPopup::Accent,Scale,LDUIFonts::ERole::Body,true));}
        Status(HostStatus,HostRing,HostFeedback);
        JoinFields->AddChildToVerticalBox(DesignText(TEXT("房主地址"),20.f,LDAstra::Muted,LDUIFonts::ERole::Body))->SetPadding(FMargin(0,24,0,0));
        UWidget* AddressEdit=MakeTextBox(FString(),TEXT("JoinAddress"),AddressBox);
        AddressBox->SetText(FText::FromString(Draft?Draft->Address:FString()));
        AddressBox->OnTextCommitted.AddDynamic(this,&ULDUIRoot::AddressTextCommitted);
        auto* AddressStack=WidgetTree->ConstructWidget<UOverlay>();
        AddressStack->AddChildToOverlay(AddressEdit)->SetHorizontalAlignment(HAlign_Fill);
        JoinHint=DesignText(TEXT("粘贴房主发来的口令或地址"),21.f,LDAstra::Muted,LDUIFonts::ERole::Body);
        auto* HintSlot=AddressStack->AddChildToOverlay(JoinHint);HintSlot->SetVerticalAlignment(VAlign_Center);HintSlot->SetPadding(FMargin(24,0,12,0));
        AddressField=UIRootLayered(WidgetTree,AddressStack,true,[this](const LDUIPaint::FContext& Paint,const UWidget*)
        {if(StartFaultKind==ELDFrontendAttempt::Join&&!bStartFaultName){PaintStartFault(Paint);}});
        JoinFields->AddChildToVerticalBox(AddressField)->SetPadding(FMargin(0,8,0,0));
        JoinButton=MakeButton(TEXT("加入房间"),TEXT("Join"),[this](){Join();});
        FrontAction(JoinButton,true,DesignPx(27),FMargin(30,18));
        JoinFields->AddChildToVerticalBox(UIRootLayered(WidgetTree,JoinButton,true,[this](const LDUIPaint::FContext& Paint,const UWidget*)
        {PaintStartAction(Paint,ELDFrontendAttempt::Join);}))->SetPadding(FMargin(0,36,0,0));
        // The port field is never shown (probes still set it); it holds the default join port.
        UWidget* PortField=MakeTextBox(TEXT("端口"),TEXT("JoinPort"),PortBox);
        PortBox->SetText(FText::FromString(FString::FromInt(DefaultJoinPort())));
        PortField->SetVisibility(ESlateVisibility::Collapsed);
        Start->AddChildToVerticalBox(PortField);
        JoinStatus=WidgetTree->ConstructWidget<UVerticalBox>();
        JoinFields->AddChildToVerticalBox(JoinStatus)->SetPadding(FMargin(0,10,0,0));
        UHorizontalBox* JoinLine=Status(JoinStatus,JoinRing,JoinFeedback);
        CancelJoinButton=LDPopup::Ghost(WidgetTree,TEXT("取消连接"),[this](){CancelJoin();},TEXT("CancelJoin"),Scale,18.f,FMargin(20.f,8.f));
        UHorizontalBoxSlot* CancelSlot=JoinLine->AddChildToHorizontalBox(CancelJoinButton);CancelSlot->SetVerticalAlignment(VAlign_Center);CancelSlot->SetPadding(FMargin(12,0,0,0));
        StartBackButton=LDPopup::Ghost(WidgetTree,TEXT("返回"),[this](){ShowStartPage(false);},TEXT("StartBack"),Scale);
        Start->AddChildToVerticalBox(StartBackButton)->SetPadding(FMargin(0,56,0,0));
        if(UVerticalBoxSlot* BackSlot=Cast<UVerticalBoxSlot>(StartBackButton->Slot)){BackSlot->SetHorizontalAlignment(HAlign_Left);}
    }
    // Notices that answer no start action (a refused rejoin, why the room ended) read under the column.
    {
        GeneralStatus=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* StatusWidth=WidgetTree->ConstructWidget<USizeBox>();StatusWidth->SetWidthOverride(560.f);StatusWidth->SetContent(GeneralStatus);
        StatusWidth->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
        Column->AddChildToVerticalBox(StatusWidth)->SetPadding(FMargin(0,16,0,0));
        Feedback=LDPopup::Line(WidgetTree,FString(),18.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Body,true);
        GeneralStatus->AddChildToVerticalBox(Feedback);
    }
    // The codes behind a failure (engine enums, refusal codes, config keys): one small 详情 switch, then the codes in grey.
    {
        auto* DetailRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        NoticeDetailButton=LDPopup::Ghost(WidgetTree,TEXT("详情"),[this](){bNoticeDetailOpen=!bNoticeDetailOpen;},TEXT("NoticeDetail"),Scale,16.f,FMargin(14.f,4.f));
        DetailRow->AddChildToHorizontalBox(NoticeDetailButton)->SetVerticalAlignment(VAlign_Center);
        NoticeDetail=LDPopup::Line(WidgetTree,FString(),15.f,LDPopup::Sub,Scale,LDUIFonts::ERole::Body,true);
        UHorizontalBoxSlot* DetailSlot=DetailRow->AddChildToHorizontalBox(NoticeDetail);DetailSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        DetailSlot->SetVerticalAlignment(VAlign_Center);DetailSlot->SetPadding(FMargin(14,0,0,0));
        NoticeDetailButton->SetVisibility(ESlateVisibility::Collapsed);NoticeDetail->SetVisibility(ESlateVisibility::Collapsed);
        GeneralStatus->AddChildToVerticalBox(DetailRow)->SetPadding(FMargin(0,6,0,0));
        NoticeDetailRow=DetailRow;
    }
    // The first main menu on this computer opens 怎么玩 by itself.
    if(PC.IsFrontend()&&GConfig)
    {
        bool bSeen=false;
        GConfig->GetBool(TEXT("Lockdown.HowTo"),TEXT("bSeen"),bSeen,GGameUserSettingsIni);
        if(!bSeen){OpenHowTo();}
    }
    FString Version,VersionError;
    UTextBlock* VersionLine=LDWidgets::Text(WidgetTree,LDDemoEntry::ReadProductVersion(Version,VersionError)?LDDemoEntry::TitleVersion(Version):TEXT("版本读取失败：")+VersionError,
        DesignPx(24.f),NAME_None,LDUIFonts::ERole::Figure);
    VersionLine->SetColorAndOpacity(LDBroadcast::Grey);VersionLine->SetAutoWrapText(false);
    // The version sits alone in the bottom right corner of the front page.
    {
        VersionLine->SetVisibility(ESlateVisibility::HitTestInvisible);
        UCanvasPanelSlot* VersionSlot=Canvas.AddChildToCanvas(VersionLine);VersionSlot->SetAnchors(FAnchors(1,1,1,1));VersionSlot->SetAlignment(FVector2D(1,1));
        VersionSlot->SetOffsets(FMargin(-64,-26,0,0));VersionSlot->SetAutoSize(true);
        FrontendCorners.Add(VersionLine);
    }
    bMenuOpen=true;
    SetFrontendPage(Draft&&Draft->bStartPage);
}

void ULDUIRoot::BuildWorld(UCanvasPanel& Canvas)
{
    if(ULDStartPageDraft* Draft=StartDraft())
    {
        // Reaching a room world ends the frontend attempt; a later return starts at the main menu.
        bArrivedFromStart=Draft->Attempt!=ELDFrontendAttempt::None;
        Draft->Attempt=ELDFrontendAttempt::None;
        Draft->Endpoint.Reset();
        Draft->Notice.Reset();
        Draft->bStartPage=false;
        if(const auto* Instance=GetGameInstance<ULDGameInstance>()){Draft->SeenConnection=Instance->ConnectionMessage;}
    }
    // Overhead unit names: under every root page and the HUD's higher viewport layer; never hit-tested or focused.
    WorldLabels=CreateWidget<ULDWorldLabels>(GetOwningPlayer());
    if(WorldLabels)
    {
        UCanvasPanelSlot* LabelSlot=Canvas.AddChildToCanvas(WorldLabels);
        LabelSlot->SetAnchors(FAnchors(0,0,1,1));
        LabelSlot->SetOffsets(FMargin(0));
        LabelSlot->SetZOrder(-1);
        WorldLabels->SetVisibility(ESlateVisibility::Collapsed);
    }
    else{UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_LABELS_CREATION_FAILED Overhead unit names are unavailable in this world."));}
    // Floating feedback over the bodies: above the names in the same bottom layer, never hit-tested or focused.
    WorldFeedback=CreateWidget<ULDWorldFeedback>(GetOwningPlayer());
    if(WorldFeedback)
    {
        UCanvasPanelSlot* FeedbackSlot=Canvas.AddChildToCanvas(WorldFeedback);
        FeedbackSlot->SetAnchors(FAnchors(0,0,1,1));
        FeedbackSlot->SetOffsets(FMargin(0));
        FeedbackSlot->SetZOrder(-1);
        WorldFeedback->SetVisibility(ESlateVisibility::Collapsed);
        WorldFeedback->SetLabelLayer(WorldLabels);
    }
    else{UE_LOG(LogLDUI,Error,TEXT("LD_WORLD_FEEDBACK_CREATION_FAILED Floating numbers, rewards and level-up and kill confirmations are unavailable in this world."));}
    WorldMoments=PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint)
    {
        if(const auto* Viewer=Cast<ALDPlayerController>(GetOwningPlayer()))
        {LDWorldMoments::PaintPractice(Paint,*Viewer);LDWorldMoments::PaintKiller(Paint,*Viewer);}
    });
    {
        UCanvasPanelSlot* MomentSlot=Canvas.AddChildToCanvas(WorldMoments);
        MomentSlot->SetAnchors(FAnchors(0,0,1,1));MomentSlot->SetOffsets(FMargin(0));MomentSlot->SetZOrder(-1);
        WorldMoments->SetVisibility(ESlateVisibility::Collapsed);
    }
    if(ALDVFXTestGameMode::IsTestWorld(GetWorld()))
    {
        PracticeCard=PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint){LDPracticeSteps::Paint(Paint,PracticeSteps,FPlatformTime::Seconds());});
        UCanvasPanelSlot* CardSlot=Canvas.AddChildToCanvas(PracticeCard);
        CardSlot->SetAnchors(FAnchors(0,0));CardSlot->SetPosition(FVector2D(24.,150.));CardSlot->SetSize(LDPracticeSteps::CardSize);CardSlot->SetZOrder(-1);
        PracticeCard->SetVisibility(ESlateVisibility::Collapsed);
    }
    if(LDRuleset::OfWorld(GetWorld())==ELDRuleset::Brawl)
    {
        // 淫人王 (docs/systems/BRAWL_UI.md): one painted layer over the whole HUD, and the next opponent's build under the
        // reveal while a pick window is open.
        BrawlLayer=PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint){LDBrawlHud::Paint(Paint,BrawlModel,BrawlMoments,FPlatformTime::Seconds(),bBrawlTableHeld,&BrawlWatched,&BrawlWatchedMoments);});
        UCanvasPanelSlot* LayerSlot=Canvas.AddChildToCanvas(BrawlLayer);
        LayerSlot->SetAnchors(FAnchors(0,0,1,1));LayerSlot->SetOffsets(FMargin(0));LayerSlot->SetZOrder(-1);
        BrawlLayer->SetVisibility(ESlateVisibility::Collapsed);
        BrawlFoeBuild=WidgetTree->ConstructWidget<USizeBox>();
        UCanvasPanelSlot* BuildSlot=Canvas.AddChildToCanvas(BrawlFoeBuild);
        BuildSlot->SetAnchors(FAnchors(.5f,0));BuildSlot->SetAlignment(FVector2D(.5,0));BuildSlot->SetAutoSize(true);BuildSlot->SetZOrder(0);
        BrawlFoeBuild->SetVisibility(ESlateVisibility::Collapsed);
        // Under the settle's table: end the wait for the next round (it ends once every present human asked).
        BrawlSkipButton=LDWidgets::Button(WidgetTree,TEXT("跳过  空格"),[this](){SkipBrawlSettle();},true,TEXT("BrawlSkipSettle"));
        BrawlSkipCaption=Cast<UTextBlock>(BrawlSkipButton->GetContent());
        USizeBox* SkipBox=WidgetTree->ConstructWidget<USizeBox>();
        SkipBox->SetMinDesiredWidth(200.f);SkipBox->SetMinDesiredHeight(44.f);SkipBox->SetContent(BrawlSkipButton);
        BrawlSkipBox=SkipBox;
        UCanvasPanelSlot* SkipSlot=Canvas.AddChildToCanvas(BrawlSkipBox);
        SkipSlot->SetAnchors(FAnchors(.5f,0));SkipSlot->SetAlignment(FVector2D(.5,0));SkipSlot->SetAutoSize(true);
        BrawlSkipBox->SetVisibility(ESlateVisibility::Collapsed);
    }
    // The lobby (approved candidate C, the group photo): the room's players stand together over the dimmed key art, the own
    // body in the middle and the largest, the others fanning out smaller toward the edges; each wears a leaning name plate.
    // A top bar carries the title and the room's links, one bottom bar the rules, the Host's settings, the ready count and
    // the one main action in the bottom-right corner.
    LobbyBackground=AddBackground(Canvas,LDUIBackgrounds::LobbyAsset);
    if(LobbyBackground)
    {
        LobbyBackground->SetVisibility(ESlateVisibility::Collapsed);
        if(UScaleBox* Fill=Cast<UScaleBox>(LobbyBackground)){if(UImage* Picture=Cast<UImage>(Fill->GetContent())){Picture->SetColorAndOpacity(LDInk::LobbyPictureTint);}}
    }
    LobbyPage=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("LobbyPage"));
    {UCanvasPanelSlot* PageSlot=Canvas.AddChildToCanvas(LobbyPage);PageSlot->SetAnchors(FAnchors(0,0,1,1));PageSlot->SetOffsets(FMargin(0));}
    LobbyPage->SetVisibility(ESlateVisibility::Collapsed);
    auto* Stage=WidgetTree->ConstructWidget<UOverlay>();
    LobbyPage->SetContent(Stage);
    const auto Fill=[Stage](UWidget* Child,const FMargin& Pad=FMargin(0),EVerticalAlignment V=VAlign_Fill)
    {UOverlaySlot* Placed=Stage->AddChildToOverlay(Child);Placed->SetHorizontalAlignment(HAlign_Fill);Placed->SetVerticalAlignment(V);Placed->SetPadding(Pad);return Placed;};
    // The floor and sky keep the portraits separate from the room's controls.
    Fill(PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
    {
        Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,BoxOf(Paint),0.f,LDUIPaint::FFill::Linear(180.f,
            {{0,LDAstra::Deep.CopyWithNewOpacity(.86f)},{.4f,LDAstra::Ink.CopyWithNewOpacity(0.f)},{1,LDAstra::Ink}}));
    }));
    // 淫人王 chosen: the arena's neon sign lights over the harbour sky (LDBrawlHud::PaintLobbySign).
    Fill(PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint){LDBrawlHud::PaintLobbySign(Paint,BrawlSignOnAt<0.?-1.:FPlatformTime::Seconds()-BrawlSignOnAt,FPlatformTime::Seconds());}));
    auto* Banner=LDWidgets::Text(WidgetTree,TEXT("FOGPORT"),232,NAME_None,LDUIFonts::ERole::Figure);
    Banner->SetColorAndOpacity(LDAstra::Linen.CopyWithNewOpacity(.19f));Banner->SetAutoWrapText(false);
    Fill(Banner,FMargin(0,142,0,0),VAlign_Top)->SetHorizontalAlignment(HAlign_Center);
    // The line-up (RebuildRoster places every figure, its plate and the floor that fades their feet).
    LobbyStage=WidgetTree->ConstructWidget<UCanvasPanel>();
    Fill(LobbyStage);
    // Until this room's roster is here: the line-up's shapes with light crossing them.
    {
        auto* Sync=UIRootLayered(WidgetTree,Label(TEXT("正在同步房间名单…"),LDHUDStyle::TypeLead,LDBroadcast::Grey),false,[](const LDUIPaint::FContext& Paint,const UWidget*)
        {
            const FBox2D Box=BoxOf(Paint);
            const double Feet=Box.Max.Y-275.,Now=FPlatformTime::Seconds();
            for(int32 Away=-2;Away<=2;++Away)
            {
                const double Middle=Box.GetCenter().X+Away*.14*Box.GetSize().X,Tall=560.-40.*FMath::Abs(Away);
                LDFx::Waiting(Paint,Paint.Layer,FBox2D(FVector2D(Middle-95.,Feet-Tall),FVector2D(Middle+95.,Feet)),Now+Away*.12);
                LDFx::Waiting(Paint,Paint.Layer,FBox2D(FVector2D(Middle-95.,Feet+14.),FVector2D(Middle+95.,Feet+78.)),Now+Away*.12);
            }
        });
        if(UOverlaySlot* WordsSlot=Cast<UOverlaySlot>(Sync->GetChildAt(1)->Slot)){WordsSlot->SetHorizontalAlignment(HAlign_Center);WordsSlot->SetVerticalAlignment(VAlign_Center);}
        Sync->SetVisibility(ESlateVisibility::Collapsed);
        Fill(Sync);
        LobbySync=Sync;
    }
    {
        // The top bar: LIVE, the title and the room line; on the right the room address (Host) and the links.
        auto* Top=WidgetTree->ConstructWidget<UHorizontalBox>();
        Top->AddChildToHorizontalBox(DesignText(TEXT("雾港\nFOGPORT"),18.f,LDAstra::Muted,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* TitleSlot=Top->AddChildToHorizontalBox(DesignText(TEXT("后街房间"),46.f,LDAstra::Linen,LDUIFonts::ERole::Title));
        TitleSlot->SetVerticalAlignment(VAlign_Center);TitleSlot->SetPadding(FMargin(24,0,0,0));
        LobbyRoomLine=DesignText(FString(),22.f,LDBroadcast::Grey,LDUIFonts::ERole::Body);
        // The room line takes what the links leave and ends in "…" rather than pushing them off the screen.
        LobbyRoomLine->SetTextOverflowPolicy(ETextOverflowPolicy::Ellipsis);LobbyRoomLine->SetClipping(EWidgetClipping::ClipToBounds);
        UHorizontalBoxSlot* RoomSlot=Top->AddChildToHorizontalBox(LobbyRoomLine);RoomSlot->SetVerticalAlignment(VAlign_Center);RoomSlot->SetPadding(FMargin(24,6,24,0));
        RoomSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        const auto Link=[this,Top](ULDCommandButton* Button,const FLinearColor& Ink,float Gap)
        {
            LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
            FButtonStyle Style=Button->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(4,8);Button->SetStyle(Style);
            if(auto* Caption=Cast<UTextBlock>(Button->GetContent())){Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,DesignPx(24.f)));Caption->SetColorAndOpacity(Ink);}
            UHorizontalBoxSlot* LinkSlot=Top->AddChildToHorizontalBox(Button);LinkSlot->SetVerticalAlignment(VAlign_Center);LinkSlot->SetPadding(FMargin(Gap,0,0,0));
        };
        // The room address with its show/hide eye and its copy action (Host only; RefreshLobby collapses it for a guest).
        RoomAddressRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        RoomAddressLabel=DesignText(FString(),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Figure);
        RoomAddressRow->AddChildToHorizontalBox(RoomAddressLabel)->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* AddressSlot=Top->AddChildToHorizontalBox(RoomAddressRow);AddressSlot->SetVerticalAlignment(VAlign_Center);
        ToggleShowAddressButton=MakeButton(FString(),TEXT("ToggleShowAddress"),[this]()
        {
            bShowFullRoomAddress=!bShowFullRoomAddress;
            if(!CachedRoomEndpoint.IsEmpty()){SetLine(RoomAddressLabel,LDRoomAddress::Shown(CachedRoomEndpoint,bShowFullRoomAddress));}
        },15);
        {
            LDWidgets::SetLook(ToggleShowAddressButton,LDUIPaint::EButton::Ghost);
            FButtonStyle Style=ToggleShowAddressButton->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(4,8);ToggleShowAddressButton->SetStyle(Style);
            LDWidgets::SetTip(ToggleShowAddressButton,TEXT("显示完整地址与口令"));
            if(UWidget* Unused=ToggleShowAddressButton->GetContent()){Unused->RemoveFromParent();}
            // A drawn eye: closed and slashed in grey while the address is masked, open with its iris in orange while shown.
            TWeakObjectPtr<ULDUIRoot> WeakRoot(this);
            TWeakObjectPtr<ULDCommandButton> WeakEye(ToggleShowAddressButton);
            auto* EyeCell=WidgetTree->ConstructWidget<USizeBox>();EyeCell->SetWidthOverride(40.f);EyeCell->SetHeightOverride(30.f);
            EyeCell->SetContent(PaintLayer(WidgetTree,[WeakRoot,WeakEye](const LDUIPaint::FContext& Paint)
            {
                const ULDUIRoot* Root=WeakRoot.Get();const ULDCommandButton* Eye=WeakEye.Get();
                if(!Root||!Eye){return;}
                const bool bOpen=Root->bShowFullRoomAddress;
                const bool bHot=Eye->IsHovered()&&Eye->GetIsEnabled();
                const FBox2D Box=BoxOf(Paint);
                const FVector2D Centre=Box.GetCenter();
                const double HalfWidth=FMath::Max(4.,FMath::Min(Box.GetSize().X*.5-3.,16.));
                const double HalfHeight=HalfWidth*.55;
                const FLinearColor EyeInk=bOpen?LDBroadcast::Orange:bHot?LDBroadcast::White:LDBroadcast::Grey;
                if(bOpen){Paint.Fill(Paint.Layer,Box,LDBroadcast::Orange.CopyWithNewOpacity(.16f),6.f);}
                if(bHot){Paint.Edge(Paint.Layer,LDUIPaint::EShape::Rounded,Box,6.f,LDBroadcast::White.CopyWithNewOpacity(.55f),1.f);}
                TArray<FVector2D> Upper,Lower;
                for(int32 Step=0;Step<=16;++Step)
                {
                    const double Across=-1.+2.*Step/16.;
                    const double Lift=HalfHeight*(1.-Across*Across);
                    Upper.Add(Centre+FVector2D(Across*HalfWidth,-Lift));
                    Lower.Add(Centre+FVector2D(Across*HalfWidth,Lift));
                }
                Paint.Stroke(Paint.Layer+1,Lower,EyeInk,2.f);
                if(bOpen)
                {
                    Paint.Stroke(Paint.Layer+1,Upper,EyeInk,2.f);
                    const double Iris=HalfHeight*.8;
                    Paint.Arc(Paint.Layer+1,Centre,float(Iris),1.f,EyeInk,2.f);
                    const double Pupil=HalfHeight*.38;
                    Paint.Fill(Paint.Layer+2,FBox2D(Centre-FVector2D(Pupil),Centre+FVector2D(Pupil)),LDBroadcast::White,float(Pupil));
                }
                else
                {
                    // Closed: the upper lid lies flat on the lower one, lashes hang below, and a slash crosses the eye.
                    Paint.Line(Paint.Layer+1,Centre-FVector2D(HalfWidth,0.),Centre+FVector2D(HalfWidth,0.),EyeInk,2.f);
                    for(const double Across:{-.55,0.,.55})
                    {
                        const FVector2D Root0=Centre+FVector2D(Across*HalfWidth,HalfHeight*(1.-Across*Across));
                        Paint.Line(Paint.Layer+1,Root0,Root0+FVector2D(Across*3.,4.),EyeInk,1.5f);
                    }
                    Paint.Line(Paint.Layer+2,Centre+FVector2D(-HalfWidth*.8,-HalfHeight*1.5),Centre+FVector2D(HalfWidth*.8,HalfHeight*1.5),EyeInk,2.5f);
                }
            }));
            ToggleShowAddressButton->SetContent(EyeCell);
            UHorizontalBoxSlot* EyeSlot=RoomAddressRow->AddChildToHorizontalBox(ToggleShowAddressButton);
            EyeSlot->SetVerticalAlignment(VAlign_Center);EyeSlot->SetPadding(FMargin(12,0,0,0));
        }
        CopyAddressButton=MakeButton(TEXT("复制"),TEXT("CopyRoomAddress"),[this](){CopyRoomAddress();},15);
        {
            LDWidgets::SetLook(CopyAddressButton,LDUIPaint::EButton::Ghost);
            FButtonStyle Style=CopyAddressButton->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(4,8);CopyAddressButton->SetStyle(Style);
            if(UTextBlock* CopyCaption=Cast<UTextBlock>(CopyAddressButton->GetContent()))
            {CopyCaption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,DesignPx(24.f)));CopyCaption->SetColorAndOpacity(LDBroadcast::Orange);}
            RoomAddressRow->AddChildToHorizontalBox(CopyAddressButton)->SetPadding(FMargin(16,0,0,0));
        }
        // #198 §10: the own last build blueprint and the read-only import view, outside any match.
        Link(MakeButton(LDTerms::BuildBlueprint,TEXT("LobbyBuildBlueprint"),[this]()
        {
            if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer())){if(Owner->BuildBlueprints){Owner->BuildBlueprints->ToggleViewer();}}
        }),LDBroadcast::Grey,28.f);
        Link(MakeButton(TEXT("规则"),TEXT("LobbyRules"),[this](){OpenMenu();ToggleRules();}),LDAstra::Linen,24.f);
        Link(MakeButton(TEXT("设置"),TEXT("LobbySettings"),[this](){ToggleMainPanel(ELDUIMainPanel::Settings);}),LDAstra::Linen,24.f);
        auto* LeaveButton=MakeButton(TEXT("离开房间"),TEXT("LeaveRoom"),[this](){OpenConfirm(ELDRootConfirm::LeaveRoom);});
        LobbyLeaveCaption=CastChecked<UTextBlock>(LeaveButton->GetContent());
        Link(LeaveButton,LDAstra::Muted,24.f);
        Fill(Top,FMargin(64.f,40.f,64.f,0.f),VAlign_Top);
    }
    {
        // The bottom bar: the rules (two lines), the Host's settings, the ready count and the one main action.
        auto* Bar=WidgetTree->ConstructWidget<UHorizontalBox>();
        // The rule lines (BuildLobbyRules): field lengths, the final, the win score and the day's draw, all from the content.
        LobbyRules=WidgetTree->ConstructWidget<UVerticalBox>();
        RoomCount=DesignText(FString(),28.f,LDAstra::Linen,LDUIFonts::ERole::Strong);
        UHorizontalBoxSlot* RulesSlot=Bar->AddChildToHorizontalBox(LobbyRules);RulesSlot->SetVerticalAlignment(VAlign_Center);
        BuildLobbyRules();
        Bar->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        // AI opponents: the Host's − count + stepper; a guest reads the count.
        {
            auto* AIControl=WidgetTree->ConstructWidget<UHorizontalBox>();
            AIControl->AddChildToHorizontalBox(DesignText(TEXT("AI"),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
            const auto Step=[this](const TCHAR* Glyph,const TCHAR* Name,int32 Delta)
            {
                ULDCommandButton* Button=MakeButton(Glyph,Name,[this,Delta]()
                {
                    auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
                    const auto* State=GetWorld()->GetGameState<ALDGameState>();
                    if(Owner&&State){Owner->SetDemoAICount(uint8(FMath::Clamp(int32(State->DemoLobby.AICount)+Delta,0,int32(LDMatchLifecycle::MaxOpponents))));}
                },18);
                if(auto* Figure=Cast<UTextBlock>(Button->GetContent())){Figure->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Figure,DesignPx(30.f)));Figure->SetColorAndOpacity(LDBroadcast::White);}
                FButtonStyle Style=Button->GetStyle();Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
                LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
                TWeakObjectPtr<ULDCommandButton> Weak(Button);
                auto* Cell=WidgetTree->ConstructWidget<USizeBox>();Cell->SetWidthOverride(50.f);Cell->SetHeightOverride(50.f);
                auto* Face=WidgetTree->ConstructWidget<UOverlay>();
                UOverlaySlot* FaceLayer=Face->AddChildToOverlay(PaintLayer(WidgetTree,[Weak](const LDUIPaint::FContext& Paint)
                {
                    const ULDCommandButton* Live=Weak.Get();
                    const FBox2D Box=BoxOf(Paint);
                    LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Raised);
                    if(Live&&Live->IsHovered()&&Live->GetIsEnabled()){LDBroadcastPaint::Frame(Paint,Paint.Layer+1,Box,LDBroadcast::White);}
                }));
                FaceLayer->SetHorizontalAlignment(HAlign_Fill);FaceLayer->SetVerticalAlignment(VAlign_Fill);
                UOverlaySlot* ButtonLayer=Face->AddChildToOverlay(Button);ButtonLayer->SetHorizontalAlignment(HAlign_Fill);ButtonLayer->SetVerticalAlignment(VAlign_Fill);
                Cell->SetContent(Face);
                return TPair<ULDCommandButton*,UWidget*>(Button,Cell);
            };
            const TPair<ULDCommandButton*,UWidget*> Fewer=Step(TEXT("−"),TEXT("AIFewer"),-1);
            const TPair<ULDCommandButton*,UWidget*> More=Step(TEXT("+"),TEXT("AIMore"),1);
            AIFewerButton=Fewer.Key;AIMoreButton=More.Key;
            AIControl->AddChildToHorizontalBox(Fewer.Value)->SetPadding(FMargin(14,0,0,0));
            AIFigure=DesignText(FString(),36.f,LDBroadcast::White,LDUIFonts::ERole::Figure);AIFigure->SetJustification(ETextJustify::Center);
            auto* FigureBox=WidgetTree->ConstructWidget<USizeBox>();FigureBox->SetMinDesiredWidth(60.f);
            UOverlay* FigureFace=LDHudFx::RollingFace(WidgetTree,AIFigure);FigureBox->SetContent(FigureFace);
            if(auto* FigureSlot=Cast<USizeBoxSlot>(FigureFace->Slot)){FigureSlot->SetHorizontalAlignment(HAlign_Center);FigureSlot->SetVerticalAlignment(VAlign_Center);}
            AIControl->AddChildToHorizontalBox(FigureBox)->SetVerticalAlignment(VAlign_Center);
            AIControl->AddChildToHorizontalBox(More.Value);
            UHorizontalBoxSlot* AISlot=Bar->AddChildToHorizontalBox(AIControl);AISlot->SetVerticalAlignment(VAlign_Center);AISlot->SetPadding(FMargin(36,0,0,0));
            AIRow=AIControl;
        }
        // 特效测试 (APP_SPEC 8): the Host's switch; on, the room enters the test field instead of a match.
        PracticeSwitch=MakeButton(FString(),TEXT("PracticeMode"),[this]()
        {
            auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
            const auto* State=GetWorld()->GetGameState<ALDGameState>();
            if(Owner&&State){Owner->SetPracticeMode(!State->DemoLobby.PracticeSelected);}
        },16);
        LDWidgets::SetLook(PracticeSwitch,LDUIPaint::EButton::Ghost);
        {
            FButtonStyle Style=PracticeSwitch->GetStyle();
            Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
            Style.NormalPadding=Style.PressedPadding=FMargin(0);PracticeSwitch->SetStyle(Style);
            if(UWidget* Unused=PracticeSwitch->GetContent()){Unused->RemoveFromParent();}
            auto* Switch=WidgetTree->ConstructWidget<UHorizontalBox>();
            Switch->AddChildToHorizontalBox(DesignText(TEXT("特效测试"),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
            PracticeState=DesignText(FString(),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong);
            Switch->AddChildToHorizontalBox(PracticeState)->SetPadding(FMargin(10,0,0,0));
            TWeakObjectPtr<ULDCommandButton> Weak(PracticeSwitch);
            auto* Track=WidgetTree->ConstructWidget<USizeBox>();Track->SetWidthOverride(64.f);Track->SetHeightOverride(34.f);
            TSharedRef<LDTween::FTrack> Turn=MakeShared<LDTween::FTrack>();
            Track->SetContent(PaintLayer(WidgetTree,[Weak,Turn](const LDUIPaint::FContext& Paint)
            {
                const ULDCommandButton* Button=Weak.Get();
                const bool bOn=Button&&Button->Tint.A>0.f;
                const bool bHot=Button&&Button->IsHovered()&&Button->GetIsEnabled();
                const FBox2D Box=BoxOf(Paint);
                // The knob slides over and the orange fills in behind it.
                const double Now=FPlatformTime::Seconds();
                Turn->Retarget(bOn?1.f:0.f,Now,.14,LDTween::ECurve::EaseOut);
                const float K=Turn->Value(Now,.14,LDTween::ECurve::EaseOut);
                LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Raised);
                const float Knob=float(Box.GetSize().Y)-10.f;
                const FVector2D At(FMath::Lerp(Box.Min.X+5.,Box.Max.X-5.-Knob,double(K)),Box.Min.Y+5.);
                if(K>0.f){LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(Box.Min,FVector2D(FMath::Lerp(Box.Min.X,Box.Max.X,double(K)),Box.Max.Y)),LDBroadcast::Orange);}
                LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(At,At+FVector2D(Knob,Knob)),FMath::Lerp(LDBroadcast::Grey,LDBroadcast::Ink,K));
                if(bHot){LDBroadcastPaint::Frame(Paint,Paint.Layer+2,Box,LDBroadcast::White);}
            }));
            UHorizontalBoxSlot* TrackSlot=Switch->AddChildToHorizontalBox(Track);TrackSlot->SetVerticalAlignment(VAlign_Center);TrackSlot->SetPadding(FMargin(14,0,0,0));
            PracticeSwitch->SetContent(Switch);
        }
        UHorizontalBoxSlot* PracticeSlot=Bar->AddChildToHorizontalBox(PracticeSwitch);PracticeSlot->SetVerticalAlignment(VAlign_Center);PracticeSlot->SetPadding(FMargin(36,0,0,0));
        PracticeRow=PracticeSwitch;
        // 淫人王 (plan v2): the Host's ruleset switch; on, the room's start enters the brawl arena instead of a match.
        BrawlSwitch=MakeButton(FString(),TEXT("BrawlMode"),[this]()
        {
            auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
            const auto* State=GetWorld()->GetGameState<ALDGameState>();
            if(Owner&&State){Owner->SetBrawlMode(State->DemoLobby.Ruleset!=ELDRuleset::Brawl);}
        },16);
        LDWidgets::SetLook(BrawlSwitch,LDUIPaint::EButton::Ghost);
        {
            FButtonStyle Style=BrawlSwitch->GetStyle();
            Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
            Style.NormalPadding=Style.PressedPadding=FMargin(0);BrawlSwitch->SetStyle(Style);
            if(UWidget* Unused=BrawlSwitch->GetContent()){Unused->RemoveFromParent();}
            auto* Switch=WidgetTree->ConstructWidget<UHorizontalBox>();
            Switch->AddChildToHorizontalBox(DesignText(TEXT("淫人王"),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong))->SetVerticalAlignment(VAlign_Center);
            BrawlState=DesignText(FString(),24.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong);
            Switch->AddChildToHorizontalBox(BrawlState)->SetPadding(FMargin(10,0,0,0));
            TWeakObjectPtr<ULDCommandButton> Weak(BrawlSwitch);
            auto* Track=WidgetTree->ConstructWidget<USizeBox>();Track->SetWidthOverride(64.f);Track->SetHeightOverride(34.f);
            TSharedRef<LDTween::FTrack> Turn=MakeShared<LDTween::FTrack>();
            Track->SetContent(PaintLayer(WidgetTree,[Weak,Turn](const LDUIPaint::FContext& Paint)
            {
                const ULDCommandButton* Button=Weak.Get();
                const bool bOn=Button&&Button->Tint.A>0.f;
                const bool bHot=Button&&Button->IsHovered()&&Button->GetIsEnabled();
                const FBox2D Box=BoxOf(Paint);
                // The knob slides over and the orange fills in behind it.
                const double Now=FPlatformTime::Seconds();
                Turn->Retarget(bOn?1.f:0.f,Now,.14,LDTween::ECurve::EaseOut);
                const float K=Turn->Value(Now,.14,LDTween::ECurve::EaseOut);
                LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Raised);
                const float Knob=float(Box.GetSize().Y)-10.f;
                const FVector2D At(FMath::Lerp(Box.Min.X+5.,Box.Max.X-5.-Knob,double(K)),Box.Min.Y+5.);
                if(K>0.f){LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(Box.Min,FVector2D(FMath::Lerp(Box.Min.X,Box.Max.X,double(K)),Box.Max.Y)),LDBroadcast::Orange);}
                LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(At,At+FVector2D(Knob,Knob)),FMath::Lerp(LDBroadcast::Grey,LDBroadcast::Ink,K));
                if(bHot){LDBroadcastPaint::Frame(Paint,Paint.Layer+2,Box,LDBroadcast::White);}
            }));
            UHorizontalBoxSlot* TrackSlot=Switch->AddChildToHorizontalBox(Track);TrackSlot->SetVerticalAlignment(VAlign_Center);TrackSlot->SetPadding(FMargin(14,0,0,0));
            BrawlSwitch->SetContent(Switch);
        }
        UHorizontalBoxSlot* BrawlSlot=Bar->AddChildToHorizontalBox(BrawlSwitch);BrawlSlot->SetVerticalAlignment(VAlign_Center);BrawlSlot->SetPadding(FMargin(36,0,0,0));
        BrawlRow=BrawlSwitch;
        // The ready count and what still blocks the start.
        {
            auto* Meter=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Count=WidgetTree->ConstructWidget<UHorizontalBox>();
            LobbyMeterFigure=DesignText(FString(),32.f,LDBroadcast::White,LDUIFonts::ERole::Figure);
            Count->AddChildToHorizontalBox(LobbyMeterFigure)->SetVerticalAlignment(VAlign_Bottom);
            LobbyMeterLabel=DesignText(FString(),22.f,LDBroadcast::White,LDUIFonts::ERole::Strong);
            UHorizontalBoxSlot* LabelSlot=Count->AddChildToHorizontalBox(LobbyMeterLabel);LabelSlot->SetVerticalAlignment(VAlign_Bottom);LabelSlot->SetPadding(FMargin(10,0,0,3));
            Meter->AddChildToVerticalBox(Count)->SetHorizontalAlignment(HAlign_Right);
            LobbyBlocker=DesignText(FString(),22.f,LDBroadcast::Orange,LDUIFonts::ERole::Strong);
            Meter->AddChildToVerticalBox(LobbyBlocker)->SetHorizontalAlignment(HAlign_Right);
            // One more ready passes a light over the count; everyone ready sweeps it whole, with a bright line under it.
            UHorizontalBoxSlot* MeterSlot=Bar->AddChildToHorizontalBox(RootPainted(WidgetTree,Meter,FMargin(0),[this](const LDUIPaint::FContext& Paint)
            {
                const FBox2D Box=BoxOf(Paint);const double Now=FPlatformTime::Seconds();
                if(MeterTickAt>=0.){LDFx::Sheen(Paint,Paint.Layer,Box,Now-MeterTickAt,LDBroadcast::White.CopyWithNewOpacity(.35f),.32);}
                const double Age=Now-AllReadyAt;
                if(AllReadyAt<0.||Age>=1.1){return;}
                LDFx::Sheen(Paint,Paint.Layer,Box,Age,LDBroadcast::Orange.CopyWithNewOpacity(.85f),.5);
                const double Across=LDTween::Progress(Age,.3,LDTween::ECurve::EaseOut);
                const float Stay=1.f-LDTween::Progress(Age-.6,.5,LDTween::ECurve::EaseIn);
                LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(FVector2D(Box.Min.X,Box.Max.Y+4.),FVector2D(FMath::Lerp(Box.Min.X,Box.Max.X,Across),Box.Max.Y+8.)),
                    LDBroadcast::Orange.CopyWithNewOpacity(Stay));
            }));MeterSlot->SetVerticalAlignment(VAlign_Center);MeterSlot->SetPadding(FMargin(40,0,0,0));
        }
        // The face lies in a layer (button → layer → place, RefreshLobby): light crosses the ready button when it changes sides
        // and the start button once the room can start, then again every few seconds while it waits.
        const auto Big=[this](ULDCommandButton* Button)
        {
            FrontAction(Button,true,DesignPx(30.f),FMargin(28,15));
            UOverlay* Lit=UIRootLayered(WidgetTree,Button,true,[this,bStart=Button==StartMatchButton.Get()](const LDUIPaint::FContext& Paint,const UWidget*)
            {
                const double Since=bStart?CanStartAt:ReadySwapAt;
                if(Since<0.){return;}
                const double Age=FPlatformTime::Seconds()-Since;
                LDFx::Sheen(Paint,Paint.Layer,BoxOf(Paint),bStart?FMath::Fmod(Age,StartSheenEverySec):Age,LDBroadcast::White.CopyWithNewOpacity(.75f),.5);
            });
            auto* Size=WidgetTree->ConstructWidget<USizeBox>();Size->SetWidthOverride(292.f);Size->SetHeightOverride(76.f);Size->SetContent(Lit);
            return Size;
        };
        ReadyButton=MakeButton(TEXT("准备"),TEXT("Ready"),[this](){Ready();});
        LDWidgets::SetLook(ReadyButton,LDUIPaint::EButton::Primary);
        UHorizontalBoxSlot* ReadySlot=Bar->AddChildToHorizontalBox(Big(ReadyButton));ReadySlot->SetVerticalAlignment(VAlign_Center);ReadySlot->SetPadding(FMargin(32,0,0,0));
        StartMatchButton=MakeButton(TEXT("开始对局"),TEXT("StartMatch"),[this](){StartMatch();});
        UHorizontalBoxSlot* StartSlot=Bar->AddChildToHorizontalBox(Big(StartMatchButton));StartSlot->SetVerticalAlignment(VAlign_Center);StartSlot->SetPadding(FMargin(32,0,0,0));
        Fill(RootPainted(WidgetTree,Bar,FMargin(72,36),[](const LDUIPaint::FContext& Paint)
        {LDBroadcastPaint::Block(Paint,Paint.Layer,BoxOf(Paint),LDAstra::Ink);}),FMargin(0),VAlign_Bottom);
        // The last intent's answer (or the copied address) under the room's links, clear of the line-up's plates.
        LobbyFeedback=DesignText(FString(),20.f,LDBroadcast::White,LDUIFonts::ERole::Body);LobbyFeedback->SetJustification(ETextJustify::Right);
        UOverlaySlot* FeedbackSlot=Stage->AddChildToOverlay(LobbyFeedback);FeedbackSlot->SetHorizontalAlignment(HAlign_Right);FeedbackSlot->SetVerticalAlignment(VAlign_Top);
        FeedbackSlot->SetPadding(FMargin(64.f,108.f,64.f,0.f));
        // A fresh page starts from what the controller already said (e.g. in the match), so only new answers show here.
        if(const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer()))
        {SeenLobbyIntentSerial=Owner->FeedbackSerial();SeenLobbyIntent=Owner->IntentFeedback;}
    }
    BuildBumper(Canvas);

    // The in-match menu (popup kit, PO 2026-12-12): a vertical panel on the left, the match running on around it with the
    // world lightly shaded and the HUD's play corners above that shade. 继续 is the slab; 设置, 规则速查 and 离开房间 are
    // plain rows (APP_SPEC 7); the rule reference opens as a second panel to the menu's right.
    {
        auto* Dim=WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(),TEXT("MenuDim"));
        Dim->SetBrushColor(LDInk::Shade(.35f));
        UCanvasPanelSlot* DimSlot=Canvas.AddChildToCanvas(Dim);
        DimSlot->SetAnchors(FAnchors(0,0,1,1));DimSlot->SetOffsets(FMargin(0));DimSlot->SetZOrder(3);
        Dim->SetVisibility(ESlateVisibility::Collapsed);
        MenuDim=Dim;
        const float Scale=AppliedTextScale;
        // Both panels share one height (560 at 1080p, more under a larger text size; ApplyTextScale keeps it).
        MenuPage=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("MenuPage"));
        MenuPage->SetHeightOverride(560.f*FMath::Max(1.f,Scale));
        UCanvasPanelSlot* PageSlot=Canvas.AddChildToCanvas(MenuPage);
        PageSlot->SetAnchors(FAnchors(0,0));PageSlot->SetAlignment(FVector2D(0,0));PageSlot->SetAutoSize(true);
        PageSlot->SetPosition(FVector2D(120,200));PageSlot->SetZOrder(5);
        MenuPage->SetVisibility(ESlateVisibility::Collapsed);
        auto* Pair=WidgetTree->ConstructWidget<UHorizontalBox>();
        MenuPage->SetContent(Pair);
        LDPopup::FFrameArgs Args;Args.Title=TEXT("雾港 · 对局菜单");Args.Width=460.f;Args.Surface=LDPopup::FFrameArgs::ESurface::Match;
        const LDPopup::FFrame Menu=LDPopup::Frame(WidgetTree,Args,Scale);
        PauseColumn=Menu.Root;
        Pair->AddChildToHorizontalBox(Menu.Root)->SetVerticalAlignment(VAlign_Fill);
        // LIVE with whether the match runs on under the menu: a solo room pauses (APP_SPEC 8), any other room does not.
        auto* PauseRow=WidgetTree->ConstructWidget<UHorizontalBox>();
        MenuPause=LDPopup::Line(WidgetTree,TEXT("对局不会暂停"),25.f,LDAstra::Linen,Scale,LDUIFonts::ERole::Strong);
        UHorizontalBoxSlot* PauseSlot=PauseRow->AddChildToHorizontalBox(MenuPause);PauseSlot->SetVerticalAlignment(VAlign_Center);PauseSlot->SetPadding(FMargin(10,0,0,0));
        Menu.Body->AddChildToVerticalBox(PauseRow)->SetPadding(FMargin(0,0,0,22));
        ULDCommandButton* ResumeSlab=MakeButton(TEXT("继续对局"),TEXT("Resume"),[this](){Resume();});
        FrontAction(ResumeSlab,true,DesignPx(28),FMargin(24,14));
        auto* ResumeWidth=WidgetTree->ConstructWidget<USizeBox>();ResumeWidth->SetWidthOverride(330.f);ResumeWidth->SetContent(ResumeSlab);
        Menu.Body->AddChildToVerticalBox(ResumeWidth)->SetHorizontalAlignment(HAlign_Left);
        // The plain rows: grey words that turn white under the pointer or focus (a faint block behind); 规则速查 is orange
        // while the rules show (TickWorld).
        auto* Rows=WidgetTree->ConstructWidget<UVerticalBox>();
        Menu.Body->AddChildToVerticalBox(Rows)->SetPadding(FMargin(0,18,0,0));
        const auto Row=[this,Rows,Scale](const TCHAR* Caption,const TCHAR* Name,TFunction<void()> Action)
        {
            ULDCommandButton* Button=LDWidgets::Button(WidgetTree,Caption,MoveTemp(Action),false,Name);
            LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
            FButtonStyle Style=Button->GetStyle();
            Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
            Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
            UTextBlock* Words=CastChecked<UTextBlock>(Button->GetContent());
            Words->RemoveFromParent();
            Words->SetFont(LDPopup::BodyFont(30.f,Scale,true));Words->SetColorAndOpacity(FSlateColor(LDPopup::GhostInk));
            Words->SetAutoWrapText(false);Words->SetJustification(ETextJustify::Left);
            TWeakObjectPtr<ULDCommandButton> Weak(Button);
            Button->SetContent(RootPainted(WidgetTree,Words,FMargin(8,14,8,14),[Weak](const LDUIPaint::FContext& Paint)
            {
                const bool bDown=Weak.IsValid()&&Weak->IsPressed()&&Weak->GetIsEnabled();
                const bool bLit=Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus());
                if(bLit||bDown){LDBroadcastPaint::Block(Paint,Paint.Layer,BoxOf(Paint),LDBroadcast::White.CopyWithNewOpacity(bDown?.04f:.06f));}
            }));
            Rows->AddChildToVerticalBox(Button);
            MenuRows.Add(Button);
            MenuRowLabels.Add(Words);
        };
        Row(TEXT("设置"),TEXT("MatchSettings"),[this](){ToggleMainPanel(ELDUIMainPanel::Settings);});
        Row(TEXT("规则速查"),TEXT("MatchRules"),[this](){ToggleRules();});
        Row(TEXT("离开房间"),TEXT("LeaveMatch"),[this](){OpenConfirm(ELDRootConfirm::LeaveRoom);});
        Menu.FootLeft->AddChildToHorizontalBox(LDPopup::Key(WidgetTree,BackKey(),Scale))->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* HintSlot=Menu.FootLeft->AddChildToHorizontalBox(LDPopup::Line(WidgetTree,TEXT("继续"),16.f,LDPopup::Sub,Scale));
        HintSlot->SetVerticalAlignment(VAlign_Center);HintSlot->SetPadding(FMargin(12,0,0,0));
        // The rule reference: a vertical tab rail (today's tabs) and the open page's lines, one rule a line, its numbers lit.
        RulesPanel=WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(),TEXT("RulesPanel"));
        RulesPanel->SetVisibility(ESlateVisibility::Collapsed);
        UHorizontalBoxSlot* RulesSlot=Pair->AddChildToHorizontalBox(RulesPanel);RulesSlot->SetVerticalAlignment(VAlign_Fill);RulesSlot->SetPadding(FMargin(20,0,0,0));
        LDPopup::FFrameArgs RulesArgs;RulesArgs.Title=TEXT("规则速查");RulesArgs.Width=1180.f;RulesArgs.bFoot=false;RulesArgs.BodyPad=FMargin(0,0,0,20);
        RulesArgs.OnClose=[this](){if(bInLobby){CloseMenu();}else{ToggleRules();}};RulesArgs.CloseName=TEXT("RulesBack");
        RulesArgs.Surface=LDPopup::FFrameArgs::ESurface::Match;
        const LDPopup::FFrame Rules=LDPopup::Frame(WidgetTree,RulesArgs,Scale);
        RulesPanel->SetContent(Rules.Root);
        auto* Split=WidgetTree->ConstructWidget<UHorizontalBox>();
        Rules.Body->AddChildToVerticalBox(Split)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* Rail=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* RailWidth=WidgetTree->ConstructWidget<USizeBox>();RailWidth->SetWidthOverride(200.f);
        RailWidth->SetContent(UIRootLayered(WidgetTree,Rail,false,[this](const LDUIPaint::FContext& Paint,const UWidget* Tabs)
        {
            UIRootGlide(Paint,Tabs,RulesTabButtons,RulesGlide,RulesTab);
            const FBox2D Box=BoxOf(Paint);
            LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FVector2D(Box.Max.X-1.,Box.Min.Y),Box.Max),LDPopup::Divider);
        }));
        Split->AddChildToHorizontalBox(RailWidth)->SetVerticalAlignment(VAlign_Fill);
        for(int32 Tab=0;Tab<int32(LDHUD::ERulesTab::Count);++Tab)
        {
            ULDCommandButton* TabButton=LDPopup::RailTab(WidgetTree,LDHUD::RulesTabName(LDHUD::ERulesTab(Tab)),[this,Tab](){ShowRulesTab(Tab);},
                FName(*FString::Printf(TEXT("RulesTab%d"),Tab)),[](){return false;},Scale,21.f,FMargin(26.f,13.f));
            Rail->AddChildToVerticalBox(TabButton)->SetHorizontalAlignment(HAlign_Fill);
            RulesTabButtons.Add(TabButton);
        }
        auto* Lines=WidgetTree->ConstructWidget<UScrollBox>();
        RulesRows=WidgetTree->ConstructWidget<UVerticalBox>();
        Lines->AddChild(RulesRows);
        UHorizontalBoxSlot* LinesSlot=Split->AddChildToHorizontalBox(Lines);LinesSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));LinesSlot->SetPadding(FMargin(40,0,40,0));
    }
}

void ULDUIRoot::BuildConfirm(UCanvasPanel& Canvas,bool bFrontend)
{
    // The root's confirmations (popup kit): centred over a shade, the question is the title; 取消 (a ghost) on the left,
    // the answer (a slab) on the right. Esc cancels; the default focus is 取消 when the answer ends something (Enter then
    // cancels until the player moves to the slab) and the slab otherwise.
    const float Scale=AppliedTextScale;
    auto* Stack=WidgetTree->ConstructWidget<UOverlay>();
    const auto Place=[this,Stack](UWidget* Dialog,ELDRootConfirm Kind,UWidget* Focus)
    {
        UOverlaySlot* DialogSlot=Stack->AddChildToOverlay(Dialog);DialogSlot->SetHorizontalAlignment(HAlign_Center);DialogSlot->SetVerticalAlignment(VAlign_Center);
        Dialog->SetVisibility(ESlateVisibility::Collapsed);
        ConfirmRows[int32(Kind)]=Dialog;
        ConfirmCancels[int32(Kind)]=Focus;
    };
    if(bFrontend)
    {
        LDPopup::FFrameArgs Args;Args.Title=TEXT("退出游戏？");Args.Surface=LDPopup::FFrameArgs::ESurface::Paper;
        const LDPopup::FFrame Dialog=LDPopup::Frame(WidgetTree,Args,Scale);
        ULDCommandButton* Cancel=MakeButton(TEXT("取消"),TEXT("CancelExit"),[this](){CloseConfirm();});
        FrontAction(Cancel,false,DesignPx(22),FMargin(24,14));
        Dialog.FootLeft->AddChildToHorizontalBox(Cancel)->SetVerticalAlignment(VAlign_Center);
        Dialog.FootRight->AddChildToHorizontalBox(LDPopup::Slab(WidgetTree,TEXT("退出"),[this](){Exit();},TEXT("ConfirmExit"),Scale))->SetVerticalAlignment(VAlign_Center);
        Place(Dialog.Root,ELDRootConfirm::Exit,Cancel);
        // Why the room ended or the connection dropped: its context as the title, the reason under it, one 知道了.
        LDPopup::FFrameArgs NoticeArgs;NoticeArgs.Surface=LDPopup::FFrameArgs::ESurface::Guide;
        const LDPopup::FFrame Notice=LDPopup::Frame(WidgetTree,NoticeArgs,Scale);
        Notice.Root->SetMinDesiredHeight(300.f);
        NoticeTitle=Notice.Title;NoticeTitle->SetAutoWrapText(true);
        NoticeBody=LDPopup::Line(WidgetTree,FString(),22.f,LDPopup::Soft,Scale,LDUIFonts::ERole::Body,true);
        Notice.Body->AddChildToVerticalBox(NoticeBody);
        RetryConnection=MakeButton(TEXT("重新连接"),TEXT("NoticeReconnect"),[this]()
        {
            CloseConfirm();
            if(auto* State=GetGameInstance<ULDGameInstance>();State&&State->CanReconnect())
            {
                if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());Owner&&!State->ReconnectRoom(*Owner))
                {if(auto* Draft=StartDraft()){Draft->Notice=State->ConnectionMessage;Draft->NoticeFor=ELDFrontendAttempt::None;}}
            }
        });
        FrontAction(RetryConnection,true,DesignPx(22),FMargin(24,14));
        Notice.FootLeft->AddChildToHorizontalBox(RetryConnection);
        ULDCommandButton* Seen=LDPopup::Slab(WidgetTree,TEXT("知道了"),[this](){CloseConfirm();},TEXT("NoticeSeen"),Scale);
        Notice.FootRight->AddChildToHorizontalBox(Seen)->SetVerticalAlignment(VAlign_Center);
        Place(Notice.Root,ELDRootConfirm::Notice,Seen);
    }
    else
    {
        // 离开房间？: the Host's version ends the room (red top line, red 结束房间); a guest's is the orange 离开.
        LDPopup::FFrameArgs Args;Args.Title=TEXT("离开房间？");Args.Width=800.f;Args.Surface=LDPopup::FFrameArgs::ESurface::Paper;
        const LDPopup::FFrame Dialog=LDPopup::Frame(WidgetTree,Args,Scale);
        Dialog.Root->SetMinDesiredHeight(340.f);
        LeaveTitle=Dialog.Title;
        ConfirmLeaveBody=LDPopup::Line(WidgetTree,FString(),22.f,LDAstra::Ink,Scale,LDUIFonts::ERole::Body,true);
        Dialog.Body->AddChildToVerticalBox(ConfirmLeaveBody);
        ULDCommandButton* Cancel=MakeButton(TEXT("取消"),TEXT("CancelLeave"),[this](){CloseConfirm();});
        FrontAction(Cancel,false,DesignPx(22),FMargin(24,14));
        Dialog.FootLeft->AddChildToHorizontalBox(Cancel)->SetVerticalAlignment(VAlign_Center);
        ConfirmLeaveSlab=LDPopup::Slab(WidgetTree,TEXT("离开"),[this](){LeaveRoom();},TEXT("ConfirmLeave"),Scale);
        FollowDanger(ConfirmLeaveSlab,[this](){return bLeaveDanger;});
        Dialog.FootRight->AddChildToHorizontalBox(ConfirmLeaveSlab)->SetVerticalAlignment(VAlign_Center);
        auto* Marked=WidgetTree->ConstructWidget<UOverlay>();
        Marked->AddChildToOverlay(Dialog.Root);
        ULDPaintLayer* RedLine=PaintLayer(WidgetTree,[this](const LDUIPaint::FContext& Paint)
        {
            if(!bLeaveDanger){return;}
            const FBox2D Box=BoxOf(Paint);
            LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(Box.Min,FVector2D(Box.Max.X,Box.Min.Y+LDPopup::TopLine)),LDPopup::Danger);
        });
        RedLine->SetVisibility(ESlateVisibility::HitTestInvisible);
        UOverlaySlot* LineSlot=Marked->AddChildToOverlay(RedLine);LineSlot->SetHorizontalAlignment(HAlign_Fill);LineSlot->SetVerticalAlignment(VAlign_Fill);
        Place(Marked,ELDRootConfirm::LeaveRoom,Cancel);
    }
    // Full-viewport modal: it disables the page beneath it and PointerOverUI reports every world click as UI.
    ConfirmLayer=LDPopup::ShadeLayer(WidgetTree);
    ConfirmLayer->SetContent(Stack);
    UCanvasPanelSlot* LayerSlot=Canvas.AddChildToCanvas(ConfirmLayer);
    LayerSlot->SetAnchors(FAnchors(0,0,1,1));
    LayerSlot->SetOffsets(FMargin(0));
    LayerSlot->SetZOrder(10);
    ConfirmLayer->SetVisibility(ESlateVisibility::Collapsed);
}

int32 ULDUIRoot::Scaled(int32 Size) const{return FMath::Max(1,FMath::RoundToInt(Size*AppliedTextScale));}

int32 ULDUIRoot::DesignPx(float Size) const{return FMath::Max(1,FMath::RoundToInt(LDBroadcastPaint::PointsOf(Size)*AppliedTextScale));}

UTextBlock* ULDUIRoot::DesignText(const FString& Value,float Size,const FLinearColor& Ink,LDUIFonts::ERole Role)
{
    UTextBlock* Line=LDWidgets::Text(WidgetTree,Value,DesignPx(Size),NAME_None,Role);
    Line->SetColorAndOpacity(Ink);Line->SetAutoWrapText(false);
    return Line;
}

LDTerms::FHowToKeys ULDUIRoot::HowToKeys() const
{
    // The keys as this computer has bound them; before the settings load, the registered defaults.
    const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    const ULDControlSettings* Bound=Owner?Owner->Controls.Get():nullptr;
    const auto KeyOf=[Bound](const TCHAR* Action)
    {
        if(Bound){return Bound->Label(Action);}
        const FLDControlBinding* Default=ULDControlSettings::Definitions().FindByPredicate([Action](const FLDControlBinding& Binding){return Binding.Action==Action;});
        return Default?Default->Key.GetDisplayName().ToString():FString(Action);
    };
    LDTerms::FHowToKeys Keys;
    Keys.Move=KeyOf(TEXT("Navigate"));Keys.Q=KeyOf(TEXT("Skill1"));Keys.W=KeyOf(TEXT("Skill2"));Keys.E=KeyOf(TEXT("SkillE"));
    Keys.Build=KeyOf(TEXT("Workshop"));Keys.Stats=KeyOf(TEXT("Details"));
    return Keys;
}

FString ULDUIRoot::BackKey() const
{
    const auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    const FString Bound=Owner&&Owner->Controls?Owner->Controls->Label(TEXT("Back")):FString();
    return Bound.IsEmpty()?FString(TEXT("Esc")):Bound;
}

void ULDUIRoot::SelectStartTab(bool bJoin)
{
    auto* Draft=StartDraft();
    if(!Draft||Draft->Attempt!=ELDFrontendAttempt::None){return;}
    const bool bTurned=Draft->bJoinTab!=bJoin;
    Draft->bJoinTab=bJoin;
    UpdateStartControls();
    if(bTurned)
    {
        StartFaultAt=-1.;
        if(LDMotion::IsShown(StartPage)){LDWidgets::PlayCue(this,ELDAudioCue::UITab);}
        LDMotion::Enter(bJoin?JoinFields.Get():HostFields.Get(),UIRootHow(bJoin?LDMotion::EFrom::Right:LDMotion::EFrom::Left,28.f));
    }
    if(NameBox->GetText().IsEmpty()){NameBox->SetKeyboardFocus();}
    else if(bJoin){AddressBox->SetKeyboardFocus();}
    else{HostButton->SetKeyboardFocus();}
}

UTextBlock* ULDUIRoot::Label(const FString& Value,int32 Size,const FLinearColor& Color)
{
    UTextBlock* Text=LDWidgets::Text(WidgetTree,Value,Scaled(Size));
    Text->SetColorAndOpacity(FSlateColor(Color));
    return Text;
}

ULDCommandButton* ULDUIRoot::MakeButton(const FString& Text,FName Name,TFunction<void()> Action,int32 Size)
{
    ULDCommandButton* Button=LDWidgets::Button(WidgetTree,Text,MoveTemp(Action),false,Name);
    auto* Caption=CastChecked<UTextBlock>(Button->GetContent());
    Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Body,Scaled(Size)));
    Caption->SetJustification(ETextJustify::Center);
    CastChecked<UButtonSlot>(Caption->Slot)->SetHorizontalAlignment(HAlign_Fill);
    // 12 px vertical padding keeps every root button at least 44 px tall (VISION_AND_UI readability).
    FButtonStyle Style=Button->GetStyle();
    Style.NormalPadding=Style.PressedPadding=FMargin(16,12);
    Button->SetStyle(Style);
    return Button;
}

UWidget* ULDUIRoot::MakeTextBox(const FString& Hint,FName Name,TObjectPtr<UEditableTextBox>& Box)
{
    Box=WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(),Name);
    Box->SetHintText(FText::FromString(Hint));
    FEditableTextBoxStyle Style=Box->GetWidgetStyle();
    Style.TextStyle.SetFont(LDPopup::BodyFont(22.f,AppliedTextScale));
    Style.Padding=FMargin(16,10);
    // The kit's field: near-black under a grey edge; hover lightens the edge, the focused field takes the orange one.
    Style.BackgroundImageNormal=FSlateRoundedBoxBrush(LDPopup::Field,0.f,LDPopup::FieldEdge,1.5f);
    Style.BackgroundImageHovered=FSlateRoundedBoxBrush(LDPopup::Field,0.f,LDPopup::Sub,1.5f);
    Style.BackgroundImageFocused=FSlateRoundedBoxBrush(LDPopup::Field,0.f,LDPopup::SlabFill,2.f);
    Style.BackgroundImageReadOnly=FSlateRoundedBoxBrush(LDPopup::Field,0.f,LDPopup::Divider,1.5f);
    Style.BackgroundColor=FSlateColor(FLinearColor::White);
    Style.ForegroundColor=FSlateColor(LDPopup::TextInk);
    Style.FocusedForegroundColor=FSlateColor(LDPopup::TextInk);
    Style.ReadOnlyForegroundColor=FSlateColor(LDPopup::Sub);
    Box->SetWidgetStyle(Style);
    Box->SetForegroundColor(LDPopup::TextInk);
    // Enter ends editing but keeps keyboard focus inside the root, so Esc and Tab keep reaching it.
    Box->SetClearKeyboardFocusOnCommit(false);
    Box->OnTextCommitted.AddDynamic(this,&ULDUIRoot::TextCommitted);
    auto* Height=WidgetTree->ConstructWidget<USizeBox>();Height->SetMinDesiredHeight(52.f);Height->SetContent(Box);
    return Height;
}

UWidget* ULDUIRoot::AddBackground(UCanvasPanel& Canvas,const TCHAR* AssetPath)
{
    UTexture2D* Texture=LoadObject<UTexture2D>(nullptr,AssetPath);
    if(!Texture)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_UI_BACKGROUND_MISSING %s is not imported; run ImportDemoArt.ps1 -Mode ImportUI."),AssetPath);
        return nullptr;
    }
    auto* Picture=WidgetTree->ConstructWidget<UImage>();
    Picture->SetBrushFromTexture(Texture,true);
    // Scale to fill: the picture covers any aspect ratio, cropping the overflow around its centre instead of stretching.
    auto* Fill=WidgetTree->ConstructWidget<UScaleBox>();
    Fill->SetStretch(EStretch::ScaleToFill);
    Fill->SetContent(Picture);
    Fill->SetVisibility(ESlateVisibility::HitTestInvisible);
    UCanvasPanelSlot* FillSlot=Canvas.AddChildToCanvas(Fill);
    FillSlot->SetAnchors(FAnchors(0,0,1,1));
    FillSlot->SetOffsets(FMargin(0));
    // Under the overhead labels and feedback (-1) and every page.
    FillSlot->SetZOrder(-2);
    return Fill;
}

void ULDUIRoot::ApplyTextScale(float Scale)
{
    if(Scale<=0||FMath::IsNearlyEqual(Scale,AppliedTextScale)){return;}
    const float Ratio=Scale/AppliedTextScale;
    WidgetTree->ForEachWidget([Ratio](UWidget* Widget)
    {
        if(auto* Text=Cast<UTextBlock>(Widget))
        {
            if(Text->GetFName().ToString().StartsWith(TEXT("TitleLogo"))){return;}
            FSlateFontInfo Font=Text->GetFont();
            Font.Size=FMath::RoundToFloat(Font.Size*Ratio);
            Text->SetFont(Font);
        }
        // Text boxes keep the size they were built with (MakeTextBox scales it then): restyling a live SEditableTextBox here
        // crashed Slate the next time the start page showed it.
    });
    AppliedTextScale=Scale;
    // The in-match panels grow with the type; the rule lines' styles are per scale, so an open page rebuilds.
    if(MenuPage){MenuPage->SetHeightOverride(560.f*FMath::Max(1.f,Scale));}
    if(IsRulesOpen()){ShowRulesTab(RulesTab);}
}

ULDStartPageDraft* ULDUIRoot::StartDraft() const
{
    const UGameInstance* Instance=GetGameInstance();
    return Instance?Instance->GetSubsystem<ULDStartPageDraft>():nullptr;
}

void ULDUIRoot::SyncWorldRendering()
{
    // Same condition that shows each picture (BuildFrontend; TickWorld's bInLobby), read before this frame's widget tick,
    // and only while this root is on screen to draw it.
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    bool bCovered=false;
    if(PC&&ConfirmLayer&&IsInViewport()&&IsVisible())
    {
        if(PC->IsFrontend()){bCovered=FrontendBackground!=nullptr;}
        else if(LobbyBackground)
        {
            const FLDPublicMatchView* Match=CurrentMatch(GetWorld()->GetGameState<ALDGameState>());
            bCovered=Match&&Match->Phase==ELDMatchPhase::Lobby;
        }
    }
    if(bCovered==bWorldRenderingOff){return;}
    UGameViewportClient* Viewport=GetWorld()?GetWorld()->GetGameViewport():nullptr;
    if(!Viewport){return;}
    Viewport->bDisableWorldRendering=bCovered;
    bWorldRenderingOff=bCovered;
}

void ULDUIRoot::FreezeForWorldTeardown()
{
    if(BigMap){BigMap->FreezeForWorldTeardown();}
}

void ULDUIRoot::NativeDestruct()
{
    if(bWorldRenderingOff)
    {
        if(UGameViewportClient* Viewport=GetWorld()?GetWorld()->GetGameViewport():nullptr){Viewport->bDisableWorldRendering=false;}
        bWorldRenderingOff=false;
    }
    if(BigMap){BigMap->RemoveFromParent();BigMap=nullptr;}
    Super::NativeDestruct();
}

void ULDUIRoot::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!ConfirmLayer){return;}
    ApplyTextScale(PC->Controls?PC->Controls->TextScale:1.f);
    if(PC->IsFrontend()){TickFrontend(*PC);}else{TickWorld(*PC);}
}

void ULDUIRoot::TickFrontend(ALDPlayerController& PC)
{
    if(JoinHint){JoinHint->SetVisibility(AddressBox->GetText().IsEmpty()
        ?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);}
    const double Now=FPlatformTime::Seconds();
    if(bFrontIntro){PlayFrontIntro();}
    TickStartFault();
    TickCodexFlips(Now);
    // A room that can no longer be rejoined takes its card along.
    if(ReconnectCard&&LDMotion::IsShown(ReconnectCard)){PresentFrontend();}
    if(FrontendBackground&&!bFrontendHidden&&!bCodexOpen&&!bHowToOpen)
    {
        // The picture leans away from the pointer by a few pixels, inside the margin its least scale leaves at every edge.
        LDTween::SetScale(FrontendBackground,1.02f+.04f*LDTween::PingPong(Now-FrontendShownAt,40.));
        const FVector2D Area(GetCachedGeometry().GetLocalSize());
        if(Area.X>1.&&Area.Y>1.&&FSlateApplication::IsInitialized())
        {
            const FVector2D Pointer(GetCachedGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()));
            const FVector2D Off(FMath::Clamp(Pointer.X/Area.X*2.-1.,-1.,1.),FMath::Clamp(Pointer.Y/Area.Y*2.-1.,-1.,1.));
            const FVector2D Wanted(Off.X*-.0085*Area.X,Off.Y*-.0085*Area.Y);
            BackdropAt=FMath::Lerp(BackdropAt,Wanted,1.-FMath::Exp(-FMath::Min(FApp::GetDeltaTime(),.1)*5.));
            if(BackdropAt.Equals(Wanted,.05)){BackdropAt=Wanted;}
            LDTween::SetTranslation(FrontendBackground,BackdropAt);
        }
    }
    // Settings is the frontend's main panel: the page yields to it and comes back unchanged when it closes.
    const bool bSettings=PanelOpen(PC.ControlsUI.Get());
    if(bSettings&&!bFrontendHidden){DismissMenu();}
    else if(!bSettings&&bFrontendHidden){RestoreFrontendPage(PC);}
    ULDStartPageDraft* Draft=StartDraft();
    const auto* Instance=GetGameInstance<ULDGameInstance>();
    if(Draft&&Instance)
    {
        if(!Instance->ConnectionMessage.Equals(Draft->SeenConnection,ESearchCase::CaseSensitive))
        {
            Draft->SeenConnection=Instance->ConnectionMessage;
            if(!Draft->SeenConnection.IsEmpty())
            {
                // The session domain's text is shown as-is; only the context of the local attempt is added.
                const TCHAR* Prefix=Draft->Attempt==ELDFrontendAttempt::Join?TEXT("连接失败：")
                    :Draft->Attempt==ELDFrontendAttempt::Host?TEXT("无法创建房间："):TEXT("已返回主菜单：");
                Draft->Notice=Prefix+Draft->SeenConnection;
                // A room that ended or a connection that dropped outside an attempt of this page opens as its own notice
                // dialog; the line under the page and its 详情 stay for after it closes.
                if(Draft->Attempt==ELDFrontendAttempt::None)
                {
                    FString Unused;
                    SplitNotice(Draft->Notice,ConfirmNotice,Unused);
                    OpenConfirm(ELDRootConfirm::Notice);
                }
                Draft->NoticeFor=Draft->Attempt;
                if(Draft->Attempt!=ELDFrontendAttempt::None){RefuseStart(Draft->Attempt);}
                Draft->Attempt=ELDFrontendAttempt::None;
                Draft->Endpoint.Reset();
            }
        }
        else if(Draft->Attempt!=ELDFrontendAttempt::None&&!TravelInFlight())
        {
            Draft->Notice=Draft->Attempt==ELDFrontendAttempt::Join?TEXT("连接已结束，没收到原因。核对房主地址。")
                :TEXT("房间没开起来，也没收到原因。反复失败就重启游戏。");
            Draft->NoticeFor=Draft->Attempt;
            RefuseStart(Draft->Attempt);
            Draft->Attempt=ELDFrontendAttempt::None;
            Draft->Endpoint.Reset();
        }
        if(Draft->Attempt!=AppliedAttempt){UpdateStartControls();}
    }
    // A host or join notice stays on its own card, under the typed values; others show under the page. The sentence shows;
    // its codes wait behind 详情.
    FString Notice,Detail;
    SplitNotice(Draft?Draft->Notice:FString(),Notice,Detail);
    const ELDFrontendAttempt NoticeCard=Draft&&bStartPage?Draft->NoticeFor:ELDFrontendAttempt::None;
    SetLine(Feedback,NoticeCard==ELDFrontendAttempt::None?Notice:FString());
    SetLine(HostFeedback,NoticeCard==ELDFrontendAttempt::Host?Notice:FString());
    SetLine(JoinFeedback,NoticeCard==ELDFrontendAttempt::Join?Notice:FString());
    if(NoticeDetailRow)
    {
        // 详情 sits under the action its notice answers.
        UVerticalBox* Home=NoticeCard==ELDFrontendAttempt::Host?HostStatus.Get():NoticeCard==ELDFrontendAttempt::Join?JoinStatus.Get():GeneralStatus.Get();
        if(Home&&NoticeDetailRow->GetParent()!=Home)
        {
            NoticeDetailRow->RemoveFromParent();
            Home->AddChildToVerticalBox(NoticeDetailRow)->SetPadding(FMargin(0,6,0,0));
        }
    }
    if(NoticeDetailButton&&NoticeDetail)
    {
        if(Detail.IsEmpty()){bNoticeDetailOpen=false;}
        const ESlateVisibility DetailSwitch=Detail.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::Visible;
        if(NoticeDetailButton->GetVisibility()!=DetailSwitch){NoticeDetailButton->SetVisibility(DetailSwitch);}
        SetLine(NoticeDetail,bNoticeDetailOpen?Detail:FString());
    }
    const FSlateColor CardInk(Draft&&Draft->Attempt!=ELDFrontendAttempt::None?LDPopup::Sub:LDPopup::TextInk);
    for(UTextBlock* CardLine:{HostFeedback.Get(),JoinFeedback.Get()}){if(CardLine->GetColorAndOpacity()!=CardInk){CardLine->SetColorAndOpacity(CardInk);}}
}

void ULDUIRoot::TickWorld(ALDPlayerController& PC)
{
    const ALDGameState* Public=GetWorld()->GetGameState<ALDGameState>();
    const FLDPublicMatchView* Match=CurrentMatch(Public);
    const bool bLobbyNow=Match&&Match->Phase==ELDMatchPhase::Lobby;
    const bool bResultsNow=Match&&Match->Phase==ELDMatchPhase::Results;
    const bool bPlaying=Match&&(Match->Phase==ELDMatchPhase::Rest||Match->Phase==ELDMatchPhase::Development
        ||Match->Phase==ELDMatchPhase::CaptureOpen);
    const bool bSettings=PanelOpen(PC.ControlsUI.Get());
    if(bLobbyNow!=bInLobby)
    {
        // A confirmation belongs to the screen that opened it; the lobby and the match never share one.
        CloseConfirm();
        bInLobby=bLobbyNow;
        bRosterBuilt=false;
        // A lobby that ended keeps its line-up for the slabs that close over it; the next one starts from an empty stage.
        if(bInLobby){ResetLobbyStage();}
        CanStartAt=-1.;
        if(bMenuOpen){bMenuOpen=false;PresentMenu(false);}
        if(!bSettings){PC.SetMenuOpen(bInLobby);}
    }
    if(bResultsNow!=bInResults)
    {
        bInResults=bResultsNow;
        // The HUD result screen owns the centre; Back may reopen the menu.
        if(bInResults&&bMenuOpen){CloseMenu();}
    }
    // Closing Settings hands keyboard focus back to the root's own full page, as it was before Settings opened.
    if(bSettingsWasOpen&&!bSettings&&(bInLobby||bMenuOpen)){PC.SetMenuOpen(true);}
    bSettingsWasOpen=bSettings;
    TickBigMap(PC,bPlaying&&PC.OwnerState.Match==Match->Generation&&!bSettings&&!bMenuOpen&&!IsBumperShown());
    if(WorldLabels||WorldFeedback||WorldMoments)
    {
        // Same condition that shows the in-match HUD (ULDHUD::RefreshReadModel): this owner's running match, no Settings over
        // it; the in-match menu card leaves them up (LDHUD::MenuCover). Both world layers themselves draw only the owner's
        // current authorized frame and own facts.
        const bool bLabels=PC.HUDUI&&bPlaying&&PC.OwnerState.Match==Match->Generation&&LDHUD::MenuCover(bSettings,bMenuOpen,IsBumperShown()).bWorldLabels;
        const ESlateVisibility Labels=bLabels?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
        if(WorldLabels&&WorldLabels->GetVisibility()!=Labels){WorldLabels->SetVisibility(Labels);}
        if(WorldFeedback&&WorldFeedback->GetVisibility()!=Labels){WorldFeedback->SetVisibility(Labels);}
        if(WorldMoments&&WorldMoments->GetVisibility()!=Labels){WorldMoments->SetVisibility(Labels);}
        if(PracticeCard){TickPracticeSteps(PC,bLabels);}
        // 淫人王 keeps its layer for the crown and the results over the ring.
        if(BrawlLayer){TickBrawlBoard(PC,bLabels||(PC.HUDUI&&bResultsNow&&PC.OwnerState.Match==Match->Generation&&!bSettings&&!bMenuOpen));}
    }
    RefreshBumper(PC,Public,Match);
    // Started from the lobby, its page and picture stay under the closing slabs, without input, until those cover them.
    const bool bLobbyHeld=!bInLobby&&BumperWipeAt>=0.&&FPlatformTime::Seconds()-BumperWipeAt<LDBumper::CloseSec;
    if(bInLobby)
    {
        LDMotion::Present(LobbyPage,!bSettings&&!bMenuOpen&&!IsBumperShown(),UIRootHow(LDMotion::EFrom::Below,20.f,ESlateVisibility::Visible));
    }
    else if(!bLobbyHeld){LDMotion::Snap(LobbyPage,false);}
    else if(LDMotion::IsShown(LobbyPage)){LobbyPage->SetVisibility(ESlateVisibility::HitTestInvisible);}
    if(LobbyBackground)
    {
        const ESlateVisibility Picture=bInLobby||bLobbyHeld?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
        if(LobbyBackground->GetVisibility()!=Picture){LobbyBackground->SetVisibility(Picture);}
    }
    if(bArrivedFromStart&&Match){bArrivedFromStart=false;LDWidgets::PlayCue(this,ELDAudioCue::UILobbyJoin);}
    if(!bInLobby){CachedRoomEndpoint.Reset();CachedRoomGeneration=0;CachedRoomPort=-1;bShowFullRoomAddress=false;}
    if(bInLobby){RefreshLobby(PC,*Public);}
    if(MenuDim)
    {
        // The world's light shade follows the menu card (every path that opens or closes it goes through PresentMenu).
        if(bMenuOpen){PlaceMenu();}
        LDMotion::Present(MenuDim,LDMotion::IsShown(MenuPage),UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::HitTestInvisible,.14,.11));
    }
    if(!bMenuOpen){return;}
    const FString Pause=!bPlaying?FString():GetWorld()->IsPaused()?FString(TEXT("单人对局 · 已暂停")):FString(TEXT("对局不会暂停"));
    SetLine(MenuPause,Pause);
    if(MenuRowLabels.IsValidIndex(2))
    {SetLine(MenuRowLabels[2],PC.OwnerState.bLobbyHost||GetWorld()->GetNetMode()==NM_ListenServer?TEXT("关闭房间"):TEXT("离开房间"));}
    if(UWidget* PauseRow=MenuPause?MenuPause->GetParent():nullptr)
    {
        const ESlateVisibility Shown=Pause.IsEmpty()?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible;
        if(PauseRow->GetVisibility()!=Shown){PauseRow->SetVisibility(Shown);}
    }
    // A plain row is white under the pointer or focus; 规则速查 is orange while its panel shows.
    const bool bRulesOpen=IsRulesOpen();
    for(int32 Index=0;Index<MenuRows.Num()&&Index<MenuRowLabels.Num();++Index)
    {
        const ULDCommandButton* Button=MenuRows[Index].Get();
        UTextBlock* Words=MenuRowLabels[Index].Get();
        if(!Button||!Words){continue;}
        const bool bOpen=bRulesOpen&&Button->GetFName()==TEXT("MatchRules");
        const FSlateColor Ink(bOpen?LDPopup::Accent:Button->IsHovered()||Button->HasKeyboardFocus()?LDPopup::TextInk:LDPopup::GhostInk);
        if(Words->GetColorAndOpacity()!=Ink){Words->SetColorAndOpacity(Ink);}
    }
}

void ULDUIRoot::TickBigMap(ALDPlayerController& PC,bool bPlaying)
{
    if(!BigMap)
    {
        if(!bPlaying||!PC.HUDUI){return;}
        BigMap=CreateWidget<ULDBigMap>(&PC);
        // Over the HUD (30) and under Settings (35).
        BigMap->AddToViewport(32);
    }
    // Held like the scoreboard; a page or the stat ring that owns the screen keeps it, and so does text being typed.
    const FKey Key=PC.BindingKey(TEXT("BigMap"));
    const ULDWorkshop* Page=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
    const bool bCovered=OpenMainPanel()!=nullptr||(Page&&(Page->IsOpen()||Page->IsOpening()||Page->IsRingActive()));
    BigMap->Step(bPlaying&&!bCovered&&!PC.IsWorldInputCaptured()&&Key.IsValid()&&PC.IsInputKeyDown(Key),float(FApp::GetDeltaTime()));
}

void ULDUIRoot::TickBrawlBoard(const ALDPlayerController& PC,bool bShown)
{
    const ALDBrawlBoard* Board=ALDBrawlBoard::Find(GetWorld());
    const FLDBrawlBoardView* View=Board?&Board->GetView():nullptr;
    const ALDGameState* State=GetWorld()->GetGameState<ALDGameState>();
    const FGuid Self=PC.OwnerState.ContenderId;
    // Life of the own body from the owner projection, of another from the bodies in sight.
    TMap<FGuid,float> Seen;
    TOptional<FVector> OpenBody;
    const int32 OwnRow=View?View->Rows.IndexOfByPredicate([&Self](const FLDBrawlBoardRow& Row){return Self.IsValid()&&Row.Contender==Self;}):INDEX_NONE;
    const FGuid Rival=OwnRow!=INDEX_NONE&&View->Rows.IsValidIndex(View->Rows[OwnRow].Opponent)?View->Rows[View->Rows[OwnRow].Opponent].Contender:FGuid();
    if(const ALDWorldViewRelay* Relay=PC.LocalView())
    {
        if(const FLDWorldView* Frame=Relay->ReadObservedFrame().Frame)
        {
            for(const FLDObservedUnitView& Unit:Frame->Units)
            {
                if(Unit.Kind==ELDObservedUnitKind::Contender&&Unit.Health.MaxP2>0)
                {Seen.Add(Unit.ContenderId,float(FMath::Clamp(double(Unit.Health.CurrentP2)/double(Unit.Health.MaxP2),0.,1.)));}
                if(Unit.Kind==ELDObservedUnitKind::Contender&&Rival.IsValid()&&Unit.ContenderId==Rival&&(Unit.CueFlags&LDObservation::DuelOpen)){OpenBody=FVector(Unit.FeetCm);}
            }
        }
    }
    LDBrawlHud::FInputs In;
    In.View=View;In.Self=Self;
    In.bClock=PC.ReadDemoAuthorityTimeMs(In.NowMs);
#if WITH_DEV_AUTOMATION_TESTS
    // -LDBrawlUIPreview (docs/systems/BRAWL_UI.md): over the real arena and its real six rows, a scripted minute replays a
    // whole duel, the table, the championship and the crown, so every moment can be captured without a player at the keyboard.
    // Development builds only; the server's board is untouched.
    if(View&&In.bClock&&FParse::Param(FCommandLine::Get(),TEXT("LDBrawlUIPreview")))
    {
        if(BrawlPreviewStartMs<0){BrawlPreviewStartMs=In.NowMs;}
        BrawlPreview=LDBrawlHud::PreviewView(*View,Self,In.NowMs-BrawlPreviewStartMs,In.NowMs);
        View=&BrawlPreview;In.View=View;
    }
#endif
    In.SeatOf=[State](const FGuid& Id){return State?LDHUD::SeatOf(State->DemoLobby,Id):int32(INDEX_NONE);};
    In.BustOf=[Portraits=ULDBrawlPortraits::Get(GetWorld())](int32 Seat)->UTexture2D*{return Portraits?Portraits->Shot(Seat):nullptr;};
    In.LifeOf=[&PC,&Seen,Self](const FGuid& Id)->float
    {
        if(Id==Self){const FLDCombatOwnerView& Own=PC.CombatView;return Own.bHasBody&&Own.MaxHPP2>0?float(FMath::Clamp(double(Own.HPP2)/double(Own.MaxHPP2),0.,1.)):-1.f;}
        const float* Life=Seen.Find(Id);return Life?*Life:-1.f;
    };
    {
        const FLDCombatOwnerView& Own=PC.CombatView;
        In.bParry=Own.bDuelParry;In.ParryReadyAtMs=Own.DuelParryReadyAtMs;In.ParryUntilMs=Own.DuelParryUntilMs;In.ActLockUntilMs=Own.DuelActLockUntilMs;
        In.ParryRefusals=PC.GetParryRefusals();
    }
#if WITH_DEV_AUTOMATION_TESTS
    // The preview presses F every 15 s, catching on even cycles and whiffing on odd ones (11 s cooldown).
    if(BrawlPreviewStartMs>=0&&FParse::Param(FCommandLine::Get(),TEXT("LDBrawlUIPreview")))
    {
        const int64 Elapsed=In.NowMs-BrawlPreviewStartMs,T=Elapsed%15000,Cycle=In.NowMs-T;
        const bool bWhiff=(Elapsed/15000)%2==1;
        In.bParry=true;
        In.ParryReadyAtMs=T>=3000?Cycle+14000:0;
        In.ParryUntilMs=T>=3000&&T<3400?Cycle+3400:0;
        In.ActLockUntilMs=bWhiff&&T>=3400&&T<3750?Cycle+3750:0;
    }
#endif
    // Paired in the pick window: the title by standing reads the ranks from before the round's knockouts.
    if(View&&View->Stage==1)
    {
        BrawlPairedRanks.Reset();
        for(const FLDBrawlBoardRow& Row:View->Rows){BrawlPairedRanks.Add(Row.Rank);}
    }
    In.PairedRanks=BrawlPairedRanks;
    // The placement round's scores outlive its pairings: the results page shows them.
    if(View&&View->Round+1==View->Rounds&&(View->Stage==2||View->Stage==3))
    {
        BrawlPlaced.Reset();
        for(const FLDBrawlBoardRow& Row:View->Rows)
        {
            LDBrawlHud::FInputs::FPlaced& Placed=BrawlPlaced.AddDefaulted_GetRef();
            if(!View->Rows.IsValidIndex(Row.Opponent)){continue;}
            Placed.Foe=Row.Opponent;Placed.KOs=Row.KOs;Placed.FoeKOs=Row.OpponentKOs;Placed.Ring=Row.Ring;
        }
    }
    else if(View&&View->Stage!=4){BrawlPlaced.Reset();}
    In.Placed=BrawlPlaced;
    if(View&&View->Stage==4&&State)
    {
        for(const FLDBrawlBoardRow& Row:View->Rows)
        {
            const FLDResultRow* Result=State->MatchResult.Rows.FindByPredicate([&Row](const FLDResultRow& Each){return Each.ContenderId==Row.Contender;});
            In.Ladder.Add(Result?FIntPoint(Result->BrawlLadderFrom,Result->BrawlLadderTo):FIntPoint(0,0));
        }
    }
    BrawlModel=LDBrawlHud::Build(In);
    if(PC.IsWatching()){In.WatchFocus=PC.BenchFocus;}
    BrawlWatched=LDBrawlHud::BuildWatched(In);
    if(PC.HUDUI){BrawlModel.ParryAnchor=PC.HUDUI->RightmostActionSlotBox();}
    bBrawlTableHeld=PC.HUDUI&&PC.HUDUI->IsScoreboardHeld();
    const double Now=FPlatformTime::Seconds();
    if(const ULDBrawlStage* Staging=ULDBrawlStage::Get(GetWorld()))
    {
        FVector WordAt;float WordAge=0.f;bool bOwnWord=false;FVector2D OnScreen;
        if(Staging->ReadParryWord(WordAt,WordAge,bOwnWord)
            &&UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(const_cast<ALDPlayerController*>(&PC),WordAt,OnScreen,false))
        {BrawlModel.ParryWordAt=OnScreen;BrawlModel.ParryWordAge=WordAge;}
    }
    // The own opponent stands open after a miss: said over it while it lasts.
    {
        const bool bOpen=OpenBody.IsSet()&&BrawlModel.bBallLive&&!BrawlModel.bDuelDone;
        if(!bOpen){BrawlOpenSince=-1.;}else if(BrawlOpenSince<0.){BrawlOpenSince=Now;}
        FVector2D OnScreen;
        if(bOpen&&UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(const_cast<ALDPlayerController*>(&PC),OpenBody.GetValue()+FVector(0.,0.,330.),OnScreen,false))
        {BrawlModel.OpenWordAt=OnScreen;BrawlModel.OpenWordAge=float(Now-BrawlOpenSince);}
    }
    TArray<ELDAudioCue> Cues;
    BrawlMoments.Observe(BrawlModel,Now,Cues);
    // Another ring's duel starts clean: what happened there before is no news.
    if(BrawlWatched.OwnRing!=BrawlWatchedRing){BrawlWatchedMoments.Reset();BrawlWatchedRing=BrawlWatched.OwnRing;}
    {
        TArray<ELDAudioCue> Heard;
        BrawlWatchedMoments.Observe(BrawlWatched,Now,Heard);
        for(const ELDAudioCue Cue:Heard)
        {
            // Nobody the player roots for: a ball and a duel sound the same whoever takes them.
            if(Cue==ELDAudioCue::BrawlBell||Cue==ELDAudioCue::CountdownTick){Cues.Add(Cue);}
            else if(Cue==ELDAudioCue::BrawlScoreFor||Cue==ELDAudioCue::BrawlScoreAgainst||Cue==ELDAudioCue::BrawlDuelWon||Cue==ELDAudioCue::BrawlDuelLost){Cues.Add(ELDAudioCue::BrawlScoreFor);}
        }
    }
    // While watching, the left and right arrows turn to the other ring still fighting.
    {
        const bool bNextKey=PC.IsInputKeyDown(EKeys::Right),bBackKey=PC.IsInputKeyDown(EKeys::Left);
        if((bNextKey||bBackKey)&&!bBrawlWatchKeyDown&&BrawlWatched.Stage==LDBrawlHud::EStage::Fight&&BrawlModel.OpenDuels>1&&!PC.IsWorldInputCaptured())
        {
            if(auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer())){Owner->CycleBrawlWatch(bNextKey);}
        }
        bBrawlWatchKeyDown=bNextKey||bBackKey;
    }
    for(const ELDAudioCue Cue:Cues)
    {
        const bool bSting=Cue==ELDAudioCue::BrawlScoreFor||Cue==ELDAudioCue::BrawlScoreAgainst||Cue==ELDAudioCue::BrawlDuelWon||Cue==ELDAudioCue::BrawlDuelLost;
        if(bSting){BrawlLateCues.Emplace(Now+.3,Cue);continue;}
        // The bell stands clear of the three ticks before it (over 4 dB), and the crown over everything else in the match.
        const float Gain=Cue==ELDAudioCue::BrawlBell?2.4f:Cue==ELDAudioCue::BrawlChampion?2.2f:Cue==ELDAudioCue::BrawlCrowned?1.7f:1.f;
        ULDAudioSubsystem* Audio=GetGameInstance()?GetGameInstance()->GetSubsystem<ULDAudioSubsystem>():nullptr;
        if(Audio){Audio->Play(Cue,Gain);}
    }
    for(int32 Index=BrawlLateCues.Num()-1;Index>=0;--Index)
    {
        if(Now>=BrawlLateCues[Index].Key){LDWidgets::PlayCue(this,BrawlLateCues[Index].Value);BrawlLateCues.RemoveAt(Index);}
    }
    // The crown has the screen for its moment; then the places stand beside the champion.
    {
        const bool bOver=BrawlModel.Stage==LDBrawlHud::EStage::Over;
        bool bPage=bOver&&bInResults&&PC.ActiveWinnerMoment()==nullptr;
#if WITH_DEV_AUTOMATION_TESTS
        bPage|=bOver&&BrawlPreviewStartMs>=0&&FMath::Max(BrawlMoments.Age(LDBrawlHud::EMoment::Champion,Now),BrawlMoments.Age(LDBrawlHud::EMoment::Crowned,Now))>5.;
#endif
        if(!bPage){BrawlResultsAt=-1.;}else if(BrawlResultsAt<0.){BrawlResultsAt=Now;}
        BrawlModel.ResultsAge=BrawlResultsAt<0.?-1.:Now-BrawlResultsAt;
    }
    TickBrawlPick(PC,Now);
    if(PC.HUDUI)
    {
        // The big-card pick page stands in for the build page through the pick window.
        const auto RowOf=[View](int32 Row)->const FLDBrawlBoardRow*{return View&&View->Rows.IsValidIndex(Row)?&View->Rows[Row]:nullptr;};
        const bool bPicking=bShown&&BrawlModel.Stage==LDBrawlHud::EStage::Pick&&!BrawlModel.bWaitingForLoad&&(BrawlModel.StageLeft<0.f||BrawlModel.StageLeft>.3f)
            &&ActiveMainPanel()==ELDUIMainPanel::Choices;
        PC.HUDUI->PresentBrawlPick(bPicking,bBrawlTableHeld,ResultDefinitions(),RowOf(BrawlModel.Me.Row),BrawlModel.Me.Seat,RowOf(BrawlModel.Foe.Row),BrawlModel.Foe.Seat);
    }
    const ESlateVisibility Wanted=bShown&&BrawlModel.Stage!=LDBrawlHud::EStage::Hidden?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
    if(BrawlLayer->GetVisibility()!=Wanted){BrawlLayer->SetVisibility(Wanted);}
    // The next opponent's cards under the duel bar for the whole pick window (the plan: you see what you pick against).
    // On the results page the champion's build stands on the other side of them.
    const bool bCrownBuild=BrawlModel.ResultsAge>=.4;
    const int32 BuildRow=bCrownBuild?BrawlModel.Champion.Row:BrawlModel.Foe.Row;
    const bool bBuild=Wanted!=ESlateVisibility::Collapsed&&!bBrawlTableHeld&&!(PC.HUDUI&&PC.HUDUI->IsBrawlPickShown())&&View&&View->Rows.IsValidIndex(BuildRow)
        &&(bCrownBuild||BrawlModel.bFinalWaiting||(BrawlModel.Stage==LDBrawlHud::EStage::Pick&&BrawlModel.bHasDuel));
    if(bBuild)
    {
        const FLDBrawlBoardRow& Foe=View->Rows[BuildRow];
        uint32 Key=GetTypeHash(Foe.Contender);
        for(const FLDResultBuildCard& Card:Foe.Cards){Key=HashCombineFast(Key,HashCombineFast(GetTypeHash(Card.DefinitionId),GetTypeHash(Card.TargetId)));}
        for(const FLDResultBuildActive& Active:Foe.Actives){Key=HashCombineFast(Key,GetTypeHash(Active.DefinitionId));}
        if(Key!=BrawlFoeBuildKey)
        {
            BrawlFoeBuildKey=Key;
            const FLDDemoContentDefinitions* Content=ResultDefinitions();
            FLDResultBuild Build;
            Build.bAvailable=Content!=nullptr;
            if(Content){Build.CatalogRoot=Content->Identity.Root.ToHex();}
            Build.Actives=Foe.Actives;Build.Cards=Foe.Cards;
            auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();
            Column->AddChildToVerticalBox(DesignText(FString::Printf(TEXT("%s 的构筑"),*Foe.Name),18.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong))
                ->SetPadding(FMargin(4,0,0,6));
            Column->AddChildToVerticalBox(LDResultBuild::Make(WidgetTree,Build,Content,420.f,64.f,AppliedTextScale));
            BrawlFoeBuild->SetContent(Column);
        }
        if(auto* BuildSlot=Cast<UCanvasPanelSlot>(BrawlFoeBuild->Slot))
        {
            const FVector2D Layer(BrawlLayer->GetCachedGeometry().GetLocalSize());
            const FBox2D Card=LDBrawlHud::FinalCardBox(Layer);
            BuildSlot->SetPosition(bCrownBuild?FVector2D(40.,240.):BrawlModel.bFinalWaiting?FVector2D(Card.Max.X-240.-Layer.X*.5,Card.Min.Y+22.):FVector2D(260.,128.));
        }
    }
    const ESlateVisibility BuildWanted=bBuild?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
    if(BrawlFoeBuild->GetVisibility()!=BuildWanted){BrawlFoeBuild->SetVisibility(BuildWanted);}
    // The settle's skip: the button under the table, or a fresh press of Space (free then: nobody stands in a live ball).
    const bool bSettle=BrawlModel.Stage==LDBrawlHud::EStage::Settle&&BrawlModel.bSeated;
    const bool bKeyDown=PC.IsInputKeyDown(EKeys::SpaceBar);
    if(!bSettle){bBrawlSkipSent=false;}
    else if(bKeyDown&&!bBrawlSkipKeyDown&&!PC.IsWorldInputCaptured()&&OpenMainPanel()==nullptr){SkipBrawlSettle();}
    bBrawlSkipKeyDown=bKeyDown;
#if WITH_DEV_AUTOMATION_TESTS
    // The probe skips a settle after three seconds, by the button's own path.
    if(bSettle&&BrawlMoments.Age(LDBrawlHud::EMoment::Table,Now)>3.&&FParse::Param(FCommandLine::Get(),TEXT("LDBrawlUIProbe"))){SkipBrawlSettle();}
#endif
    const bool bSkip=bSettle&&Wanted!=ESlateVisibility::Collapsed;
    if(bSkip)
    {
        const FVector2D Layer(BrawlLayer->GetCachedGeometry().GetLocalSize());
        if(auto* SkipSlot=Cast<UCanvasPanelSlot>(BrawlSkipBox->Slot)){SkipSlot->SetPosition(FVector2D(0.,LDBrawlHud::TableBox(BrawlModel.Table.Num(),Layer).Max.Y+60.));}
        const FString Caption=bBrawlSkipSent?FString(TEXT("已跳过，等其他人")):FString(TEXT("跳过  空格"));
        if(BrawlSkipCaption&&BrawlSkipCaption->GetText().ToString()!=Caption){BrawlSkipCaption->SetText(FText::FromString(Caption));}
        BrawlSkipButton->SetIsEnabled(!bBrawlSkipSent);
    }
    const ESlateVisibility SkipWanted=bSkip?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed;
    if(BrawlSkipBox->GetVisibility()!=SkipWanted){BrawlSkipBox->SetVisibility(SkipWanted);}
}

void ULDUIRoot::TickBrawlPick(const ALDPlayerController& PC,double Now)
{
    const int32 Index=MainPanelIndex(ELDUIMainPanel::Choices);
    ULDPanel* Page=Index==INDEX_NONE?nullptr:MainPanels[Index].Get();
    if(!Page){return;}
    // No page stands over a fight, and the last moment of the window belongs to the entry.
    const bool bPicking=BrawlModel.Stage==LDBrawlHud::EStage::Pick&&!BrawlModel.bWaitingForLoad&&(BrawlModel.StageLeft<0.f||BrawlModel.StageLeft>.3f);
    if(!bPicking)
    {
        BrawlPickEmptySince=-1.;
        if(BrawlModel.Stage!=LDBrawlHud::EStage::Hidden&&Page->IsPanelOpen()){Page->ClosePanel();}
        return;
    }
    const FLDProgressionView* Own=PC.ReadOwnProgression();
    const bool bValid=Own&&Own->bValid&&Own->Generation==PC.OwnerState.Match;
    const bool bOffer=bValid&&(Own->bHasCardOffer||!Own->BankedOffers.IsEmpty());
    const bool bOpened=BrawlPickMatch==PC.OwnerState.Match&&BrawlPickRound==BrawlModel.Round;
    if(!bOpened)
    {
        const LDBrawlHud::EMoment Kind=BrawlMoments.Current(Now);
        if(!bOffer||Kind==LDBrawlHud::EMoment::Reveal||Kind==LDBrawlHud::EMoment::FinalIntro||PC.IsWorldInputCaptured()||ActiveMainPanel()!=ELDUIMainPanel::None){return;}
        if(ShowMainPanel(ELDUIMainPanel::Choices)){BrawlPickMatch=PC.OwnerState.Match;BrawlPickRound=BrawlModel.Round;BrawlPickEmptySince=-1.;}
        return;
    }
    // Everything picked: the page goes once (a page the player opens again afterwards stays).
    if(bOffer||!bValid){BrawlPickEmptySince=-1.;return;}
    if(BrawlPickEmptySince<0.){BrawlPickEmptySince=Now;return;}
    if(BrawlPickEmptySince<TNumericLimits<double>::Max()&&Now-BrawlPickEmptySince>=1.2)
    {
        BrawlPickEmptySince=TNumericLimits<double>::Max();
        if(Page->IsPanelOpen()){Page->ClosePanel();}
    }
}

void ULDUIRoot::SkipBrawlSettle()
{
    if(bBrawlSkipSent||BrawlModel.Stage!=LDBrawlHud::EStage::Settle){return;}
    auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!Owner){return;}
    bBrawlSkipSent=true;
    Owner->SkipBrawlSettle();
}

void ULDUIRoot::TickPracticeSteps(const ALDPlayerController& PC,bool bShown)
{
    const ALDPracticeRoomState* Room=ALDPracticeRoomState::Find(GetWorld());
    const FLDProgressionView* Progression=PC.ReadOwnProgression();
    if(PracticeSteps.Next()!=INDEX_NONE&&PracticeSteps.Observe(LDPracticeSteps::Read(&PC.CombatView,Progression,ResultDefinitions(),
        Room?Room->FindCourse(PC.OwnerState.ContenderId):nullptr),FPlatformTime::Seconds()))
    {LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);}
    const ULDWorkshop* Page=PC.HUDUI?PC.HUDUI->Workshop.Get():nullptr;
    const bool bCovered=OpenMainPanel()!=nullptr||(Page&&(Page->IsOpen()||Page->IsOpening()||Page->IsRingActive()));
    const ESlateVisibility Wanted=bShown&&!bCovered?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed;
    if(PracticeCard->GetVisibility()!=Wanted){PracticeCard->SetVisibility(Wanted);}
}

void ULDUIRoot::RefreshLobby(const ALDPlayerController& PC,const ALDGameState& Public)
{
    const FLDLobbyView& Lobby=Public.DemoLobby;
    const FLDOwnerState& Mine=PC.OwnerState;
    // Rows belong to the generation PublicMatch reports; until both match the roster is syncing, never a stale room.
    const bool bCurrent=Lobby.Generation==Public.PublicMatch.Generation;
    const bool bOwnerCurrent=bCurrent&&Mine.Match==Lobby.Generation;
    const bool bHost=bOwnerCurrent&&Mine.bLobbyHost;
    SetLine(LobbyLeaveCaption,bHost?TEXT("关闭房间"):TEXT("离开房间"));
    const int32 RoomSeats=Lobby.Ruleset==ELDRuleset::Brawl?int32(LDBrawlRoom::MaxHumans):int32(LDMatchLifecycle::MaxContenders);
    SetLine(RoomCount,bCurrent?FString::Printf(TEXT("%d / %d 人"),Lobby.Members.Num(),RoomSeats):FString());
    if(!bLobbyRulesBuilt){BuildLobbyRules();}
    // Lobby sounds: a member (human or AI) joining or leaving, and the own ready state once the server confirmed it.
    // The first sample of a room only primes.
    if(bCurrent)
    {
        TArray<FGuid> Members;
        for(const FLDLobbyMember& Member:Lobby.Members){Members.Add(Member.ContenderId);}
        if(Lobby.Generation==SoundLobbyGeneration)
        {
            if(Members.ContainsByPredicate([this](const FGuid& Id){return !SoundLobbyMembers.Contains(Id);})){LDWidgets::PlayCue(this,ELDAudioCue::UILobbyJoin);}
            else if(SoundLobbyMembers.ContainsByPredicate([&Members](const FGuid& Id){return !Members.Contains(Id);})){LDWidgets::PlayCue(this,ELDAudioCue::UILobbyLeave);}
            if(bOwnerCurrent&&bSoundLobbyOwner&&Mine.bReady!=bSoundLobbyReady){LDWidgets::PlayCue(this,ELDAudioCue::UIReady);}
        }
        SoundLobbyGeneration=Lobby.Generation;
        SoundLobbyMembers=MoveTemp(Members);
        bSoundLobbyOwner=bOwnerCurrent;
        bSoundLobbyReady=bOwnerCurrent&&Mine.bReady;
    }
    const double Now=FPlatformTime::Seconds();
    const bool bWasSyncing=LDMotion::IsShown(LobbySync);
    LDMotion::Present(LobbySync,!bCurrent,UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::HitTestInvisible,.12,.16));
    if(!bCurrent)
    {
        if(bRosterBuilt||LobbyStage->GetChildrenCount()>0){bRosterBuilt=false;ResetLobbyStage();}
    }
    else if(!bRosterBuilt||Lobby.Generation!=SeenLobbyGeneration||Lobby.RosterRevision!=SeenLobbyRoster
        ||Lobby.PublicRevision!=SeenLobbyPublic||Mine.ContenderId!=SeenSelf||bHost!=bSeenHost
        ||Public.MatchResult.ResultId!=SeenLobbyResult||Public.MatchResult.ResultSerial!=SeenLobbyResultSerial)
    {
        bRosterBuilt=true;
        SeenLobbyGeneration=Lobby.Generation;
        SeenLobbyRoster=Lobby.RosterRevision;
        SeenLobbyPublic=Lobby.PublicRevision;
        SeenLobbyResult=Public.MatchResult.ResultId;
        SeenLobbyResultSerial=Public.MatchResult.ResultSerial;
        SeenSelf=Mine.ContenderId;
        bSeenHost=bHost;
        RebuildRoster(Public,Mine.ContenderId,bHost);
        if(bWasSyncing){LDMotion::Enter(LobbyStage,UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::SelfHitTestInvisible,.2));}
        AIFewerButton->SetIsEnabled(Lobby.AICount>0);
        AIMoreButton->SetIsEnabled(Lobby.AICount<LDMatchLifecycle::MaxOpponents&&Lobby.Members.Num()<LDMatchLifecycle::MaxContenders);
    }
    AnimateLobby(Now);
    const FLDLobbyMember* HostMember=Lobby.Members.FindByPredicate([](const FLDLobbyMember& Member){return Member.Host;});
    SetLine(LobbyRoomLine,!bCurrent?FString():FString::Printf(TEXT("雾港 · 最多 %d 人%s"),RoomSeats,
        HostMember?*FString::Printf(TEXT(" · %s 的房间"),*HostMember->Name):TEXT("")));
    if(RoomAddressRow&&RoomAddressLabel)
    {
        RoomAddressRow->SetVisibility(bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
        if(bHost)
        {
            const UWorld* World=GetWorld();
            const int32 LivePort=(World&&World->URL.Port>0&&World->URL.Port<=65535)?World->URL.Port:0;
            if(CachedRoomEndpoint.IsEmpty()||CachedRoomGeneration!=Lobby.Generation||CachedRoomPort!=LivePort)
            {
                CachedRoomEndpoint=ResolveRoomEndpoint();
                CachedRoomGeneration=Lobby.Generation;
                CachedRoomPort=LivePort;
                bShowFullRoomAddress=false;
            }
            // P4-B: the room page masks the Host's IP by default (a streamed screen would leak it); the eye shows the full
            // address and its code on demand, and 复制 gives the FG- code.
            SetLine(RoomAddressLabel,LDRoomAddress::Shown(CachedRoomEndpoint,bShowFullRoomAddress));
            if(ToggleShowAddressButton)
            {
                const FString EyeTip=bShowFullRoomAddress?FString(TEXT("隐藏完整地址")):FString(TEXT("显示完整地址与口令"));
                LDWidgets::SetTip(ToggleShowAddressButton,EyeTip);
            }
        }
        else if(!CachedRoomEndpoint.IsEmpty()||bShowFullRoomAddress)
        {
            CachedRoomEndpoint.Reset();CachedRoomGeneration=0;CachedRoomPort=-1;bShowFullRoomAddress=false;
        }
    }
    // AI opponents: the Host's counters, a guest's figure; the test field takes real players only, so the row goes away.
    if(AIRow){AIRow->SetVisibility(bCurrent&&!Lobby.PracticeSelected&&Lobby.Ruleset!=ELDRuleset::Brawl?(bHost?ESlateVisibility::Visible:ESlateVisibility::HitTestInvisible):ESlateVisibility::Collapsed);}
    // The stepper's cells (button → face → cell) show for the Host only.
    for(ULDCommandButton* Step:{AIFewerButton.Get(),AIMoreButton.Get()})
    {
        if(UWidget* Cell=Step->GetParent()?Step->GetParent()->GetParent():nullptr){Cell->SetVisibility(bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    }
    SetLine(AIFigure,bCurrent?FString::FromInt(int32(Lobby.AICount)):FString());
    // 特效测试: the Host's switch; a guest sees the row only while it is on.
    if(PracticeRow){PracticeRow->SetVisibility(bCurrent&&Lobby.Ruleset!=ELDRuleset::Brawl&&(bHost||Lobby.PracticeSelected)?ESlateVisibility::Visible:ESlateVisibility::Collapsed);}
    const bool bPracticeFits=Lobby.PracticeSelected||Lobby.Members.Num()-Lobby.AICount<=LDMatchLifecycle::VFXMaxPlayers;
    PracticeSwitch->SetIsEnabled(bHost&&bPracticeFits);
    // A switch that cannot be turned says why under the pointer.
    const FString PracticeWhy=!bHost?FString(TEXT("只有房主能切换"))
        :!bPracticeFits?FString::Printf(TEXT("真人超过 %d 个，开不了特效测试"),int32(LDMatchLifecycle::VFXMaxPlayers)):FString();
    LDWidgets::SetTip(PracticeSwitch,PracticeWhy);
    PracticeSwitch->Tint=Lobby.PracticeSelected?LDBroadcast::Orange:FLinearColor::Transparent;
    SetLine(PracticeState,Lobby.PracticeSelected?TEXT("开"):TEXT("关"));
    // 淫人王: the Host's switch; a guest sees the row only while it is on.
    const bool bBrawlOn=Lobby.Ruleset==ELDRuleset::Brawl;
    // The row is the button itself, so it stays Visible: SelfHitTestInvisible would let every click fall through to the bar.
    if(BrawlRow){BrawlRow->SetVisibility(bCurrent&&(bHost||bBrawlOn)?ESlateVisibility::Visible:ESlateVisibility::Collapsed);}
    const bool bBrawlFits=bBrawlOn||Lobby.Members.Num()-Lobby.AICount<=LDBrawlRoom::MaxHumans;
    if(BrawlSwitch)
    {
        BrawlSwitch->SetIsEnabled(bHost&&bBrawlFits);
        LDWidgets::SetTip(BrawlSwitch,!bHost?FString(TEXT("只有房主能切换"))
            :!bBrawlFits?FString::Printf(TEXT("真人超过 %d 个，开不了淫人王"),LDBrawlRoom::MaxHumans):FString(TEXT("一对一循环赛，对手补满六人")));
        BrawlSwitch->Tint=bBrawlOn?LDBroadcast::Orange:FLinearColor::Transparent;
        SetLine(BrawlState,bBrawlOn?TEXT("开"):TEXT("关"));
    }
    if(bBrawlOn!=(BrawlSignOnAt>=0.))
    {
        // The sign switches on with its tube's buzz when the room turns to 淫人王 (also on arriving in such a room).
        BrawlSignOnAt=bBrawlOn?Now:-1.;
        // The crown's own sound stays for the crown.
        if(bBrawlOn&&bCurrent){LDWidgets::PlayCue(this,ELDAudioCue::UISlotReady);}
    }
    if(ClassicRuleLine&&BrawlRuleLine)
    {
        ClassicRuleLine->SetVisibility(bBrawlOn?ESlateVisibility::Collapsed:ESlateVisibility::HitTestInvisible);
        BrawlRuleLine->SetVisibility(bBrawlOn?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    }
#if WITH_DEV_AUTOMATION_TESTS
    // -LDBrawlUIProbe (docs/systems/BRAWL_UI.md): the Host turns 淫人王 on and enters the arena by itself, so the brawl
    // interface can be captured in a real match without anyone at the keyboard. Development builds only.
    if(bHost&&bCurrent&&FParse::Param(FCommandLine::Get(),TEXT("LDBrawlUIProbe")))
    {
        auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
        if(Owner&&!bBrawlOn&&Now-BrawlProbeAskedAt>2.){BrawlProbeAskedAt=Now;Owner->SetBrawlMode(true);}
        else if(bBrawlOn&&Lobby.CanStart&&Now-BrawlProbeAskedAt>2.){BrawlProbeAskedAt=Now;StartMatch();}
    }
#endif
    // The one main action: the Host's 开始对局 (orange once the room can start, grey otherwise) or a guest's 准备 (orange) /
    // 取消准备 (white, the taken choice that can be undone). The other button's place collapses.
    const bool bCanStart=bHost&&bCurrent&&Lobby.CanStart;
    const auto PlaceOf=[](const ULDCommandButton* Button)->UWidget*{const UPanelWidget* Lit=Button->GetParent();return Lit?Lit->GetParent():nullptr;};
    if(UWidget* StartBox=PlaceOf(StartMatchButton)){StartBox->SetVisibility(bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    // Pressed, the button holds its answer while the room travels, so a second press does nothing.
    const bool bEntering=bBrawlOn&&BrawlEnterAt>=0.&&Now-BrawlEnterAt<8.;
    StartMatchButton->SetIsEnabled(bCanStart&&!bEntering);
    if(!bCanStart){CanStartAt=-1.;}else if(CanStartAt<0.){CanStartAt=Now;}
    if(auto* Caption=Cast<UTextBlock>(StartMatchButton->GetContent())){SetLine(Caption,Lobby.PracticeSelected?TEXT("进入测试场"):bEntering?TEXT("正在进场"):bBrawlOn?TEXT("进入擂台"):TEXT("开始对局"));}
    const LDUIPaint::EButton StartLook=bCanStart?LDUIPaint::EButton::Primary:LDUIPaint::EButton::Normal;
    if(StartMatchButton->Look!=StartLook){LDWidgets::SetLook(StartMatchButton,StartLook);}
    if(UWidget* ReadyBox=PlaceOf(ReadyButton)){ReadyBox->SetVisibility(!bHost?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);}
    ReadyButton->SetIsEnabled(bOwnerCurrent&&!bHost);
    const LDUIPaint::EButton ReadyLook=Mine.bReady?LDUIPaint::EButton::White:LDUIPaint::EButton::Primary;
    if(ReadyButton->Look!=ReadyLook)
    {
        LDWidgets::SetLook(ReadyButton,ReadyLook);
        FrontAction(ReadyButton,!Mine.bReady,DesignPx(30.f),FMargin(28,15));
        ReadySwapAt=Now;
        LDMotion::Pop(ReadyButton->GetParent(),1.07f);
    }
    if(UTextBlock* ReadyCap=Cast<UTextBlock>(ReadyButton->GetContent())){SetLine(ReadyCap,Mine.bReady?TEXT("取消准备"):TEXT("准备"));}
    int32 GuestTotal=0,GuestReady=0;
    TArray<FString> Waiting;
    for(const FLDLobbyMember& Member:Lobby.Members)
    {
        if(Member.Kind==ELDContenderKind::Human&&!Member.Host)
        {
            ++GuestTotal;
            if(Member.Ready){++GuestReady;}else{Waiting.Add(Member.Name);}
        }
    }
    // The ready count over the action: guests only (the Host is exempt). A room without guests says who is in it.
    const bool bAlone=GuestTotal==0&&Lobby.AICount==0;
    SetLine(LobbyMeterFigure,bCurrent&&GuestTotal>0?FString::Printf(TEXT("%d/%d"),GuestReady,GuestTotal):FString());
    SetLine(LobbyMeterLabel,!bCurrent?FString():GuestTotal>0?FString(TEXT("真人已准备")):bBrawlOn?FString::Printf(TEXT("对手自动补满 %d 人"),RoomSeats):bAlone?FString(TEXT("没有对手 · 练习模式")):FString());
    const bool bCounted=bCurrent&&GuestTotal>0;
    const int32 ReadyNow=bCounted?GuestReady:INDEX_NONE;
    if(ReadyNow!=SeenGuestsReady)
    {
        if(SeenGuestsReady!=INDEX_NONE&&ReadyNow!=INDEX_NONE)
        {
            const bool bMore=ReadyNow>SeenGuestsReady;
            LDMotion::Enter(LobbyMeterFigure,UIRootHow(bMore?LDMotion::EFrom::Below:LDMotion::EFrom::Above,18.f,ESlateVisibility::HitTestInvisible,.14));
            if(bMore){MeterTickAt=Now;}
            // A guest's own ready already sounded above, and the last one sounds as everyone ready.
            if(bMore&&bHost&&GuestReady<GuestTotal){LDWidgets::PlayCue(this,ELDAudioCue::UITab);}
        }
        SeenGuestsReady=ReadyNow;
    }
    const bool bAllReady=bCounted&&GuestReady==GuestTotal;
    if(bAllReady&&!bSeenAllReady){AllReadyAt=Now;if(bHost){LDWidgets::PlayCue(this,ELDAudioCue::UIGain);}}
    bSeenAllReady=bAllReady;
    // What still blocks the start, named: the guests not ready yet, the server's own reason, or the Host's turn.
    FString ReasonLine;
    FLinearColor ReasonInk=LDBroadcast::Orange;
    if(bCurrent&&!Lobby.CanStart)
    {
        if(!bHost&&!Mine.bReady){ReasonLine=TEXT("就差你准备");}
        else if(!Waiting.IsEmpty())
        {ReasonLine=Waiting.Num()<=2?TEXT("等 ")+FString::Join(Waiting,TEXT("、")):FString::Printf(TEXT("等 %d 人准备"),Waiting.Num());}
        else if(!Lobby.StartBlocker.IsEmpty()){ReasonLine=Lobby.StartBlocker;}
    }
    else if(bCurrent&&!bHost){ReasonLine=TEXT("等房主开局");ReasonInk=LDBroadcast::Grey;}
    SetLine(LobbyBlocker,ReasonLine);
    if(LobbyBlocker){LobbyBlocker->SetColorAndOpacity(ReasonInk);}
    // The last answer (or the copied address) shows for a while: a refusal in orange and longer, an answer in white.
    if(PC.FeedbackSerial()!=SeenLobbyIntentSerial||!PC.IntentFeedback.Equals(SeenLobbyIntent,ESearchCase::CaseSensitive))
    {
        const bool bRefused=LDLobbyLine::Refused(SeenLobbyIntentSerial,PC.FeedbackSerial(),PC.RefusedFeedbackSerial());
        SeenLobbyIntentSerial=PC.FeedbackSerial();SeenLobbyIntent=PC.IntentFeedback;
        ShowLobbyLine(SeenLobbyIntent,bRefused);
    }
    // At the end of its time the line keeps its words and fades with them.
    const bool bLineOn=!LobbyLine.IsEmpty()&&LDLobbyLine::Visible(Now-LobbyLineAt,bLobbyLineRefused,PC.IsRoomCommandPending());
    LDMotion::Present(LobbyFeedback,bLineOn,UIRootHow(LDMotion::EFrom::Right,24.f,ESlateVisibility::HitTestInvisible,.16,.3));
}

void ULDUIRoot::ShowLobbyLine(const FString& Line,bool bRefused)
{
    LobbyLine=Line;LobbyLineAt=FPlatformTime::Seconds();bLobbyLineRefused=bRefused;
    if(!LobbyFeedback||Line.IsEmpty()){return;}
    LDMotion::Snap(LobbyFeedback,true,ESlateVisibility::HitTestInvisible);
    SetLine(LobbyFeedback,Line);
    LobbyFeedback->SetColorAndOpacity(bRefused?LDBroadcast::Orange:LDBroadcast::White);
    LDMotion::Enter(LobbyFeedback,UIRootHow(LDMotion::EFrom::Right,36.f,ESlateVisibility::HitTestInvisible,.16,.3));
    if(bRefused){BrawlEnterAt=-1.;}
    if(bRefused){LDMotion::Shake(LobbyFeedback,11.f,.36);LDWidgets::PlayCue(this,ELDAudioCue::UIReject);}
}

void ULDUIRoot::BuildLobbyRules()
{
    if(!LobbyRules){return;}
    bLobbyRulesBuilt=true;
    LobbyRules->ClearChildren();
    LobbyRules->AddChildToVerticalBox(RoomCount);
    const auto Line=[this](const FString& Value,float Px,const FLinearColor& Ink,LDUIFonts::ERole Role)
    {LobbyRules->AddChildToVerticalBox(DesignText(Value,Px,Ink,Role))->SetPadding(FMargin(0,1,0,1));};
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    if(!Content)
    {
        Line(TEXT("规则数据没读到 · 重启游戏再试"),24.f,LDBroadcast::Orange,LDUIFonts::ERole::Strong);
        return;
    }
    const auto& Params=Content->Parameters;
    Line(FString::Printf(TEXT("先交 %lld 枚徽章获胜"),int64(Params.TurfWinScore)),20.f,LDAstra::Muted,LDUIFonts::ERole::Body);
    // 淫人王: its own rule line takes this one's place while it is chosen (RefreshLobby).
    ClassicRuleLine=LobbyRules->GetChildAt(LobbyRules->GetChildrenCount()-1);
    BrawlRuleLine=DesignText(LDBrawlHud::LobbyRuleLine(),20.f,LDAstra::Muted,LDUIFonts::ERole::Body);
    LobbyRules->AddChildToVerticalBox(BrawlRuleLine)->SetPadding(FMargin(0,1,0,1));
    BrawlRuleLine->SetVisibility(ESlateVisibility::Collapsed);
}

void ULDUIRoot::BuildBumper(UCanvasPanel& Canvas)
{
    // No simulated transfer percentages: the roster is authoritative for remote seats, only the own projection signals load.
    auto* Column=WidgetTree->ConstructWidget<UVerticalBox>();
    auto* Face=WidgetTree->ConstructWidget<UOverlay>();
    auto* Art=WidgetTree->ConstructWidget<UImage>();
    Art->SetBrushFromTexture(LoadObject<UTexture2D>(nullptr,LDUIBackgrounds::LobbyAsset),false);
    auto* ImageSlot=Face->AddChildToOverlay(Art);ImageSlot->SetHorizontalAlignment(HAlign_Fill);ImageSlot->SetVerticalAlignment(VAlign_Fill);
    auto* Film=RootPainted(WidgetTree,Column,FMargin(84,0,84,60),[](const LDUIPaint::FContext& Paint)
    {
        Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,BoxOf(Paint),0.f,LDUIPaint::FFill::Linear(180.f,
            {{0,LDAstra::Deep.CopyWithNewOpacity(0.f)},{.50f,LDAstra::Deep.CopyWithNewOpacity(.12f)},{.68f,LDAstra::Deep.CopyWithNewOpacity(.94f)},{1,LDAstra::Deep}}));
    });
    auto* FilmSlot=Face->AddChildToOverlay(Film);FilmSlot->SetHorizontalAlignment(HAlign_Fill);FilmSlot->SetVerticalAlignment(VAlign_Fill);
    CastChecked<UOverlaySlot>(Column->Slot)->SetVerticalAlignment(VAlign_Bottom);
    BumperHeadline=DesignText(TEXT("大学城后街"),72.f,LDAstra::Linen,LDUIFonts::ERole::Title);
    Column->AddChildToVerticalBox(BumperHeadline);
    BumperFormat=DesignText(FString(),26.f,LDAstra::Muted,LDUIFonts::ERole::Body);
    Column->AddChildToVerticalBox(BumperFormat)->SetPadding(FMargin(0,6,0,0));
    BumperSeats=WidgetTree->ConstructWidget<UHorizontalBox>();
    Column->AddChildToVerticalBox(BumperSeats)->SetPadding(FMargin(0,24,0,0));
    BumperProblem=DesignText(FString(),28.f,LDBroadcast::Grey,LDUIFonts::ERole::Strong);BumperProblem->SetAutoWrapText(true);
    Column->AddChildToVerticalBox(BumperProblem)->SetPadding(FMargin(0,28,0,0));
    // A faulted room stays stopped: leaving straight away is its only action (no confirmation, the room is already over).
    BumperLeave=MakeButton(TEXT("回主菜单"),TEXT("BumperLeave"),[this](){LeaveRoom();});
    LDWidgets::SetLook(BumperLeave,LDUIPaint::EButton::Primary);
    {
        auto* Size=WidgetTree->ConstructWidget<USizeBox>();Size->SetWidthOverride(292.f);Size->SetHeightOverride(76.f);Size->SetContent(BumperLeave);
        UVerticalBoxSlot* LeaveSlot=Column->AddChildToVerticalBox(Size);LeaveSlot->SetHorizontalAlignment(HAlign_Left);LeaveSlot->SetPadding(FMargin(0,24,0,0));
    }
    BumperLeave->SetVisibility(ESlateVisibility::Collapsed);
    BumperPicture=Face;
    auto* Whole=UIRootLayered(WidgetTree,Face,true,[this](const LDUIPaint::FContext& Paint,const UWidget*){PaintBumperWipe(Paint);});
    UCanvasPanelSlot* BumperSlot=Canvas.AddChildToCanvas(Whole);BumperSlot->SetAnchors(FAnchors(0,0,1,1));BumperSlot->SetOffsets(FMargin(0));
    // Over the lobby page; under the in-match menu (5), the rule reference (6) and the confirmation (10), so a stopped room
    // can still be left through the menu.
    BumperSlot->SetZOrder(4);
    Whole->SetVisibility(ESlateVisibility::Collapsed);
    Bumper=Whole;
}

void ULDUIRoot::PaintBumperWipe(const LDUIPaint::FContext& Paint) const
{
    // The HUD's stage change (ULDHUD::PaintMoments): an ink slab behind an orange edge closes from the left, then travels on.
    const double Now=FPlatformTime::Seconds();
    const LDBumper::FWipe Wipe=LDBumper::Wipe(BumperWipeAt<0.?-1.:Now-BumperWipeAt,BumperReleasedAt<0.?-1.:Now-BumperReleasedAt);
    if(!Wipe.bSlabs){return;}
    const FVector2D Size(Paint.Geometry.GetLocalSize());
    const double H=Size.Y,Lean=LDBroadcastPaint::Lean(float(H)),Lead=double(LDBumper::BandWidth[0]),Travel=Size.X+Lean+Lead;
    // One lean for the whole screen; a band is the slice of it between two edges, Y0..Y1 of its height.
    const auto Slab=[&Paint,H,Lean](double X0,double X1,const FLinearColor& Ink,int32 Layer,double Y0=0.,double Y1=-1.)
    {
        const double Bottom=Y1<0.?H:Y1;
        const auto X=[Lean,H](double At,double Y){return At+Lean*(.5-Y/H);};
        Paint.Polygon(Layer,{FVector2D(X(X0,Y0),Y0),FVector2D(X(X1,Y0),Y0),FVector2D(X(X1,Bottom),Bottom),FVector2D(X(X0,Bottom),Bottom)},LDUIPaint::FFill::Solid(Ink));
    };
    // HUD motion batch 3 (bold): front to back a dark lead band, the orange band with a light running down it, a white line and
    // the ink fill, each starting a share after the one before (closing: fast out, slow stop; opening: the fill goes first and
    // the bands trail on its back edge).
    const FLinearColor Inks[LDBumper::Bands]={LDBroadcast::Raised,LDBroadcast::Orange,LDBroadcast::White,LDBroadcast::Ink};
    const bool bOpening=Wipe.Closing>=1.;
    const double Share=bOpening?Wipe.Opening:Wipe.Closing;
    const double Run=FMath::Fmod(Now,.7)/.7;
    for(int32 Band=LDBumper::Bands-1;Band>=0;--Band)
    {
        const double K=LDBumper::BandShare(Share,Band,bOpening);
        const double Width=double(LDBumper::BandWidth[Band]);
        const int32 Layer=Paint.Layer+(LDBumper::Bands-1-Band);
        if(!bOpening)
        {
            if(K<=0.){continue;}
            const double Front=-Lean*.5+Travel*double(LDTween::Ease(LDTween::ECurve::EaseOut,float(K)));
            if(Width<=0.){Slab(-Lean*1.5-Lead,Front,Inks[Band],Layer);}else{Slab(Front-Width,Front,Inks[Band],Layer);}
            if(Band==1){Slab(Front-Width*.7,Front-Width*.3,LDInk::GlassFlare.CopyWithNewOpacity(.7f),Layer,H*Run-90.,H*Run+90.);}
            continue;
        }
        if(K>=1.&&Width>0.){continue;}
        const double Back=-Lean*.5+Travel*double(LDTween::Ease(LDTween::ECurve::EaseOut,float(K)));
        if(Width<=0.){Slab(Back,FMath::Max(Back,Size.X+Lean),Inks[Band],Layer);}
        else
        {
            Slab(Back-Width,Back,Inks[Band],Layer);
            if(Band==1){Slab(Back-Width*.7,Back-Width*.3,LDInk::GlassFlare.CopyWithNewOpacity(.7f),Layer,H*Run-90.,H*Run+90.);}
        }
    }
}

bool ULDUIRoot::IsBumperShown() const
{
    return Bumper&&Bumper->GetVisibility()!=ESlateVisibility::Collapsed;
}

void ULDUIRoot::RefreshBumper(const ALDPlayerController& PC,const ALDGameState* Public,const FLDPublicMatchView* Match)
{
    if(!Bumper){return;}
    const double Now=FPlatformTime::Seconds();
    const ELDMatchPhase Phase=Match?Match->Phase:ELDMatchPhase::Faulted;
    const bool bPlaying=Match&&(Phase==ELDMatchPhase::Rest||Phase==ELDMatchPhase::Development||Phase==ELDMatchPhase::CaptureOpen);
    const bool bOwnLoaded=Match&&PC.OwnerState.Match==Match->Generation;
    // Shown while this client arrives in the room world, while the match starts (also when the start skips straight into
    // R0 between two samples) until this client's own projection is in, while the room returns from the results, and while
    // a room stops; held at least BumperMinHoldSec, then wiped away (LDBumper::FadeSec).
    const bool bStarted=BumperSeenPhase==uint8(ELDMatchPhase::Lobby)&&(Phase==ELDMatchPhase::Starting||bPlaying);
    BumperSeenPhase=Match?uint8(Phase):MAX_uint8;
    FString Status;
    bool bProblem=false;
    bool bWant=false;
    if(!Match){bWant=true;Status=TEXT("正在进房间…");}
    else if(Phase==ELDMatchPhase::Starting){bWant=true;}
    else if(Phase==ELDMatchPhase::Resetting){bWant=true;Status=TEXT("回房间，下一局马上来");}
    else if(Phase==ELDMatchPhase::Closing){bWant=true;bProblem=true;Status=TEXT("房间关了，马上回主菜单。");}
    else if(Phase==ELDMatchPhase::Faulted)
    {
        bWant=true;bProblem=true;
        Status=TEXT("房间出错停了");
    }
    else if(bPlaying&&!bOwnLoaded&&(bStarted||BumperShownAt>=0.)){bWant=true;}
    if(bWant||bStarted)
    {
        if(BumperShownAt<0.)
        {
            BumperShownAt=Now;BumperSeatsKey=0;BumperSeatIds.Reset();BumperSeatLitAt.Reset();
            // A match started from the lobby closes the lobby; any other bumper is simply there.
            BumperWipeAt=bStarted?Now:-1.;
            if(bStarted){LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);}
        }
        BumperReleasedAt=-1.;
    }
    else if(BumperShownAt>=0.&&BumperReleasedAt<0.){BumperReleasedAt=FMath::Max(Now,BumperShownAt+BumperMinHoldSec);}
    const bool bLeaving=BumperReleasedAt>=0.&&Now>=BumperReleasedAt;
    if(bLeaving&&!bBumperLeaving&&bPlaying){LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopOpen);}
    if(bLeaving&&!bBumperLeaving)
    {
        // HUD motion batch 3: where each seat plate stands as the bumper lets go; they fly into the HUD's seat strip.
        BumperPlatesFrom.Reset();bBumperEntered=false;
        for(int32 Seat=0;BumperSeats&&Seat<BumperSeats->GetChildrenCount();++Seat)
        {
            const auto* TileWidth=Cast<USizeBox>(BumperSeats->GetChildAt(Seat));
            const auto* Tile=TileWidth?Cast<UPanelWidget>(TileWidth->GetContent()):nullptr;
            const UWidget* Plate=Tile&&Tile->GetChildrenCount()>0?Tile->GetChildAt(0):nullptr;
            if(!Plate){continue;}
            const FGeometry& At=Plate->GetCachedGeometry();
            if(At.GetLocalSize().X<=1.f){continue;}
            BumperPlatesFrom.Emplace(Seat,FBox2D(At.LocalToAbsolute(FVector2D::ZeroVector),At.LocalToAbsolute(FVector2D(At.GetLocalSize()))));
        }
    }
    bBumperLeaving=bLeaving;
    const double Released=bLeaving?Now-BumperReleasedAt:-1.;
    // The field shows: the HUD's blocks come in one after another, the plates land on the strip and the camera settles in.
    if(Released>=LDBumper::ExitCloseSec&&!bBumperEntered&&bPlaying)
    {
        bBumperEntered=true;
        if(ALDPlayerController* Own=const_cast<ALDPlayerController*>(&PC)){Own->EntryViewAt=Now;}
        if(PC.HUDUI){PC.HUDUI->PlayEntrance(BumperPlatesFrom);}
    }
    if(Released>=LDBumper::FadeSec){BumperShownAt=-1.;BumperReleasedAt=-1.;BumperWipeAt=-1.;bBumperLeaving=false;}
    // Only a faulted room's bumper takes the pointer (for its leave button); every other one lets input through.
    const bool bFaulted=Match&&Phase==ELDMatchPhase::Faulted;
    const ESlateVisibility Through=bFaulted?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::HitTestInvisible;
    const ESlateVisibility Shown=BumperShownAt>=0.?Through:ESlateVisibility::Collapsed;
    if(Bumper->GetVisibility()!=Shown){Bumper->SetVisibility(Shown);}
    if(BumperShownAt<0.){return;}
    const ESlateVisibility Picture=LDBumper::Wipe(BumperWipeAt<0.?-1.:Now-BumperWipeAt,Released).bPicture
        ?Through:ESlateVisibility::Collapsed;
    if(BumperPicture->GetVisibility()!=Picture){BumperPicture->SetVisibility(Picture);}
    const ESlateVisibility Leave=bFaulted?ESlateVisibility::Visible:ESlateVisibility::Collapsed;
    if(BumperLeave&&BumperLeave->GetVisibility()!=Leave){BumperLeave->SetVisibility(Leave);}
    // HUD motion batch 3 (bold): the picture slowly pushes in while it stands, and its title and format lines slide in from the
    // left one after the other as it first shows.
    {
        const double OpenAt=BumperWipeAt<0.?BumperShownAt:BumperWipeAt+LDBumper::CloseSec;
        const float Push=LDBumper::PictureScale(Now-OpenAt);
        if(!FMath::IsNearlyEqual(BumperPicture->GetRenderTransform().Scale.X,Push,.0005f)){BumperPicture->SetRenderScale(FVector2D(Push,Push));}
        const bool bWords=Picture!=ESlateVisibility::Collapsed;
        if(bWords&&!bBumperWordsIn)
        {
            LDMotion::FPresence How;How.From=LDMotion::EFrom::Left;How.Travel=28.f;How.In=.22;How.Shown=BumperHeadline?BumperHeadline->GetVisibility():ESlateVisibility::HitTestInvisible;
            TArray<UWidget*> Lines;
            if(BumperHeadline){Lines.Add(BumperHeadline);}
            if(BumperFormat){Lines.Add(BumperFormat);}
            LDMotion::Stagger(Lines,.06,How);
        }
        bBumperWordsIn=bWords;
    }
    // The roster of this room's current generation: who plays, their seats and kinds.
    const FLDLobbyView* Lobby=Public&&Match&&Public->DemoLobby.Generation==Match->Generation?&Public->DemoLobby:nullptr;
    const int32 Heads=Lobby?Lobby->Members.Num():0;
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    FString Format=Heads>0?FString::Printf(TEXT("%d 人 · %s · 混战"),Heads,LDTerms::Winner):FString(LDTerms::Winner)+TEXT(" · 混战");
    if(Content&&Content->Parameters.TurfWinScore>0){Format+=FString::Printf(TEXT(" · 交够 %lld 枚徽章赢"),int64(Content->Parameters.TurfWinScore));}
    SetLine(BumperFormat,Format);
    SetLine(BumperProblem,Status);
    if(BumperProblem){BumperProblem->SetColorAndOpacity(bProblem?LDBroadcast::Orange:LDBroadcast::Grey);}
    // Each seat's real state: this client loading until its own projection is in (a stopped room loads nothing: 已连接),
    // every other connected human 已连接 (the server sends no per-player load progress), AI ready.
    enum class ESeatState : uint8 {Ready,Loading,Connected};
    TArray<TPair<int32,ESeatState>> Seats;
    uint32 Key=HashCombine(GetTypeHash(Heads),1u);
    if(Lobby)
    {
        for(int32 Seat=0;Seat<Lobby->Members.Num();++Seat)
        {
            const FLDLobbyMember& Member=Lobby->Members[Seat];
            const bool bSelf=PC.OwnerState.ContenderId.IsValid()&&Member.ContenderId==PC.OwnerState.ContenderId;
            const ESeatState State=Member.Kind!=ELDContenderKind::Human?ESeatState::Ready
                :bSelf&&!bFaulted?(bPlaying&&bOwnLoaded?ESeatState::Ready:ESeatState::Loading):ESeatState::Connected;
            Seats.Emplace(Seat,State);
            Key=HashCombine(Key,HashCombine(GetTypeHash(Member.ContenderId),FCrc::StrCrc32(*Member.Name)));
        }
    }
    if(Key!=BumperSeatsKey)
    {
        BumperSeatsKey=Key;
        BumperSeats->ClearChildren();
        BumperSeatStates.Reset();
        TArray<FGuid> Ids;
        TArray<double> LitAt;
        for(const TPair<int32,ESeatState>& Entry:Seats)
        {
            const int32 Seat=Entry.Key;
            const FLDLobbyMember& Member=Lobby->Members[Seat];
            // A seat that stays keeps its light when somebody else comes or goes.
            const int32 Was=BumperSeatIds.IndexOfByKey(Member.ContenderId);
            Ids.Add(Member.ContenderId);
            LitAt.Add(BumperSeatLitAt.IsValidIndex(Was)?BumperSeatLitAt[Was]:-1.);
            auto* Tile=WidgetTree->ConstructWidget<UVerticalBox>();
            auto* Plate=WidgetTree->ConstructWidget<USizeBox>();Plate->SetWidthOverride(52.f);Plate->SetHeightOverride(52.f);
            Plate->SetContent(PaintLayer(WidgetTree,[this,Seat](const LDUIPaint::FContext& Paint)
            {
                // The plate waits dim and turns over into its colours once its seat is in.
                const double Lit=BumperSeatLitAt.IsValidIndex(Seat)?BumperSeatLitAt[Seat]:-1.;
                const double Age=Lit<0.?-1.:FPlatformTime::Seconds()-Lit;
                const double K=LDTween::Progress(Age,.24,LDTween::ECurve::EaseOut);
                const FBox2D Box=BoxOf(Paint);
                const FVector2D Middle=Box.GetCenter();
                const FVector2D Half(Box.GetExtent().X*FMath::Max(.04,FMath::Abs(1.-2.*K)),Box.GetExtent().Y);
                LDBroadcastPaint::SeatPlate(Paint.WithOpacity(K>=.5?1.f:.3f),Paint.Layer,FBox2D(Middle-Half,Middle+Half),Seat);
                LDFx::Burst(Paint,Paint.Layer+4,Box,LDBroadcast::SeatInk(uint8(Seat)),Age-.1,1.5f);
            }));
            Tile->AddChildToVerticalBox(Plate)->SetHorizontalAlignment(HAlign_Left);
            Tile->AddChildToVerticalBox(LDWidgets::Fit(WidgetTree,DesignText(Member.Name,22.f,LDBroadcast::White,LDUIFonts::ERole::Strong)))->SetPadding(FMargin(0,10,0,0));
            UTextBlock* Words=DesignText(FString(),18.f,LDBroadcast::Grey,LDUIFonts::ERole::Body);
            BumperSeatStates.Add(Words);
            Tile->AddChildToVerticalBox(Words)->SetPadding(FMargin(0,2,0,0));
            auto* TileWidth=WidgetTree->ConstructWidget<USizeBox>();TileWidth->SetWidthOverride(150.f);TileWidth->SetContent(Tile);
            BumperSeats->AddChildToHorizontalBox(TileWidth)->SetPadding(FMargin(0,0,24,0));
        }
        BumperSeatIds=MoveTemp(Ids);
        BumperSeatLitAt=MoveTemp(LitAt);
    }
    // The states as they change, each on its own plate: the seats already in light up one after the other once the picture is
    // there, the own one when this client has loaded.
    const double OpenAt=BumperWipeAt<0.?BumperShownAt:BumperWipeAt+LDBumper::CloseSec;
    for(const TPair<int32,ESeatState>& Entry:Seats)
    {
        const int32 Seat=Entry.Key;
        if(!BumperSeatStates.IsValidIndex(Seat)||!BumperSeatLitAt.IsValidIndex(Seat)){continue;}
        const bool bReady=Entry.Value==ESeatState::Ready;
        UTextBlock* Words=BumperSeatStates[Seat];
        SetLine(Words,bReady?TEXT("就绪"):Entry.Value==ESeatState::Loading?TEXT("载入中"):TEXT("已连接"));
        const FSlateColor StateInk(bReady?LDBroadcast::SeatInk(uint8(Seat)):LDBroadcast::Grey);
        if(Words->GetColorAndOpacity()!=StateInk){Words->SetColorAndOpacity(StateInk);}
        if(BumperSeatLitAt[Seat]<0.&&Entry.Value!=ESeatState::Loading){BumperSeatLitAt[Seat]=FMath::Max(Now,OpenAt+.1+.07*double(Seat));}
    }
}

const FLDDemoContentDefinitions* ULDUIRoot::ResultDefinitions()
{
    if(!bResultContentTried)
    {
        bResultContentTried=true;
        FString Error;
        if(!LDDemoEntry::LoadRuntimeContent(ResultContent,Error)||!ResultContent)
        {
            ResultContent.Reset();
            UE_LOG(LogLDUI,Warning,TEXT("LD_RESULT_BUILD_CONTENT_UNAVAILABLE %s"),*Error);
        }
    }
    return ResultContent?&ResultContent->Get():nullptr;
}

void ULDUIRoot::ResetLobbyStage()
{
    if(LobbyStage){LobbyStage->ClearChildren();}
    LobbySeats.Reset();
    for(FLDLobbyPlace& Ghost:LobbyGhosts){Ghost=FLDLobbyPlace();}
    LobbySeatsGeneration=0;
    SeenGuestsReady=INDEX_NONE;bSeenAllReady=false;
    MeterTickAt=-1.;AllReadyAt=-1.;ReadySwapAt=-1.;
}

void ULDUIRoot::RebuildRoster(const ALDGameState& Public,const FGuid& Self,bool bHost)
{
    // The group photo (approved candidate C). The own member stands in the middle and the largest; the others alternate right
    // and left of it in seat order, each step out a little smaller and dimmer and further back. The Host also sees up to two
    // dashed 「+ AI」 places at the ends while another opponent fits. Under each figure a leaning plate names it: the seat ink
    // for the Host and a ready guest (已准备), dark for a guest not ready and for AI; the own plate wears the orange rule. The
    // floor fades every figure's feet to ink, and a member's last build (when one is public) sits on that floor over the plate.
    // Every member keeps its widgets while it stays: only what changed is built again, a newcomer lands, a leaver fades and the
    // others glide to their new places (AnimateLobby).
    const FLDLobbyView& Lobby=Public.DemoLobby;
    if(LobbySeatsGeneration!=Lobby.Generation){ResetLobbyStage();LobbySeatsGeneration=Lobby.Generation;}
    const bool bFirst=LobbySeats.IsEmpty();
    const bool bHasPrevious=Lobby.PreviousResultId.IsValid();
    const bool bPreviousReady=bHasPrevious&&Public.MatchResult.ResultId==Lobby.PreviousResultId
        &&Public.MatchResult.Generation>0&&Public.MatchResult.Generation<Lobby.Generation;
    const int32 Members=FMath::Min(Lobby.Members.Num(),int32(LDMatchLifecycle::MaxContenders));
    const bool bCanAddAI=bHost&&!Lobby.PracticeSelected&&Lobby.Ruleset!=ELDRuleset::Brawl&&Lobby.AICount<LDMatchLifecycle::MaxOpponents&&Members<LDMatchLifecycle::MaxContenders;
    const double Now=FPlatformTime::Seconds();
    // The line from left to right: seat indices, INDEX_NONE for a 「+ AI」 place.
    int32 Centre=Lobby.Members.IndexOfByPredicate([&Self](const FLDLobbyMember& Member){return Self.IsValid()&&Member.ContenderId==Self;});
    if(Centre==INDEX_NONE||Centre>=Members){Centre=0;}
    TArray<int32> Line;
    if(Members>0){Line.Add(Centre);}
    bool bRight=true;
    for(int32 Seat=0;Seat<Members;++Seat)
    {
        if(Seat==Centre){continue;}
        if(bRight){Line.Add(Seat);}else{Line.Insert(Seat,0);}
        bRight=!bRight;
    }
    const int32 Ghosts=bCanAddAI?FMath::Min(2,int32(LDMatchLifecycle::MaxContenders)-Members):0;
    if(Ghosts>=1){Line.Add(INDEX_NONE);}
    if(Ghosts>=2){Line.Insert(INDEX_NONE,0);}
    const int32 CentreAt=Line.IndexOfByKey(Centre);
    // The feet line and the spread across the stage (fractions of its width).
    constexpr float FeetLift=275.f;
    const float Step=Line.Num()>1?FMath::Min(.14f,.86f/float(Line.Num()-1)):0.f;
    // A place's holder: made once, then only moved. It scales about the point it stands on.
    const auto Put=[this](TWeakObjectPtr<USizeBox>& Holder,float X,float Y,FVector2D Align,int32 Z)->USizeBox*
    {
        if(!Holder.IsValid())
        {
            Holder=WidgetTree->ConstructWidget<USizeBox>();
            Holder->SetRenderTransformPivot(Align);
            LobbyStage->AddChildToCanvas(Holder.Get())->SetAutoSize(true);
        }
        if(auto* Placed=Cast<UCanvasPanelSlot>(Holder->Slot))
        {
            Placed->SetAnchors(FAnchors(X,1.f));Placed->SetAlignment(Align);Placed->SetPosition(FVector2D(0.f,Y));Placed->SetZOrder(Z);
        }
        return Holder.Get();
    };
    const auto MoveTo=[Now](FLDLobbyPlace& Place,float X,float Height)
    {
        if(FMath::IsNearlyEqual(Place.X,X)&&FMath::IsNearlyEqual(Place.Height,Height)){return;}
        // Turning round mid-way goes on from where it is.
        const float Along=LDTween::Progress(Now-Place.MovedAt,LobbySlideSec,LDTween::ECurve::EaseOut);
        Place.FromX=FMath::Lerp(Place.FromX,Place.X,Along);Place.FromHeight=FMath::Lerp(Place.FromHeight,Place.Height,Along);
        Place.X=X;Place.Height=Height;Place.MovedAt=Now;
    };
    const auto StandAt=[](FLDLobbyPlace& Place,float X,float Height){Place.X=Place.FromX=X;Place.Height=Place.FromHeight=Height;};
    // The floor: the figures' feet fade into ink a little above the feet line (over the figures, under the plates).
    if(LobbyStage->GetChildrenCount()==0)
    {
        UCanvasPanelSlot* FloorSlot=LobbyStage->AddChildToCanvas(PaintLayer(WidgetTree,[FeetLift](const LDUIPaint::FContext& Paint)
        {
            const FVector2D Size(Paint.Geometry.GetLocalSize());
            const double Feet=Size.Y-FeetLift;
            Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(0.,Feet-110.),FVector2D(Size.X,Feet)),0.f,
                LDUIPaint::FFill::Linear(180.f,{{0.f,LDBroadcast::Ink.CopyWithNewOpacity(0.f)},{1.f,LDBroadcast::Ink}}));
            Paint.Shape(Paint.Layer,LDUIPaint::EShape::Rounded,FBox2D(FVector2D(0.,Feet),Size),0.f,LDUIPaint::FFill::Solid(LDBroadcast::Ink));
        }));
        FloorSlot->SetAnchors(FAnchors(0,0,1,1));FloorSlot->SetOffsets(FMargin(0));FloorSlot->SetZOrder(100);
    }
    for(FLDLobbyPlace& Place:LobbySeats)
    {
        const bool bStays=Lobby.Members.ContainsByPredicate([&Place](const FLDLobbyMember& Member){return Member.ContenderId==Place.Member;});
        if(Place.LeftAt<0.&&!bStays){Place.LeftAt=Now;}
    }
    const FLinearColor Dash=LDInk::DashRule;
    bool bGhostShown[2]={false,false};
    int32 Newcomers=0;
    for(int32 Index=0;Index<Line.Num();++Index)
    {
        const float X=.5f+(float(Index)-float(Line.Num()-1)*.5f)*Step;
        const int32 Away=FMath::Abs(Index-CentreAt);
        const int32 Seat=Line[Index];
        if(Seat==INDEX_NONE)
        {
            // The right end's place and the left end's, each kept and only shown, hidden or moved.
            const int32 Side=Index==0&&Ghosts>=2?1:0;
            bGhostShown[Side]=true;
            FLDLobbyPlace& Ghost=LobbyGhosts[Side];
            if(Ghost.Figure.IsValid()&&LDMotion::IsShown(Ghost.Figure->GetContent())){MoveTo(Ghost,X,360.f);}else{StandAt(Ghost,X,360.f);}
            USizeBox* Holder=Put(Ghost.Figure,X,-FeetLift,FVector2D(.5f,1.f),105);
            if(!Holder->GetContent())
            {
                ULDCommandButton* AddAI=MakeButton(TEXT("+ AI"),FName(*FString::Printf(TEXT("SeatAddAI%d"),Side)),[this]()
                {
                    auto* Owner=Cast<ALDPlayerController>(GetOwningPlayer());
                    const auto* State=GetWorld()->GetGameState<ALDGameState>();
                    if(Owner&&State){Owner->SetDemoAICount(uint8(FMath::Min(int32(State->DemoLobby.AICount)+1,int32(LDMatchLifecycle::MaxOpponents))));}
                });
                LDWidgets::SetLook(AddAI,LDUIPaint::EButton::Ghost);
                if(UTextBlock* Caption=Cast<UTextBlock>(AddAI->GetContent())){Caption->SetFont(LDUIFonts::Font(LDUIFonts::ERole::Strong,DesignPx(26.f)));Caption->SetColorAndOpacity(LDBroadcast::Grey);}
                TWeakObjectPtr<ULDCommandButton> Weak(AddAI);
                auto* Hole=WidgetTree->ConstructWidget<UOverlay>();
                UOverlaySlot* Edge=Hole->AddChildToOverlay(PaintLayer(WidgetTree,[Weak,Dash](const LDUIPaint::FContext& Paint)
                {
                    const bool bHot=Weak.IsValid()&&(Weak->IsHovered()||Weak->HasKeyboardFocus());
                    const FBox2D Box=BoxOf(Paint);
                    LDBroadcastPaint::Block(Paint,Paint.Layer,Box,LDBroadcast::Ink.CopyWithNewOpacity(.35f));
                    Paint.DashedEdge(Paint.Layer+1,LDUIPaint::EShape::Rounded,LDUIPaint::Grow(Box,-2.f),0.f,bHot?LDBroadcast::White:Dash,3.f,10.f,6.f);
                }));
                Edge->SetHorizontalAlignment(HAlign_Fill);Edge->SetVerticalAlignment(VAlign_Fill);
                UOverlaySlot* Press=Hole->AddChildToOverlay(AddAI);Press->SetHorizontalAlignment(HAlign_Fill);Press->SetVerticalAlignment(VAlign_Fill);
                Hole->SetVisibility(ESlateVisibility::Collapsed);
                Holder->SetWidthOverride(150.f);Holder->SetHeightOverride(360.f);Holder->SetContent(Hole);
            }
            continue;
        }
        const FLDLobbyMember& Member=Lobby.Members[Seat];
        const bool bMine=Self.IsValid()&&Member.ContenderId==Self;
        const bool bHuman=Member.Kind==ELDContenderKind::Human;
        const FLinearColor Ink=LDBroadcast::SeatInk(uint8(Seat));
        // The figure: the seat's hooper, taller toward the middle, dimmer toward the edges.
        // The middle head stays well under the top bar and its links. The portrait's cut-out ends about 12% above
        // its bottom edge, so the picture drops by that much to put the cut on the feet line, under the solid floor.
        const float Height=FMath::Max(640.f,760.f-30.f*float(Away));
        FLDLobbyPlace* Found=LobbySeats.FindByPredicate([&Member](const FLDLobbyPlace& Place){return Place.LeftAt<0.&&Place.Member==Member.ContenderId;});
        if(Found){MoveTo(*Found,X,Height);}
        else
        {
            Found=&LobbySeats.AddDefaulted_GetRef();
            Found->Member=Member.ContenderId;Found->bReady=Member.Ready;
            StandAt(*Found,X,Height);
            // Several at once land one after the other, all within a fifth of a second.
            if(!bFirst){Found->LandAt=Now+FMath::Min(.2,.06*double(Newcomers++));}
        }
        FLDLobbyPlace& Each=*Found;
        if(Member.Ready!=Each.bReady){Each.ReadyAt=Member.Ready?Now:-1.;Each.bReady=Member.Ready;}
        USizeBox* Figure=Put(Each.Figure,X,-FeetLift+Height*.12f,FVector2D(.5f,1.f),50-Away*5);
        const uint32 FigureKey=uint32(Seat*64+Away+1);
        if(Each.FigureKey!=FigureKey)
        {
            Each.FigureKey=FigureKey;
            if(UTexture2D* Portrait=LoadObject<UTexture2D>(nullptr,*LDUIBackgrounds::SeatAsset(Seat)))
            {
                // Platform dimensions can belong to the placeholder while the portrait is compiling on its first load.
                const FIntPoint Imported=Portrait->GetImportedSize();
                const FVector2D Native=Imported.X>0&&Imported.Y>0?FVector2D(Imported):FVector2D(2,3);
                // Set the brush size before the Slate widget exists so the first layout uses the portrait proportions.
                FSlateBrush Portrayed;Portrayed.SetResourceObject(Portrait);Portrayed.ImageSize=Native*(Height/Native.Y);
                auto* Picture=WidgetTree->ConstructWidget<UImage>();Picture->SetBrush(Portrayed);
                const float Light=Away==0?1.f:Away==1?.92f:.8f;
                Picture->SetColorAndOpacity(FLinearColor(Light,Light,Light));
                Figure->SetContent(Picture);
            }
            else{UE_LOG(LogLDUI,Warning,TEXT("LD_LOBBY_SEAT_PORTRAIT_MISSING seat=%d"),Seat);}
        }
        // The last build this member ended the previous match with, on the floor over the plate.
        const FLDResultRow* Row=bHasPrevious?LDCapture::PreviousLobbyResult(Public.MatchResult,Lobby,Member):nullptr;
        constexpr uint32 PreviousOnItsWay=1u;
        const uint32 PreviousKey=Row?(HashCombine(GetTypeHash(Public.MatchResult.ResultId),GetTypeHash(Public.MatchResult.ResultSerial))|2u)
            :bHasPrevious&&!bPreviousReady?PreviousOnItsWay:0u;
        if(Each.PreviousKey!=PreviousKey)
        {
            UWidget* Build=nullptr;
            if(Row){Build=LDResultBuild::Make(WidgetTree,Row->Build,ResultDefinitions(),180.f,40.f,AppliedTextScale);}
            else if(PreviousKey==PreviousOnItsWay)
            {
                // Its place, with light crossing it until the result is here.
                Build=RootPainted(WidgetTree,DesignText(TEXT("上局构筑同步中…"),15.f,LDBroadcast::Grey,LDUIFonts::ERole::Body),FMargin(12,10),
                    [](const LDUIPaint::FContext& Paint){LDFx::Waiting(Paint,Paint.Layer,BoxOf(Paint),FPlatformTime::Seconds());});
            }
            UWidget* Fitted=nullptr;
            if(Build){Fitted=LDWidgets::Fit(WidgetTree,Build);}
            Put(Each.Previous,X,-FeetLift-8.f,FVector2D(.5f,1.f),110)->SetContent(Fitted);
            if(Fitted&&Each.PreviousKey==PreviousOnItsWay){LDMotion::Enter(Fitted,UIRootHow(LDMotion::EFrom::Below,10.f));}
            Each.PreviousKey=PreviousKey;
        }
        else if(Each.Previous.IsValid()){Put(Each.Previous,X,-FeetLift-8.f,FVector2D(.5f,1.f),110);}
        // The plate: the name and, under it, who this is (你 · 房主, 已准备 ✓, 未准备, AI).
        enum class EPlate : uint8 {Ready,Waiting,Host,AI};
        const EPlate Kind=Member.Host?EPlate::Host:!bHuman?EPlate::AI:Member.Ready?EPlate::Ready:EPlate::Waiting;
        USizeBox* Plate=Put(Each.Plate,X,-FeetLift+14.f,FVector2D(.5f,0.f),120);
        // A plate never grows past its share of the line, so neighbours' plates do not overlap (the name shrinks instead).
        Plate->SetMinDesiredWidth(172.f);Plate->SetMaxDesiredWidth(Line.Num()>1?FMath::Max(150.f,1920.f*Step-18.f):600.f);
        const uint32 PlateKey=HashCombine(FCrc::StrCrc32(*Member.Name),
            uint32(Seat)*64u+uint32(Kind)+(bMine?8u:0u)+(Away==0?16u:0u)+(Member.Ready?32u:0u))|1u;
        if(Each.PlateKey==PlateKey){continue;}
        Each.PlateKey=PlateKey;
        auto* Words=WidgetTree->ConstructWidget<UVerticalBox>();
        UTextBlock* NameLine=DesignText(bMine?Member.Name+TEXT(" · 你"):Member.Name,Away==0?26.f:22.f,bMine?LDAstra::Ink:LDAstra::Linen,LDUIFonts::ERole::Strong);
        Words->AddChildToVerticalBox(LDWidgets::Fit(WidgetTree,NameLine))->SetHorizontalAlignment(HAlign_Center);
        const FString State=Kind==EPlate::Host?FString(TEXT("房主")):Kind==EPlate::Ready?FString(TEXT("已准备 ✓")):Kind==EPlate::Waiting?FString(TEXT("未准备")):FString(TEXT("AI"));
        Words->AddChildToVerticalBox(DesignText(State,17.f,bMine?LDAstra::Slate:Kind==EPlate::Ready?LDAstra::Mint:LDAstra::Muted,LDUIFonts::ERole::Strong))->SetHorizontalAlignment(HAlign_Center);
        Plate->SetContent(RootPainted(WidgetTree,Words,FMargin(22.f,8.f,18.f,8.f),[Ink,bMine,ChangedAt=Now,ReadyAt=Each.ReadyAt](const LDUIPaint::FContext& Paint)
        {
            const FBox2D Box=BoxOf(Paint);
            const double At=FPlatformTime::Seconds();
            LDBroadcastPaint::Block(Paint,Paint.Layer,Box,bMine?LDAstra::Linen:LDAstra::Ink);
            // Getting ready: the seat's ink sweeps the whole plate from the left and sinks back into the line at its side.
            if(ReadyAt>=0.&&At-ReadyAt<.7)
            {
                const double Across=LDTween::Progress(At-ReadyAt,.2,LDTween::ECurve::EaseOut);
                const float Stay=1.f-LDTween::Progress(At-ReadyAt-.32,.38,LDTween::ECurve::EaseOut);
                LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(Box.Min,FVector2D(FMath::Lerp(Box.Min.X,Box.Max.X,Across),Box.Max.Y)),Ink.CopyWithNewOpacity(.85f*Stay));
                LDFx::Burst(Paint,Paint.Layer+2,Box,Ink,At-ReadyAt-.16,1.25f);
                // B6: two slanted bolts close over the plate's ends in 180 ms (the latch), then one sheen runs across.
                const double Latch=LDTween::Progress(At-ReadyAt,.18,LDTween::ECurve::EaseOut);
                const float Bolt=FMath::Min(Box.GetSize().Y*.9f,22.f)*float(Latch);
                const float H=float(Box.GetSize().Y),Lean=H*.35f;
                for(const int32 Side:{-1,1})
                {
                    const float Edge=Side<0?float(Box.Min.X):float(Box.Max.X);
                    const float Inner=Edge-float(Side)*Bolt;
                    TArray<FVector2D> Wedge={FVector2D(Edge,Box.Min.Y),FVector2D(Inner+Lean*.5f,Box.Min.Y),FVector2D(Inner-Lean*.5f,Box.Max.Y),FVector2D(Edge,Box.Max.Y),FVector2D(Edge,Box.Min.Y)};
                    Paint.Stroke(Paint.Layer+3,Wedge,LDBroadcast::White.CopyWithNewOpacity(.8f*Stay),2.f);
                }
                LDFx::Sheen(Paint,Paint.Layer+3,Box,At-ReadyAt-.18,LDBroadcast::White.CopyWithNewOpacity(.5f));
            }
            const float Wipe=LDTween::Progress(At-ChangedAt,LDBroadcast::SlideIn,LDTween::ECurve::EaseOut);
            Paint.Line(Paint.Layer+1,{14,10},{10,10+20*Wipe},Ink,7);
        }));
        if(UOverlaySlot* WordsSlot=Cast<UOverlaySlot>(Words->Slot)){WordsSlot->SetHorizontalAlignment(HAlign_Center);WordsSlot->SetVerticalAlignment(VAlign_Center);}
    }
    for(int32 Side=0;Side<2;++Side)
    {
        if(LobbyGhosts[Side].Figure.IsValid())
        {LDMotion::Present(LobbyGhosts[Side].Figure->GetContent(),bGhostShown[Side],UIRootHow(LDMotion::EFrom::Small,0.f));}
    }
    LobbyStage->ForceLayoutPrepass();
}

void ULDUIRoot::AnimateLobby(double Now)
{
    if(!LobbyStage){return;}
    const double Width=FVector2D(LobbyStage->GetCachedGeometry().GetLocalSize()).X;
    const auto Show=[](USizeBox* Part,FVector2D Offset,float Opacity,float Scale=1.f)
    {
        if(!Part){return;}
        LDTween::SetTranslation(Part,Offset);LDTween::SetOpacity(Part,Opacity);LDTween::SetScale(Part,Scale);
    };
    for(int32 Index=LobbySeats.Num()-1;Index>=0;--Index)
    {
        const FLDLobbyPlace& Each=LobbySeats[Index];
        if(Each.LeftAt>=0.&&Now-Each.LeftAt>=LobbyLeaveSec)
        {
            for(USizeBox* Part:{Each.Figure.Get(),Each.Plate.Get(),Each.Previous.Get()}){if(Part){Part->RemoveFromParent();}}
            LobbySeats.RemoveAt(Index);
            continue;
        }
        const float Stay=Each.LeftAt<0.?1.f:1.f-LDTween::Progress(Now-Each.LeftAt,LobbyLeaveSec,LDTween::ECurve::EaseOut);
        // A newcomer drops onto its feet, then its plate slides in under it.
        const double Landed=Each.LandAt<0.?10.:Now-Each.LandAt;
        const double Drop=1.-double(LDTween::Progress(Landed,LobbyLandSec,LDTween::ECurve::Back));
        const float Seen=LDTween::Progress(Landed,.1,LDTween::ECurve::EaseOut)*Stay;
        const float Tag=LDTween::Progress(Landed-.1,LobbyPlateSec,LDTween::ECurve::EaseOut);
        // Getting ready is a small hop.
        const double HopAge=Each.ReadyAt<0.?1.:(Now-Each.ReadyAt)/.3;
        const double Hop=HopAge>=0.&&HopAge<1.?FMath::Sin(HopAge*UE_DOUBLE_PI):0.;
        const float Moved=LDTween::Progress(Now-Each.MovedAt,LobbySlideSec,LDTween::ECurve::EaseOut);
        const double Along=double(Each.FromX-Each.X)*Width*double(1.f-Moved);
        const float Grown=Each.Height>0.f?FMath::Lerp(Each.FromHeight/Each.Height,1.f,Moved):1.f;
        Show(Each.Figure.Get(),FVector2D(Along,-110.*Drop-22.*Hop+30.*double(1.f-Stay)),Seen,Grown);
        Show(Each.Plate.Get(),FVector2D(Along-70.*double(1.f-Tag),-6.*Hop),Tag*Stay);
        Show(Each.Previous.Get(),FVector2D(Along,0.),Tag*Stay);
    }
    for(const FLDLobbyPlace& Ghost:LobbyGhosts)
    {
        const float Moved=LDTween::Progress(Now-Ghost.MovedAt,LobbySlideSec,LDTween::ECurve::EaseOut);
        Show(Ghost.Figure.Get(),FVector2D(double(Ghost.FromX-Ghost.X)*Width*double(1.f-Moved),0.),1.f);
    }
}

void ULDUIRoot::SetFrontendPage(bool bStart)
{
    bStartPage=bStart;
    // Forward goes in from the right as the menu leaves to the left; 返回 turns both round.
    LDMotion::Present(HomePage,!bStart,UIRootHow(LDMotion::EFrom::Left,28.f));
    LDMotion::Present(StartPage,bStart,UIRootHow(LDMotion::EFrom::Right,28.f));
    PresentFrontend();
    if(ULDStartPageDraft* Draft=StartDraft()){Draft->bStartPage=bStart;}
    UpdateStartControls();
}

void ULDUIRoot::PresentFrontend()
{
    const bool bBase=!bFrontendHidden&&!bCodexOpen&&!bHowToOpen;
    LDMotion::Present(FrontendPage,bBase,UIRootHow(LDMotion::EFrom::Left,24.f));
    const auto* Instance=GetGameInstance<ULDGameInstance>();
    for(UWidget* Corner:FrontendCorners)
    {
        // The start content has no room for the menu's links and its patch; the reconnect card lives while its match does.
        const bool bHere=!(bStartPage&&(Corner==FrontLinks.Get()||Corner==HomePatch.Get()))&&(Corner!=ReconnectCard.Get()||(Instance&&Instance->CanReconnect()));
        // A corner that is a button (the reconnect card) takes clicks; the others only let their own buttons take them.
        const bool bCard=Cast<UButton>(Corner)!=nullptr;
        LDMotion::Present(Corner,bBase&&bHere,UIRootHow(bCard?LDMotion::EFrom::Right:LDMotion::EFrom::Nowhere,bCard?60.f:0.f,
            bCard?ESlateVisibility::Visible:ESlateVisibility::SelfHitTestInvisible));
    }
}

void ULDUIRoot::PlayFrontIntro()
{
    // The title settles first, then the menu's items come in from the left one after the other, the corners last. They take
    // input from the start.
    TArray<UWidget*> Items;
    if(StartButton){Items.Add(StartButton->GetParent());}
    for(ULDCommandButton* Item:HomeItems){if(Item!=StartButton.Get()){Items.Add(Item);}}
    for(ULDCommandButton* Item:CornerItems){Items.Add(Item);}
    if(HomePatch){Items.Add(HomePatch);}
    TArray<UWidget*> All=Items;
    All.Add(FrontendLogo);All.Add(ReconnectCard);
    // The first tick comes before the first paint, when nothing can move yet: they wait unseen for that one frame.
    const bool bPainted=FVector2D(GetCachedGeometry().GetLocalSize()).X>0.;
    for(UWidget* Each:All){LDTween::SetOpacity(Each,bPainted?1.f:0.f);}
    if(!bPainted){return;}
    bFrontIntro=false;
    LDMotion::Enter(FrontendLogo,UIRootHow(LDMotion::EFrom::Above,44.f,ESlateVisibility::SelfHitTestInvisible,.32));
    LDMotion::FPresence Item=UIRootHow(LDMotion::EFrom::Left,48.f,ESlateVisibility::SelfHitTestInvisible,.24);
    Item.Delay=.16;
    LDMotion::Stagger(Items,.055,Item,.4);
    LDMotion::FPresence Card=UIRootHow(LDMotion::EFrom::Right,140.f,ESlateVisibility::Visible,.3);
    Card.Delay=.4;
    LDMotion::Enter(ReconnectCard,Card);
}

void ULDUIRoot::PaintItemRule(const LDUIPaint::FContext& Paint,const UWidget* Layer) const
{
    const ULDCommandButton* Hot=nullptr;
    if(!bFrontendHidden&&!bCodexOpen&&!bHowToOpen&&Confirm==ELDRootConfirm::None)
    {
        const auto Seek=[&Hot](const TArray<TObjectPtr<ULDCommandButton>>& Items)
        {for(const ULDCommandButton* Item:Items){if(Item&&Item->IsHovered()&&Item->GetIsEnabled()){Hot=Item;}}};
        if(!bStartPage){Seek(HomeItems);}
        Seek(CornerItems);
    }
    constexpr double GlideSec=.14,LeaveSec=.12;
    const double Now=FPlatformTime::Seconds();
    if(Hot)
    {
        const FBox2D Item=UIRootPlace(Layer,Hot);
        const FBox2D Under(FVector2D(Item.Min.X,Item.Max.Y+7.),FVector2D(Item.Max.X,Item.Max.Y+12.));
        if(RuleOn.Get()!=Hot)
        {
            // From the item it was just under, or else drawn out from the left.
            const bool bGlides=RuleSeenAt>=0.&&Now-RuleSeenAt<.3&&RuleLast.bIsValid;
            RuleFrom=bGlides?RuleLast:FBox2D(Under.Min,FVector2D(Under.Min.X,Under.Max.Y));
            RuleOn=Hot;RuleAt=Now;
        }
        const double T=LDTween::Progress(Now-RuleAt,GlideSec,LDTween::ECurve::EaseOut);
        RuleLast=FBox2D(FMath::Lerp(RuleFrom.Min,Under.Min,T),FMath::Lerp(RuleFrom.Max,Under.Max,T));
        RuleSeenAt=Now;
        LDBroadcastPaint::Block(Paint,Paint.Layer,RuleLast,LDBroadcast::White);
        return;
    }
    RuleOn.Reset();
    if(RuleSeenAt<0.||Now-RuleSeenAt>=LeaveSec||!RuleLast.bIsValid){return;}
    const double Gone=LDTween::Progress(Now-RuleSeenAt,LeaveSec,LDTween::ECurve::EaseIn);
    LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FVector2D(FMath::Lerp(RuleLast.Min.X,RuleLast.Max.X,Gone),RuleLast.Min.Y),RuleLast.Max),LDBroadcast::White);
}

void ULDUIRoot::RefuseStart(ELDFrontendAttempt Kind,bool bName)
{
    const UEditableTextBox* Typed=bName?NameBox.Get():AddressBox.Get();
    StartFaultKind=Kind;bStartFaultName=bName;bStartFaultDue=true;
    StartFaultAt=FPlatformTime::Seconds();
    StartFaultText=Typed?Typed->GetText().ToString():FString();
}

void ULDUIRoot::TickStartFault()
{
    if(StartFaultAt<0.){return;}
    const double Now=FPlatformTime::Seconds();
    const bool bJoin=StartFaultKind==ELDFrontendAttempt::Join;
    if(bStartFaultDue)
    {
        // A failed travel reloads this map, so the field may not have been drawn yet: the knock waits until it can be seen.
        UWidget* Field=bStartFaultName?NameField.Get():bJoin?AddressField.Get():static_cast<UWidget*>(HostButton->GetParent());
        if(Field&&LDMotion::IsShown(StartPage)&&FVector2D(Field->GetCachedGeometry().GetLocalSize()).X>0.)
        {
            bStartFaultDue=false;StartFaultAt=Now;
            LDMotion::Shake(Field,10.f,.38);
            LDWidgets::PlayCue(this,ELDAudioCue::UIReject);
        }
        else if(Now-StartFaultAt>3.){StartFaultAt=-1.;}
        return;
    }
    // The line goes once its cause may be gone: another attempt, another text, another page.
    const UEditableTextBox* Typed=bStartFaultName?NameBox.Get():bJoin?AddressBox.Get():nullptr;
    if(!bStartPage||AppliedAttempt!=ELDFrontendAttempt::None||(Typed&&!Typed->GetText().ToString().Equals(StartFaultText,ESearchCase::CaseSensitive)))
    {StartFaultAt=-1.;}
}

void ULDUIRoot::PaintStartFault(const LDUIPaint::FContext& Paint) const
{
    if(StartFaultAt<0.||bStartFaultDue){return;}
    const FBox2D Box=BoxOf(Paint);
    const double Across=LDTween::Progress(FPlatformTime::Seconds()-StartFaultAt,.16,LDTween::ECurve::EaseOut);
    LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FVector2D(Box.Min.X,Box.Max.Y-4.),FVector2D(FMath::Lerp(Box.Min.X,Box.Max.X,Across),Box.Max.Y)),LDBroadcast::LiveRed);
}

void ULDUIRoot::PaintStartAction(const LDUIPaint::FContext& Paint,ELDFrontendAttempt Kind) const
{
    if(AppliedAttempt!=Kind)
    {
        if(Kind==ELDFrontendAttempt::Host&&StartFaultKind==Kind&&!bStartFaultName){PaintStartFault(Paint);}
        return;
    }
    // The button is the progress: light keeps crossing it over a run along its lower edge.
    const FBox2D Box=BoxOf(Paint);
    const double Turn=FMath::Fmod(FPlatformTime::Seconds(),1.15)/1.15;
    LDFx::Band(Paint,Paint.Layer,Box,float(Turn)*1.6f-.3f,float(Box.GetSize().X)*.26f,LDAstra::Hot.CopyWithNewOpacity(.6f),false);
    const double Wide=Box.GetSize().X,From=FMath::Clamp(Turn*1.35-.35,0.,1.),To=FMath::Clamp(Turn*1.35,0.,1.);
    LDBroadcastPaint::Block(Paint,Paint.Layer+1,FBox2D(FVector2D(Box.Min.X,Box.Max.Y-5.),Box.Max),LDBroadcast::Ink.CopyWithNewOpacity(.5f));
    LDBroadcastPaint::Block(Paint,Paint.Layer+2,FBox2D(FVector2D(Box.Min.X+Wide*From,Box.Max.Y-5.),FVector2D(Box.Min.X+Wide*To,Box.Max.Y)),LDBroadcast::White);
}

void ULDUIRoot::ShowStartPage(bool bShow)
{
    ULDStartPageDraft* Draft=StartDraft();
    if(!MainMenu||bShow==bStartPage||(Draft&&Draft->Attempt!=ELDFrontendAttempt::None)){return;}
    // Starting a game puts 怎么玩 away (and counts as seen).
    if(bShow){CloseHowTo();}
    if(Draft){Draft->Notice.Reset();Draft->NoticeFor=ELDFrontendAttempt::None;}
    SetFrontendPage(bShow);
    if(!bShow){StartButton->SetKeyboardFocus();return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(NameBox->GetText().IsEmpty()&&PC&&PC->Controls){NameBox->SetText(FText::FromString(PC->Controls->PlayerName));}
    SelectStartTab(Draft&&Draft->bJoinTab);
}

void ULDUIRoot::OpenCodex()
{
    if(!CodexPage||bCodexOpen){return;}
    CloseHowTo();
    TArray<FLDChainCodexEntry> Entries=LDChainCodex::Load();
    Entries.Sort([](const FLDChainCodexEntry& A,const FLDChainCodexEntry& B){return A.FirstSeenUnix>B.FirstSeenUnix;});
    CodexRows->ClearChildren();
    CodexFlips.Reset();
    // Chains found since the page was last open turn over from a hole, newest first.
    ULDStartPageDraft* Seen=StartDraft();
    const int64 SeenUnix=Seen?Seen->CodexSeenUnix:MAX_int64;
    if(Seen){Seen->CodexSeenUnix=FDateTime::UtcNow().ToUnixTimestamp();}
    CodexCount->SetText(FText::FromString(FString::FromInt(Entries.Num())));
    const float Scale=AppliedTextScale;
    const auto Tile=[this](UWidget* Child)
    {
        return RootPainted(WidgetTree,Child,FMargin(26,22,26,22),[](const LDUIPaint::FContext& Paint){LDBroadcastPaint::Block(Paint,Paint.Layer,BoxOf(Paint),LDPopup::Tile);});
    };
    // Found chains, newest first: today's row (the chain in words and its longest length) on the tile colour. The saved key
    // keeps the canonical step ids; each row names them like the new-chain line does.
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    for(const FLDChainCodexEntry& Entry:Entries)
    {
        TArray<FString> Parts;
        Entry.Key.ParseIntoArray(Parts,TEXT(">"));
        TArray<FName> Steps;
        for(const FString& Part:Parts){Steps.Add(FName(*Part));}
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
        UTextBlock* Chain=LDPopup::Line(WidgetTree,LDHUD::ChainKeyText(Content,Steps),24.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Strong,true);
        UHorizontalBoxSlot* ChainSlot=Line->AddChildToHorizontalBox(Chain);ChainSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));ChainSlot->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* LongSlot=Line->AddChildToHorizontalBox(LDPopup::Line(WidgetTree,LDTerms::ChainLongest(Entry.LongestSteps),18.f,LDPopup::Sub,Scale));
        LongSlot->SetVerticalAlignment(VAlign_Center);LongSlot->SetPadding(FMargin(18,0,0,0));
        TArray<FString> Details;
        for(const FName Step:Steps)
        {
            const FString Name=LDHUD::ChainStepName(Content,Step);
            const FString Rule=LDTerms::ReactionExplanation(Name);
            Details.Add(Rule.IsEmpty()?Name:Name+TEXT(" · ")+Rule);
        }
        auto* Row=WidgetTree->ConstructWidget<UVerticalBox>();
        auto* Explanation=LDPopup::Line(WidgetTree,FString::Join(Details,TEXT("\n")),21.f,LDAstra::Muted,Scale,LDUIFonts::ERole::Body,true);
        Explanation->SetVisibility(ESlateVisibility::Collapsed);
        auto* Open=LDWidgets::Button(WidgetTree,TEXT(""),[Explanation]()
            {LDMotion::Present(Explanation,!LDMotion::IsShown(Explanation),UIRootHow(LDMotion::EFrom::Above,12.f,ESlateVisibility::HitTestInvisible,.14));});
        Open->SetContent(Line);CastChecked<UButtonSlot>(Line->Slot)->SetHorizontalAlignment(HAlign_Fill);
        Row->AddChildToVerticalBox(Open);
        // B5: the chain as coloured steps, one swatch per step in its element's colour, a chevron between each.
        auto* Swatches=WidgetTree->ConstructWidget<USizeBox>();
        Swatches->SetHeightOverride(12.f*Scale);
        TArray<FLinearColor> Inks;
        for(const FName Step:Steps){Inks.Add(LDHudNext::ChainStepInk(Step));}
        Swatches->SetContent(PaintLayer(WidgetTree,[Inks](const LDUIPaint::FContext& Paint)
        {
            const FBox2D All=BoxOf(Paint);
            const double H=All.GetSize().Y,Gap=H*1.4,Each=FMath::Min(96.,(All.GetSize().X-Gap*double(FMath::Max(Inks.Num()-1,0)))/double(FMath::Max(Inks.Num(),1)));
            double X=All.Min.X;
            for(int32 Index=0;Index<Inks.Num();++Index)
            {
                if(Index>0)
                {
                    const double Mid=X-Gap*.5;
                    Paint.Polygon(Paint.Layer+1,{FVector2D(Mid-H*.25,All.Min.Y),FVector2D(Mid+H*.3,All.Min.Y+H*.5),FVector2D(Mid-H*.25,All.Max.Y)},
                        LDUIPaint::FFill::Solid(LDPopup::Faint));
                }
                LDBroadcastPaint::Block(Paint,Paint.Layer,FBox2D(FVector2D(X,All.Min.Y),FVector2D(X+Each,All.Max.Y)),Inks[Index]);
                X+=Each+Gap;
            }
        }));
        Swatches->SetVisibility(ESlateVisibility::HitTestInvisible);
        Row->AddChildToVerticalBox(Swatches)->SetPadding(FMargin(18,8,18,0));
        Row->AddChildToVerticalBox(Explanation)->SetPadding(FMargin(18,12,18,0));
        UWidget* Found=Tile(Row);
        if(Entry.FirstSeenUnix>SeenUnix)
        {
            FLDCodexFlip Flip;Flip.Tile=Found;
            auto* Hole=PaintLayer(WidgetTree,[](const LDUIPaint::FContext& Paint)
            {
                LDBroadcastPaint::Block(Paint,Paint.Layer,BoxOf(Paint),LDPopup::Field);
                Paint.DashedEdge(Paint.Layer+1,LDUIPaint::EShape::Rounded,LDUIPaint::Grow(BoxOf(Paint),-2.f),0.f,LDPopup::GhostEdge,2.f,8.f,6.f);
            });
            Hole->SetVisibility(ESlateVisibility::HitTestInvisible);
            Flip.Hole=Hole;Flip.At=FPlatformTime::Seconds()+.2+.08*double(FMath::Min(CodexFlips.Num(),5));
            CodexFlips.Add(Flip);
            auto* Both=WidgetTree->ConstructWidget<UOverlay>();
            for(UWidget* Side:{Found,static_cast<UWidget*>(Hole)})
            {UOverlaySlot* SideSlot=Both->AddChildToOverlay(Side);SideSlot->SetHorizontalAlignment(HAlign_Fill);SideSlot->SetVerticalAlignment(VAlign_Fill);}
            Found->SetRenderOpacity(0.f);
            Found=Both;
        }
        CodexRows->AddChildToVerticalBox(Found)->SetPadding(FMargin(0,0,0,14));
    }
    // The kinds still to find: on an empty codex first what a chain looks like (湿 → 麻 → ?) and what counts as one.
    CodexRows->AddChildToVerticalBox(LDPopup::Section(WidgetTree,TEXT("还没发现的连锁"),Scale))->SetPadding(FMargin(0,Entries.IsEmpty()?8:12,0,8));
    if(Entries.IsEmpty())
    {
        auto* Example=WidgetTree->ConstructWidget<UHorizontalBox>();
        const auto Step=[this,Example,Scale](const FString& Value,const FLinearColor& Ink,float Gap)
        {
            UHorizontalBoxSlot* StepSlot=Example->AddChildToHorizontalBox(LDPopup::Line(WidgetTree,Value,26.f,Ink,Scale,LDUIFonts::ERole::Strong));
            StepSlot->SetVerticalAlignment(VAlign_Center);StepSlot->SetPadding(FMargin(Gap,0,0,0));
        };
        Step(LDTerms::ElementWater,LDBroadcast::Water,0.f);
        Step(TEXT("→"),LDPopup::Faint,18.f);
        Step(LDTerms::ElementElectric,LDBroadcast::Shock,18.f);
        Step(TEXT("→"),LDPopup::Faint,18.f);
        UTextBlock* Unknown=LDPopup::Line(WidgetTree,TEXT("?"),26.f,LDPopup::Faint,Scale,LDUIFonts::ERole::Strong);
        UHorizontalBoxSlot* UnknownSlot=Example->AddChildToHorizontalBox(RootPainted(WidgetTree,Unknown,FMargin(18,2,18,2),[](const LDUIPaint::FContext& Paint)
        {Paint.DashedEdge(Paint.Layer,LDUIPaint::EShape::Rounded,BoxOf(Paint),0.f,LDPopup::GhostEdge,1.5f,4.f,3.f);}));
        UnknownSlot->SetVerticalAlignment(VAlign_Center);UnknownSlot->SetPadding(FMargin(18,0,0,0));
        Example->AddChildToHorizontalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        CodexRows->AddChildToVerticalBox(Tile(Example));
    }
    bCodexOpen=true;
    PresentFrontend();
    LDMotion::Present(CodexPage,true,UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::Visible,.12));
    LDMotion::Enter(CodexCard,UIRootHow(LDMotion::EFrom::Right,36.f));
    LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);
    CodexBack->SetKeyboardFocus();
}

void ULDUIRoot::TickCodexFlips(double Now)
{
    constexpr double FlipSec=.34;
    for(int32 Index=CodexFlips.Num()-1;Index>=0;--Index)
    {
        FLDCodexFlip& Flip=CodexFlips[Index];
        UWidget* Tile=Flip.Tile.Get();
        UWidget* Hole=Flip.Hole.Get();
        if(!Tile||!Hole){CodexFlips.RemoveAt(Index);continue;}
        // The hole folds flat about its middle and the chain opens out of it.
        const double K=FMath::Clamp((Now-Flip.At)/FlipSec,0.,1.);
        const bool bOpen=K>=.5;
        if(bOpen&&!Flip.bTurned){Flip.bTurned=true;LDWidgets::PlayCue(this,ELDAudioCue::UISwapCard);}
        LDTween::SetOpacity(Hole,bOpen?0.f:1.f);LDTween::SetOpacity(Tile,bOpen?1.f:0.f);
        if(!bOpen){Hole->SetRenderScale(FVector2D(1.,FMath::Max(.02,1.-double(LDTween::Ease(LDTween::ECurve::EaseIn,float(K*2.))))));continue;}
        Tile->SetRenderScale(FVector2D(1.,FMath::Max(.02,double(LDTween::Ease(LDTween::ECurve::Back,float(K*2.-1.))))));
        if(K<1.){continue;}
        Tile->SetRenderScale(FVector2D(1.,1.));Hole->SetVisibility(ESlateVisibility::Collapsed);
        CodexFlips.RemoveAt(Index);
    }
}

void ULDUIRoot::ShowHowTo(int32 Index)
{
    if(!HowToPage){return;}
    const int32 Old=HowToIndex;
    HowToIndex=FMath::Clamp(Index,0,LDTerms::HowToCards-1);
    HowToCount->SetText(FText::FromString(FString::Printf(TEXT("%02d"),HowToIndex+1)));
    const int32 Topic=(HowToIndex+LDTerms::HowToCards-1)%LDTerms::HowToCards;
    HowToTitle->SetText(FText::FromString(LDTerms::HowToTitle(Topic)));
    const FString Package=LDUIBackgrounds::LessonPackage(HowToIndex);
    UTexture2D* Texture=LoadObject<UTexture2D>(nullptr,*(Package+TEXT(".")+FPaths::GetCleanFilename(Package)));
    if(!Texture){UE_LOG(LogLDUI,Error,TEXT("LD_UI_LESSON_MISSING %s"),*Package);}
    LessonImage->SetBrushFromTexture(Texture,true);
    LessonPrevious->SetIsEnabled(HowToIndex>0);
    SetLine(Cast<UTextBlock>(LessonNext->GetContent()),HowToIndex==LDTerms::HowToCards-1?TEXT("开始游戏"):TEXT("下一页"));
    for(int32 I=0;I<LessonTabs.Num();++I){LDPopup::RefreshRailTab(LessonTabs[I],I==HowToIndex,23.f,AppliedTextScale);}
    // The card's sentence as lines: each line's keys as keycaps, its words beside them.
    const float Scale=AppliedTextScale;
    HowToLines->ClearChildren();
    for(const FKeyLine& Each:KeyLines(LDTerms::HowToBody(Topic,HowToKeys()),HowToKeys()))
    {
        auto* Line=WidgetTree->ConstructWidget<UHorizontalBox>();
        for(const FString& Key:Each.Keys)
        {Line->AddChildToHorizontalBox(LDPopup::Key(WidgetTree,Key,Scale))->SetPadding(FMargin(0,0,8,0));}
        UHorizontalBoxSlot* WordsSlot=Line->AddChildToHorizontalBox(LDPopup::Line(WidgetTree,Each.Words,20.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Body,true));
        WordsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));WordsSlot->SetVerticalAlignment(VAlign_Center);WordsSlot->SetPadding(FMargin(Each.Keys.IsEmpty()?0:4,0,0,0));
        HowToLines->AddChildToVerticalBox(Line)->SetPadding(FMargin(0,HowToLines->GetChildrenCount()==0?14:10,0,0));
    }
    if(Old==HowToIndex||!LDMotion::IsShown(HowToPage)){return;}
    // The card's content turns like a page, its tab's block following down the rail.
    LessonGlide.Start(Old);
    LDWidgets::PlayCue(this,ELDAudioCue::UITab);
    UWidget* const Parts[]={HowToCount.Get(),HowToTitle.Get(),LessonPhoto.Get(),HowToLines.Get()};
    LDMotion::Stagger(Parts,.02,UIRootHow(HowToIndex>Old?LDMotion::EFrom::Right:LDMotion::EFrom::Left,44.f,ESlateVisibility::SelfHitTestInvisible,.18));
}

void ULDUIRoot::OpenHowTo()
{
    if(!HowToPage||bHowToOpen||bCodexOpen){return;}
    ShowHowTo(0);
    bHowToOpen=true;
    PresentFrontend();
    LDMotion::Present(HowToPage,true,UIRootHow(LDMotion::EFrom::Right,36.f,ESlateVisibility::Visible));
    // The first run opens it before the title has been seen; only a press sounds.
    if(!bFrontIntro){LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);}
    HowToBack->SetKeyboardFocus();
}

bool ULDUIRoot::CloseHowTo()
{
    if(!bHowToOpen){return false;}
    bHowToOpen=false;
    if(GConfig)
    {
        GConfig->SetBool(TEXT("Lockdown.HowTo"),TEXT("bSeen"),true,GGameUserSettingsIni);
        GConfig->Flush(false,GGameUserSettingsIni);
    }
    LDMotion::Present(HowToPage,false,UIRootHow(LDMotion::EFrom::Right,36.f,ESlateVisibility::Visible));
    LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);
    PresentFrontend();
    if(StartButton&&!bStartPage){StartButton->SetKeyboardFocus();}
    return true;
}

bool ULDUIRoot::CloseCodex()
{
    if(!bCodexOpen){return false;}
    bCodexOpen=false;
    LDMotion::Present(CodexPage,false,UIRootHow(LDMotion::EFrom::Right,36.f,ESlateVisibility::Visible));
    LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);
    PresentFrontend();
    if(StartButton){StartButton->SetKeyboardFocus();}
    return true;
}

bool ULDUIRoot::CloseStartPage()
{
    if(!bStartPage||bFrontendHidden){return false;}
    const ULDStartPageDraft* Draft=StartDraft();
    const ELDFrontendAttempt Attempt=Draft?Draft->Attempt:ELDFrontendAttempt::None;
    // One Back step: a join in flight is cancelled first; a host travel already handed to OpenLevel only consumes Back.
    if(Attempt==ELDFrontendAttempt::Join){CancelJoin();}
    else if(Attempt==ELDFrontendAttempt::None){ShowStartPage(false);}
    return true;
}

void ULDUIRoot::UpdateStartControls()
{
    if(!HostButton){return;}
    const ULDStartPageDraft* Draft=StartDraft();
    AppliedAttempt=Draft?Draft->Attempt:ELDFrontendAttempt::None;
    const bool bBusy=AppliedAttempt!=ELDFrontendAttempt::None;
    const bool bJoining=AppliedAttempt==ELDFrontendAttempt::Join;
    const bool bJoin=bBusy?bJoining:Draft&&Draft->bJoinTab;
    HostFields->SetVisibility(bJoin?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);
    JoinFields->SetVisibility(bJoin?ESlateVisibility::SelfHitTestInvisible:ESlateVisibility::Collapsed);
    for(auto* Tab:{HostTab.Get(),JoinTab.Get()})
    {
        const bool bActive=(Tab==JoinTab)==bJoin;
        Tab->SetIsEnabled(!bBusy);
        auto* Caption=CastChecked<UTextBlock>(Tab->GetContent());
        Caption->SetColorAndOpacity(bActive?LDAstra::Linen:LDAstra::Muted);
        FButtonStyle Style=Tab->GetStyle();
        Style.Normal=FSlateRoundedBoxBrush(bActive?LDAstra::Dim:LDAstra::Deep,4.f,bActive?LDAstra::Hot:LDAstra::Dim,bActive?2.f:1.f);
        Tab->SetStyle(Style);
    }
    HostButton->SetIsEnabled(!bBusy&&bListenPortValid);
    JoinButton->SetIsEnabled(!bBusy);
    if(!bJoining&&CancelJoinButton->HasKeyboardFocus()){JoinButton->SetKeyboardFocus();}
    CancelJoinButton->SetVisibility(bJoining?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
    // The ring turns on the card whose attempt runs.
    HostRing->SetVisibility(AppliedAttempt==ELDFrontendAttempt::Host?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    JoinRing->SetVisibility(bJoining?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
    StartBackButton->SetVisibility(bStartPage&&!bBusy?ESlateVisibility::Visible:ESlateVisibility::Collapsed);
    // The typed values stay readable while connecting but cannot change under the attempt.
    for(UEditableTextBox* Box:{NameBox.Get(),AddressBox.Get(),PortBox.Get()}){Box->SetIsReadOnly(bBusy);}
}

FReply ULDUIRoot::NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event)
{
    if(Confirm==ELDRootConfirm::None&&!bMenuOpen&&!bSettingsWasOpen&&Event.GetWheelDelta()!=0.f)
    {
        const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
        UWidget* Row=bInLobby&&PC&&PC->OwnerState.bLobbyHost?AIRow.Get():nullptr;
        if(Row&&Row->IsVisible()&&Row->GetCachedGeometry().IsUnderLocation(Event.GetScreenSpacePosition()))
        {
            const bool bUp=Event.GetWheelDelta()>0.f;
            ULDCommandButton* Button=bUp?AIMoreButton.Get():AIFewerButton.Get();
            if(Button&&Button->GetIsEnabled()&&Button->IsVisible()){Button->OnClicked.Broadcast();}
            return FReply::Handled();
        }
    }
    return Super::NativeOnMouseWheel(Geometry,Event);
}

void ULDUIRoot::RestoreFrontendPage(ALDPlayerController& PC)
{
    bFrontendHidden=false;
    bMenuOpen=true;
    PresentFrontend();
    PC.SetMenuOpen(true);
}

bool ULDUIRoot::ApplyPlayerName(ALDPlayerController& PC,FString& Name)
{
    ULDStartPageDraft* Draft=StartDraft();
    auto* Instance=GetGameInstance<ULDGameInstance>();
    FString Error;
    Name=NameBox->GetText().ToString();
    if(!ULDControlSettings::ValidatePlayerName(Name,Error)){Draft->Notice=Error;return false;}
    if(!PC.Controls)
    {
        const FString Message=Instance->GetLocalSettingsMessage();
        Draft->Notice=TEXT("本地设置不可用，无法保存名称：")+(Message.IsEmpty()?FString(TEXT("没有已加载的本地设置。")):Message);
        return false;
    }
    if(!PC.Controls->SetAppliedPlayerName(Name,Error)){Draft->Notice=Error;return false;}
    Instance->RequestLocalSettingsFlush();
    // Travel with exactly the applied value that the settings file will hold.
    Name=PC.Controls->PlayerName;
    return true;
}

bool ULDUIRoot::TravelInFlight() const
{
    const FWorldContext* Context=GEngine?GEngine->GetWorldContextFromWorld(GetWorld()):nullptr;
    return Context&&(Context->PendingNetGame!=nullptr||!Context->TravelURL.IsEmpty());
}

void ULDUIRoot::Host()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=GetGameInstance<ULDGameInstance>();
    ULDStartPageDraft* Draft=StartDraft();
    if(!PC||!Instance||!Draft||Draft->Attempt!=ELDFrontendAttempt::None||!NameBox){return;}
    Draft->NoticeFor=ELDFrontendAttempt::Host;
    FString Name;
    if(!ApplyPlayerName(*PC,Name)){RefuseStart(ELDFrontendAttempt::Host,true);return;}
    // Keep the typed join address too: UE reloads the frontend map when a host travel fails.
    Draft->Address=AddressBox->GetText().ToString().TrimStartAndEnd();
    if(!bListenPortValid){Draft->Notice=TEXT("本机端口没配好，开不了房（[URL] Port）。检查游戏配置里的端口后重启游戏。");RefuseStart(ELDFrontendAttempt::Host);return;}
    FString Error;
    if(!LDDemoEntry::VerifyRuntimeFiles(Error)||!LDDemoEntry::VerifyWorldPackages(Error))
    {
        Instance->ConnectionMessage=Error;
        Draft->SeenConnection=Error;
        Draft->Notice=TEXT("无法创建房间：")+Error;
        RefuseStart(ELDFrontendAttempt::Host);
        return;
    }
    Instance->ConnectionMessage.Reset();
    Draft->SeenConnection.Reset();
    Draft->Attempt=ELDFrontendAttempt::Host;
    Draft->Endpoint.Reset();
    Draft->Notice=TEXT("正在创建房间…");
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    UpdateStartControls();
    // The engine replaces ?Name= with the online subsystem's nickname; the chosen name travels as ?LDName=. The new room
    // starts with the start page's AI count (?LDOpponents=, the Host's own login only); the Host still changes it in the Lobby.
    const int32 Opponents=FMath::Clamp(Draft->AICount,0,int32(LDMatchLifecycle::MaxOpponents));
    UGameplayStatics::OpenLevel(this,LDDemoEntry::WorldMap,true,FString::Printf(TEXT("listen?LDName=%s?LDOpponents=%d"),*Name,Opponents));
}

void ULDUIRoot::EnterPracticeField()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=GetGameInstance<ULDGameInstance>();
    ULDStartPageDraft* Draft=StartDraft();
    if(!PC||!Instance||!Draft||Draft->Attempt!=ELDFrontendAttempt::None||!NameBox){return;}
    // Asked from the home page: what stops it is said there, under the menu.
    Draft->NoticeFor=ELDFrontendAttempt::None;
    FString Name;
    if(!ApplyPlayerName(*PC,Name)){return;}
    Draft->Address=AddressBox->GetText().ToString().TrimStartAndEnd();
    if(!bListenPortValid){Draft->Notice=TEXT("本机端口没配好，进不了练功场（[URL] Port）。检查游戏配置里的端口后重启游戏。");return;}
    FString Error;
    if(!LDDemoEntry::VerifyRuntimeFiles(Error)||!LDDemoEntry::VerifyWorldPackages(Error))
    {
        Instance->ConnectionMessage=Error;
        Draft->SeenConnection=Error;
        Draft->Notice=TEXT("进不了练功场：")+Error;
        return;
    }
    Instance->ConnectionMessage.Reset();
    Draft->SeenConnection.Reset();
    Draft->Attempt=ELDFrontendAttempt::Host;
    Draft->Endpoint.Reset();
    Draft->Notice=TEXT("正在进练功场…");
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    UpdateStartControls();
    // The field starts its own match once its one player is in (ALDVFXTestGameMode::TryStartTest).
    UGameplayStatics::OpenLevel(this,LDDemoEntry::VFXTestMap,true,FString::Printf(TEXT("listen?LDName=%s"),*Name));
}

void ULDUIRoot::Join()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=GetGameInstance<ULDGameInstance>();
    ULDStartPageDraft* Draft=StartDraft();
    if(!PC||!Instance||!Draft||Draft->Attempt!=ELDFrontendAttempt::None||!NameBox){return;}
    Draft->NoticeFor=ELDFrontendAttempt::Join;
    if(!Draft->bJoinTab){Draft->bJoinTab=true;UpdateStartControls();}
    FString Name;
    if(!ApplyPlayerName(*PC,Name)){RefuseStart(ELDFrontendAttempt::Join,true);return;}
    // The address is the Host's IP or name, or the room page's FG- code (decoded locally); a pasted host:port keeps its
    // own port, otherwise the default one (the never shown port field holds it).
    const FString Typed=AddressBox->GetText().ToString().TrimStartAndEnd();
    Draft->Address=Typed;
    const bool bCode=LDRoomCode::LooksLikeCode(Typed);
    FString Decoded;
    if(bCode)
    {
        FString CodeError;
        if(!LDRoomCode::Decode(Typed,Decoded,CodeError)){Draft->Notice=CodeError;RefuseStart(ELDFrontendAttempt::Join);return;}
    }
    const FString JoinText=bCode?Decoded:Typed;
    FString HostName=JoinText;
    int32 Port=0;
    FString SplitHost,SplitPort;
    if(LDDemoEntry::SplitPastedEndpoint(JoinText,SplitHost,SplitPort)&&ParsePort(SplitPort,Port)){HostName=SplitHost;}
    if(HostName.IsEmpty()){Draft->Notice=TEXT("先填房主发来的口令（FG-…）或 IP。");RefuseStart(ELDFrontendAttempt::Join);return;}
    if(Port==0)
    {
        if(HostName.Contains(TEXT(":"))){Draft->Notice=TEXT("房主地址格式不对：填 FG- 口令、IP 或主机名。");RefuseStart(ELDFrontendAttempt::Join);return;}
        if(!ParsePort(PortBox->GetText().ToString().TrimStartAndEnd(),Port)){Port=DefaultJoinPort();}
    }
    const FString Address=FString::Printf(TEXT("%s:%d"),*HostName,Port);
    FString Error,Digest,Version;
    if(!LDDemoEntry::ValidateAddress(Address,Error)||!LDDemoEntry::ReadProductVersion(Version,Error)
        ||!LDDemoEntry::VerifyRuntimeFiles(Error,&Digest)||!LDDemoEntry::VerifyWorldPackages(Error))
    {
        Instance->ConnectionMessage=Error;
        Draft->SeenConnection=Error;
        Draft->Notice=TEXT("无法加入：")+Error;
        RefuseStart(ELDFrontendAttempt::Join);
        return;
    }
    Instance->ConnectionMessage.Reset();
    Draft->SeenConnection.Reset();
    Draft->Attempt=ELDFrontendAttempt::Join;
    Draft->Endpoint=Address;
    // The port stays out of sight here too; a code's address stays out of sight altogether.
    Draft->Notice=bCode?FString(TEXT("正在连接（房间口令）…")):FString::Printf(TEXT("正在连接 %s…"),*HostName);
    LDWidgets::PlayCue(this,ELDAudioCue::UIChoose);
    UpdateStartControls();
    CancelJoinButton->SetKeyboardFocus();
    PC->ClientTravel(Address+FString::Printf(TEXT("?LDWire=%u?LDProduct=%s?LDCatalog=%s?LDName=%s"),
        LDDemoEntry::WireProtocol,*Version,*Digest,*Name),TRAVEL_Absolute);
}

void ULDUIRoot::CancelJoin()
{
    ULDStartPageDraft* Draft=StartDraft();
    if(!Draft||Draft->Attempt!=ELDFrontendAttempt::Join||!GEngine){return;}
    if(FWorldContext* Context=GEngine->GetWorldContextFromWorld(GetWorld()))
    {
        // A client travel the engine has not started yet would still connect after CancelPending; drop only this attempt's URL.
        if(!Draft->Endpoint.IsEmpty()&&Context->TravelURL.StartsWith(Draft->Endpoint)){Context->TravelURL.Reset();}
        GEngine->CancelPending(GetWorld());
    }
    Draft->Attempt=ELDFrontendAttempt::None;
    Draft->Endpoint.Reset();
    Draft->NoticeFor=ELDFrontendAttempt::Join;
    Draft->Notice=TEXT("已取消连接");
    UpdateStartControls();
}

void ULDUIRoot::AddressTextCommitted(const FText&,ETextCommit::Type Method)
{
    // Enter in the address field is 加入.
    if(Method==ETextCommit::OnEnter){Join();}
}

FString ULDUIRoot::ResolveRoomEndpoint() const
{
    int32 Port=7777;
    if(const UWorld* World=GetWorld();World&&World->URL.Port>0&&World->URL.Port<=65535)
    {
        Port=World->URL.Port;
    }
    else if(GConfig)
    {
        GConfig->GetInt(TEXT("URL"),TEXT("Port"),Port,GEngineIni);
    }
    FString ChosenIP=TEXT("127.0.0.1");
    if(ISocketSubsystem* Sockets=ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM))
    {
        TArray<TSharedPtr<FInternetAddr>> Addresses;
        if(Sockets->GetLocalAdapterAddresses(Addresses))
        {
            int32 BestRank=0;
            for(const TSharedPtr<FInternetAddr>& Addr:Addresses)
            {
                if(!Addr.IsValid()){continue;}
                const FString Text=Addr->ToString(false);
                if(Text.IsEmpty()||Text.Contains(TEXT(":"))||Text==TEXT("0.0.0.0")||Text==TEXT("127.0.0.1")||Text.StartsWith(TEXT("169.254.")))
                {continue;}
                int32 Rank=1;
                if(Text.StartsWith(TEXT("192.168."))||Text.StartsWith(TEXT("10."))){Rank=3;}
                else if(Text.StartsWith(TEXT("172."))){Rank=2;}
                if(Rank>BestRank){BestRank=Rank;ChosenIP=Text;}
            }
        }
    }
    return FString::Printf(TEXT("%s:%d"),*ChosenIP,Port);
}

FString LDRoomAddress::Shown(const FString& Endpoint,bool bFull)
{
    if(!bFull){return LDRoomCode::MaskEndpoint(Endpoint);}
    FString Code;
    return LDRoomCode::Encode(Endpoint,Code)?Endpoint+TEXT(" · ")+Code:Endpoint;
}

void ULDUIRoot::CopyRoomAddress()
{
    if(CachedRoomEndpoint.IsEmpty()){CachedRoomEndpoint=ResolveRoomEndpoint();}
    // A purely local reversible code stands in for the address; the answer line under the links never shows either.
    FString Code;
    const bool bCode=LDRoomCode::Encode(CachedRoomEndpoint,Code);
    FPlatformApplicationMisc::ClipboardCopy(bCode?*Code:*CachedRoomEndpoint);
    ShowLobbyLine(bCode?FString(TEXT("已复制房间口令：发给好友，粘贴到“加入房间”即可。")):FString(TEXT("已复制房间地址（本机地址无法生成口令）。")),false);
    LDWidgets::PlayCue(this,ELDAudioCue::UIGain);
}

void ULDUIRoot::TextCommitted(const FText&,ETextCommit::Type Method)
{
    if(Method==ETextCommit::OnEnter){SetKeyboardFocus();}
}

UUserWidget* ULDUIRoot::TextEditingOwner() const
{
    if(!FSlateApplication::IsInitialized()){return nullptr;}
    static const FName EditableText(TEXT("SEditableText"));
    static const FName MultiLineText(TEXT("SMultiLineEditableText"));
    const TSharedPtr<SWidget> Focused=FSlateApplication::Get().GetKeyboardFocusedWidget();
    if(!Focused.IsValid()||(Focused->GetType()!=EditableText&&Focused->GetType()!=MultiLineText)){return nullptr;}
    TArray<UUserWidget*,TInlineAllocator<8>> Candidates;
    Candidates.Add(const_cast<ULDUIRoot*>(this));
    if(const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
    {
        Candidates.Add(PC->ControlsUI.Get());
        Candidates.Add(PC->HUDUI.Get());
    }
    for(const TWeakObjectPtr<ULDPanel>& Panel:MainPanels){Candidates.Add(Panel.Get());}
    for(UUserWidget* Candidate:Candidates)
    {
        if(!Candidate){continue;}
        const TSharedPtr<SWidget> Root=Candidate->GetCachedWidget();
        for(TSharedPtr<SWidget> Ancestor=Focused;Root.IsValid()&&Ancestor.IsValid();Ancestor=Ancestor->GetParentWidget())
        {
            if(Ancestor==Root){return Candidate;}
        }
    }
    return nullptr;
}

bool ULDUIRoot::EndTextEditing()
{
    UUserWidget* Editor=TextEditingOwner();
    if(!Editor){return false;}
    // Focus returns to the owning panel so its own keys keep working; nothing typed is submitted or discarded.
    if(Editor!=this&&Editor->IsFocusable()){Editor->SetKeyboardFocus();}else{SetKeyboardFocus();}
    return true;
}

ULDPanel* ULDUIRoot::OpenMainPanel() const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return nullptr;}
    if(PanelOpen(PC->ControlsUI.Get())){return PC->ControlsUI.Get();}
    for(const TWeakObjectPtr<ULDPanel>& Panel:MainPanels){if(PanelOpen(Panel.Get())){return Panel.Get();}}
    return nullptr;
}

ELDUIMainPanel ULDUIRoot::ActiveMainPanel() const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return ELDUIMainPanel::None;}
    if(PanelOpen(PC->ControlsUI.Get())){return ELDUIMainPanel::Settings;}
    for(int32 Index=0;Index<MainPanelCount;++Index)
    {
        if(PanelOpen(MainPanels[Index].Get())){return static_cast<ELDUIMainPanel>(int32(ELDUIMainPanel::Choices)+Index);}
    }
    // The frontend main menu and the lobby are base pages; the Start page and the in-match menu are closable panels.
    if(PC->IsFrontend()){return bStartPage&&!bFrontendHidden?ELDUIMainPanel::Menu:ELDUIMainPanel::None;}
    return bMenuOpen?ELDUIMainPanel::Menu:ELDUIMainPanel::None;
}

ELDUIInputLayer ULDUIRoot::TopInputLayer() const
{
    if(TextEditingOwner()){return ELDUIInputLayer::TextEditing;}
    const ULDPanel* Open=OpenMainPanel();
    if(Confirm!=ELDRootConfirm::None||(Open&&Open->HasChildConfirmation())){return ELDUIInputLayer::ChildConfirmation;}
    return Open||ActiveMainPanel()!=ELDUIMainPanel::None?ELDUIInputLayer::MainPanel:ELDUIInputLayer::None;
}

ULDPanel* ULDUIRoot::YieldingConfirmation() const
{
    if(TextEditingOwner()||Confirm!=ELDRootConfirm::None){return nullptr;}
    ULDPanel* Open=OpenMainPanel();
    return Open&&Open->HasChildConfirmation()&&Open->ChildConfirmationYields()?Open:nullptr;
}

bool ULDUIRoot::CloseTopModal()
{
    if(EndTextEditing()){return true;}
    if(Confirm!=ELDRootConfirm::None){CloseConfirm();return true;}
    ULDPanel* Open=OpenMainPanel();
    if(!Open||!Open->HasChildConfirmation()){return false;}
    // A prompt that must be answered explicitly (keep or revert a display trial) still consumes Back.
    Open->CloseChildConfirmation();
    return true;
}

bool ULDUIRoot::CloseTopPanel()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return false;}
    if(ULDPanel* Open=OpenMainPanel())
    {
        Open->ClosePanel();
        return true;
    }
    // The read-only blueprint page lies over the menu, the lobby or the results: Back closes it first.
    if(PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen())
    {
        PC->BuildBlueprints->ToggleViewer();
        return true;
    }
    if(PC->IsFrontend()){return CloseHowTo()||CloseCodex()||CloseStartPage();}
    if(bMenuOpen){CloseMenu();return true;}
    return false;
}

void ULDUIRoot::ToggleMainPanel(ELDUIMainPanel Panel)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    // The root's own confirmation is modal: Back answers it before any panel may switch.
    if(!PC||!ConfirmLayer||Panel==ELDUIMainPanel::None||Confirm!=ELDRootConfirm::None){return;}
    ULDControlsPanel* SettingsPanel=PC->ControlsUI.Get();
    if(Panel==ELDUIMainPanel::Settings)
    {
        const bool bOpening=!PanelOpen(SettingsPanel);
        if(bOpening&&!CloseMainPanelsExcept(Panel)){return;}
        // Opening a main panel clears the local armed preview only; accepted orders keep running (MOVEMENT_INPUT_AND_CAMERA input ownership).
        if(bOpening){PC->CancelArmedCombat();}
        // One page at a time: the read-only blueprint viewer gives way to Settings instead of lying over it.
        if(bOpening&&PC->BuildBlueprints&&PC->BuildBlueprints->IsViewerOpen()){PC->BuildBlueprints->ToggleViewer();}
        PC->ToggleControlsPanel();
        return;
    }
    if(PC->IsFrontend())
    {
        // The main menu is the frontend's base page: Menu only closes Settings or the Start page and never quits.
        if(Panel!=ELDUIMainPanel::Menu){return;}
        if(PanelOpen(SettingsPanel)){SettingsPanel->ClosePanel();}else if(!CloseHowTo()&&!CloseCodex()){CloseStartPage();}
        return;
    }
    if(bInLobby){return;}
    if(Panel==ELDUIMainPanel::Menu)
    {
        if(bMenuOpen){CloseMenu();}
        else if(CloseMainPanelsExcept(Panel)){PC->CancelArmedCombat();OpenMenu();}
        return;
    }
    const int32 Index=MainPanelIndex(Panel);
    ULDPanel* Target=Index==INDEX_NONE?nullptr:MainPanels[Index].Get();
    if(!Target)
    {
        UE_LOG(LogLDUI,Warning,TEXT("LD_UI_MAIN_PANEL_UNREGISTERED %d"),int32(Panel));
        PC->PostIntentNotice(TEXT("该面板在当前版本尚未接入。"));
        return;
    }
    if(Target->IsPanelOpen()){Target->ClosePanel();}
    else if(CloseMainPanelsExcept(Panel)){PC->CancelArmedCombat();Target->OpenPanel();}
}

bool ULDUIRoot::ShowMainPanel(ELDUIMainPanel Panel)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const int32 Index=MainPanelIndex(Panel);
    ULDPanel* Target=Index==INDEX_NONE?nullptr:MainPanels[Index].Get();
    if(!PC||!Target||PC->IsFrontend()||bInLobby||Confirm!=ELDRootConfirm::None){return false;}
    if(Target->IsPanelOpen()){return true;}
    // A late event never replaces the menu or Settings the player opened afterwards.
    const ELDUIMainPanel Active=ActiveMainPanel();
    if(Active==ELDUIMainPanel::Menu||Active==ELDUIMainPanel::Settings){return false;}
    if(!CloseMainPanelsExcept(Panel)){return false;}
    PC->CancelArmedCombat();
    Target->OpenPanel();
    return Target->IsPanelOpen();
}

bool ULDUIRoot::CloseMainPanelsExcept(ELDUIMainPanel Keep)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return false;}
    // A panel that keeps itself open (its own confirmation, an unapplied draft) blocks the switch.
    if(Keep!=ELDUIMainPanel::Settings&&PanelOpen(PC->ControlsUI.Get())&&!PC->ControlsUI->ClosePanel()){return false;}
    for(int32 Index=0;Index<MainPanelCount;++Index)
    {
        ULDPanel* Other=MainPanels[Index].Get();
        if(Index!=MainPanelIndex(Keep)&&PanelOpen(Other)&&!Other->ClosePanel()){return false;}
    }
    if(!PC->IsFrontend()&&Keep!=ELDUIMainPanel::Menu&&bMenuOpen)
    {
        // ToggleControlsPanel dismisses the menu itself and takes over SetMenuOpen; other panels never suppress the world.
        if(Keep==ELDUIMainPanel::Settings){DismissMenu();}else{CloseMenu();}
    }
    return true;
}

void ULDUIRoot::RegisterMainPanel(ELDUIMainPanel Panel,ULDPanel* Widget)
{
    const int32 Index=MainPanelIndex(Panel);
    if(Index==INDEX_NONE)
    {
        UE_LOG(LogLDUI,Error,TEXT("LD_UI_MAIN_PANEL_REGISTRATION_REJECTED %d: only Choices and DevTest are registered panels."),int32(Panel));
        return;
    }
    MainPanels[Index]=Widget;
}

void ULDUIRoot::OpenMenu()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!MenuPage){return;}
    if(!bMenuOpen){LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);}
    if(PauseColumn){PauseColumn->SetVisibility(bInLobby?ESlateVisibility::Collapsed:ESlateVisibility::SelfHitTestInvisible);}
    bMenuOpen=true;
    PlaceMenu();
    PresentMenu(true);
    PC->SetMenuOpen(true);
}

void ULDUIRoot::PlaceMenu()
{
    auto* PageSlot=MenuPage?Cast<UCanvasPanelSlot>(MenuPage->Slot):nullptr;
    if(!PageSlot){return;}
    FVector2D Place(bInLobby?350.:120.,200.);
    const double RoomY=GetCachedGeometry().GetLocalSize().Y;
    if(!bInLobby&&RoomY>1.)
    {
        // In a match it keeps clear of the minimap (280 square in the lower left): higher up while that is enough, else beside it.
        constexpr double MapSide=280.,Gap=12.,Highest=90.;
        const double Fits=RoomY-MapSide-Gap-MenuPage->GetHeightOverride();
        if(Fits<Place.Y){Place.Y=FMath::Max(Fits,Highest);}
        if(Fits<Highest){Place.X=MapSide+Gap;}
    }
    if(!PageSlot->GetPosition().Equals(Place,.5)){PageSlot->SetPosition(Place);}
}

void ULDUIRoot::PresentMenu(bool bShown)
{
    LDMotion::Present(MenuPage,bShown,UIRootHow(LDMotion::EFrom::Above,52.f,ESlateVisibility::Visible,.14,.11));
    // The rules leave with the card they stand beside; they open on their own (ToggleRules).
    if(!bShown&&RulesPanel){LDMotion::Present(RulesPanel,false,UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::Visible,.16,.11));}
}

void ULDUIRoot::ToggleRules()
{
    if(!RulesPanel){return;}
    // It slides out from beside the menu card and back behind it.
    const LDMotion::FPresence How=UIRootHow(LDMotion::EFrom::Left,40.f,ESlateVisibility::Visible,.16);
    if(IsRulesOpen()){LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);LDMotion::Present(RulesPanel,false,How);return;}
    const FLDPublicMatchView* Match=CurrentMatch(GetWorld()->GetGameState<ALDGameState>());
    const bool bFinal=Match&&Match->Showdown.bStarted;
    ShowRulesTab(int32(LDHUD::RulesTabFor(Match?Match->Phase:ELDMatchPhase::Lobby,bFinal)));
    LDMotion::Present(RulesPanel,true,How);
}

void ULDUIRoot::ShowRulesTab(int32 Tab)
{
    if(!RulesRows){return;}
    const int32 Old=RulesTab;
    RulesTab=FMath::Clamp(Tab,0,int32(LDHUD::ERulesTab::Count)-1);
    for(int32 Index=0;Index<RulesTabButtons.Num();++Index){LDPopup::RefreshRailTab(RulesTabButtons[Index],Index==RulesTab,21.f,AppliedTextScale);}
    // One rule a line at 22 px under a rule, its numbers lit (the kit's number styles); a "名称：规则" line leads with its
    // name in bold. The styles are per text scale.
    if(!RulesStyles||!FMath::IsNearlyEqual(RulesStylesScale,AppliedTextScale))
    {
        RulesStyles=LDPopup::NumberStyles(this,22.f,LDPopup::TextInk,AppliedTextScale);
        if(const FRichTextStyleRow* Plain=RulesStyles->FindRow<FRichTextStyleRow>(TEXT("Default"),TEXT("RulesStyles")))
        {
            FRichTextStyleRow Name=*Plain;
            Name.TextStyle.SetFont(LDPopup::BodyFont(22.f,AppliedTextScale,true));
            RulesStyles->AddRow(TEXT("k"),Name);
        }
        RulesTableStyles=LDPopup::NumberStyles(this,17.f,LDPopup::TextInk,AppliedTextScale);
        RulesStylesScale=AppliedTextScale;
    }
    RulesRows->ClearChildren();
    if(Old!=RulesTab&&IsRulesOpen())
    {
        // The page follows the rail: a lower tab's comes up from below, a higher one's down from above.
        RulesGlide.Start(Old);
        LDWidgets::PlayCue(this,ELDAudioCue::UITab);
        LDMotion::Enter(RulesRows,UIRootHow(RulesTab>Old?LDMotion::EFrom::Below:LDMotion::EFrom::Above,36.f));
    }
    // 元素 and 元素反应 are tables that fit the panel without scrolling.
    const FLDDemoContentDefinitions* Content=ResultDefinitions();
    if(RulesTab==int32(LDHUD::ERulesTab::Elements)&&Content){ShowElementsTable(*Content);return;}
    if(RulesTab==int32(LDHUD::ERulesTab::Reactions)){ShowReactionsGrid();return;}
    auto Lines=LDHUD::RulesPage(LDHUD::ERulesTab(RulesTab),Content);
    if(Content&&RulesTab==int32(LDHUD::ERulesTab::Flow))
    {
        const auto& Params=Content->Parameters;
        TArray<FString> Lengths;
        for(const int64 Ms:Params.FieldSegmentsMs){Lengths.Add(MinutesText(Ms));}
        Lines.Insert(FString::Printf(TEXT("赛程：共%s段野外（时长 %s 分钟），之后进入 %s 分钟终局。终局靠抢章送栈桥定胜负，击杀不决定输赢。"),
            *CountWord(Lengths.Num()),*FString::Join(Lengths,TEXT(" / ")),*MinutesText(Params.ShowdownDurationMs)),0);
    }
    bool bFirstRule=true;
    for(const FString& Line:Lines)
    {
        FString Markup;
        FString Topic;
        int32 Split=INDEX_NONE;
        if(Line.FindChar(TEXT('：'),Split)&&Split<8)
        {
            Topic=Line.Left(Split);
            Markup=LDPopup::NumberMarkup(Line.Mid(Split+1));
        }
        else{Markup=LDPopup::NumberMarkup(Line);}
        auto* Rich=WidgetTree->ConstructWidget<URichTextBlock>();
        Rich->SetTextStyleSet(RulesStyles);
        Rich->SetAutoWrapText(true);
        Rich->SetText(FText::FromString(Markup));
        if(!Topic.IsEmpty())
        {
            auto* Expand=LDPopup::Ghost(WidgetTree,Topic,[Rich]()
                {LDMotion::Present(Rich,!LDMotion::IsShown(Rich),UIRootHow(LDMotion::EFrom::Above,12.f,ESlateVisibility::HitTestInvisible,.14));},
                NAME_None,AppliedTextScale,21,FMargin(18,9));
            RulesRows->AddChildToVerticalBox(Expand)->SetHorizontalAlignment(HAlign_Left);
            Rich->SetVisibility(bFirstRule?ESlateVisibility::HitTestInvisible:ESlateVisibility::Collapsed);
            bFirstRule=false;
        }
        RulesRows->AddChildToVerticalBox(Rich)->SetPadding(FMargin(0,14,12,14));
        RulesRows->AddChildToVerticalBox(LDPopup::Hairline(WidgetTree,LDPopup::RowRule));
    }
}

bool ULDUIRoot::IsRulesOpen() const
{
    return LDMotion::IsShown(RulesPanel);
}

void ULDUIRoot::ShowElementsTable(const FLDDemoContentDefinitions& Content)
{
    // One row per element: its name in its colour, what it does, its numbers (content); then R, the reaction base 麻 uses.
    const FLDDemoContentParameters& P=Content.Parameters;
    const FLDDemoElementParameters& E=P.Elements;
    const float Scale=AppliedTextScale;
    const FString Numbers[]={
        FString::Printf(TEXT("每层每秒 %s + %s 技能强度（每 %s 跳一次），持续 %s，最多 %lld 层；技能挂上的前 %lld 层，每层每秒不低于技能伤害的 %s"),
            *RulesPoints(P.BurnPerSecP2),*RulesPercent(P.BurnAPRatioBp),*RulesSeconds(P.BurnTickMs),*RulesSeconds(P.BurnMs),P.BurnMaxStacks,
            P.BurnMaxStacks,*RulesPercent(E.BurnSkillRatioPerSecBp)),
        FString::Printf(TEXT("移速 -%s，持续 %s"),*RulesPercent(P.WetSlowBp),*RulesSeconds(P.WetMs)),
        FString::Printf(TEXT("持续 %s；每挨 %lld 次直接命中，对自己和 %s 米内其他敌人造成 %s × R"),
            *RulesSeconds(E.ShockMs),E.ShockEveryNthHit,*RulesMeters(E.ShockSplashRadiusCm),*RulesPercent(E.ShockRatioBp)),
        FString::Printf(TEXT("攻速 -%s、移速 -%s，持续 %s"),*RulesPercent(E.ChillAttackSlowBp),*RulesPercent(E.ChillMoveSlowBp),*RulesSeconds(E.ChillMs)),
        FString::Printf(TEXT("持续 %s；受治疗 -%s、新护盾 -%s，每秒 %s + %s 技能强度（每 %s 跳一次）；技能挂上的每秒不低于技能伤害的 %s"),
            *RulesSeconds(E.RotMs),*RulesPercent(E.RotHealCutBp),*RulesPercent(FMath::Max(E.RotShieldCutBp,E.RotHealCutBp)),*RulesPoints(E.RotPerSecP2),*RulesPercent(E.RotAPRatioPerSecBp),*RulesSeconds(E.RotTickMs),
            *RulesPercent(E.RotSkillRatioPerSecBp)),
        FString::Printf(TEXT("%s + %s ×（等级 − 1）+ %s 技能强度；技能挂上的元素不低于技能伤害的 %s"),
            *RulesPoints(P.ReactionBaseP2),*RulesPoints(P.ReactionPerLevelP2),*RulesPercent(P.ReactionAPRatioBp),*RulesPercent(E.ElementSkillRatioBp))};
    const auto AddRow=[this](UWidget* First,UWidget* Second,UWidget* Third,const FMargin& Pad)
    {
        auto* RowBox=WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* FirstWidth=WidgetTree->ConstructWidget<USizeBox>();FirstWidth->SetWidthOverride(64.f);FirstWidth->SetContent(First);
        auto* SecondWidth=WidgetTree->ConstructWidget<USizeBox>();SecondWidth->SetWidthOverride(180.f);SecondWidth->SetContent(Second);
        RowBox->AddChildToHorizontalBox(FirstWidth)->SetVerticalAlignment(VAlign_Center);
        UHorizontalBoxSlot* SecondSlot=RowBox->AddChildToHorizontalBox(SecondWidth);SecondSlot->SetVerticalAlignment(VAlign_Center);SecondSlot->SetPadding(FMargin(0,0,20,0));
        UHorizontalBoxSlot* ThirdSlot=RowBox->AddChildToHorizontalBox(Third);ThirdSlot->SetVerticalAlignment(VAlign_Center);ThirdSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        RulesRows->AddChildToVerticalBox(RowBox)->SetPadding(Pad);
    };
    AddRow(LDPopup::Line(WidgetTree,TEXT("元素"),16.f,LDPopup::Sub,Scale),LDPopup::Line(WidgetTree,TEXT("效果"),16.f,LDPopup::Sub,Scale),
        LDPopup::Line(WidgetTree,TEXT("数值"),16.f,LDPopup::Sub,Scale),FMargin(0,0,0,6));
    RulesRows->AddChildToVerticalBox(LDPopup::Hairline(WidgetTree,LDPopup::Divider));
    for(int32 Index=0;Index<UE_ARRAY_COUNT(Numbers);++Index)
    {
        const bool bBase=Index==5;
        UTextBlock* NameCell=LDPopup::Line(WidgetTree,bBase?FString(TEXT("R")):FString(RulesElementTerm(Index)),22.f,
            bBase?LDPopup::TextInk:RulesElementInk(Index),Scale,LDUIFonts::ERole::Title);
        UTextBlock* EffectCell=LDPopup::Line(WidgetTree,bBase?FString(TEXT("反应基准伤害")):FString(LDTerms::ElementBriefs[Index]),17.f,LDPopup::Soft,Scale,
            LDUIFonts::ERole::Body,true);
        URichTextBlock* NumberCell=LDPopup::RichLine(WidgetTree,RulesTableStyles,Numbers[Index]);
        NumberCell->SetAutoWrapText(true);
        AddRow(NameCell,EffectCell,NumberCell,FMargin(0,7,0,7));
        RulesRows->AddChildToVerticalBox(LDPopup::Hairline(WidgetTree,LDPopup::RowRule));
    }
}

void ULDUIRoot::ShowReactionsGrid()
{
    // The elements on both axes, each pair once (the upper triangle): the reaction's name and one short line of what it does.
    // ELDCombatReaction numbers by element pair, in the rules' element order.
    static const uint8 PairReaction[5][5]={{0,1,3,4,5},{1,0,2,7,8},{3,2,0,10,11},{4,7,10,0,13},{5,8,11,13,0}};
    const float Scale=AppliedTextScale;
    const auto NewRow=[this](UWidget* Head,const FMargin& Pad)
    {
        auto* RowBox=WidgetTree->ConstructWidget<UHorizontalBox>();
        auto* HeadWidth=WidgetTree->ConstructWidget<USizeBox>();HeadWidth->SetWidthOverride(56.f);
        if(Head){HeadWidth->SetContent(Head);}
        RowBox->AddChildToHorizontalBox(HeadWidth)->SetVerticalAlignment(VAlign_Center);
        RulesRows->AddChildToVerticalBox(RowBox)->SetPadding(Pad);
        return RowBox;
    };
    const auto AddCell=[](UHorizontalBox* RowBox,UWidget* Cell)
    {
        UHorizontalBoxSlot* CellSlot=RowBox->AddChildToHorizontalBox(Cell);
        CellSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));CellSlot->SetVerticalAlignment(VAlign_Center);CellSlot->SetPadding(FMargin(0,0,18,0));
    };
    UHorizontalBox* HeadRow=NewRow(nullptr,FMargin(0,0,0,6));
    for(int32 Column=1;Column<5;++Column)
    {AddCell(HeadRow,LDPopup::Line(WidgetTree,RulesElementTerm(Column),22.f,RulesElementInk(Column),Scale,LDUIFonts::ERole::Title));}
    RulesRows->AddChildToVerticalBox(LDPopup::Hairline(WidgetTree,LDPopup::Divider));
    for(int32 RowIndex=0;RowIndex<4;++RowIndex)
    {
        UHorizontalBox* RowBox=NewRow(LDPopup::Line(WidgetTree,RulesElementTerm(RowIndex),22.f,RulesElementInk(RowIndex),Scale,LDUIFonts::ERole::Title),
            FMargin(0,9,0,9));
        for(int32 Column=1;Column<5;++Column)
        {
            const uint8 Reaction=Column>RowIndex?PairReaction[RowIndex][Column]:0;
            auto* Cell=WidgetTree->ConstructWidget<UVerticalBox>();
            if(Reaction>0)
            {
                Cell->AddChildToVerticalBox(LDPopup::Line(WidgetTree,LDTerms::ReactionNames[Reaction],20.f,LDPopup::TextInk,Scale,LDUIFonts::ERole::Strong));
                Cell->AddChildToVerticalBox(LDPopup::Line(WidgetTree,LDTerms::ReactionBriefs[Reaction],16.f,LDPopup::Soft,Scale,LDUIFonts::ERole::Body,true))
                    ->SetPadding(FMargin(0,2,0,0));
            }
            AddCell(RowBox,Cell);
        }
        RulesRows->AddChildToVerticalBox(LDPopup::Hairline(WidgetTree,LDPopup::RowRule));
    }
}

void ULDUIRoot::CloseMenu()
{
    if(!MenuPage){return;}
    if(Confirm==ELDRootConfirm::LeaveRoom){CloseConfirm();}
    if(bMenuOpen){LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);}
    bMenuOpen=false;
    PresentMenu(false);
    if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->SetMenuOpen(bInLobby);}
}

void ULDUIRoot::OpenConfirm(ELDRootConfirm Kind)
{
    const int32 Index=int32(Kind);
    if(Confirm!=ELDRootConfirm::None||!ConfirmRows.IsValidIndex(Index)||!ConfirmRows[Index]){return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    // The listen Host's departure ends the whole room for every player (APP_SPEC 9).
    const bool bHost=(PC&&PC->OwnerState.bLobbyHost)||GetWorld()->GetNetMode()==NM_ListenServer;
    const FLDPublicMatchView* Match=CurrentMatch(GetWorld()->GetGameState<ALDGameState>());
    const bool bLobbyPhase=Match&&Match->Phase==ELDMatchPhase::Lobby;
    switch(Kind)
    {
    case ELDRootConfirm::Exit: break;
    case ELDRootConfirm::Notice:
    {
        // Its context ("已返回主菜单") is the title, the reason the line under it.
        FString Head,Reason;
        if(!ConfirmNotice.Split(TEXT("："),&Head,&Reason)){Head=ConfirmNotice;Reason.Reset();}
        if(NoticeTitle){NoticeTitle->SetText(FText::FromString(Head));}
        const auto* Instance=GetGameInstance<ULDGameInstance>();
        if(RetryConnection){RetryConnection->SetVisibility(Instance&&Instance->CanReconnect()?ESlateVisibility::Visible:ESlateVisibility::Collapsed);}
        SetLine(NoticeBody,Reason.TrimStartAndEnd());
        break;
    }
    default:
    {
        bLeaveDanger=bHost;
        SetLine(LeaveTitle,bHost?TEXT("关闭房间？"):TEXT("离开房间？"));
        SetLine(ConfirmLeaveBody,bHost?TEXT("你是房主，离开会结束整个房间，所有玩家返回主菜单。")
            :bLobbyPhase?TEXT("离开后将返回主菜单；房间继续运行，其他成员仍留在房间里。")
            :TEXT("离开后不能重新加入本局"));
        if(UTextBlock* Cap=LDPopup::CaptionOf(ConfirmLeaveSlab))
        {
            Cap->SetText(FText::FromString(bHost?TEXT("关闭房间"):TEXT("离开")));
            Cap->SetColorAndOpacity(FSlateColor(bHost?LDBroadcast::White:LDPopup::SlabInk));
        }
        break;
    }
    }
    for(int32 Row=0;Row<ConfirmRows.Num();++Row)
    {
        if(Row!=Index){LDMotion::Snap(ConfirmRows[Row],false);}
    }
    Confirm=Kind;
    // The shade fades in under the dialog, which grows to its size; both go back the same way (CloseConfirm).
    LDMotion::Present(ConfirmLayer,true,UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::Visible,.12,.11));
    LDMotion::Present(ConfirmRows[Index],true,UIRootHow(LDMotion::EFrom::Small,0.f));
    LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);
    for(USizeBox* Page:{FrontendPage.Get(),LobbyPage.Get(),MenuPage.Get(),HowToPage.Get()}){if(Page){Page->SetIsEnabled(false);}}
    ConfirmCancels[Index]->SetKeyboardFocus();
}

void ULDUIRoot::CloseConfirm()
{
    if(Confirm==ELDRootConfirm::None){return;}
    Confirm=ELDRootConfirm::None;
    LDMotion::Present(ConfirmLayer,false,UIRootHow(LDMotion::EFrom::Nowhere,0.f,ESlateVisibility::Visible,.12,.11));
    for(UWidget* Dialog:ConfirmRows){LDMotion::Present(Dialog,false,UIRootHow(LDMotion::EFrom::Small,0.f));}
    LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);
    for(USizeBox* Page:{FrontendPage.Get(),LobbyPage.Get(),MenuPage.Get(),HowToPage.Get()}){if(Page){Page->SetIsEnabled(true);}}
    SetKeyboardFocus();
}

bool ULDUIRoot::PointerOverUI(bool bAllowMinimapHover) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&PC->Navigation->Enabled()&&PC->HUDUI&&PC->HUDUI->PointerOverUI(bAllowMinimapHover)){return true;}
    if(!FSlateApplication::IsInitialized()){return false;}
    if(Confirm!=ELDRootConfirm::None){return true;}
    const FVector2D Pointer=FSlateApplication::Get().GetCursorPos();
    // A hover over the enlarged map reaches the world like one over the minimap.
    if(!bAllowMinimapHover&&BigMap&&BigMap->IsHit(Pointer)){return true;}
    // A lobby the match's slabs still close over (TickWorld) no longer holds the pointer, nor does a page on its way out.
    const UWidget* Surfaces[]={FrontendPage.Get(),bInLobby?LobbyPage.Get():nullptr,MenuPage.Get()};
    for(const UWidget* Surface:Surfaces)
    {
        if(LDMotion::IsShown(Surface)&&Surface->GetCachedGeometry().IsUnderLocation(Pointer)){return true;}
    }
    return false;
}

void ULDUIRoot::ToggleMenu()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    if(PC->IsFrontend()&&bFrontendHidden)
    {
        if(!PanelOpen(PC->ControlsUI.Get())){RestoreFrontendPage(*PC);}
        return;
    }
    ToggleMainPanel(ELDUIMainPanel::Menu);
}

void ULDUIRoot::DismissMenu()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    if(PC->IsFrontend())
    {
        // Settings replaces the frontend page; TickFrontend hands the same page back once Settings closes.
        if(FrontendPage&&!bFrontendHidden)
        {
            CloseConfirm();
            bFrontendHidden=true;
            bMenuOpen=false;
            PresentFrontend();
        }
        return;
    }
    if(Confirm==ELDRootConfirm::LeaveRoom){CloseConfirm();}
    if(bMenuOpen&&MenuPage){bMenuOpen=false;PresentMenu(false);}
}

FReply ULDUIRoot::NativeOnKeyDown(const FGeometry& Geometry,const FKeyEvent& Event)
{
    if(Event.GetKey()!=EKeys::Escape){return Super::NativeOnKeyDown(Geometry,Event);}
    if(!Event.IsRepeat())
    {
        if(TextEditingOwner()==this){EndTextEditing();}
        else if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
        {
            PC->V05Back();
        }
    }
    return FReply::Handled();
}

FReply ULDUIRoot::NativeOnPreviewKeyDown(const FGeometry& Geometry,const FKeyEvent& Event)
{
    if(Event.GetKey()==EKeys::Enter && Event.IsControlDown())
    {
        if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()); PC && !Event.IsRepeat() && PC->ToggleDevTestMenu())
        {return FReply::Handled();}
        if(Event.IsRepeat()) {return FReply::Handled();}
    }
    if(!Event.IsRepeat() && !TextEditingOwner() && ActiveMainPanel()!=ELDUIMainPanel::Settings && Confirm==ELDRootConfirm::None)
    {
        if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
            PC && PC->HandleContextualKeyPress(Event.GetKey(), Event.IsAltDown(), Event.IsControlDown(), Event.IsShiftDown()))
        {
            return FReply::Handled();
        }
    }
    return Super::NativeOnPreviewKeyDown(Geometry,Event);
}

void ULDUIRoot::LeaveRoom()
{
    CloseConfirm();
    bShowFullRoomAddress=false;
    if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());PC&&!PC->IsFrontend()&&PC->OwnerState.Match)
    {PC->LeaveDemoRoom();}
    else{UGameplayStatics::OpenLevel(this,LDDemoEntry::FrontendMap);}
}

void ULDUIRoot::Leave(){LeaveRoom();}
void ULDUIRoot::Exit(){UKismetSystemLibrary::QuitGame(this,GetOwningPlayer(),EQuitPreference::Quit,false);}
void ULDUIRoot::Resume(){if(bMenuOpen){CloseMenu();}}
void ULDUIRoot::Ready(){if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->SetDemoReady(!PC->OwnerState.bReady);}}
void ULDUIRoot::StartMatch(){BrawlEnterAt=FPlatformTime::Seconds();if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer())){PC->StartDemoMatch();}}
