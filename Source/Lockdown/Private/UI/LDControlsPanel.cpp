#include "UI/LDControlsPanel.h"
#include "Audio/LDAudioSubsystem.h"
#include "Character/LDCameraSettings.h"
#include "Character/LDHitFeel.h"
#include "UI/LDControlSettings.h"
#include "UI/LDBroadcastPaint.h"
#include "UI/LDFxPaint.h"
#include "UI/LDMotion.h"
#include "UI/LDPopup.h"
#include "UI/LDTween.h"
#include "UI/LDHUDStyle.h"
#include "UI/LDUIInks.h"
#include "UI/LDWidgets.h"
#include "Framework/LDPlayerController.h"
#include "Framework/LDGameInstance.h"
#include "Framework/LDGameState.h"
#include "UI/LDUIRoot.h"
#include "UI/LDHUD.h"
#include "UI/LDFirstMatchGuide.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/SizeBoxSlot.h"
#include "Components/Slider.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "CoreGlobals.h"
#include "GameFramework/GameUserSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace
{
    using ECategory=ULDControlsPanel::ECategory;
    using FPainter=TFunction<void(const LDUIPaint::FContext&)>;

    // Local presentation of the settings page only (the popup kit's tokens, LDPopup); no rule or value lives here. Orange is
    // only the open tab, the chosen option, a switch that is on, the capturing key and an available primary action.
    const FLinearColor NoteInk=LDInk::NoteGrey;
    const FLinearColor ChangedInk=LDPopup::Accent;
    const FLinearColor ProblemInk=LDHUDStyle::TextWarning;
    // 1080p sizes of the mock (menus redesign, Settings): type in px, then the rail, the page's side padding, the row and the
    // fixed control column with its slider, numeral and stepper widths (room for 125% text).
    constexpr float SettingNamePx=21.f,NotePx=15.f,SettingValuePx=26.f,ChoicePx=18.f,KeyPx=20.f,ChipPx=16.f,SmallPx=16.f;
    constexpr float RailWidth=230.f,PageSide=44.f,RowHeight=58.f,ControlColumn=600.f,SliderWidth=420.f,SliderValueWidth=110.f;
    constexpr float ValueWidth=200.f,KeyWidth=150.f,PageHeight=840.f,ChipMaxWidth=620.f;
    // How long a plain result (or a problem) stays in the title bar's storage button.
    constexpr double ResultSeconds=4.,ProblemSeconds=8.;
    // One press of the camera pan speed arrows; the legal domain itself belongs to ULDControlSettings.
    constexpr float PanStepCmPerSec=300;
    constexpr int32 QualityLevels=5;
    // How long an applied window mode or resolution waits to be kept before it reverts by itself (a local UI timing).
    constexpr double DisplayTrialSeconds=15.;
    const TCHAR* const QualityNames[QualityLevels]={TEXT("低"),TEXT("中"),TEXT("高"),TEXT("极高"),TEXT("电影级")};
    constexpr ELDMinimapOrientation Orientations[]={ELDMinimapOrientation::Camera,ELDMinimapOrientation::Facing,ELDMinimapOrientation::North};
    const TCHAR* const VSyncHint=TEXT("帧率不超过刷新率；显卡吃紧时掉帧更多、操作延迟更高");
    // Each preset's fixed render scale (PerfIndexValues_ResolutionQuality, 50/71/87/100/100) and its one tradeoff.
    const TCHAR* const QualityHints[QualityLevels]={
        TEXT("渲染比例 50% · 最省显卡，画面明显变糊"),
        TEXT("渲染比例 71% · 光照与阴影简化"),
        TEXT("渲染比例 87% · 完整实时光照"),
        TEXT("渲染比例 100% · 对显卡要求最高的常规档"),
        TEXT("渲染比例 100% · 面向截图录像，不建议对局使用")};
    // The unapplied-draft prompt names what Esc does next, so it never just toggles the prompt away and back.
    const TCHAR* const CloseDraftText=TEXT("其他页已生效的更改会保留。再按 Esc 将放弃画面更改并返回。");
    struct FWindowModeOption { EWindowMode::Type Mode; const TCHAR* Name; const TCHAR* Button; };
    constexpr FWindowModeOption WindowModes[] = {
        { EWindowMode::WindowedFullscreen, TEXT("无边框全屏"), TEXT("WindowModeBorderless") },
        { EWindowMode::Fullscreen, TEXT("独占全屏"), TEXT("WindowModeFullscreen") },
        { EWindowMode::Windowed, TEXT("窗口化"), TEXT("WindowModeWindowed") }
    };
    const TCHAR* WindowModeName(EWindowMode::Type Mode)
    {
        for (const auto& Entry : WindowModes) { if (Entry.Mode == Mode) { return Entry.Name; } }
        return TEXT("无边框全屏");
    }
    struct FFrameRateOption { float Value; const TCHAR* Label; const TCHAR* Button; };
    constexpr FFrameRateOption FrameRateOptions[] = {
        { 60.f, TEXT("60"), TEXT("FPSLimit60") },
        { 120.f, TEXT("120"), TEXT("FPSLimit120") },
        { 144.f, TEXT("144"), TEXT("FPSLimit144") },
        { 240.f, TEXT("240"), TEXT("FPSLimit240") },
        { 0.f, TEXT("无限制"), TEXT("FPSLimitUnlimited") }
    };
    FString FrameRateLabel(float Limit)
    {
        if (Limit <= 0.f) { return TEXT("无限制"); }
        for (const auto& Opt : FrameRateOptions)
        {
            if (Opt.Value > 0.f && FMath::IsNearlyEqual(Limit, Opt.Value, .5f)) { return Opt.Label; }
        }
        return FString::Printf(TEXT("%.0f"), Limit);
    }

    // Tab names are stable automation handles; titles are player-facing copy only.
    struct FCategoryInfo {const TCHAR* Title;const TCHAR* Tab;};
    const FCategoryInfo Categories[ULDControlsPanel::CategoryCount]={
        {TEXT("画面"),TEXT("TabDisplay")},{TEXT("音频"),TEXT("TabAudio")},{TEXT("操作"),TEXT("TabControls")},
        {TEXT("镜头"),TEXT("TabCamera")},{TEXT("界面"),TEXT("TabInterface")},{TEXT("特效"),TEXT("TabEffects")}};
    const TCHAR* CategoryTitle(ECategory Category){return Categories[int32(Category)].Title;}
    // The automation name of one effects row: "Feel" plus the console name after "ld.Feel.", then Lower/Higher/Value.
    FName EffectPart(int32 Field,const TCHAR* Suffix)
    {return FName(*(FString(TEXT("Feel"))+FString(LDHitFeel::Fields()[Field].ConsoleName).RightChop(8)+Suffix));}

    FName Part(FName Base,const TCHAR* Suffix){return FName(*(Base.ToString()+Suffix));}
    const TCHAR* OnOff(bool Value){return Value?TEXT("开"):TEXT("关");}
    FString QualityName(const Scalability::FQualityLevels& Quality)
    {const int32 Level=Quality.GetSingleQualityLevel();return Level>=0&&Level<QualityLevels?QualityNames[Level]:TEXT("自定义");}
    FString QualityHint(const Scalability::FQualityLevels& Quality)
    {
        const int32 Level=Quality.GetSingleQualityLevel();
        if(Level>=0&&Level<QualityLevels){return QualityHints[Level];}
        // The engine default (a fresh profile or restored defaults) is one preset's groups at render scale 0, which the
        // engine resolves from the display resolution; it matches no preset, so it reads as custom.
        const int32 Min=Quality.GetMinQualityLevel();
        if(Min>=0&&Min<QualityLevels)
        {
            Scalability::FQualityLevels Uniform=Quality;Uniform.SetFromSingleQualityLevel(Min);Uniform.ResolutionQuality=0.f;
            if(Uniform==Quality)
            {return FString::Printf(TEXT("默认%s档 · 渲染比例随显示器分辨率自动定"),QualityNames[Min]);}
        }
        return FString();
    }
    FName OrientationButton(ELDMinimapOrientation Value)
    {return Value==ELDMinimapOrientation::Facing?FName(TEXT("MinimapFacing")):Value==ELDMinimapOrientation::North?FName(TEXT("MinimapNorth")):FName(TEXT("MinimapCamera"));}
    constexpr int32 InterfaceScales[]={80,90,100,110};
    FName InterfaceScaleButton(int32 Percent){return FName(*FString::Printf(TEXT("InterfaceScale%d"),Percent));}
    // P1-B 地面投掷超射程规则: the three rules in Settings order, their automation names and their short segment captions.
    struct FOverreachOption { ELDGroundOverreach Value; const TCHAR* Button; const TCHAR* Caption; };
    constexpr FOverreachOption OverreachOptions[] = {
        { ELDGroundOverreach::Smart, TEXT("GroundOverreachSmart"), TEXT("智能分化") },
        { ELDGroundOverreach::ClampAll, TEXT("GroundOverreachClamp"), TEXT("全部锁射程瞬发") },
        { ELDGroundOverreach::ApproachAll, TEXT("GroundOverreachApproach"), TEXT("全部走近投放") }
    };

    // A text line at a 1080p pixel size (the kit's type), optionally under a stable name.
    UTextBlock* MakeText(UWidgetTree* Tree,const FString& Value,float Px,const FLinearColor& Color,LDUIFonts::ERole Role=LDUIFonts::ERole::Body,
        bool bWrap=false,FName Name=NAME_None)
    {
        UTextBlock* Out=LDWidgets::Text(Tree,Value,1,Name,Role);
        Out->SetFont(LDUIFonts::Font(Role,FMath::Max(1.f,FMath::RoundToFloat(LDBroadcastPaint::PointsOf(Px)))));
        Out->SetColorAndOpacity(FSlateColor(Color));Out->SetAutoWrapText(bWrap);
        return Out;
    }
    UButton* Find(UWidgetTree* Tree,FName Name){return CastChecked<UButton>(Tree->FindWidget(Name));}
    void Show(UWidget* Widget,bool bShown,ESlateVisibility Visible=ESlateVisibility::Visible)
    {Widget->SetVisibility(bShown?Visible:ESlateVisibility::Collapsed);}
    void SetNote(UTextBlock* Note,const FString& Value,const FLinearColor& Color)
    {Note->SetText(FText::FromString(Value));Note->SetColorAndOpacity(Color);Show(Note,!Value.IsEmpty(),ESlateVisibility::HitTestInvisible);}
    void SetInk(UButton* Button,const FLinearColor& Color)
    {
        UTextBlock* Words=LDPopup::CaptionOf(Cast<ULDCommandButton>(Button));
        const FSlateColor Ink(Color);
        if(Words&&Words->GetColorAndOpacity()!=Ink){Words->SetColorAndOpacity(Ink);}
    }

    FBox2D Whole(const LDUIPaint::FContext& P){return FBox2D(FVector2D::ZeroVector,FVector2D(P.Geometry.GetLocalSize()));}
    UWidget* PaintOnly(UWidgetTree* Tree,FPainter Painter)
    {
        auto* Layer=Tree->ConstructWidget<ULDPaintLayer>();Layer->Painter=MoveTemp(Painter);
        return Layer;
    }
    // Child inset over a painted surface that fills the overlay; bCentre centres the child instead of filling.
    UOverlay* Painted(UWidgetTree* Tree,UWidget* Child,const FMargin& Inset,FPainter Painter,bool bCentre=false)
    {
        auto* Surface=Tree->ConstructWidget<UOverlay>();
        UOverlaySlot* LayerSlot=Surface->AddChildToOverlay(PaintOnly(Tree,MoveTemp(Painter)));
        LayerSlot->SetHorizontalAlignment(HAlign_Fill);LayerSlot->SetVerticalAlignment(VAlign_Fill);
        UOverlaySlot* ChildSlot=Surface->AddChildToOverlay(Child);
        ChildSlot->SetHorizontalAlignment(bCentre?HAlign_Center:HAlign_Fill);ChildSlot->SetVerticalAlignment(bCentre?VAlign_Center:VAlign_Fill);
        ChildSlot->SetPadding(Inset);
        return Surface;
    }
    // A command button with no face of its own: the painted content is the whole surface (as the kit builds its parts).
    ULDCommandButton* Bare(UWidgetTree* Tree,const FString& Value,TFunction<void()> Action,FName Name,UTextBlock*& OutLabel)
    {
        ULDCommandButton* Button=LDWidgets::Button(Tree,Value,MoveTemp(Action),false,Name);
        LDWidgets::SetLook(Button,LDUIPaint::EButton::Ghost);
        FButtonStyle Style=Button->GetStyle();
        Style.Normal=FSlateNoResource();Style.Hovered=FSlateNoResource();Style.Pressed=FSlateNoResource();Style.Disabled=FSlateNoResource();
        Style.NormalPadding=Style.PressedPadding=FMargin(0);Button->SetStyle(Style);
        OutLabel=CastChecked<UTextBlock>(Button->GetContent());
        OutLabel->RemoveFromParent();
        OutLabel->SetAutoWrapText(false);OutLabel->SetJustification(ETextJustify::Center);
        return Button;
    }
    struct FLook{bool bHot=false;bool bDown=false;bool bFocus=false;bool bOff=false;};
    FLook LookOf(const TWeakObjectPtr<UButton>& Weak)
    {
        FLook Look;
        if(!Weak.IsValid()){return Look;}
        Look.bOff=!Weak->GetIsEnabled();
        Look.bHot=!Look.bOff&&Weak->IsHovered();
        Look.bFocus=Weak->HasKeyboardFocus();
        Look.bDown=!Look.bOff&&Weak->IsPressed();
        return Look;
    }
    void StrokeSlab(const LDUIPaint::FContext& P,int32 Layer,const FBox2D& Box,const FLinearColor& Color,float Width)
    {
        TArray<FVector2D> Points=LDBroadcastPaint::Slab(Box);
        if(Points.Num()>0){const FVector2D First=Points[0];Points.Add(First);}
        P.Stroke(Layer,Points,Color,Width);
    }

    // An option of a segmented choice: the kit's outlined leaning button; the chosen one is the orange slab with an ink caption.
    ULDCommandButton* Choice(UWidgetTree* Tree,const FString& Value,TFunction<void()> Action,FName Name,TFunction<bool()> IsChosen)
    {
        UTextBlock* Words=nullptr;
        ULDCommandButton* Button=Bare(Tree,Value,MoveTemp(Action),Name,Words);
        Words->SetFont(LDPopup::BodyFont(ChoicePx,1.f,true));Words->SetColorAndOpacity(FSlateColor(LDPopup::GhostInk));
        TWeakObjectPtr<UButton> Weak(Button);
        const TSharedRef<LDTween::FFollow> Landed=MakeShared<LDTween::FFollow>();
        Button->SetContent(Painted(Tree,Words,FMargin(18.f,7.f),[Weak,IsChosen,Landed](const LDUIPaint::FContext& P)
        {
            const FLook Look=LookOf(Weak);
            const FBox2D Box=Whole(P);
            const bool bChosen=IsChosen&&IsChosen();
            const float Across=Landed->To(bChosen?1.f:0.f,FPlatformTime::Seconds(),.16);
            if(bChosen)
            {
                LDBroadcastPaint::FillSlab(P,P.Layer,FBox2D(Box.Min,FVector2D(FMath::Lerp(Box.Min.X+FMath::Min(16.,Box.GetSize().X),Box.Max.X,double(Across)),Box.Max.Y)),
                    Look.bHot?LDPopup::SlabFillHot:LDPopup::SlabFill);
                if(Look.bFocus){StrokeSlab(P,P.Layer+1,Box,FLinearColor::White,2.f);}
                return;
            }
            if(Look.bHot||Look.bDown){LDBroadcastPaint::FillSlab(P,P.Layer,Box,LDInk::Light(Look.bDown?.04f:.08f));}
            StrokeSlab(P,P.Layer+1,Box,Look.bOff?LDPopup::Hole:Look.bHot||Look.bFocus?LDPopup::Soft:LDPopup::GhostEdge,Look.bFocus?2.f:1.5f);
        }));
        return Button;
    }
    // A switch: a track with its knob plus the state word, so on and off never rely on colour alone. On is the orange track.
    ULDCommandButton* Switch(UWidgetTree* Tree,FName Name,TFunction<void()> Action,TFunction<bool()> IsOn)
    {
        UTextBlock* Unused=nullptr;
        ULDCommandButton* Button=Bare(Tree,TEXT(""),MoveTemp(Action),Name,Unused);
        TWeakObjectPtr<UButton> Weak(Button);
        auto* Track=Tree->ConstructWidget<USizeBox>();Track->SetWidthOverride(52.f);Track->SetHeightOverride(26.f);
        const TSharedRef<LDTween::FFollow> Slide=MakeShared<LDTween::FFollow>();
        Track->SetContent(PaintOnly(Tree,[Weak,IsOn,Slide](const LDUIPaint::FContext& P)
        {
            const FLook Look=LookOf(Weak);
            const FBox2D Box=Whole(P);
            const bool bOn=IsOn&&IsOn();
            // The knob slides and pours the orange in behind it.
            const float Across=Slide->To(bOn?1.f:0.f,FPlatformTime::Seconds(),.15);
            if(!bOn||Look.bFocus){LDBroadcastPaint::Frame(P,P.Layer+1,Box,Look.bFocus?FLinearColor::White:Look.bHot?LDPopup::Soft:LDPopup::GhostEdge,Look.bFocus?2.f:1.f);}
            const double Knob=Box.GetSize().Y-8.;
            const double X=FMath::Lerp(Box.Min.X+4.,Box.Max.X-4.-Knob,double(Across));
            LDBroadcastPaint::Block(P,P.Layer,Box,LDPopup::Divider);
            if(Across>.001f)
            {LDBroadcastPaint::Block(P,P.Layer,FBox2D(Box.Min,FVector2D(FMath::Min(Box.Max.X,X+Knob+4.),Box.Max.Y)),Look.bHot?LDPopup::SlabFillHot:LDPopup::SlabFill);}
            LDBroadcastPaint::Block(P,P.Layer+2,FBox2D(FVector2D(X,Box.Min.Y+4.),FVector2D(X+Knob,Box.Max.Y-4.)),FMath::Lerp(LDPopup::Sub,LDPopup::SlabInk,Across));
        }));
        auto* Line=Tree->ConstructWidget<UHorizontalBox>();
        Line->AddChildToHorizontalBox(Track)->SetVerticalAlignment(VAlign_Center);
        auto* State=MakeText(Tree,TEXT(""),SettingNamePx,LDPopup::TextInk,LDUIFonts::ERole::Body,false,Part(Name,TEXT("State")));
        UHorizontalBoxSlot* StateSlot=Line->AddChildToHorizontalBox(State);StateSlot->SetPadding(FMargin(12,0,0,0));StateSlot->SetVerticalAlignment(VAlign_Center);
        Line->SetVisibility(ESlateVisibility::HitTestInvisible);
        Button->SetContent(Line);
        return Button;
    }
    // An arrow of a stepper: a small outlined square; at the end of the range it is disabled instead of wrapping around.
    ULDCommandButton* Arrow(UWidgetTree* Tree,FName Name,const TCHAR* Glyph,TFunction<void()> Action)
    {
        UTextBlock* Words=nullptr;
        ULDCommandButton* Button=Bare(Tree,Glyph,MoveTemp(Action),Name,Words);
        Words->SetFont(LDPopup::BodyFont(24.f,1.f,true));Words->SetColorAndOpacity(FSlateColor(LDPopup::Soft));
        TWeakObjectPtr<UButton> Weak(Button);
        auto* Box=Tree->ConstructWidget<USizeBox>();Box->SetWidthOverride(42.f);Box->SetHeightOverride(40.f);
        Box->SetContent(Painted(Tree,Words,FMargin(0.f,0.f,0.f,3.f),[Weak](const LDUIPaint::FContext& P)
        {
            const FLook Look=LookOf(Weak);
            if(Look.bHot||Look.bDown){LDBroadcastPaint::Block(P,P.Layer,Whole(P),LDInk::Light(Look.bDown?.04f:.08f));}
            LDBroadcastPaint::Frame(P,P.Layer+1,Whole(P),Look.bFocus?FLinearColor::White:Look.bOff?LDPopup::Hole:Look.bHot?LDPopup::Soft:LDPopup::GhostEdge,Look.bFocus?2.f:1.5f);
        },true));
        Button->SetContent(Box);
        return Button;
    }
    // An ordered value in large numerals between two arrows.
    UHorizontalBox* Stepper(UWidgetTree* Tree,FName Lower,FName Higher,FName Value,TFunction<void()> OnLower,TFunction<void()> OnHigher)
    {
        auto* Line=Tree->ConstructWidget<UHorizontalBox>();
        Line->AddChildToHorizontalBox(Arrow(Tree,Lower,TEXT("‹"),MoveTemp(OnLower)))->SetVerticalAlignment(VAlign_Center);
        auto* Shown=MakeText(Tree,TEXT(""),SettingValuePx,LDPopup::TextInk,LDUIFonts::ERole::Figure,false,Value);Shown->SetJustification(ETextJustify::Center);
        auto* ValueBox=Tree->ConstructWidget<USizeBox>();ValueBox->SetWidthOverride(ValueWidth);
        CastChecked<USizeBoxSlot>(ValueBox->SetContent(Shown))->SetVerticalAlignment(VAlign_Center);
        Line->AddChildToHorizontalBox(ValueBox)->SetVerticalAlignment(VAlign_Center);
        Line->AddChildToHorizontalBox(Arrow(Tree,Higher,TEXT("›"),MoveTemp(OnHigher)))->SetVerticalAlignment(VAlign_Center);
        return Line;
    }
    void SetStepper(UWidgetTree* Tree,FName Lower,FName Higher,FName Value,const FString& Shown,bool bCanLower,bool bCanRaise)
    {
        CastChecked<UTextBlock>(Tree->FindWidget(Value))->SetText(FText::FromString(Shown));
        Find(Tree,Lower)->SetIsEnabled(bCanLower);Find(Tree,Higher)->SetIsEnabled(bCanRaise);
    }
    // A key binding: the key as a keycap; the capturing one is filled orange.
    ULDCommandButton* KeyCap(UWidgetTree* Tree,FName Name,TFunction<void()> Action,TFunction<bool()> IsCapturing)
    {
        UTextBlock* Words=nullptr;
        ULDCommandButton* Button=Bare(Tree,TEXT(""),MoveTemp(Action),Name,Words);
        Words->SetFont(LDPopup::BodyFont(KeyPx,1.f,true));Words->SetColorAndOpacity(FSlateColor(LDPopup::Soft));
        TWeakObjectPtr<UButton> Weak(Button);
        auto* Box=Tree->ConstructWidget<USizeBox>();Box->SetMinDesiredWidth(KeyWidth);
        Box->SetContent(Painted(Tree,Words,FMargin(16.f,6.f),[Weak,IsCapturing](const LDUIPaint::FContext& P)
        {
            const FLook Look=LookOf(Weak);
            if(IsCapturing&&IsCapturing()){P.Fill(P.Layer,Whole(P),LDPopup::SlabFill,4.f);}
            else if(Look.bHot||Look.bDown){P.Fill(P.Layer,Whole(P),LDInk::Light(.08f),4.f);}
            P.Frame(P.Layer+1,LDUIPaint::EShape::Rounded,Whole(P),Look.bFocus?FLinearColor::White:Look.bOff?LDPopup::Hole:Look.bHot?LDPopup::Soft:LDPopup::Faint,
                Look.bFocus?2.f:1.5f,4.f);
        },true));
        Button->SetContent(Box);
        return Button;
    }
    // The title bar's small outlined storage button (16 px grey, a 1 px edge, padding 14/6).
    UOverlay* ChipFace(UWidgetTree* Tree,UTextBlock* Words,TWeakObjectPtr<UButton> Weak)
    {
        // One line: a wrapped label in the title bar's auto-sized slot measures against its last width and breaks early.
        Words->SetAutoWrapText(false);Words->SetClipping(EWidgetClipping::ClipToBounds);
        auto* Limit=Tree->ConstructWidget<USizeBox>();Limit->SetMaxDesiredWidth(ChipMaxWidth);Limit->SetContent(Words);
        return Painted(Tree,Limit,FMargin(14.f,6.f),[Weak](const LDUIPaint::FContext& P)
        {
            const FLook Look=LookOf(Weak);
            if(Look.bHot||Look.bDown){LDBroadcastPaint::Block(P,P.Layer,Whole(P),LDInk::Light(.06f));}
            LDBroadcastPaint::Frame(P,P.Layer+1,Whole(P),Look.bFocus?FLinearColor::White:Look.bHot?LDPopup::Soft:LDPopup::GhostEdge,Look.bFocus?2.f:1.f);
        });
    }
    ULDCommandButton* Chip(UWidgetTree* Tree,const FString& Value,TFunction<void()> Action,FName Name)
    {
        UTextBlock* Words=nullptr;
        ULDCommandButton* Button=Bare(Tree,Value,MoveTemp(Action),Name,Words);
        Words->SetFont(LDPopup::BodyFont(ChipPx,1.f));Words->SetColorAndOpacity(FSlateColor(LDPopup::Sub));Words->SetJustification(ETextJustify::Left);
        Button->SetContent(ChipFace(Tree,Words,TWeakObjectPtr<UButton>(Button)));
        return Button;
    }

    // One setting: its name (and a note under it, when there is one) on the left, its control right-aligned in a fixed right
    // column so every control ends on the same edge; at least 58 px with the row rule under it. Returns the note, which a row
    // may later rewrite with its current state.
    // IsEdited, when given, marks a row whose value is changed but not applied yet with a white rule at its left.
    UTextBlock* AddRow(UWidgetTree* Tree,UVerticalBox* Page,const FString& Name,const FString& Note,UWidget* Control,TFunction<bool()> IsEdited=nullptr)
    {
        auto* Line=Tree->ConstructWidget<UHorizontalBox>();
        if(IsEdited)
        {
            const TSharedRef<LDTween::FFollow> Grown=MakeShared<LDTween::FFollow>();
            auto* Mark=Tree->ConstructWidget<USizeBox>();Mark->SetWidthOverride(5.f);Mark->SetVisibility(ESlateVisibility::HitTestInvisible);
            Mark->SetContent(PaintOnly(Tree,[IsEdited=MoveTemp(IsEdited),Grown](const LDUIPaint::FContext& P)
            {
                const float Tall=Grown->To(IsEdited()?1.f:0.f,FPlatformTime::Seconds(),.18);
                if(Tall<=.001f){return;}
                const FBox2D Box=Whole(P);const double Mid=Box.GetCenter().Y,Half=Box.GetSize().Y*.5*Tall;
                LDBroadcastPaint::Block(P,P.Layer,FBox2D(FVector2D(Box.Min.X,Mid-Half),FVector2D(Box.Max.X,Mid+Half)),FLinearColor::White);
            }));
            // It hangs in the page's side padding and takes no room of the row.
            auto* MarkSlot=Line->AddChildToHorizontalBox(Mark);MarkSlot->SetPadding(FMargin(-16.f,0.f,11.f,0.f));MarkSlot->SetVerticalAlignment(VAlign_Fill);
        }
        auto* Words=Tree->ConstructWidget<UVerticalBox>();
        Words->AddChildToVerticalBox(MakeText(Tree,Name,SettingNamePx,LDPopup::TextInk,LDUIFonts::ERole::Body,true));
        auto* NoteText=MakeText(Tree,Note,NotePx,NoteInk,LDUIFonts::ERole::Body,true);
        Words->AddChildToVerticalBox(NoteText)->SetPadding(FMargin(0,3,0,0));
        Show(NoteText,!Note.IsEmpty(),ESlateVisibility::HitTestInvisible);
        auto* WordsSlot=Line->AddChildToHorizontalBox(Words);WordsSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        WordsSlot->SetVerticalAlignment(VAlign_Center);WordsSlot->SetPadding(FMargin(0,0,24,0));
        auto* Column=Tree->ConstructWidget<USizeBox>();Column->SetWidthOverride(ControlColumn);
        auto* ControlSlot=CastChecked<USizeBoxSlot>(Column->SetContent(Control));
        ControlSlot->SetHorizontalAlignment(HAlign_Right);ControlSlot->SetVerticalAlignment(VAlign_Center);
        Line->AddChildToHorizontalBox(Column)->SetVerticalAlignment(VAlign_Center);
        auto* RowBox=Tree->ConstructWidget<USizeBox>();RowBox->SetMinDesiredHeight(RowHeight);
        CastChecked<USizeBoxSlot>(RowBox->SetContent(Line))->SetPadding(FMargin(0,6));
        Page->AddChildToVerticalBox(RowBox);
        Page->AddChildToVerticalBox(LDPopup::Hairline(Tree,LDPopup::RowRule));
        return NoteText;
    }
    void AddSection(UWidgetTree* Tree,UVerticalBox* Page,const TCHAR* Title)
    {Page->AddChildToVerticalBox(LDPopup::Section(Tree,Title,1.f))->SetPadding(FMargin(0,26,0,8));}

    // Keeps a whole row (its control and its result line) in view, also at the bottom edge of a page. A note sits in the
    // name column of a row line inside the row's height box.
    UWidget* RowOf(UWidget* Note)
    {
        UWidget* Words=Note?Note->GetParent():nullptr;
        UWidget* Line=Words?Words->GetParent():nullptr;
        return Line?Line->GetParent():nullptr;
    }
    void RevealRow(UWidget* Row)
    {
        for(UWidget* Parent=Row?Row->GetParent():nullptr;Parent;Parent=Parent->GetParent())
        {if(auto* List=Cast<UScrollBox>(Parent)){List->ScrollWidgetIntoView(Row,false,EDescendantScrollDestination::IntoView,8);return;}}
    }
    int32 BindingIndex(FName Action)
    {return ULDControlSettings::Definitions().IndexOfByPredicate([Action](const FLDControlBinding& B){return B.Action==Action;});}
}

