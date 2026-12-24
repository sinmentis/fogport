#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UI/LDBuildRingModel.h"
#include "UI/LDUIPaint.h"
#include "LDBrawlPick.generated.h"

class ULDChoicesPanel;
class ULDWorkshop;
struct FLDBrawlBoardRow;

// 淫人王: the pick page. Both fighters' builds in words side by side, and the head batch as big cards that say which key each
// goes on and what that key does then. It stands in for the build page (ULDWorkshop, which keeps the model this reads and stays
// one click away) while a batch waits in the pick window. Presentation only: a click is an intent through ULDChoicesPanel.
namespace LDBrawlPick
{
    struct FSkill
    {
        FString Key, Name, IconId;
        // The installed cards by name, copies counted ("引力 ×2").
        FString Cards;
        bool bEmpty = true;
    };
    struct FBuild
    {
        FString Name;
        // The roster opponent's 打法族, else the recipes the build has formed; what to call an unformed one.
        FString Family;
        int32 Seat = INDEX_NONE;
        bool bSelf = false;
        FSkill Skills[3];
        // The body's cards by name.
        FString Body;
    };
    LOCKDOWN_API FBuild BuildOf(const LDBuildRing::FView& Ring, const FString& Name, const FString& Family, int32 Seat, bool bSelf);
    // Another seat's public build in the build page's own model (its rows only: no offers, no library).
    LOCKDOWN_API LDBuildRing::FView PublicRing(const FLDBrawlBoardRow& Row, const FLDDemoContentDefinitions& Content, const LDHUD::FSlotKeys& Keys);
    // Text broken to at most Lines lines of Width, the last one cut with "…"; Measure gives a piece's width.
    LOCKDOWN_API TArray<FString> Wrap(const FString& Text, float Width, int32 Lines, TFunctionRef<float(const FString&)> Measure);
    // A 打法族 as the first pick offers it: how it fights in one line, its name and its three deliveries.
    struct FFamily
    {
        FString Name, How;
        FSkill Skills[3];
    };
    // How the family Id wins its duel, in one line; empty for an id without a line here.
    LOCKDOWN_API FString WayOf(FName Id);
    // The family whose core card Core is; false when the ruleset has none.
    LOCKDOWN_API bool FamilyOf(const FLDDemoContentDefinitions& Content, FName Core, const LDHUD::FSlotKeys& Keys, FFamily& Out);
    // The cards' boxes on a layer of this size, centred, for Count options.
    LOCKDOWN_API TArray<FBox2D> CardBoxes(int32 Count, const FVector2D& Size);
}

UCLASS()
class LOCKDOWN_API ULDBrawlPick : public UUserWidget
{
    GENERATED_BODY()
public:
    struct FInput
    {
        bool bShown = false;
        const ULDWorkshop* Page = nullptr;
        const FLDDemoContentDefinitions* Content = nullptr;
        LDHUD::FSlotKeys Keys;
        FString PickKeys[4];
        const FLDBrawlBoardRow* Me = nullptr;
        const FLDBrawlBoardRow* Foe = nullptr;
        // The own 打法族 (FLDProgressionView::BrawlFamily); None before it is chosen.
        FName OwnFamily;
        int32 MySeat = INDEX_NONE, FoeSeat = INDEX_NONE;
    };
    TWeakObjectPtr<ULDChoicesPanel> Choices;
    // The own build page is asked for (the bag, the deliveries, the points).
    TFunction<void()> Arrange;
    void Present(const FInput& Input);
    bool IsShown() const { return bShown; }
    bool IsHit(FVector2D Absolute) const;
    // A pick key: the head batch's option Index, or while an element is asked for, that element. True when taken.
    bool HandleKey(int32 Index);
    // Probes: what can be pressed on the page now, and the middle of one of them in absolute space (false when it is not there).
    enum class EPart : uint8 { Card = 1, Element, Reroll, Skip, Arrange };
    bool ProbeBox(EPart Part, int32 Index, FVector2D& OutAbsolute) const;
    bool IsAskingElement() const { return Asking != INDEX_NONE; }
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
    virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
    virtual int32 NativePaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Culling, FSlateWindowElementList& Elements,
        int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
private:
    enum class EHit : uint8 { None, Card, Element, Reroll, Skip, Arrange };
    struct FHit
    {
        EHit Kind = EHit::None;
        int32 Index = INDEX_NONE;
        bool operator==(const FHit& Other) const { return Kind == Other.Kind && Index == Other.Index; }
    };
    struct FCard
    {
        FName Id;
        FString Name, IconId, Text;
        int32 Host = INDEX_NONE;
        bool bPinned = false;
        // "装到 Q", "装在身上", or why it goes to the bag.
        FString Place;
        bool bInstalls = false;
        // What the key does then, and its cost there.
        TArray<FString> After;
        LDBuildRing::ERadar Radar = LDBuildRing::ERadar::None;
        FString RadarLine;
        TArray<ELDDemoElement> Elements;
        // The family the card stands for (bFamily: the first pick), whose core card it is.
        LDBrawlPick::FFamily Family;
    };
    void PaintFamily(const LDUIPaint::FContext& P, int32 Layer, const FCard& Card, const FBox2D& Box) const;
    void Click(const FHit& Hit);
    void Take(int32 Card, ELDDemoElement Element);
    FHit HitAt(const FGeometry& Geometry, FVector2D Absolute) const;
    // Every pressable box on a layer of this size.
    TArray<TPair<FHit, FBox2D>> Boxes(const FVector2D& Size) const;
    void PaintBuild(const LDUIPaint::FContext& P, int32 Layer, const LDBrawlPick::FBuild& Build, const FBox2D& Box) const;
    void PaintCard(const LDUIPaint::FContext& P, int32 Layer, int32 Index, const FBox2D& Box, double Now) const;
    bool bShown = false;
    double ShownAt = -1., BatchAt = -1.;
    uint32 Model = 0;
    FGuid Offer;
    FString Source;
    // The head batch is the choice of a family: it cannot be skipped, and the round's other batches are dealt after it.
    bool bFamily = false;
    int32 Waiting = 0, Rerolls = 0, SkipPoints = 0;
    TArray<FCard> Cards;
    LDBrawlPick::FBuild Mine, Theirs;
    FString PickKeys[4];
    FHit Hovered;
    double HoveredAt = -1.;
    // The card whose element is being asked for.
    int32 Asking = INDEX_NONE;
    int32 Sent = INDEX_NONE;
    double SentAt = -1.;
};