TSharedRef<SWidget> ULDControlsPanel::RebuildWidget()
{
    SetIsFocusable(true);
    if(!Feedback)
    {
        // Every interactive control is built once under a stable name (automation and Back routing find it by name, never by
        // copy); later refreshes only change text, chosen states, enablement and visibility. Built at text scale 1; Populate
        // rescales the whole tree to the player's text size.
        UWidgetTree* Tree=WidgetTree;
        auto* Root=Tree->ConstructWidget<UOverlay>();Tree->RootWidget=Root;
        auto AddLayer=[Root](UWidget* Layer){UOverlaySlot* Placed=Root->AddChildToOverlay(Layer);Placed->SetHorizontalAlignment(HAlign_Fill);Placed->SetVerticalAlignment(VAlign_Fill);};
        // The world keeps running under Settings (MOVEMENT_INPUT_AND_CAMERA input ownership); the shade separates the page from
        // it and takes the pointer so nothing under it is clicked. The HUD stays drawn under it.
        UBorder* Shade=LDPopup::ShadeLayer(Tree);Shade->SetVisibility(ESlateVisibility::Visible);Shade->SetPadding(FMargin(24));
        AddLayer(Shade);
        LDPopup::FFrameArgs Args;
        Args.Title=TEXT("设置");Args.Width=LDPopup::PageWidth;Args.Height=PageHeight;Args.BodyPad=FMargin(0);
        Args.Surface=LDPopup::FFrameArgs::ESurface::Guide;
        Args.OnClose=[this](){Close();};Args.CloseName=TEXT("CloseKey");
        const LDPopup::FFrame Dialog=LDPopup::Frame(Tree,Args,1.f);
        // Esc itself closes; keyboard order starts at the rail, not at the keycap.
PRAGMA_DISABLE_DEPRECATION_WARNINGS
        Dialog.Close->IsFocusable=false;
PRAGMA_ENABLE_DEPRECATION_WARNINGS
        // The 1400x840 page shrinks to fit a smaller window (1280x720, 4:3); at 125% text its pages scroll.
        auto* FitBox=Tree->ConstructWidget<UScaleBox>();FitBox->SetStretch(EStretch::ScaleToFit);FitBox->SetStretchDirection(EStretchDirection::DownOnly);
        FitBox->SetContent(Dialog.Root);Shade->SetContent(FitBox);DialogFace=Dialog.Root;

        // Title bar, right: the match notice, then the local storage state as one small button (only while storage needs an
        // answer) or the last result for a few seconds.
        MatchNote=MakeText(Tree,TEXT("对局不会暂停，角色仍在场上"),SmallPx,LDHUDStyle::TextWarning,LDUIFonts::ERole::Body,false,TEXT("MatchNote"));
        Dialog.HeadRight->AddChildToHorizontalBox(MatchNote)->SetVerticalAlignment(VAlign_Center);
        auto AddChip=[&Dialog](UWidget* Piece){UHorizontalBoxSlot* Placed=Dialog.HeadRight->AddChildToHorizontalBox(Piece);Placed->SetVerticalAlignment(VAlign_Center);Placed->SetPadding(FMargin(16,0,0,0));};
        AddChip(Chip(Tree,TEXT("设置未保存 · 立即保存"),[this]()
        {
            if(auto* Instance=SettingsInstance.Get()){const auto Result=Instance->FlushLocalSettings(true);SetFeedback(Result.Message,!Result.IsSaved());}
            Populate();
        },TEXT("RetryLocalSave")));
        AddChip(Chip(Tree,TEXT("仅本次运行有效 · 恢复设置文件"),[this](){ShowRecoveryConfirmation();},TEXT("RecoverLocalSettings")));
        Feedback=MakeText(Tree,TEXT(""),ChipPx,LDPopup::Sub);Feedback->SetJustification(ETextJustify::Left);
        FeedbackChip=ChipFace(Tree,Feedback,nullptr);FeedbackChip->SetVisibility(ESlateVisibility::Collapsed);
        AddChip(FeedbackChip);

        // Body: the tab rail, its divider, then the shown page.
        auto* Columns=Tree->ConstructWidget<UHorizontalBox>();
        Dialog.Body->AddChildToVerticalBox(Columns)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto* Rail=Tree->ConstructWidget<UVerticalBox>();
        auto* RailBox=Tree->ConstructWidget<USizeBox>();RailBox->SetWidthOverride(RailWidth);RailBox->SetContent(Rail);
        Columns->AddChildToHorizontalBox(RailBox)->SetPadding(FMargin(0,6,0,0));
        for(int32 Index=0;Index<CategoryCount;++Index)
        {
            const ECategory Target=static_cast<ECategory>(Index);
            ULDCommandButton* Tab=LDPopup::RailTab(Tree,FString::Printf(TEXT("%02d    %s"),Index+1,*FString(Categories[Index].Title)),[this,Target](){ShowCategory(Target);},Categories[Index].Tab,
                [this,Index](){return int32(Category)==Index;},1.f);
            RailTabs.Add(Tab);Rail->AddChildToVerticalBox(Tab);
            // The hit-feel tuning page is a development tool: a shipping build has no 特效 tab.
            if(UE_BUILD_SHIPPING&&Target==ECategory::Effects){Tab->SetVisibility(ESlateVisibility::Collapsed);}
        }
        auto* RailEdge=Tree->ConstructWidget<USizeBox>();RailEdge->SetWidthOverride(1.f);
        RailEdge->SetContent(PaintOnly(Tree,[](const LDUIPaint::FContext& P){LDBroadcastPaint::Block(P,P.Layer,Whole(P),LDPopup::Divider);}));
        RailEdge->SetVisibility(ESlateVisibility::HitTestInvisible);
        Columns->AddChildToHorizontalBox(RailEdge);
        auto* Body=Tree->ConstructWidget<UVerticalBox>();
        Columns->AddChildToHorizontalBox(Body)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        auto AddPage=[this,Body](UWidget* Page){Pages.Add(Page);Body->AddChildToVerticalBox(Page)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));};
        auto NewPage=[Tree](UScrollBox*& Scroll)
        {
            Scroll=Tree->ConstructWidget<UScrollBox>();Scroll->SetScrollBarVisibility(ESlateVisibility::Visible);
            auto* Content=Tree->ConstructWidget<UVerticalBox>();
            CastChecked<UScrollBoxSlot>(Scroll->AddChild(Content))->SetPadding(FMargin(PageSide,0,PageSide,16));return Content;
        };
        // Chosen options and switches are drawn from ChosenOptions (the applied values, refreshed by Populate).
        auto IsChosen=[this](FName Option){return TFunction<bool()>([this,Option](){return ChosenOptions.Contains(Option);});};
        auto AddSegment=[this,Tree,IsChosen](UHorizontalBox* Segments,FName Option,const FString& Caption,TFunction<void()> Action)
        {Segments->AddChildToHorizontalBox(Choice(Tree,Caption,MoveTemp(Action),Option,IsChosen(Option)))->SetPadding(FMargin(8,0,0,0));};
        auto MakeSwitch=[Tree,IsChosen](FName Option,TFunction<void()> Action){return Switch(Tree,Option,MoveTemp(Action),IsChosen(Option));};
        auto SmallGhost=[Tree](const TCHAR* Caption,FName Option,TFunction<void()> Action)
        {return LDPopup::Ghost(Tree,Caption,MoveTemp(Action),Option,1.f,ChoicePx,FMargin(22.f,8.f));};

        // Display: the draft rows, and the apply bar that stays in view below the page's own scroll.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            auto* Page=Tree->ConstructWidget<UVerticalBox>();Page->AddChildToVerticalBox(Scroll)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            DisplayUnavailable=MakeText(Tree,TEXT(""),SettingNamePx,ProblemInk,LDUIFonts::ERole::Body,true);DisplayUnavailable->SetVisibility(ESlateVisibility::Collapsed);
            Content->AddChildToVerticalBox(DisplayUnavailable)->SetPadding(FMargin(0,18,0,0));
            DisplayRows=Tree->ConstructWidget<UVerticalBox>();Content->AddChildToVerticalBox(DisplayRows);
            AddSection(Tree,DisplayRows,TEXT("显示"));
            // Every draft edit is a new request, so an apply the instance refused may be tried again.
            auto* ModeSegs=Tree->ConstructWidget<UHorizontalBox>();
            for(const auto& Opt:WindowModes)
            {
                const EWindowMode::Type Mode=Opt.Mode;
                AddSegment(ModeSegs,Opt.Button,Opt.Name,[this,Mode]()
                {
                    DisplayDraft.WindowMode=Mode;
                    if(Mode==EWindowMode::WindowedFullscreen)
                    {
                        if(const auto* Live=GEngine?GEngine->GetGameUserSettings():nullptr)
                        {
                            const FIntPoint Desktop=Live->GetDesktopResolution();
                            if(Desktop.X>=640&&Desktop.Y>=360){DisplayDraft.Resolution=Desktop;}
                        }
                    }
                    EditDisplayDraft();
                });
            }
            WindowModeNote=AddRow(Tree,DisplayRows,TEXT("窗口模式"),TEXT(""),ModeSegs,[this](){return bDisplayDraftDirty&&AppliedDisplay.WindowMode!=DisplayDraft.WindowMode;});
            ResolutionNote=AddRow(Tree,DisplayRows,TEXT("分辨率"),TEXT(""),
                Stepper(Tree,TEXT("ResolutionDraftLower"),TEXT("ResolutionDraftHigher"),TEXT("ResolutionDraftValue"),
                    [this](){StepResolution(-1);},[this](){StepResolution(1);}),
                [this](){return bDisplayDraftDirty&&AppliedDisplay.Resolution!=DisplayDraft.Resolution;});
            auto* FpsSegs=Tree->ConstructWidget<UHorizontalBox>();
            for(const auto& Opt:FrameRateOptions)
            {
                const float Limit=Opt.Value;
                AddSegment(FpsSegs,Opt.Button,Opt.Label,[this,Limit](){DisplayDraft.FrameRateLimit=Limit;EditDisplayDraft();});
            }
            FrameRateNote=AddRow(Tree,DisplayRows,TEXT("帧率上限"),TEXT(""),FpsSegs,
                [this](){return bDisplayDraftDirty&&!FMath::IsNearlyEqual(AppliedDisplay.FrameRateLimit,DisplayDraft.FrameRateLimit,.01f);});
            VSyncNote=AddRow(Tree,DisplayRows,TEXT("垂直同步"),VSyncHint,
                MakeSwitch(TEXT("VSyncDraft"),[this](){DisplayDraft.bVSync=!DisplayDraft.bVSync;EditDisplayDraft();}),
                [this](){return bDisplayDraftDirty&&AppliedDisplay.bVSync!=DisplayDraft.bVSync;});
            QualityNote=AddRow(Tree,DisplayRows,TEXT("画质"),QualityHint(DisplayDraft.Quality),Stepper(Tree,TEXT("QualityDraftLower"),TEXT("QualityDraftHigher"),
                TEXT("QualityDraftValue"),[this](){StepQuality(-1);},[this](){StepQuality(1);}),
                [this](){return bDisplayDraftDirty&&!(AppliedDisplay.Quality==DisplayDraft.Quality);});
            // The apply bar: what the draft changes (or the last display result), then retry save, revert and apply.
            auto* BarColumn=Tree->ConstructWidget<UVerticalBox>();
            BarColumn->AddChildToVerticalBox(LDPopup::Hairline(Tree,LDPopup::Divider));
            auto* Bar=Tree->ConstructWidget<UHorizontalBox>();BarColumn->AddChildToVerticalBox(Bar)->SetPadding(FMargin(PageSide,14,PageSide,14));
            DisplayFeedback=MakeText(Tree,TEXT(""),SmallPx,LDPopup::Sub,LDUIFonts::ERole::Body,true);
            auto* FeedbackSlot=Bar->AddChildToHorizontalBox(DisplayFeedback);FeedbackSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
            FeedbackSlot->SetVerticalAlignment(VAlign_Center);FeedbackSlot->SetPadding(FMargin(0,0,16,0));
            auto BarAction=[Bar](UWidget* Action){UHorizontalBoxSlot* Placed=Bar->AddChildToHorizontalBox(Action);Placed->SetVerticalAlignment(VAlign_Center);Placed->SetPadding(FMargin(12,0,0,0));};
            BarAction(SmallGhost(TEXT("重试保存"),TEXT("RetryDisplaySave"),[this]()
            {
                if(auto* Owner=SettingsInstance.Get())
                {
                    SetDisplayMessage(Owner->RetryDisplaySave());SeenDisplayStatus=Owner->GetDisplaySettingsResult().Status;
                    AdoptVerifiedDisplay();PopulateDisplay();
                }
            }));
            BarAction(SmallGhost(TEXT("撤销更改"),TEXT("RevertDisplayDraft"),[this]()
            {
                // A save that still failed keeps its own message beside its retry.
                RefreshDisplayDraft();
            }));
            BarAction(LDPopup::Slab(Tree,TEXT("应用"),[this](){ApplyDisplay();},TEXT("ApplyDisplayDraft"),1.f,LDPopup::ESlab::Primary,20.f,FMargin(32.f,9.f)));
            DisplayBar=BarColumn;
            Page->AddChildToVerticalBox(BarColumn);
            AddPage(Page);
        }
        // Audio
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            AddSection(Tree,Content,TEXT("音量"));
            // The five buses (AUDIO_AND_FEEL): one 0–100% slider each with its percentage beside it. Master scales the
            // other four. Releasing a slider (or a keyboard step) plays that bus's own sample; music and ambience are heard as
            // they play.
            struct FBusRow{ELDAudioBus Bus;const TCHAR* Widget;const TCHAR* Label;const TCHAR* Note;};
            static const FBusRow Rows[]={
                {ELDAudioBus::Master,TEXT("MasterVolume"),TEXT("总音量"),TEXT("")},
                {ELDAudioBus::Music,TEXT("MusicVolume"),TEXT("音乐"),TEXT("")},
                {ELDAudioBus::Sfx,TEXT("SfxVolume"),TEXT("音效"),TEXT("")},
                {ELDAudioBus::UI,TEXT("UiVolume"),TEXT("界面"),TEXT("")},
                {ELDAudioBus::Ambience,TEXT("AmbienceVolume"),TEXT("环境"),TEXT("")}};
            // The native slider keeps its input (drag, keys, capture begin/end) and draws nothing; the kit's thick slider is
            // painted under it from its value. The invisible thumb keeps the kit thumb's width so both share one track.
            FSlateBrush NoDraw;NoDraw.DrawAs=ESlateBrushDrawType::NoDrawType;
            FSlateBrush NoThumb=NoDraw;NoThumb.ImageSize=FVector2D(14.,24.);
            for(const FBusRow& Bus:Rows)
            {
                const int32 Index=int32(Bus.Bus);
                auto* Slider=Tree->ConstructWidget<USlider>(USlider::StaticClass(),Bus.Widget);
                Slider->SetMinValue(0);Slider->SetMaxValue(1);Slider->SetStepSize(.05f);Slider->IsFocusable=true;
                FSliderStyle SliderStyle=Slider->GetWidgetStyle();
                SliderStyle.NormalBarImage=SliderStyle.HoveredBarImage=SliderStyle.DisabledBarImage=NoDraw;
                SliderStyle.NormalThumbImage=SliderStyle.HoveredThumbImage=SliderStyle.DisabledThumbImage=NoThumb;
                SliderStyle.BarThickness=8;Slider->SetWidgetStyle(SliderStyle);
                TWeakObjectPtr<USlider> WeakSlider(Slider);
                auto* Track=Tree->ConstructWidget<UOverlay>();
                UOverlaySlot* PaintSlot=Track->AddChildToOverlay(PaintOnly(Tree,[WeakSlider,Bubble=MakeShared<LDTween::FFollow>()](const LDUIPaint::FContext& P)
                {
                    if(!WeakSlider.IsValid()){return;}
                    const bool bHeld=WeakSlider->HasMouseCapture()||WeakSlider->HasKeyboardFocus();
                    const FBox2D Box=Whole(P);
                    LDPopup::PaintSlider(P,P.Layer,Box,WeakSlider->GetValue(),WeakSlider->IsHovered()||bHeld);
                    // While it is held its value rides above the thumb.
                    const float Up=Bubble->To(bHeld?1.f:0.f,FPlatformTime::Seconds(),.12);
                    if(Up<=.001f){return;}
                    const LDUIPaint::FContext Rising=P.WithOpacity(Up);
                    const double X=FMath::Lerp(Box.Min.X+7.,Box.Max.X-7.,double(FMath::Clamp(WeakSlider->GetValue(),0.f,1.f))),Foot=Box.GetCenter().Y-16.-2.*Up;
                    LDBroadcastPaint::FillSlab(Rising,P.Layer+3,FBox2D(FVector2D(X-30.,Foot-28.),FVector2D(X+30.,Foot)),LDPopup::SlabFill);
                    LDBroadcastPaint::Text(Rising,P.Layer+4,FString::Printf(TEXT("%d%%"),FMath::RoundToInt(100.f*WeakSlider->GetValue())),
                        LDBroadcastPaint::FigureFont(20.f),FVector2D(X,Foot-14.),LDPopup::SlabInk,FVector2D(.5,.5));
                }));
                PaintSlot->SetHorizontalAlignment(HAlign_Fill);PaintSlot->SetVerticalAlignment(VAlign_Fill);
                UOverlaySlot* InputSlot=Track->AddChildToOverlay(Slider);InputSlot->SetHorizontalAlignment(HAlign_Fill);InputSlot->SetVerticalAlignment(VAlign_Fill);
                auto* Line=Tree->ConstructWidget<UHorizontalBox>();
                auto* SliderBox=Tree->ConstructWidget<USizeBox>();SliderBox->SetWidthOverride(SliderWidth);SliderBox->SetHeightOverride(32);SliderBox->SetContent(Track);
                Line->AddChildToHorizontalBox(SliderBox)->SetVerticalAlignment(VAlign_Center);
                auto* Value=MakeText(Tree,TEXT(""),SettingValuePx,LDPopup::TextInk,LDUIFonts::ERole::Figure);Value->SetJustification(ETextJustify::Right);
                auto* ValueBox=Tree->ConstructWidget<USizeBox>();ValueBox->SetWidthOverride(SliderValueWidth);ValueBox->SetContent(Value);
                Line->AddChildToHorizontalBox(ValueBox)->SetVerticalAlignment(VAlign_Center);
                BusSliders[Index]=Slider;BusValues[Index]=Value;
                switch(Bus.Bus)
                {
                case ELDAudioBus::Master:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleMasterVolumeChanged);break;
                case ELDAudioBus::Music:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleMusicVolumeChanged);break;
                case ELDAudioBus::Sfx:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleSfxVolumeChanged);break;
                case ELDAudioBus::Ambience:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleAmbienceVolumeChanged);break;
                default:Slider->OnValueChanged.AddDynamic(this,&ULDControlsPanel::HandleUiVolumeChanged);break;
                }
                Slider->OnMouseCaptureBegin.AddDynamic(this,&ULDControlsPanel::HandleVolumeMouseCaptureBegin);Slider->OnMouseCaptureEnd.AddDynamic(this,&ULDControlsPanel::HandleVolumeMouseCaptureEnd);
                Slider->OnControllerCaptureBegin.AddDynamic(this,&ULDControlsPanel::HandleVolumeControllerCaptureBegin);Slider->OnControllerCaptureEnd.AddDynamic(this,&ULDControlsPanel::HandleVolumeControllerCaptureEnd);
                AddRow(Tree,Content,Bus.Label,Bus.Note,Line);
            }
            AddPage(Scroll);
        }
        // Controls: quick cast, then one row per registered action with its key in the right column.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            AddSection(Tree,Content,TEXT("施法"));
            // Quick cast (on by default): a tap under ALDPlayerController::QuickCastHoldPreviewSeconds casts on release toward the pointer;
            // a longer hold shows the preview and casts on release.
            AddRow(Tree,Content,TEXT("快速施法"),FString::Printf(TEXT("短按不足 %.2f 秒松开即施放；按住显示预览，松开施放"),ALDPlayerController::QuickCastHoldPreviewSeconds),
                MakeSwitch(TEXT("ToggleQuickCast"),[this](){ChangePreference([](auto& S){S.bQuickCast=!S.bQuickCast;});}));
            // Auto attack after cast (on by default): a completed Q/W cast order continues with an ordinary attack order.
            AddRow(Tree,Content,TEXT("施法后自动攻击"),TEXT("对单位技能打其目标；地面/方向技能打施法前的目标"),
                MakeSwitch(TEXT("ToggleAutoAttackAfterCast"),[this](){ChangePreference([](auto& S){S.bAutoAttackAfterCast=!S.bAutoAttackAfterCast;});}));
            // 自施技能长按预览 (off by default): off, a self skill fires on its key press; on, holding shows its range and release fires.
            AddRow(Tree,Content,TEXT("自施技能长按预览"),TEXT("关闭时自施技能按下即发；开启后按住显示范围，松开施放"),
                MakeSwitch(TEXT("ToggleSelfCastHold"),[this](){ChangePreference([](auto& S){S.bSelfCastHold=!S.bSelfCastHold;});}));
            // P1-B 地面投掷超射程规则: what a ground skill clicked beyond its range does; the aim preview shows the same rule.
            auto* Overreach=Tree->ConstructWidget<UHorizontalBox>();
            for(const FOverreachOption& Option:OverreachOptions)
            {
                const ELDGroundOverreach Value=Option.Value;
                AddSegment(Overreach,Option.Button,Option.Caption,[this,Value](){ChangePreference([Value](auto& S){S.GroundOverreach=Value;});});
            }
            AddRow(Tree,Content,TEXT("地面技能超射程"),TEXT("智能分化：墙、地雷、封条等走近放到点上，其余锁最大射程原地施放"),Overreach);
            AddSection(Tree,Content,TEXT("按键"));
            for(const FLDControlBinding& Binding:ULDControlSettings::Definitions())
            {
                const FName Id=Binding.Action;
                ULDCommandButton* Key=KeyCap(Tree,Part(TEXT("Bind"),*Id.ToString()),[this,Id](){BeginCapture(Id);},[this,Id](){return Capture==Id;});
                BindingKeys.Add(Key);
                BindingNotes.Add(AddRow(Tree,Content,Binding.Label,TEXT(""),Key));
                // The playtest mark is a development tool: its row is not offered in a shipping build.
                if(UE_BUILD_SHIPPING&&Id==TEXT("Mark"))
                {
                    // The row and the hairline under it.
                    const int32 RowIndex=Content->GetChildIndex(RowOf(BindingNotes.Last()));
                    for(int32 At=RowIndex;RowIndex!=INDEX_NONE&&At<=RowIndex+1;++At){Show(Content->GetChildAt(At),false);}
                }
            }
            AddPage(Scroll);
        }
        // Camera
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            AddSection(Tree,Content,TEXT("镜头"));
            auto* Distance=Tree->ConstructWidget<UHorizontalBox>();
            Distance->AddChildToHorizontalBox(SmallGhost(TEXT("采用推荐镜头"),TEXT("UseRecommendedCameraZoom"),
                [this](){ChangePreference([](auto& S){S.UseRecommendedCameraZoom();});}))->SetVerticalAlignment(VAlign_Center);
            ZoomValue=MakeText(Tree,TEXT(""),SettingValuePx,LDPopup::TextInk,LDUIFonts::ERole::Figure);ZoomValue->SetJustification(ETextJustify::Right);
            auto* ZoomBox=Tree->ConstructWidget<USizeBox>();ZoomBox->SetWidthOverride(ValueWidth);
            CastChecked<USizeBoxSlot>(ZoomBox->SetContent(ZoomValue))->SetVerticalAlignment(VAlign_Center);
            Distance->AddChildToHorizontalBox(ZoomBox)->SetVerticalAlignment(VAlign_Center);
            AddRow(Tree,Content,TEXT("镜头距离"),FString::Printf(TEXT("推荐 %.1f 米"),LDCamera::DefaultArmLength/100.f),Distance);
            AddRow(Tree,Content,TEXT("边缘平移"),TEXT(""),
                MakeSwitch(TEXT("ToggleEdgePan"),[this](){ChangePreference([](auto& S){S.bEdgePan=!S.bEdgePan;});}));
            AddRow(Tree,Content,TEXT("开局镜头跟随"),TEXT(""),
                MakeSwitch(TEXT("ToggleStartFollow"),[this](){ChangePreference([](auto& S){S.bStartFollowing=!S.bStartFollowing;});}));
            AddRow(Tree,Content,TEXT("镜头平移速度"),TEXT(""),Stepper(Tree,TEXT("SlowerCameraPan"),TEXT("FasterCameraPan"),TEXT("CameraPanValue"),
                [this](){ChangePreference([](auto& S){S.CameraPanCmPerSec=FMath::Max(S.CameraPanCmPerSec-PanStepCmPerSec,ULDControlSettings::MinCameraPanCmPerSec);});},
                [this](){ChangePreference([](auto& S){S.CameraPanCmPerSec=FMath::Min(S.CameraPanCmPerSec+PanStepCmPerSec,ULDControlSettings::MaxCameraPanCmPerSec);});}));
            AddPage(Scroll);
        }
        // Interface: text size and minimap, then the two diagnostic overlays.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            AddSection(Tree,Content,TEXT("战斗反馈"));
            auto* EffectsScale=Tree->ConstructWidget<UHorizontalBox>();
            AddSegment(EffectsScale,TEXT("CombatEffectsFull"),TEXT("标准"),[this](){ChangePreference([](auto& S){S.bReduceCombatEffects=false;});});
            AddSegment(EffectsScale,TEXT("CombatEffectsReduced"),TEXT("降低"),[this](){ChangePreference([](auto& S){S.bReduceCombatEffects=true;});});
            AddRow(Tree,Content,TEXT("战斗特效强度"),TEXT("只减闪光、火花和施法光效"),EffectsScale);
            AddRow(Tree,Content,TEXT("镜头震动"),TEXT(""),
                MakeSwitch(TEXT("ToggleCameraShake"),[this](){ChangePreference([](auto& S){S.bCameraShake=!S.bCameraShake;});}));
            AddSection(Tree,Content,TEXT("界面"));
            auto* Sizes=Tree->ConstructWidget<UHorizontalBox>();
            AddSegment(Sizes,TEXT("TextScale100"),TEXT("100%"),[this](){ChangePreference([](auto& S){S.TextScale=1;});});
            AddSegment(Sizes,TEXT("TextScale125"),TEXT("125%"),[this](){ChangePreference([](auto& S){S.TextScale=1.25f;});});
            AddRow(Tree,Content,TEXT("文字大小"),TEXT(""),Sizes);
            auto* Scales=Tree->ConstructWidget<UHorizontalBox>();
            for(const int32 Percent:InterfaceScales)
            {
                AddSegment(Scales,InterfaceScaleButton(Percent),FString::Printf(TEXT("%d%%"),Percent),
                    [this,Percent](){ChangePreference([Percent](auto& S){S.InterfaceScale=float(Percent)/100.f;});});
            }
            AddRow(Tree,Content,TEXT("界面大小"),TEXT(""),Scales);
            auto* Orientation=Tree->ConstructWidget<UHorizontalBox>();
            for(const ELDMinimapOrientation Option:Orientations)
            {
                AddSegment(Orientation,OrientationButton(Option),ULDControlSettings::MinimapOrientationLabel(Option),
                    [this,Option](){ChangePreference([Option](auto& S){S.MinimapOrientation=Option;});});
            }
            AddRow(Tree,Content,TEXT("小地图朝向"),TEXT(""),Orientation);
            AddRow(Tree,Content,TEXT("色盲友好血条（红绿色弱）"),TEXT("己方蓝、敌方橙"),
                MakeSwitch(TEXT("ToggleColorblind"),[this](){ChangePreference([](auto& S){S.bColorblindMode=!S.bColorblindMode;});}));
            AddRow(Tree,Content,TEXT("野外指引"),TEXT("野外段显示目标行和脚下箭头"),
                MakeSwitch(TEXT("ToggleFieldGuide"),[this](){ChangePreference([](auto& S){S.bFieldGuide=!S.bFieldGuide;});}));
            AddRow(Tree,Content,TEXT("首局引导"),TEXT(""),
                SmallGhost(TEXT("重置首局引导"),TEXT("ResetFirstMatchGuide"),[this]()
                {
                    LDFirstMatchGuide::Reset();
                    SetFeedback(TEXT("下一局再提示一次"),false);
                }));
            AddSection(Tree,Content,TEXT("诊断"));
            AddRow(Tree,Content,TEXT("网络诊断"),TEXT(""),
                MakeSwitch(TEXT("ToggleNetworkDiagnostics"),[this](){ChangePreference([](auto& S){S.bShowNetworkDiagnostics=!S.bShowNetworkDiagnostics;});}));
            AddRow(Tree,Content,TEXT("FPS 显示"),TEXT(""),
                MakeSwitch(TEXT("ToggleFPS"),[this](){ChangePreference([](auto& S){S.bShowFPS=!S.bShowFPS;});}));
            // Off in every new world and never saved; only a match world has the HUD that draws it.
            ArtPerformanceRow=RowOf(AddRow(Tree,Content,TEXT("美术性能检测"),
                TEXT("编辑器里是整个进程的总量，GPU 粒子读数有延迟；不保存"),
                MakeSwitch(TEXT("ToggleArtPerformance"),[this](){ToggleArtPerformance();})));
            AddPage(Scroll);
        }
        // Effects: one stepper per hit-feel tunable, grouped by its section; a change shows on the next hit. These values are
        // never saved, which the page states once in a quiet line.
        {
            UScrollBox* Scroll=nullptr;UVerticalBox* Content=NewPage(Scroll);
            Content->AddChildToVerticalBox(MakeText(Tree,TEXT("只在本次运行有效"),SmallPx,LDPopup::Sub,LDUIFonts::ERole::Body,false,TEXT("EffectsNote")))
                ->SetPadding(FMargin(0,18,0,0));
            const TConstArrayView<LDHitFeel::FField> Fields=LDHitFeel::Fields();
            const TCHAR* Section=nullptr;
            for(int32 Field=0;Field<Fields.Num();++Field)
            {
                if(!Section||FCString::Strcmp(Section,Fields[Field].Section)!=0){Section=Fields[Field].Section;AddSection(Tree,Content,Section);}
                AddRow(Tree,Content,Fields[Field].Label,TEXT(""),Stepper(Tree,EffectPart(Field,TEXT("Lower")),EffectPart(Field,TEXT("Higher")),
                    EffectPart(Field,TEXT("Value")),[this,Field](){StepEffect(Field,-1);},[this,Field](){StepEffect(Field,1);}));
            }
            AddPage(Scroll);
        }

        // Foot: restore this page's defaults on the left, 完成 (what Back did: apply-or-close) on the right.
        Dialog.FootLeft->AddChildToHorizontalBox(LDPopup::Ghost(Tree,TEXT("恢复本页默认"),[this](){AskReset();},TEXT("ResetCategoryDefaults"),1.f));
        Dialog.FootRight->AddChildToHorizontalBox(LDPopup::Slab(Tree,TEXT("完成"),[this](){Close();},TEXT("Close"),1.f));

        // Child confirmations: kit dialogs at the confirmation width over their own shade; the safe answer on the left, the
        // primary on the right. Esc answers them as Back does (CloseChildConfirmation).
        UBorder* ConfirmShade=LDPopup::ShadeLayer(Tree,.5f);ConfirmShade->SetVisibility(ESlateVisibility::Collapsed);
        auto* ConfirmStack=Tree->ConstructWidget<UOverlay>();ConfirmShade->SetContent(ConfirmStack);
        ConfirmLayer=ConfirmShade;AddLayer(ConfirmShade);
        auto MakeConfirm=[Tree,ConfirmStack](const TCHAR* Heading,const FString& Prompt,TObjectPtr<UTextBlock>* OutPrompt)
        {
            LDPopup::FFrameArgs ConfirmArgs;ConfirmArgs.Title=Heading;ConfirmArgs.Width=LDPopup::ConfirmWidth;ConfirmArgs.TitlePx=30.f;
            LDPopup::FFrame Out=LDPopup::Frame(Tree,ConfirmArgs,1.f);
            UTextBlock* Words=MakeText(Tree,Prompt,19.f,LDPopup::Soft,LDUIFonts::ERole::Body,true);
            Out.Body->AddChildToVerticalBox(Words)->SetPadding(FMargin(0,2,0,0));
            if(OutPrompt){*OutPrompt=Words;}
            UOverlaySlot* Placed=ConfirmStack->AddChildToOverlay(Out.Root);Placed->SetHorizontalAlignment(HAlign_Center);Placed->SetVerticalAlignment(VAlign_Center);
            Out.Root->SetVisibility(ESlateVisibility::Collapsed);
            return Out;
        };
        auto AddCancel=[Tree](const LDPopup::FFrame& On,const TCHAR* Caption,FName Option,TFunction<void()> Action)
        {On.FootLeft->AddChildToHorizontalBox(LDPopup::Ghost(Tree,Caption,MoveTemp(Action),Option,1.f))->SetPadding(FMargin(0,0,14,0));};
        auto AddPrimary=[Tree](const LDPopup::FFrame& On,const TCHAR* Caption,FName Option,TFunction<void()> Action)
        {On.FootRight->AddChildToHorizontalBox(LDPopup::Slab(Tree,Caption,MoveTemp(Action),Option,1.f));};
        {
            const LDPopup::FFrame ResetDialog=MakeConfirm(TEXT("恢复默认值？"),TEXT(""),&ResetPrompt);ResetRows=ResetDialog.Root;
            AddCancel(ResetDialog,TEXT("取消"),TEXT("KeepLocalPreferences"),[this](){ShowChild(EChildConfirmation::None);});
            AddPrimary(ResetDialog,TEXT("恢复默认"),TEXT("ConfirmLocalReset"),[this](){ConfirmResetDefaults();});
        }
        {
            const LDPopup::FFrame RecoveryDialog=MakeConfirm(TEXT("替换设置文件？"),
                TEXT("用当前生效的名称、按键、镜头、文字、小地图、诊断、战斗反馈与音量偏好替换无法读取或不兼容的设置文件？确认前旧文件保持不变。"),nullptr);
            RecoveryRows=RecoveryDialog.Root;
            AddCancel(RecoveryDialog,TEXT("保持文件不变"),TEXT("KeepSettingsFile"),[this](){ShowChild(EChildConfirmation::None);});
            AddPrimary(RecoveryDialog,TEXT("替换设置文件"),TEXT("ConfirmRecovery"),[this]()
            {
                ShowChild(EChildConfirmation::None);
                if(auto* Instance=SettingsInstance.Get()){const auto Result=Instance->ConfirmLocalSettingsRecovery();SetFeedback(Result.Message,!Result.IsSaved());}
                Populate();
            });
        }
        {
            const LDPopup::FFrame DraftDialog=MakeConfirm(TEXT("画面更改尚未应用"),CloseDraftText,&CloseDraftPrompt);CloseRows=DraftDialog.Root;
            AddCancel(DraftDialog,TEXT("继续编辑"),TEXT("ContinueEditing"),[this](){ShowChild(EChildConfirmation::None);});
            AddCancel(DraftDialog,TEXT("放弃更改并返回"),TEXT("DiscardDisplayDraft"),[this](){ForceClose();});
            AddPrimary(DraftDialog,TEXT("应用并返回"),TEXT("ApplyDisplayAndReturn"),[this](){ApplyDisplayAndReturn();});
        }
        {
            const LDPopup::FFrame TrialDialog=MakeConfirm(TEXT("保留新的画面设置？"),TEXT(""),&TrialPrompt);TrialRows=TrialDialog.Root;
            AddCancel(TrialDialog,TEXT("恢复"),TEXT("RevertDisplayChange"),[this](){RevertDisplayTrial();});
            AddPrimary(TrialDialog,TEXT("保留"),TEXT("KeepDisplayChange"),[this](){KeepDisplayTrial();});
        }
        ShowCategory(Category);
    }
    Populate();return Super::RebuildWidget();
}

void ULDControlsPanel::ShowCategory(ECategory Next)
{
    if(!Feedback){return;}
    // Switching pages answers an open confirmation with its "keep" choice and ends a key capture unchanged; edits, the
    // display draft and each page's scroll position stay.
    if(!Capture.IsNone()){EndCapture();}
    // A display trial waits for its own answer (or its countdown) on any page.
    if(Child!=EChildConfirmation::None&&Child!=EChildConfirmation::DisplayTrial){ShowChild(EChildConfirmation::None);}
    const int32 Way=FMath::Sign(int32(Next)-int32(Category));
    Category=Next;
    for(int32 Index=0;Index<CategoryCount;++Index)
    {
        const bool bShown=Index==int32(Next);
        Show(Pages[Index],bShown);
        if(bShown&&Way!=0&&bOpen)
        {
            // The new page comes in from the side of the rail it was chosen on.
            LDMotion::FPresence How;How.From=Way>0?LDMotion::EFrom::Right:LDMotion::EFrom::Left;How.Travel=56.f;How.In=.18;How.Shown=ESlateVisibility::Visible;
            LDMotion::Enter(Pages[Index],How);LDWidgets::PlayCue(this,ELDAudioCue::UITab);
        }
        if(RailTabs.IsValidIndex(Index)){LDPopup::RefreshRailTab(RailTabs[Index],bShown,24.f,AppliedTextScale);}
    }
    if(!bFeedbackProblem){ShowPageHint();}
    PopulateFooter();
}

void ULDControlsPanel::ShowPageHint()
{
    // A page switch clears a plain result; the effects page states its own note (never saved) on the page itself.
    SetFeedback(FString(),false);
}

void ULDControlsPanel::SetFeedback(const FString& Message,bool bProblem)
{
    if(!Feedback){return;}
    bFeedbackProblem=bProblem;bFeedbackFromDisplay=false;FeedbackMessage=Message;
    // A result shows for a few seconds in the title bar's storage button (or alone in its place); the button's own state and
    // its tip carry anything that still needs an answer.
    FeedbackUntil=Message.IsEmpty()?0.:FPlatformTime::Seconds()+(bProblem?ProblemSeconds:ResultSeconds);
    PopulateFooter();
}

void ULDControlsPanel::Populate()
{
    if(!Feedback){return;}
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    const auto& Applied=*PC->Controls;
    // Text size (VISION_AND_UI readability) rescales every label once per change; the fixed control columns already leave room for 125%.
    ApplyTextScale(Applied.TextScale);
    PopulatePreferences();
    PopulateBindings();
    PopulateEffects();
    bSyncingVolume=true;
    for(int32 Bus=0;Bus<int32(ELDAudioBus::Count);++Bus){BusSliders[Bus]->SetValue(Applied.BusVolume(ELDAudioBus(Bus)));}
    bSyncingVolume=false;
    PopulateFooter();
}

void ULDControlsPanel::MarkChosen(FName Option,bool bChosen)
{
    if(bChosen){ChosenOptions.Add(Option);}else{ChosenOptions.Remove(Option);}
    SetInk(Find(WidgetTree,Option),bChosen?LDPopup::SlabInk:LDPopup::GhostInk);
}

void ULDControlsPanel::SetSwitch(FName Option,bool bOn)
{
    if(bOn){ChosenOptions.Add(Option);}else{ChosenOptions.Remove(Option);}
    auto* State=CastChecked<UTextBlock>(WidgetTree->FindWidget(Part(Option,TEXT("State"))));
    State->SetText(FText::FromString(OnOff(bOn)));State->SetColorAndOpacity(FSlateColor(bOn?LDPopup::TextInk:LDPopup::Sub));
}

void ULDControlsPanel::PopulatePreferences()
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    const auto& Applied=*PC->Controls;
    SetSwitch(TEXT("ToggleQuickCast"),Applied.GetQuickCast());
    SetSwitch(TEXT("ToggleAutoAttackAfterCast"),Applied.GetAutoAttackAfterCast());
    SetSwitch(TEXT("ToggleSelfCastHold"),Applied.GetSelfCastHold());
    SetSwitch(TEXT("ToggleEdgePan"),Applied.bEdgePan);
    SetSwitch(TEXT("ToggleStartFollow"),Applied.bStartFollowing);
    SetSwitch(TEXT("ToggleNetworkDiagnostics"),Applied.bShowNetworkDiagnostics);
    SetSwitch(TEXT("ToggleFPS"),Applied.bShowFPS);
    SetSwitch(TEXT("ToggleArtPerformance"),bArtPerformance);
    // A development diagnostic: never in a shipping build.
    if(ArtPerformanceRow){Show(ArtPerformanceRow,!UE_BUILD_SHIPPING&&PC->HUDUI&&!PC->HUDUI->IsFrozenForTeardown());}
    SetSwitch(TEXT("ToggleCameraShake"),Applied.bCameraShake);
    SetSwitch(TEXT("ToggleColorblind"),Applied.bColorblindMode);
    SetSwitch(TEXT("ToggleFieldGuide"),Applied.FieldGuideShown());
    for(int32 Bus=0;Bus<int32(ELDAudioBus::Count);++Bus)
    {BusValues[Bus]->SetText(FText::FromString(FString::Printf(TEXT("%d%%"),FMath::RoundToInt(100*Applied.BusVolume(ELDAudioBus(Bus))))));}
    ZoomValue->SetText(FText::FromString(FString::Printf(TEXT("%.1f 米"),Applied.Zoom/100.f)));
    Find(WidgetTree,TEXT("UseRecommendedCameraZoom"))->SetIsEnabled(Applied.Zoom!=LDCamera::DefaultArmLength);
    const float Pan=Applied.GetCameraPanCmPerSec();
    SetStepper(WidgetTree,TEXT("SlowerCameraPan"),TEXT("FasterCameraPan"),TEXT("CameraPanValue"),FString::Printf(TEXT("%.0f 米/秒"),Pan/100.f),
        Pan>ULDControlSettings::MinCameraPanCmPerSec,Pan<ULDControlSettings::MaxCameraPanCmPerSec);
    MarkChosen(TEXT("TextScale100"),Applied.TextScale<=1);
    MarkChosen(TEXT("TextScale125"),Applied.TextScale>1);
    for(const int32 Percent:InterfaceScales){MarkChosen(InterfaceScaleButton(Percent),FMath::RoundToInt(100.f*Applied.InterfaceScale)==Percent);}
    for(const ELDMinimapOrientation Option:Orientations)
    {MarkChosen(OrientationButton(Option),Option==Applied.GetMinimapOrientation());}
    for(const FOverreachOption& Option:OverreachOptions)
    {MarkChosen(Option.Button,Option.Value==Applied.GetGroundOverreach());}
    MarkChosen(TEXT("CombatEffectsFull"),!Applied.bReduceCombatEffects);
    MarkChosen(TEXT("CombatEffectsReduced"),Applied.bReduceCombatEffects);
}

void ULDControlsPanel::PopulateEffects()
{
    const TConstArrayView<LDHitFeel::FField> Fields=LDHitFeel::Fields();
    for(int32 Field=0;Field<Fields.Num();++Field)
    {
        const float Value=LDHitFeel::Value(Field);
        SetStepper(WidgetTree,EffectPart(Field,TEXT("Lower")),EffectPart(Field,TEXT("Higher")),EffectPart(Field,TEXT("Value")),
            LDHitFeel::Current(Field),Value>0.f,Value<Fields[Field].Max);
    }
}

void ULDControlsPanel::StepEffect(int32 Field,int32 Direction)
{
    LDHitFeel::Step(Field,Direction);
    PopulateEffects();PopulateFooter();
}

void ULDControlsPanel::PopulateBindings()
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    const auto& Applied=*PC->Controls;
    const auto& Definitions=ULDControlSettings::Definitions();
    for(int32 Index=0;Index<Definitions.Num()&&Index<BindingKeys.Num();++Index)
    {
        const FName Id=Definitions[Index].Action;
        const bool bCapturing=Capture==Id,bReserved=Id==TEXT("Back");
        ULDCommandButton* Key=BindingKeys[Index];
        LDPopup::CaptionOf(Key)->SetText(FText::FromString(bCapturing?FString(TEXT("按下新键…")):Applied.Label(Id)));
        SetInk(Key,bCapturing?LDPopup::SlabInk:LDPopup::Soft);
        Key->SetIsEnabled(!bReserved);
        // The row being captured, or the one that just ended a capture, states the result in place.
        if(bCapturing)
        {
            SetNote(BindingNotes[Index],bCaptureProblem?CaptureResult:FString(),
                bCaptureProblem?ProblemInk:ChangedInk);
        }
        else if(Id==LastCapture&&!CaptureResult.IsEmpty())
        {SetNote(BindingNotes[Index],CaptureResult,bCaptureProblem?ProblemInk:NoteInk);}
        else{SetNote(BindingNotes[Index],bReserved?FString(TEXT("Esc 保留给返回与取消，不能更改。")):FString(),NoteInk);}
    }
}

void ULDControlsPanel::FooterActions(bool& bRetrySave,bool& bRecover) const
{
    const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    const ULDControlSettings* Applied=PC?PC->Controls.Get():nullptr;
    const auto* Instance=SettingsInstance.Get();
    // Unconfirmed values offer an explicit save only once no automatic flush is still on its way; a file that needs
    // recovery offers the recovery instead, because saving waits for that confirmation.
    bRecover=Applied&&Applied->NeedsRecovery();
    bRetrySave=Instance&&Applied&&!bRecover&&Applied->IsDirty()&&!Instance->IsLocalSettingsFlushPending();
}

void ULDControlsPanel::PopulateFooter()
{
    if(!Feedback){return;}
    FooterActions(bShownRetrySave,bShownRecover);
    // The title bar's storage button: shown only while storage needs an answer (a save to retry, a file to recover); a
    // result shows briefly in its place, or alone while storage is fine. Its tip names the full storage state.
    const bool bResult=!FeedbackMessage.IsEmpty()&&FPlatformTime::Seconds()<FeedbackUntil;
    const FString StorageTip=SettingsInstance.Get()?SettingsInstance->GetLocalSettingsMessage():FString();
    const auto ShowChip=[this,bResult,&StorageTip](FName Name,bool bShown,const TCHAR* Rest)
    {
        UButton* Button=Find(WidgetTree,Name);
        Show(Button,bShown);
        UTextBlock* Words=LDPopup::CaptionOf(Cast<ULDCommandButton>(Button));
        const FString Shown=bResult?FeedbackMessage:FString(Rest);
        if(Words&&!Words->GetText().ToString().Equals(Shown,ESearchCase::CaseSensitive)){Words->SetText(FText::FromString(Shown));}
        if(Words){Words->SetColorAndOpacity(FSlateColor(bResult&&bFeedbackProblem?ProblemInk:LDPopup::Sub));}
        if(!Button->GetToolTipText().ToString().Equals(StorageTip,ESearchCase::CaseSensitive)){LDWidgets::SetTip(Button,StorageTip);}
    };
    ShowChip(TEXT("RetryLocalSave"),bShownRetrySave,TEXT("设置未保存 · 立即保存"));
    ShowChip(TEXT("RecoverLocalSettings"),bShownRecover,TEXT("仅本次运行有效 · 恢复设置文件"));
    const FString Alone=bResult&&!bShownRetrySave&&!bShownRecover?FeedbackMessage:FString();
    if(!Feedback->GetText().ToString().Equals(Alone,ESearchCase::CaseSensitive)){Feedback->SetText(FText::FromString(Alone));}
    Feedback->SetColorAndOpacity(FSlateColor(bFeedbackProblem?ProblemInk:LDPopup::Sub));
    Show(FeedbackChip,!Alone.IsEmpty(),ESlateVisibility::HitTestInvisible);
    // A reset that cannot run says why under the pointer.
    const FString ResetWhy=Category==ECategory::Effects?(LDHitFeel::IsAllDefault()?TEXT("本页已经是默认值"):TEXT(""))
        :!SettingsInstance.Get()?TEXT("本地设置不可用")
        :Category==ECategory::Display&&!bDisplayAvailable?TEXT("画面设置现在改不了"):TEXT("");
    UButton* ResetButton=Find(WidgetTree,TEXT("ResetCategoryDefaults"));
    ResetButton->SetIsEnabled(ResetWhy.IsEmpty());
    if(!ResetButton->GetToolTipText().ToString().Equals(ResetWhy,ESearchCase::CaseSensitive)){LDWidgets::SetTip(ResetButton,ResetWhy);}
}

void ULDControlsPanel::ChangePreference(TFunction<void(ULDControlSettings&)> Change)
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    auto* Instance=SettingsInstance.Get();
    if(!Instance||!PC||!PC->Controls){SetFeedback(TEXT("本地设置的所有者不可用，没有应用任何更改。"),true);return;}
    auto* Draft=PC->Controls->CreateDraft();
    Change(*Draft);
    const auto Result=Instance->ApplyLocalSettings(*Draft);
    SetFeedback(Result.Message,!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges);
    Populate();
}

void ULDControlsPanel::HandleMasterVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Master,Value);}
void ULDControlsPanel::HandleMusicVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Music,Value);}
void ULDControlsPanel::HandleSfxVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Sfx,Value);}
void ULDControlsPanel::HandleUiVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::UI,Value);}
void ULDControlsPanel::HandleAmbienceVolumeChanged(float Value){ApplyBusVolume(ELDAudioBus::Ambience,Value);}
void ULDControlsPanel::ApplyBusVolume(ELDAudioBus Bus,float Value)
{
    auto* Instance=SettingsInstance.Get();auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(bSyncingVolume||!Instance||!PC||!PC->Controls){return;}
    // A drag reports many sub-percent values; only a changed whole percent is applied, and the instance saves it later.
    const float Linear=FMath::RoundToFloat(Value*100)/100;
    if(Linear==PC->Controls->BusVolume(Bus)){return;}
    const auto Result=Instance->SetAppliedBusVolume(Bus,Linear);
    SetFeedback(Result.Message,Result.Status==ELDLocalSettingsSaveStatus::Invalid);PopulatePreferences();PopulateFooter();
    if(Result.Status==ELDLocalSettingsSaveStatus::Invalid){return;}
    bVolumeSavePending=true;PreviewBus=Bus;
    // A drag ticks at every 5%.
    if(const int32 Mark=FMath::RoundToInt(Linear*20.f);Mark!=VolumeTick)
    {
        VolumeTick=Mark;
        if(bVolumeMouseCapture){LDWidgets::PlayCue(this,ELDAudioCue::UIHover);}
    }
    if(!bVolumeMouseCapture&&!bVolumeControllerCapture){PreviewBusVolume();}
}
void ULDControlsPanel::HandleVolumeMouseCaptureBegin(){bVolumeMouseCapture=true;}
void ULDControlsPanel::HandleVolumeMouseCaptureEnd(){EndVolumeCapture(bVolumeMouseCapture);}
void ULDControlsPanel::HandleVolumeControllerCaptureBegin(){bVolumeControllerCapture=true;}
void ULDControlsPanel::HandleVolumeControllerCaptureEnd(){EndVolumeCapture(bVolumeControllerCapture);}
void ULDControlsPanel::EndVolumeCapture(bool& bCaptured)
{
    // A capture can report its end twice (touch release, lost capture); the preview plays once, after the last capture ends.
    if(!bCaptured){return;}bCaptured=false;
    if(!bVolumeMouseCapture&&!bVolumeControllerCapture){PreviewBusVolume();}
}
void ULDControlsPanel::PreviewBusVolume()
{if(auto* Instance=SettingsInstance.Get()){if(auto* AudioOutput=Instance->GetSubsystem<ULDAudioSubsystem>()){AudioOutput->PlayBusPreview(PreviewBus);}}}

void ULDControlsPanel::ShowChild(EChildConfirmation Which)
{
    // Showing or dismissing a child confirmation never applies or discards a value; the close prompt starts from its own text.
    if(!CloseRows){Child=Which;return;}
    if(Which==EChildConfirmation::None&&bOpen&&ConfirmLayer->HasFocusedDescendants()){SetKeyboardFocus();}
    Child=Which;
    const auto Toggle=[Which](UWidget* Box,EChildConfirmation Kind)
    {
        LDMotion::FPresence How;How.From=LDMotion::EFrom::Small;How.Shown=ESlateVisibility::Visible;
        LDMotion::Present(Box,Which==Kind,How);
    };
    const bool bAsked=LDMotion::IsShown(ConfirmLayer);
    if(bOpen&&bAsked!=(Which!=EChildConfirmation::None)){LDWidgets::PlayCue(this,bAsked?ELDAudioCue::UIWorkshopClose:ELDAudioCue::UIMenuOpen);}
    CloseDraftPrompt->SetText(FText::FromString(CloseDraftText));
    Toggle(ResetRows,EChildConfirmation::LocalReset);Toggle(RecoveryRows,EChildConfirmation::Recovery);Toggle(CloseRows,EChildConfirmation::CloseDraft);
    Toggle(TrialRows,EChildConfirmation::DisplayTrial);
    LDMotion::FPresence Dim;Dim.From=LDMotion::EFrom::Nowhere;Dim.In=.12;Dim.Shown=ESlateVisibility::Visible;
    LDMotion::Present(ConfirmLayer,Which!=EChildConfirmation::None,Dim);
    // The safe answer takes keyboard focus once the card is arranged: keep for a reset or a recovery, apply for the close
    // prompt while the draft can still be applied.
    PendingFocus=Which==EChildConfirmation::LocalReset?FName(TEXT("KeepLocalPreferences"))
        :Which==EChildConfirmation::Recovery?FName(TEXT("KeepSettingsFile"))
        :Which==EChildConfirmation::CloseDraft?FName(Find(WidgetTree,TEXT("ApplyDisplayAndReturn"))->GetIsEnabled()?TEXT("ApplyDisplayAndReturn"):TEXT("DiscardDisplayDraft"))
        :Which==EChildConfirmation::DisplayTrial?FName(TEXT("RevertDisplayChange"))
        :FName();
    PendingFocusFrame=GFrameCounter;
}

void ULDControlsPanel::AskReset()
{
    if(Child==EChildConfirmation::DisplayTrial){return;}
    if(!Capture.IsNone()){EndCapture();}
    ResetCategory=Category;
    const auto* Defaults=GetDefault<ULDControlSettings>();
    FString Scope;
    switch(Category)
    {
    case ECategory::Display:
    {
        FLDDisplaySettings Product;FString Error;const auto* Live=GEngine?GEngine->GetGameUserSettings():nullptr;
        Scope=Live&&FLDDisplaySettings::ProductDefaults(*Live,Product,Error)
            ?FString::Printf(TEXT("窗口模式 %s、分辨率 %dx%d、帧率上限 %s、垂直同步 %s、画质 %s，确认后立即应用；未应用的画面更改会被替换。"),
                WindowModeName(Product.WindowMode),Product.Resolution.X,Product.Resolution.Y,*FrameRateLabel(Product.FrameRateLimit),
                OnOff(Product.bVSync),*QualityName(Product.Quality))
            :FString(TEXT("画面与画质恢复为产品默认值，确认后立即应用；未应用的画面更改会被替换。"));
        break;
    }
    case ECategory::Audio:
        Scope=FString::Printf(TEXT("总音量 %d%%、音乐 %d%%、音效 %d%%、界面 %d%%、环境 %d%%。"),FMath::RoundToInt(100*Defaults->MasterVolume),FMath::RoundToInt(100*Defaults->MusicVolume),
            FMath::RoundToInt(100*Defaults->SfxVolume),FMath::RoundToInt(100*Defaults->UiVolume),FMath::RoundToInt(100*Defaults->AmbienceVolume));break;
    case ECategory::Controls:
        Scope=FString::Printf(TEXT("全部按键恢复为默认键，快速施法 %s，施法后自动攻击 %s，自施技能长按预览 %s，地面技能超射程 %s。"),OnOff(Defaults->bQuickCast),
            OnOff(Defaults->bAutoAttackAfterCast),OnOff(Defaults->bSelfCastHold),*ULDControlSettings::GroundOverreachLabel(Defaults->GroundOverreach));break;
    case ECategory::Camera:
        Scope=FString::Printf(TEXT("镜头距离 %.1f 米、边缘平移 %s、开局镜头跟随 %s、镜头平移速度 %.1f 米/秒。"),
            Defaults->Zoom/100.f,OnOff(Defaults->bEdgePan),OnOff(Defaults->bStartFollowing),Defaults->CameraPanCmPerSec/100.f);break;
    case ECategory::Interface:
        Scope=FString::Printf(TEXT("战斗特效降低 %s、镜头震动 %s、色盲友好血条 %s、野外指引 %s、文字大小 %.0f%%、小地图朝向 %s、网络诊断 %s、FPS 显示 %s。"),
            OnOff(Defaults->bReduceCombatEffects),OnOff(Defaults->bCameraShake),OnOff(Defaults->bColorblindMode),OnOff(Defaults->bFieldGuide),100*Defaults->TextScale,
            *ULDControlSettings::MinimapOrientationLabel(Defaults->MinimapOrientation),OnOff(Defaults->bShowNetworkDiagnostics),OnOff(Defaults->bShowFPS));break;
    case ECategory::Effects:
        Scope=TEXT("全部特效调参恢复试玩初值。");break;
    }
    ResetPrompt->SetText(FText::FromString(FString::Printf(TEXT("恢复“%s”页的默认值？%s\n其他页、名称与本局进度不变。"),CategoryTitle(Category),*Scope)));
    ShowChild(EChildConfirmation::LocalReset);
}

void ULDControlsPanel::ShowRecoveryConfirmation()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(Child==EChildConfirmation::DisplayTrial){return;}
    if(!PC||!PC->Controls||!PC->Controls->NeedsRecovery())
    {ShowChild(EChildConfirmation::None);SetFeedback(TEXT("没有需要替换的无法读取或不兼容的设置文件。"),false);PopulateFooter();return;}
    ShowChild(EChildConfirmation::Recovery);
}

void ULDControlsPanel::SetDisplayMessage(const FLDDisplaySettingsResult& Result)
{
    DisplayMessage=Result.Message;
    bDisplayMessageProblem=Result.Status!=ELDDisplaySettingsStatus::Loaded&&Result.Status!=ELDDisplaySettingsStatus::PersistenceVerified;
}

void ULDControlsPanel::RefreshDisplayDraft()
{
    auto* Instance=SettingsInstance.Get();
    bDisplayAvailable=false;bDisplayDraftDirty=false;bDisplayDraftRejected=false;
    if(!Instance){DisplayMessage=TEXT("画面设置不可用：找不到本地设置的所有者。");bDisplayMessageProblem=true;PopulateDisplay();return;}
    FLDDisplaySettings Live;
    const auto Result=Instance->ReadDisplaySettings(Live);
    bDisplayAvailable=Result.Status==ELDDisplaySettingsStatus::Loaded;
    if(!bDisplayAvailable){SetDisplayMessage(Result);PopulateDisplay();return;}
    // After a failed apply the settings fields hold the refused request, so they are not taken as the live values: the draft
    // restarts from the last verified values and stays pending until an apply or a retry succeeds.
    const bool bUnresolved=DisplayApplyUnresolved();
    if(!bUnresolved||!bAppliedDisplayKnown){AppliedDisplay=Live;bAppliedDisplayKnown=true;}
    DisplayDraft=AppliedDisplay;
    bDisplayDraftDirty=bUnresolved;
    // A plain read is not news; an unresolved apply, or an applied value whose save still failed, keeps its failure in view.
    if(bUnresolved||Instance->AreDisplaySettingsDirty()){SetDisplayMessage(Instance->GetDisplaySettingsResult());}
    else{DisplayMessage.Reset();bDisplayMessageProblem=false;}
    PopulateDisplay();
}

bool ULDControlsPanel::DisplayApplyUnresolved() const
{
    const auto* Instance=SettingsInstance.Get();
    return Instance&&Instance->GetDisplaySettingsResult().Status==ELDDisplaySettingsStatus::ApplyFailed;
}

void ULDControlsPanel::AdoptVerifiedDisplay()
{
    auto* Instance=SettingsInstance.Get();FLDDisplaySettings Live;
    if(!bDisplayAvailable||!Instance||DisplayApplyUnresolved()||Instance->ReadDisplaySettings(Live).Status!=ELDDisplaySettingsStatus::Loaded){return;}
    AppliedDisplay=Live;bAppliedDisplayKnown=true;
    bDisplayDraftDirty=!(DisplayDraft==AppliedDisplay);
}

void ULDControlsPanel::EditDisplayDraft()
{
    // A draft edited back to the verified values leaves nothing to apply or to confirm on Back, unless a failed apply is
    // still unresolved: then even the verified values have to be applied again.
    bDisplayDraftDirty=!bAppliedDisplayKnown||DisplayApplyUnresolved()||!(DisplayDraft==AppliedDisplay);
    bDisplayDraftRejected=false;DisplayMessage.Reset();bDisplayMessageProblem=false;
    PopulateDisplay();
}

void ULDControlsPanel::RebuildResolutionChoices()
{
    SupportedResolutions.Reset();
    auto AddUnique=[this](const FIntPoint& Res)
    {
        if(Res.X<640||Res.Y<360){return;}
        SupportedResolutions.AddUnique(Res);
    };
    TArray<FIntPoint> Hardware;
    if(UKismetSystemLibrary::GetSupportedFullscreenResolutions(Hardware))
    {
        for(const FIntPoint& Res:Hardware){AddUnique(Res);}
    }
    TArray<FIntPoint> Windowed;
    if(UKismetSystemLibrary::GetConvenientWindowedResolutions(Windowed))
    {
        for(const FIntPoint& Res:Windowed){AddUnique(Res);}
    }
    FIntPoint Desktop(1920,1080);
    if(const auto* Live=GEngine?GEngine->GetGameUserSettings():nullptr)
    {
        const FIntPoint D=Live->GetDesktopResolution();
        if(D.X>=640&&D.Y>=360){Desktop=D;}
    }
    for(const FIntPoint Preset:{FIntPoint(1280,720),FIntPoint(1600,900),FIntPoint(1920,1080),FIntPoint(2560,1440),FIntPoint(3840,2160)})
    {
        if(Preset.X<=Desktop.X&&Preset.Y<=Desktop.Y){AddUnique(Preset);}
    }
    AddUnique(Desktop);
    AddUnique(AppliedDisplay.Resolution);
    AddUnique(DisplayDraft.Resolution);
    SupportedResolutions.Sort([](const FIntPoint& A,const FIntPoint& B)
    {
        return A.X!=B.X?A.X<B.X:A.Y<B.Y;
    });
}

void ULDControlsPanel::StepResolution(int32 Direction)
{
    if(DisplayDraft.WindowMode==EWindowMode::WindowedFullscreen){return;}
    RebuildResolutionChoices();
    if(SupportedResolutions.IsEmpty()){return;}
    int32 Index=SupportedResolutions.IndexOfByKey(DisplayDraft.Resolution);
    if(Index==INDEX_NONE)
    {
        Index=0;
        for(int32 i=0;i<SupportedResolutions.Num();++i)
        {
            if(SupportedResolutions[i].X<=DisplayDraft.Resolution.X){Index=i;}
        }
    }
    const int32 Next=FMath::Clamp(Index+Direction,0,SupportedResolutions.Num()-1);
    if(SupportedResolutions.IsValidIndex(Next))
    {
        DisplayDraft.Resolution=SupportedResolutions[Next];
        EditDisplayDraft();
    }
}

void ULDControlsPanel::StepQuality(int32 Direction)
{
    const int32 Level=DisplayDraft.Quality.GetSingleQualityLevel();
    // A custom mix steps from its lowest group, so neither arrow skips past a preset the player has not seen.
    const int32 From=Level>=0?Level:DisplayDraft.Quality.GetMinQualityLevel();
    DisplayDraft.Quality.SetFromSingleQualityLevel(FMath::Clamp(From+Direction,0,QualityLevels-1));
    EditDisplayDraft();
}

void ULDControlsPanel::PopulateDisplay()
{
    if(!DisplayRows){return;}
    auto* Instance=SettingsInstance.Get();
    const bool Available=bDisplayAvailable&&Instance;
    // A refused draft is not offered again, from the page or from the close prompt, until it is edited.
    const bool CanApply=Available&&bDisplayDraftDirty&&!bDisplayDraftRejected;
    Find(WidgetTree,TEXT("ApplyDisplayAndReturn"))->SetIsEnabled(CanApply);
    // The display tab carries a marker while its page holds changes that are not applied yet.
    LDPopup::CaptionOf(RailTabs[int32(ECategory::Display)])->SetText(FText::FromString(
        FString::Printf(TEXT("%02d    %s%s"),int32(ECategory::Display)+1,CategoryTitle(ECategory::Display),Available&&bDisplayDraftDirty?TEXT(" ●"):TEXT(""))));
    Show(DisplayRows,Available);Show(DisplayBar,Available);
    SetNote(DisplayUnavailable,Available?FString():DisplayMessage,ProblemInk);
    PopulateFooter();
    if(!Available){return;}
    const bool bUnresolved=DisplayApplyUnresolved();
    RebuildResolutionChoices();
    for(const auto& Opt:WindowModes)
    {
        MarkChosen(Opt.Button,DisplayDraft.WindowMode==Opt.Mode);
    }
    const bool bBorderless=DisplayDraft.WindowMode==EWindowMode::WindowedFullscreen;
    const int32 ResIdx=SupportedResolutions.IndexOfByKey(DisplayDraft.Resolution);
    SetStepper(WidgetTree,TEXT("ResolutionDraftLower"),TEXT("ResolutionDraftHigher"),TEXT("ResolutionDraftValue"),
        FString::Printf(TEXT("%d × %d"),DisplayDraft.Resolution.X,DisplayDraft.Resolution.Y),
        !bBorderless&&ResIdx>0,!bBorderless&&ResIdx!=INDEX_NONE&&ResIdx<SupportedResolutions.Num()-1);
    for(const auto& Opt:FrameRateOptions)
    {
        const bool bMatch=(Opt.Value<=0.f&&DisplayDraft.FrameRateLimit<=0.f)
            ||(Opt.Value>0.f&&FMath::IsNearlyEqual(DisplayDraft.FrameRateLimit,Opt.Value,.5f));
        MarkChosen(Opt.Button,bMatch);
    }
    SetSwitch(TEXT("VSyncDraft"),DisplayDraft.bVSync);
    const int32 Level=DisplayDraft.Quality.GetSingleQualityLevel();
    SetStepper(WidgetTree,TEXT("QualityDraftLower"),TEXT("QualityDraftHigher"),TEXT("QualityDraftValue"),QualityName(DisplayDraft.Quality),
        Level!=0,Level<QualityLevels-1);
    const bool bModeChanged=AppliedDisplay.WindowMode!=DisplayDraft.WindowMode;
    const bool bResChanged=AppliedDisplay.Resolution!=DisplayDraft.Resolution;
    const bool bFpsChanged=!FMath::IsNearlyEqual(AppliedDisplay.FrameRateLimit,DisplayDraft.FrameRateLimit,.01f);
    const bool bVSyncChanged=AppliedDisplay.bVSync!=DisplayDraft.bVSync;
    const bool bQualityChanged=!(AppliedDisplay.Quality==DisplayDraft.Quality);
    SetNote(WindowModeNote,bModeChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）"),WindowModeName(AppliedDisplay.WindowMode))
        :FString(),
        bModeChanged?ChangedInk:NoteInk);
    SetNote(ResolutionNote,bResChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%d × %d）"),AppliedDisplay.Resolution.X,AppliedDisplay.Resolution.Y)
        :FString(bBorderless?TEXT("无边框全屏固定用桌面分辨率"):TEXT("")),
        bResChanged?ChangedInk:NoteInk);
    SetNote(FrameRateNote,bFpsChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）"),*FrameRateLabel(AppliedDisplay.FrameRateLimit))
        :FString(),
        bFpsChanged?ChangedInk:NoteInk);
    SetNote(VSyncNote,bVSyncChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）"),OnOff(AppliedDisplay.bVSync)):FString(VSyncHint),
        bVSyncChanged?ChangedInk:NoteInk);
    const FString Hint=QualityHint(DisplayDraft.Quality);
    SetNote(QualityNote,bQualityChanged?FString::Printf(TEXT("已更改，尚未应用（当前生效：%s）%s%s"),*QualityName(AppliedDisplay.Quality),Hint.IsEmpty()?TEXT(""):TEXT("\n"),*Hint)
        :Hint,
        bQualityChanged?ChangedInk:NoteInk);
    Find(WidgetTree,TEXT("ApplyDisplayDraft"))->SetIsEnabled(CanApply);
    Find(WidgetTree,TEXT("RevertDisplayDraft"))->SetIsEnabled(bDisplayDraftDirty);
    Show(Find(WidgetTree,TEXT("RetryDisplaySave")),Instance->AreDisplaySettingsDirty());
    FString Line;FLinearColor Color=LDPopup::Sub;
    if(bDisplayDraftRejected){Line=DisplayMessage+TEXT("\n修改后才能再次应用；也可以撤销更改。");Color=ProblemInk;}
    else if(bDisplayDraftDirty)
    {
        TArray<FString> Changes;
        if(bModeChanged){Changes.Add(FString::Printf(TEXT("窗口模式 %s → %s"),WindowModeName(AppliedDisplay.WindowMode),WindowModeName(DisplayDraft.WindowMode)));}
        if(bResChanged){Changes.Add(FString::Printf(TEXT("分辨率 %dx%d → %dx%d"),AppliedDisplay.Resolution.X,AppliedDisplay.Resolution.Y,DisplayDraft.Resolution.X,DisplayDraft.Resolution.Y));}
        if(bFpsChanged){Changes.Add(FString::Printf(TEXT("帧率上限 %s → %s"),*FrameRateLabel(AppliedDisplay.FrameRateLimit),*FrameRateLabel(DisplayDraft.FrameRateLimit)));}
        if(bVSyncChanged){Changes.Add(FString::Printf(TEXT("垂直同步 %s → %s"),OnOff(AppliedDisplay.bVSync),OnOff(DisplayDraft.bVSync)));}
        if(bQualityChanged){Changes.Add(FString::Printf(TEXT("画质 %s → %s"),*QualityName(AppliedDisplay.Quality),*QualityName(DisplayDraft.Quality)));}
        Line=Changes.IsEmpty()?FString(TEXT("有未应用的画面更改。")):TEXT("未应用：")+FString::Join(Changes,TEXT(" · "));
        if(bUnresolved){Line+=TEXT("\n上次应用没有完全生效，需要再次应用。");}
        Color=ChangedInk;
    }
    else if(!DisplayMessage.IsEmpty()){Line=DisplayMessage;Color=bDisplayMessageProblem?ProblemInk:LDPopup::Sub;}
    DisplayFeedback->SetText(FText::FromString(Line));DisplayFeedback->SetColorAndOpacity(Color);
    // A display reset's failure in the footer is answered once the bar no longer reports a display problem.
    if(bFeedbackFromDisplay&&bFeedbackProblem&&!bDisplayMessageProblem&&!bDisplayDraftRejected){ShowPageHint();}
}

bool ULDControlsPanel::ApplyDisplay(FString& Message)
{
    auto* Instance=SettingsInstance.Get();
    if(!Instance){Message=TEXT("画面设置不可用：找不到本地设置的所有者。");bDisplayDraftRejected=true;}
    else
    {
        const FLDDisplaySettings Before=AppliedDisplay;
        const bool bBeforeKnown=bAppliedDisplayKnown;
        const auto Result=Instance->ApplyDisplaySettings(DisplayDraft);
        SeenDisplayStatus=Result.Status;Message=Result.Message;
        // A new window mode or resolution may leave a picture the player cannot read or reach: it stays only when kept.
        // The resolution goes in before the later checks, so a failed apply may already have changed it and is on trial too.
        // A trial already running keeps its first rollback target: applying A, B, C unkept still returns to A.
        const bool bTrial=!bRevertingTrial&&bBeforeKnown&&(Before.WindowMode!=DisplayDraft.WindowMode||Before.Resolution!=DisplayDraft.Resolution);
        const auto StartTrial=[this,&Before](bool bFailed)
        {
            if(Child!=EChildConfirmation::DisplayTrial){TrialPrevious=Before;}
            TrialEndsAt=FPlatformTime::Seconds()+DisplayTrialSeconds;
            if(!Capture.IsNone()){EndCapture();}
            ShowChild(EChildConfirmation::DisplayTrial);
            const int32 Seconds=FMath::CeilToInt(DisplayTrialSeconds);
            TrialPrompt->SetText(FText::FromString(bFailed
                ?FString::Printf(TEXT("没有完全应用，画面可能已经变了。保留现在的画面？%d 秒后恢复"),Seconds)
                :FString::Printf(TEXT("保留这些设置？%d 秒后恢复"),Seconds)));
        };
        // Applied means saved, or applied with only the save left to retry ("重试保存").
        if(Result.Status==ELDDisplaySettingsStatus::PersistenceVerified||Result.Status==ELDDisplaySettingsStatus::PersistenceFailed)
        {
            AppliedDisplay=DisplayDraft;bAppliedDisplayKnown=true;
            bDisplayDraftDirty=false;bDisplayDraftRejected=false;SetDisplayMessage(Result);PopulateDisplay();
            if(bTrial){StartTrial(false);}
            return true;
        }
        bDisplayDraftRejected=true;
        if(bTrial){StartTrial(true);}
    }
    DisplayMessage=Message;bDisplayMessageProblem=true;
    PopulateDisplay();
    return false;
}
void ULDControlsPanel::ApplyDisplay(){FString Message;ApplyDisplay(Message);}
void ULDControlsPanel::ApplyDisplayAndReturn()
{
    FString Message;
    if(ApplyDisplay(Message))
    {
        // A change on trial is answered first; keeping it then closes the page.
        if(Child==EChildConfirmation::DisplayTrial){bCloseAfterTrial=true;return;}
        ForceClose();return;
    }
    // A failed apply that may have changed the picture is answered on its trial first; the page stays open.
    if(Child==EChildConfirmation::DisplayTrial){return;}
    // The failure is stated on the confirmation itself, whose default choice becomes leaving without the draft.
    ShowChild(EChildConfirmation::CloseDraft);
    CloseDraftPrompt->SetText(FText::FromString(FString::Printf(TEXT("画面更改没有应用：%s\n可以放弃更改并返回（再按 Esc 也会放弃），或继续编辑。"),*Message)));
    PendingFocus=TEXT("DiscardDisplayDraft");
}

void ULDControlsPanel::KeepDisplayTrial()
{
    if(Child!=EChildConfirmation::DisplayTrial){return;}
    TrialEndsAt=0;ShowChild(EChildConfirmation::None);
    DisplayMessage.Reset();bDisplayMessageProblem=false;PopulateDisplay();
    if(bCloseAfterTrial){bCloseAfterTrial=false;ForceClose();}
}
void ULDControlsPanel::RevertDisplayTrial()
{
    if(Child!=EChildConfirmation::DisplayTrial){return;}
    TrialEndsAt=0;bCloseAfterTrial=false;ShowChild(EChildConfirmation::None);
    DisplayDraft=TrialPrevious;bDisplayDraftDirty=true;bDisplayDraftRejected=false;
    bRevertingTrial=true;
    FString Message;
    const bool bApplied=ApplyDisplay(Message);
    bRevertingTrial=false;
    if(bApplied){DisplayMessage=TEXT("已换回之前的画面设置。");bDisplayMessageProblem=false;PopulateDisplay();}
}
void ULDControlsPanel::ToggleArtPerformance()
{
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(PC&&PC->HUDUI){bArtPerformance=PC->HUDUI->ToggleArtPerformance();}
    SetSwitch(TEXT("ToggleArtPerformance"),bArtPerformance);
}

void ULDControlsPanel::ConfirmResetDefaults()
{
    ShowChild(EChildConfirmation::None);
    if(ResetCategory==ECategory::Effects)
    {
        LDHitFeel::ResetAll();
        ShowPageHint();
        PopulateEffects();PopulateFooter();
        return;
    }
    auto* Instance=SettingsInstance.Get();
    if(!Instance){SetFeedback(TEXT("本地设置的所有者不可用，没有恢复任何默认值。"),true);return;}
    const FString Prefix=FString::Printf(TEXT("恢复“%s”页默认值："),CategoryTitle(ResetCategory));
    if(ResetCategory==ECategory::Display)
    {
        RestoreDisplayDefaults(*Instance);
        // A verified save has no message of its own; only something to report gets the page prefix.
        SetFeedback(DisplayMessage.IsEmpty()?FString():Prefix+DisplayMessage,bDisplayMessageProblem);
        bFeedbackFromDisplay=true;
        return;
    }
    const ELDPreferenceGroup Group=ResetCategory==ECategory::Audio?ELDPreferenceGroup::Audio
        :ResetCategory==ECategory::Controls?ELDPreferenceGroup::Controls
        :ResetCategory==ECategory::Camera?ELDPreferenceGroup::Camera:ELDPreferenceGroup::Interface;
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return;}
    auto* Draft=PC->Controls->CreateDraft();
    Draft->ResetPreferenceGroup(Group);
    const auto Result=Instance->ApplyLocalSettings(*Draft);
    if(Group==ELDPreferenceGroup::Controls){LastCapture=NAME_None;CaptureResult.Reset();bCaptureProblem=false;}
    SetFeedback(Result.Message.IsEmpty()?FString():Prefix+Result.Message,!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges);
    Populate();
}

void ULDControlsPanel::RestoreDisplayDefaults(ULDGameInstance& Instance)
{
    auto* LiveSettings=GEngine?GEngine->GetGameUserSettings():nullptr;
    FLDDisplaySettings Current,Defaults;FString Error;
    const auto Read=Instance.ReadDisplaySettings(Current);
    if(Read.Status!=ELDDisplaySettingsStatus::Loaded||!LiveSettings)
    {DisplayMessage=TEXT("画面没有恢复默认：")+Read.Message;bDisplayMessageProblem=true;PopulateDisplay();return;}
    if(!FLDDisplaySettings::ProductDefaults(*LiveSettings,Defaults,Error))
    {DisplayMessage=Error;bDisplayMessageProblem=true;PopulateDisplay();return;}
    // The confirmed reset replaces any unapplied draft; after a failed apply the defaults are applied even when they equal
    // the verified values, because the engine's current values are not known.
    RefreshDisplayDraft();
    if(!DisplayApplyUnresolved()&&Defaults==AppliedDisplay)
    {DisplayMessage=TEXT("垂直同步与画质已是默认值。");bDisplayMessageProblem=false;PopulateDisplay();return;}
    DisplayDraft=Defaults;bDisplayDraftDirty=true;
    ApplyDisplay();
}

void ULDControlsPanel::Open()
{
    // Reopening an open panel only refocuses it; it must not silently discard an unapplied display draft.
    if(bOpen){SetKeyboardFocus();return;}
    bOpen=true;Capture=NAME_None;LastCapture=NAME_None;CaptureResult.Reset();bCaptureProblem=false;bFeedbackProblem=false;
    SettingsInstance=GetGameInstance<ULDGameInstance>();
    {
        // The shade dims in and the page grows to its place.
        LDMotion::FPresence Dim;Dim.From=LDMotion::EFrom::Nowhere;Dim.In=.12;Dim.Shown=ESlateVisibility::Visible;
        LDMotion::Present(this,true,Dim);
        LDMotion::FPresence Grow;Grow.From=LDMotion::EFrom::Small;Grow.Shown=ESlateVisibility::Visible;
        LDMotion::Enter(DialogFace,Grow);
        LDWidgets::PlayCue(this,ELDAudioCue::UIMenuOpen);
    }
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC){return;}
    PC->SetMenuOpen(true);
    ShowChild(EChildConfirmation::None);PendingFocus=NAME_None;
    auto* Instance=SettingsInstance.Get();
    // Only results that arrive while the panel is open are news; the last apply of an earlier visit is not shown again. A
    // debounced save already on its way is followed until it ends.
    if(Instance){SeenDisplayStatus=Instance->GetDisplaySettingsResult().Status;bSeenFlushPending=Instance->IsLocalSettingsFlushPending();}
    SetKeyboardFocus();Populate();RefreshDisplayDraft();
    // The panel reopens on the page it was left on.
    ShowCategory(Category);
    // A recovery or not-yet-saved values (migration, a failed save) show as the title bar's storage button, whose tip
    // carries the storage message; no storage text is written on the page.
    PopulateFooter();
}
void ULDControlsPanel::BeginCapture(FName Action)
{
    if(Child==EChildConfirmation::DisplayTrial){return;}
    if(Child!=EChildConfirmation::None){ShowChild(EChildConfirmation::None);}
    Capture=Action;LastCapture=Action;CaptureResult.Reset();bCaptureProblem=false;
    PopulateBindings();
    const int32 Index=BindingIndex(Action);
    if(BindingNotes.IsValidIndex(Index)){PendingRevealRow=RowOf(BindingNotes[Index]);PendingRevealFrame=GFrameCounter;RevealRow(PendingRevealRow);}
}
void ULDControlsPanel::EndCapture()
{
    LastCapture=Capture;Capture=NAME_None;CaptureResult.Reset();bCaptureProblem=false;
    PopulateBindings();
}
bool ULDControlsPanel::Close()
{
    if(!bOpen){return true;}
    if(!Capture.IsNone()){EndCapture();return false;}
    // Back while a display change is on trial takes the safe answer: the previous values come back and the page stays.
    if(Child==EChildConfirmation::DisplayTrial){RevertDisplayTrial();return false;}
    // Back while the unapplied-draft prompt shows leaves without the draft, as the prompt says.
    if(Child==EChildConfirmation::CloseDraft){ForceClose();return true;}
    if(Child!=EChildConfirmation::None){ShowChild(EChildConfirmation::None);return false;}
    // The prompt opens over the display page, so the pending changes it names are in view.
    if(bDisplayDraftDirty){ShowCategory(ECategory::Display);ShowChild(EChildConfirmation::CloseDraft);return false;}
    ForceClose();return true;
}
bool ULDControlsPanel::HasChildConfirmation() const
{return bOpen&&(!Capture.IsNone()||Child!=EChildConfirmation::None);}
bool ULDControlsPanel::CloseChildConfirmation()
{
    if(!bOpen){return false;}
    if(!Capture.IsNone()){EndCapture();return true;}
    if(Child==EChildConfirmation::DisplayTrial){RevertDisplayTrial();return true;}
    // Back on the unapplied-draft prompt is the same as its "discard and return" choice, so it can never loop.
    if(Child==EChildConfirmation::CloseDraft){ForceClose();return true;}
    // Same as the visible "keep unchanged" choices: nothing is applied or discarded.
    if(Child!=EChildConfirmation::None){ShowChild(EChildConfirmation::None);return true;}
    return false;
}
void ULDControlsPanel::ForceClose()
{
    // A change still on trial was never kept.
    if(bOpen&&Child==EChildConfirmation::DisplayTrial){RevertDisplayTrial();}
    bCloseAfterTrial=false;
    if(auto* Instance=SettingsInstance.Get()){Instance->FlushLocalSettings();}
    Capture=NAME_None;bOpen=false;bDisplayDraftDirty=false;bDisplayDraftRejected=false;ShowChild(EChildConfirmation::None);PendingFocus=NAME_None;PendingRevealRow=nullptr;
    // The flush above already settled any pending volume save; a capture still open on the hidden slider ends silently.
    bVolumeSavePending=false;bVolumeMouseCapture=false;bVolumeControllerCapture=false;
    if(LDMotion::IsShown(this)){LDWidgets::PlayCue(this,ELDAudioCue::UIWorkshopClose);}
    LDMotion::FPresence Dim;Dim.From=LDMotion::EFrom::Nowhere;Dim.Shown=ESlateVisibility::Visible;
    LDMotion::Present(this,false,Dim);
    if(auto* PC=Cast<ALDPlayerController>(GetOwningPlayer()))
    {
        PC->SetMenuOpen(false);
        if(PC->IsFrontend()&&PC->RootUI&&!PC->RootUI->IsMenuOpen()){PC->RootUI->ToggleMenu();}
    }
}
void ULDControlsPanel::NativeDestruct()
{
    if(auto* Instance=SettingsInstance.Get()){Instance->FlushLocalSettings();}
    bOpen=false;
    Super::NativeDestruct();
}
void ULDControlsPanel::NativeTick(const FGeometry& Geometry,float Delta)
{
    Super::NativeTick(Geometry,Delta);
    auto* Instance=SettingsInstance.Get();
    if(!bOpen||!Instance){return;}
    const auto* Public=GetWorld()->GetGameState<ALDGameState>();
    const bool bPlaying=Public&&(Public->PublicMatch.Phase==ELDMatchPhase::Rest
        ||Public->PublicMatch.Phase==ELDMatchPhase::Development||Public->PublicMatch.Phase==ELDMatchPhase::CaptureOpen);
    Show(MatchNote,bPlaying,ESlateVisibility::HitTestInvisible);
    {
        // The solo room pauses under Settings (ALDPlayerController::SetMenuOpen); any other room runs on.
        const FString Note=GetWorld()->IsPaused()?TEXT("单人对局 · 已暂停"):TEXT("对局不会暂停，角色仍在场上");
        if(MatchNote&&MatchNote->GetText().ToString()!=Note){MatchNote->SetText(FText::FromString(Note));}
    }
    if(Child==EChildConfirmation::DisplayTrial)
    {
        const double Left=TrialEndsAt-FPlatformTime::Seconds();
        if(Left<=0.){RevertDisplayTrial();}
        else
        {
            const FString Prompt=FString::Printf(TEXT("保留这些设置？%d 秒后恢复"),int32(FMath::CeilToInt(Left)));
            if(TrialPrompt&&!TrialPrompt->GetText().ToString().Equals(Prompt)){TrialPrompt->SetText(FText::FromString(Prompt));}
        }
    }
    if(!PendingFocus.IsNone()&&GFrameCounter>PendingFocusFrame)
    {
        UWidget* Target=WidgetTree->FindWidget(PendingFocus);
        if(Target&&Target->IsVisible()&&Target->GetIsEnabled()){Target->SetKeyboardFocus();}
        PendingFocus=NAME_None;
    }
    // A wrapped result line changes the row height only after layout, so the row is revealed a frame later.
    if(PendingRevealRow&&GFrameCounter>PendingRevealFrame+1){RevealRow(PendingRevealRow);PendingRevealRow=nullptr;}
    // A save retried elsewhere (travel, exit) reports here; the panel's own applies already recorded their status.
    const auto& Result=Instance->GetDisplaySettingsResult();
    if(Result.Status!=SeenDisplayStatus){SetDisplayMessage(Result);AdoptVerifiedDisplay();PopulateDisplay();}
    SeenDisplayStatus=Result.Status;
    // Whoever requested the debounced save (the volume slider, a zoom or a follow change made before Settings opened), its
    // end is reported here; a failure stays in the footer beside the action that answers it.
    const bool bFlushPending=Instance->IsLocalSettingsFlushPending();
    if((bSeenFlushPending||bVolumeSavePending)&&!bFlushPending)
    {
        const auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
        const ULDControlSettings* Applied=PC?PC->Controls.Get():nullptr;
        const bool bProblem=Applied&&(Applied->IsDirty()||Applied->NeedsRecovery());
        if(bProblem||bVolumeSavePending||!bFeedbackProblem){SetFeedback(Instance->GetLocalSettingsMessage(),bProblem);}
        bVolumeSavePending=false;
        PopulatePreferences();
    }
    bSeenFlushPending=bFlushPending;
    // The offered save actions follow the settings state itself, not only the panel's own actions.
    bool bRetrySave=false,bRecover=false;FooterActions(bRetrySave,bRecover);
    if(bRetrySave!=bShownRetrySave||bRecover!=bShownRecover){PopulateFooter();}
    // A result in the title bar gives way after its few seconds.
    if(FeedbackUntil>0.&&FPlatformTime::Seconds()>=FeedbackUntil)
    {FeedbackUntil=0.;FeedbackMessage.Reset();bFeedbackProblem=false;bFeedbackFromDisplay=false;PopulateFooter();}
}
FReply ULDControlsPanel::CaptureKey(FKey Key)
{
    if(Key==EKeys::Escape){EndCapture();return FReply::Handled();}
    // A chord action keeps its modifier (Alt+ / Shift+): pressing the modifier itself while capturing waits for the key.
    if(Key.IsModifierKey()&&ULDControlSettings::ChordOf(Capture)!=ELDKeyChord::None){return FReply::Handled();}
    auto* PC=Cast<ALDPlayerController>(GetOwningPlayer());
    if(!PC||!PC->Controls){return FReply::Handled();}
    FString Error,SwappedLabel;auto* Draft=PC->Controls->CreateDraft();
    if(!Draft->Rebind(Capture,Key,Error,&SwappedLabel))
    {
        // A refused key (reserved, wrong device or unswappable axis) is named on the row and the capture keeps waiting.
        CaptureResult=Error;bCaptureProblem=true;PopulateBindings();
        const int32 Index=BindingIndex(Capture);
        if(BindingNotes.IsValidIndex(Index)){PendingRevealRow=RowOf(BindingNotes[Index]);PendingRevealFrame=GFrameCounter;}
        return FReply::Handled();
    }
    const FName Action=Capture;
    LastCapture=Action;Capture=NAME_None;
    auto* Instance=SettingsInstance.Get();
    const FLDLocalSettingsSaveResult Result=Instance?Instance->ApplyLocalSettings(*Draft)
        :FLDLocalSettingsSaveResult{ELDLocalSettingsSaveStatus::Invalid,TEXT("本地设置的所有者不可用。")};
    const bool bApplied=PC->Controls->Key(Action)==Key;
    bCaptureProblem=!bApplied;
    // The key itself shows on the row; only a swap with another action, which changed a second row, is named.
    if(bApplied)
    {
        CaptureResult=SwappedLabel.IsEmpty()?FString():FString::Printf(TEXT("已与 [%s] 互换"),*SwappedLabel);
    }
    else
    {
        CaptureResult=TEXT("按键未更改：")+Result.Message;
    }
    SetFeedback(Result.Message,!Result.IsSaved()&&Result.Status!=ELDLocalSettingsSaveStatus::NoChanges);
    Populate();
    return FReply::Handled();
}
FReply ULDControlsPanel::NativeOnKeyDown(const FGeometry& G,const FKeyEvent& E)
{
    if(!Capture.IsNone()&&!E.IsRepeat()){return CaptureKey(E.GetKey());}
    if(E.GetKey()==EKeys::Escape){if(!E.IsRepeat()){Close();}return FReply::Handled();}
    // Enter that no focused control took is the foot's 完成 (a confirmation waits for its own answer).
    if(E.GetKey()==EKeys::Enter&&Capture.IsNone()&&Child==EChildConfirmation::None)
    {if(!E.IsRepeat()){Close();}return FReply::Handled();}
    return Super::NativeOnKeyDown(G,E);
}
UWidget* ULDControlsPanel::FocusScope() const
{
    // A child confirmation is modal: keyboard order stays inside it.
    if(ConfirmLayer&&LDMotion::IsShown(ConfirmLayer)){return ConfirmLayer;}
    return Super::FocusScope();
}
UWidget* ULDControlsPanel::HitArea() const{return WidgetTree?WidgetTree->RootWidget:nullptr;}
FReply ULDControlsPanel::NativeOnPreviewKeyDown(const FGeometry& G,const FKeyEvent& E)
{if(!Capture.IsNone()){return E.IsRepeat()?FReply::Handled():CaptureKey(E.GetKey());}if(E.GetKey()==EKeys::Escape){if(!E.IsRepeat()){Close();}return FReply::Handled();}return Super::NativeOnPreviewKeyDown(G,E);}
FReply ULDControlsPanel::NativeOnPreviewMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{
    if(!Capture.IsNone())
    {
        // A category tab stays a page switch during a capture: the capture ends with the key unchanged and the tab below
        // takes the click. Any other press is the new binding.
        if(IsCategoryTabAt(E.GetScreenSpacePosition())){EndCapture();return Super::NativeOnPreviewMouseButtonDown(G,E);}
        return CaptureKey(E.GetEffectingButton());
    }
    return Super::NativeOnPreviewMouseButtonDown(G,E);
}
bool ULDControlsPanel::IsCategoryTabAt(const FVector2D& Point) const
{
    for(const FCategoryInfo& Info:Categories)
    {
        const UWidget* Tab=WidgetTree?WidgetTree->FindWidget(Info.Tab):nullptr;
        if(Tab&&Tab->IsVisible()&&Tab->GetCachedGeometry().IsUnderLocation(Point)){return true;}
    }
    return false;
}
FReply ULDControlsPanel::NativeOnMouseButtonDown(const FGeometry& G,const FPointerEvent& E)
{if(!Capture.IsNone()){return CaptureKey(E.GetEffectingButton());}return FReply::Handled();}
FReply ULDControlsPanel::NativeOnMouseWheel(const FGeometry& G,const FPointerEvent& E)
{if(!Capture.IsNone()){return CaptureKey(EKeys::MouseWheelAxis);}return Super::NativeOnMouseWheel(G,E);}
