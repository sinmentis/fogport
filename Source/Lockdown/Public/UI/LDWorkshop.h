#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Development/LDGrowthProtocol.h"
#include "Slate/WidgetTransform.h"
#include "UI/LDBuildRingModel.h"
#include "UI/LDBuildRingPaint.h"
#include "UI/LDHUDModel.h"
#include "UI/LDMotion.h"
#include "UI/LDTween.h"
#include "UI/LDWorkshopModel.h"
#include "LDWorkshop.generated.h"

class ULDChoicesPanel;
class ULDControlSettings;
class ULDComponentStorage;
class ULDStatBar;
class UTexture2D;
struct FLDCombatOwnerView;
struct FLDDemoContentDefinitions;

// The build page (构筑页, APP_SPEC §7; the approved two-wing table, issue #406 B · 双翼表格, Artifacts/Audits/LowLoadUI).
// Open in a rest and in the death wait, it leaves the centre of the screen to the map and the own character. The left wing is
// the build, always shown: capacity, unspent points and the respec, the five stats compactly, then one block per Q, W, E (a
// summary: key, icon, name, delivery, 劲, 前摇, cooldown and castability; under it the installed element cards and build cards
// as icon strips, +N past what fits (hovered, it names the hidden cards); a locked slot names the rest that opens it) and 本体
// (its passive cards). The right wing is one workspace with three tabs: 待领取 (the banked batches, each with its own reroll
// and stash; paged when even folded they do not fit), 背包 (the library as an icon grid by group, with sell and trade three)
// and 商店. A click on an option picks it and installs it on its suggested skill (the corner tag); a drag installs it
// elsewhere; a right click only collects it. A hovered card states its live numbers as formulas and what its copies add.
// A choice a row needs hangs under it as a tree (the approved mock B · 树形): a card that offers elements asks for its element
// when it goes onto a row (nothing is sent until one is picked), and a skill's icon opens its delivery choice with its
// 攻击/非攻击 switch as the last node.
// Closed (the field), it draws only the stat chip beside the HUD band (unspent points with the ring key, and the banked
// batches' count), the "+N" that flies from the own character to the chip when points arrive and, while the ring key is
// held, the cursor-centric five-stat marking menu (anchored where the cursor stood on open, clamped inside the viewport:
// unspent points at the hub, five fixed stat sectors with milestone arcs (ticks at the three tiers), contextual gain callout on hover,
// instant pass-through on release); card picks and installs are available on the field too.
// Presentation only: a click is an intent sent through the existing command owners (the card storage for installs, the 构筑
// tray for offers, the shop and rest services, the stat bar for points); the server decides and every refusal reads as one
// line.
UCLASS()
class LOCKDOWN_API ULDWorkshop : public UUserWidget
{
    GENERATED_BODY()
public:
    enum class EMode : uint8 { Closed, Open };
    // The right wing's tabs: the banked batches, the library, the shop and the attribute sheet (PV-03 属性).
    enum class ETab : uint8 { Offers, Library, Shop, Stats, Recipes };
    struct FInput
    {
        EMode Mode=EMode::Closed;
        // The gameplay HUD shows for the own match (the closed state draws only then).
        bool bShown=false;
        const FLDProgressionView* Progression=nullptr;
        uint32 Match=0;
        const FLDDemoContentDefinitions* Content=nullptr;
        const FLDCombatOwnerView* Combat=nullptr;
        // The catalog snapshot (the 属性 tab and the permanent card numbers project the build with it; null: the stat bar's) and
        // the authority clock (negative: unknown, the owner view's AsOfMs stands in).
        const FLDDemoContentSnapshot* Snapshot=nullptr;
        int64 NowMs=-1;
        LDProgression::EMatchStage Stage=LDProgression::EMatchStage::Closed;
        // The current card stats (temporary terms in); the page's card numbers read the permanent ones (PV-04).
        LDHUD::FCardStats Stats;
        LDHUD::FSlotKeys Keys;
        FString DashKey;
        // The ring key (held, the field's stat ring shows).
        FString StatKey;
        // The build page's key (B): the closed chip names it where the build can change.
        FString BuildKey;
        TArray<FLDCombatAttributeRowView> Attributes;
        // The rest's index (R0..R3) in a rest, else INDEX_NONE.
        int32 RestIndex=INDEX_NONE;
        // A closed match is read-only; individual commands retain their authority-stage gates.
        bool bReadOnly=false;
        // The ring key is held: the field's stat ring shows.
        bool bStatRing=false;
        // The own character's place on the screen (viewport pixels; negative: unknown), where arriving points start.
        FVector2D OwnScreen=FVector2D(-1.,-1.);
        // Points of this sample's rise another presentation carries to the chip (the own assist plate's motes, HUD motion
        // 12): they open no flight from the character of their own.
        int64 QuietPoints=0;
        // The HUD band (absolute; empty when hidden): the field chip stands right of it, the stat rows above it.
        FSlateRect Band;
        // HUD blocks the stat ring opens clear of (absolute): it shifts to the nearest clear centre as it latches, then stays.
        TArray<FSlateRect> Avoid;
        // The hold-Tab board replaces the page: it hides and takes no pointer, keeping its tab, page and selection, and the
        // ring does not open meanwhile (LDHUD::ScoreboardHold).
        bool bVeiled=false;
    };
    void Present(const FInput& Input,const FGeometry* HudGeometry=nullptr);
    bool IsOpen() const {return Mode==EMode::Open;}
    // The open 属性 tab counts down a temporary bonus (the HUD keeps presenting while it does).
    bool ShowsCountdown() const;
    // The page is still fading in or dealing its batches (the HUD keeps presenting every frame meanwhile).
    bool IsOpening() const;
    // Over a part of the page that takes the pointer (world clicks elsewhere still move the character).
    bool IsHit(FVector2D Absolute) const;
    // The pick key of slot Index (0..2, as bound; INDEX_NONE for none) picks an option of the first open batch (Alt: only
    // collect it); true when the key was taken.
    bool HandleKey(int32 Index,bool bAlt);
    TWeakObjectPtr<ULDComponentStorage> Storage;
    TWeakObjectPtr<ULDStatBar> StatBar;
    TWeakObjectPtr<ULDChoicesPanel> Choices;
    // A local refusal line (the HUD's personal lane).
    TFunction<void(const FString&)> Notify;
    // The closed chip's click: opens the page (the HUD's B).
    TFunction<void()> OpenPage;
    void ApplyTextScale(float Scale);
    void AllocationApplied(const FLDBuildReceipt& Receipt);
    // In a fight the field chip dims and waits (hovered or knocked it is full again); it stays clickable.
    void SetFieldChipQuiet(bool bQuiet){bChipQuiet=bQuiet;}
    // Something arrived at the field chip: it pops once with a ring, from From (an own assist's point mote: harder).
    void KnockFieldChip(float From=1.25f);
    // The pointer's parts. Host is a row (LDHUD::EStorageColumn) or a batch's place in the shown order; Index a card, option,
    // delivery, stat or shop item.
    // Index of a Tab is its ETab; of a More (+N) its strip group; of a Page the step (-1, +1). Toggle: the 攻击/非攻击 node
    // of an open delivery tree. Deliveries: a Q/W/E row's skill icon (opens its tree). Choice: a node of the open tree (Host
    // its row, Index the option). Sheet: a row of the 属性 tab (Index its row); SheetMode: its 现在 (0) / 只看永久 (1) switch.
    // Recipe: a line of the 配方 tab (Index in the view's Recipes); a click marks the cards it asks for wherever they are.
    enum class EHit : uint8 { None, Batch, Option, Reroll, Stash, Tab, Hand, Row, Deliveries, Installed, Stat, Respec, Shop,
        ShopRefresh, Chip, Mark, Sell, Trade, More, Page, Toggle, Choice, Rules, Sheet, SheetMode, Skip, Pair, Recipe };
    bool CancelInteraction();
    // Back: closes the open tree (nothing is sent). False when none was open.
    bool CloseTree();
    // Probes and tests: hover a part as if the pointer were over it (Kind None releases it), select a library card, show a
    // tab and fold a batch open or shut.
    void PinHover(EHit Kind,int32 Host,int32 Index);
    // Probes: hold Host's recipe moment at Age seconds (<0 releases it).
    void PinRecipe(int32 Host,double Age);
    // Probes: hold the stat ring open as if the ring key were held (false releases it); LocalOrigin >= 0 pins its local anchor.
    void PinRing(bool bHeld,FVector2D LocalOrigin=FVector2D(-1.,-1.)){bPinnedRing=bHeld;PinnedRingOrigin=bHeld?LocalOrigin:FVector2D(-1.,-1.);}
    // The stat ring is up (its key held, or pinned): the camera wheel leaves the view alone while it is.
    bool IsRingActive() const;
    // The open stat ring with its callout, in absolute space (invalid while closed): world labels keep off it.
    FBox2D RingAbsoluteBounds() const;
    // The field chip (◆ points, 按住 C, B 构筑) in absolute space (invalid when not laid out): world labels keep off it too.
    FBox2D ChipAbsoluteBounds() const;
    void FinishStatAllocation(bool bCommit);
    // Probes (WITH_DEV_AUTOMATION_TESTS; nothing otherwise): the click a pointer press on that part makes.
    void ProbeClick(EHit Kind,int32 Host,int32 Index,bool bRight=false);
    // Probes: the middle of a part as it is laid out now, in absolute space; false when it is not on the page.
    bool ProbeBox(EHit Kind,int32 Host,int32 Index,FVector2D& OutAbsolute) const;
    bool SelectHand(int32 Index);
    void ShowTab(ETab Next);
    ETab ShownTab() const {return Tab;}
    void ExpandBatch(int32 ShownIndex,bool bOpen);
    // Probes: show the drag of an option onto a row as it would be mid-drag (ShownIndex INDEX_NONE releases it).
    void PinDrag(int32 ShownIndex,int32 Option,int32 OverHost);
    // The same for a library card (an invalid Index releases it).
    void PinDragHand(int32 Index,int32 OverHost);
    // Probes and tests: show the hover's equations as if Alt were held.
    void PinFormula(bool bHeld){bPinnedFormula=bHeld;}
    const LDBuildRing::FView& View() const {return Ring;}
    // Counts the model's builds (the brawl pick page reads View again only when it moved).
    uint32 Serial() const {return ModelSerial;}
    // What option Index of batch Batch does on the Q/W/E row a plain pick puts it on; null when it goes nowhere there.
    const LDHUD::FCraftSlotPreview* OptionPreview(int32 Batch,int32 Index) const;
    // The current layout's faults: empty when every part is inside the screen, the wings keep the centre clear, no row
    // overlaps another, nothing reaches the HUD band and the hover card covers neither the hovered part nor its row (probes
    // and tests). The page never scrolls: what does not fit folds (the library first, then the batches' cards).
    TArray<FString> LayoutProblems() const;
    // The ground under the open page: side scrims (ink 72% at the edge, 50% at the wing's inner edge, clear by 720 design px)
    // and the bottom scrim, painted by the HUD's ULDWorkshopGround layer under every HUD surface.
    int32 PaintGround(const FGeometry& Geometry,FSlateWindowElementList& Elements,int32 Layer) const;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& Geometry,float DeltaSeconds) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseButtonUp(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
private:
    friend class FLDBuildPageLayoutTest;
#if WITH_DEV_AUTOMATION_TESTS
    TArray<FString> ProbeOptionLines(int32 Batch,int32 Index) const;
    // The open option's foot line as painted (OptionFoot at its laid-out width); empty when it shows none.
    FString ProbeOptionFoot(int32 Batch,int32 Index) const;
#endif
    friend class FLDBuildPageIntentTest;
    friend class FLDHUDStatWheelTest;
    friend class FLDBuildPagePredictableTest;
    friend class FLDBuildPageStatsTest;
    struct FHit
    {
        EHit Kind=EHit::None;
        int32 Host=INDEX_NONE;
        int32 Index=INDEX_NONE;
        bool operator==(const FHit& Other) const {return Kind==Other.Kind&&Host==Other.Host&&Index==Other.Index;}
        bool IsNone() const {return Kind==EHit::None;}
    };
    struct FBoxHit
    {
        FHit Hit;
        FBox2D Box;
        // A part of the board: it takes no pointer while the board slides out after a close.
        bool bBoard=false;
    };
    // One frame's layout in local units, shared by the paint pass and the hit test.
    struct FLayout
    {
        float U=1.f;      // design px -> local units
        float F=1.f;      // text scale
        float K=1.f;      // local units -> pixels
        FVector2D Size=FVector2D(1920.,1080.);
        // The two wings' outer boxes and the header of each.
        FBox2D Left=FBox2D(ForceInit);
        FBox2D Right=FBox2D(ForceInit);
        // Each skill block (by host), each batch shown (by shown place), the batches' page bar, the tab body's top.
        TArray<FBox2D> Rows;
        // The body's breakdown is open: the Q/W/E rows show their summary alone (no card strip), so the table stays above
        // the minimap.
        bool bCompactSkills=false;
        TArray<FBox2D> Batches;
        FBox2D PageBar=FBox2D(ForceInit);
        float BodyTop=0.f;
        // 属性: the attributes' five-sided shape under the legend (empty: no room for it).
        FBox2D Shape=FBox2D(ForceInit);
        // A block's card strip: up to two groups (element and build cards, or the body's passives), each its label's left
        // edge, copies and +N chip; the rule between them; the previewed card's place (empty: none).
        struct FStrip
        {
            bool bShown=false;
            float Top=0.f;
            int32 Count=0;
            LDBuildRing::ECardGroup Group[2]={LDBuildRing::ECardGroup::Element,LDBuildRing::ECardGroup::Build};
            float LabelX[2]={0.f,0.f};
            int32 Copies[2]={0,0};
            int32 Hidden[2]={0,0};
            int32 Window[2]={0,0};
            FBox2D More[2]={FBox2D(ForceInit),FBox2D(ForceInit)};
            float RuleX=0.f;
            FBox2D Preview=FBox2D(ForceInit);
        };
        TArray<FStrip> Strips;
        // The field chip, and the stat ring (RingOuter 0: not shown) around its centre.
        FBox2D Chip=FBox2D(ForceInit);
        FVector2D RingCentre=FVector2D::ZeroVector;
        float RingInner=0.f;
        float RingOuter=0.f;
        FBox2D RingCallout=FBox2D(ForceInit);
        // FInput::Avoid in local space: the HUD blocks the ring and its callout keep clear of.
        TArray<FBox2D> Avoid;
        // The library's group headings.
        struct FGroupHead
        {
            FBox2D Box;
            LDBuildRing::ECardGroup Group=LDBuildRing::ECardGroup::Body;
            int32 Count=0;
        };
        TArray<FGroupHead> Groups;
        // The open tree's panel (empty: none).
        FBox2D Tree=FBox2D(ForceInit);
        // The hover card (empty while nothing is hovered).
        FBox2D Card=FBox2D(ForceInit);
        FBox2D Band=FBox2D(ForceInit);
        // The open skill's 理论最高伤害 under its row (empty: none open).
        FBox2D Breakdown=FBox2D(ForceInit);
        TArray<FBoxHit> Boxes;
    };
    EMode Mode=EMode::Closed;
    // The right wing's tab, whether the player chose it (an emptied tab then stays) and when it changed (its body slides in).
    ETab Tab=ETab::Offers;
    ETab PrevTab=ETab::Offers;
    bool bTabManual=false;
    double TabAt=-1.;
    void SetTab(ETab Next,bool bManual);
    // The batches' pages (first shown index of each) when even folded they do not fit, and the page shown.
    TArray<int32> BatchPages;
    int32 BatchPage=0;
    // The library's and the shop's pages (first card or shelf item of each) when even the smallest cells do not fit, and
    // the page shown; a tab change starts at the first page.
    TArray<int32> TabPages;
    int32 TabPage=0;
    // The page bar's pages for the shown tab (the batches' or the library's and the shop's) and the one shown.
    int32 PageCount() const {return Tab==ETab::Offers?BatchPages.Num():TabPages.Num();}
    int32 PageShown() const {return Tab==ETab::Offers?BatchPage:TabPage;}
    // Each strip group's first shown card (key Host*2+group) when its cards do not fit: the +N chip pages through them.
    TMap<int32,int32> StripFrom;
    // A press on this part keeps an open tree (its nodes and the icon that opened it); any other press only closes it.
    static bool KeepsTreeOpen(EHit Kind){return Kind==EHit::Choice||Kind==EHit::Toggle||Kind==EHit::Deliveries||Kind==EHit::Pair;}
    // A drag released or held over this part lands on its host's row (the skill icon is part of the row).
    static bool IsRowTarget(EHit Kind){return Kind==EHit::Row||Kind==EHit::Installed||Kind==EHit::Deliveries;}
    // The batch the player opened by its head last (it keeps its room when the others fold), and the batch the pick keys take:
    // the first shown open on the current page (INDEX_NONE: none).
    FGuid OpenedOffer;
    bool bFollowOpened=false;
    int32 KeyBatch() const;
    // Motion: when the page closed (it slides out), the last time an animation started (the HUD keeps presenting until then).
    double ClosedAt=-1.;
    double AnimUntil=-1.;
    // Feedback on confirmed changes: each skill's numbers, capacity and points as last built, when they changed, and when a
    // card face first appeared (or gained a copy), installed or stored.
    struct FHostNumbers{int64 CostP2=0;int64 CooldownMs=0;int64 WindupMs=0;};
    TArray<FHostNumbers> LastNumbers;
    // Each host's recipes, icon and name as last built: a recipe it did not have starts the moment below, which turns the old
    // look over to the new one.
    struct FHostLook{TArray<FName> Recipes;FString IconId;FString Name;};
    TArray<FHostLook> LastLooks;
    TArray<double> NumbersAt;
    TMap<FName,int32> KnownCopies;
    TMap<FName,double> BornAt;
    int32 LastInstalled=-1;
    int64 LastUnspent=-1;
    double InstalledAt=-1.;
    double UnspentAt=-1.;
    uint32 TrackMatch=0;
    void TrackChanges();
    FInput Latest;
    FLDProgressionView View0;
    LDBuildRing::FView Ring;
    LDHUD::FStorageView StorageView;
    FLayout Layout;
    FHit Hovered;
    FHit Pinned;
    // The option whose rows the left wing lights, and when it began (the rows rise from then).
    mutable FHit OfferedLit;
    mutable double OfferedLitAt=-1.;
    bool bPinnedRing=false;
    FVector2D PinnedRingOrigin=FVector2D(-1.,-1.);
    // Cursor-centric marking menu state: anchored where the cursor stood on open, animated without blocking input.
    bool bRingLatched=false;
    FVector2D RingAnchorRaw=FVector2D(-1.,-1.);
    float RingOpenLinear=0.f;
    TArray<float> RingHover;
    TArray<float> RingShownPoints;
    TArray<double> RingConfirmAt;
    // When each stat last gained a milestone tier (the unlock wave), and the tier each stat is known at.
    TArray<double> RingTierAt;
    TArray<int32> RingAckBonus;
    uint64 RingAckRevision=0;
    uint32 RingStateMatch=0;
    TArray<uint8> RingKnownTiers;
    // Whether the ring was active when its open or close cue last sounded.
    bool bRingSounded=false;
    bool bRingPointsSeeded=false;
    double RingHubConfirmAt=-1.;
    double LastRingHoverCueAt=-1.;
    int32 LastHoveredRingStat=INDEX_NONE;
    bool IsRingAnimating() const;
    int32 ConfirmedStatPoints(int32 Stat) const;
    // The stat's confirmed milestone tier (its points plus its installed cards').
    int32 ConfirmedTier(int32 Stat) const;
    // 将失去: the tiers a change of the own milestone points would lose; a second click within ConfirmWindow commits it.
    FString LostMilestones(const LDMilestones::FStatPoints& After) const;
    // Every path that can lose a tier asks here: Change judged by growth's own rule (LDWorkshop::*Change, the cards it returns
    // counted); the first try names the tiers and the cards going back, the same action again within the window commits.
    bool ConfirmLoss(FName Action,const FString& Lost,const FString& Again);
    bool ConfirmChange(FName Action,const LDWorkshop::FBuildChange& Change,const TCHAR* Again);
    // The context growth judges a change in (the build stage, the own life phase).
    LDProgression::FBuildContext ChangeContext() const;
    // The change a card put on Host (replacing Replacing, a card key or none) makes, as the card storage would send it.
    LDWorkshop::FBuildChange CardOnRowChange(FName Key,int32 Host,FName Replacing) const;
    FString ArmedLoss;
    double ArmedLossAt=-1.;
    int32 RingAllocateStep(int32 Stat) const;
    struct FRingGainRow
    {
        FString Amount;
        FString Label;
    };
    struct FRingCallout
    {
        FString StatName;
        FString FromPoints;
        FString ToPoints;
        TArray<FRingGainRow> Gains;
        // Each attribute a step changes, before → after with a cap reason (LDHUD::FStatHoverPreview::AttributeLines).
        TArray<FString> Lines;
        FString MilestoneHead;
        FString MilestoneRule;
        int32 Tier=0;
    };
    FRingCallout BuildRingCallout(int32 Stat) const;
    // The batches in the order shown: the queue's order, the stashed ones after it in the order they were stashed.
    TArray<int32> Shown;
    TArray<FGuid> Stashed;
    // A batch the player folded open or shut (the first shown is open by default).
    TMap<FGuid,bool> Folded;
    bool IsExpanded(int32 ShownIndex) const;
    // The selected library card (its first copy's key).
    FName Selected;
    // The library copies marked for the outlet (copy keys; a row of copies marks one more per click).
    TArray<FName> Marked;
    // Points that arrived on the field, flying to the chip: the gain, when it left and from where (viewport pixels).
    struct FFly
    {
        int64 Gain=0;
        double At=0.;
        FVector2D From=FVector2D(-1.,-1.);
        // It reached the chip and knocked it.
        bool bLanded=false;
    };
    TArray<FFly> Flies;
    uint32 FlyMatch=0;
    int64 LastEarned=-1;
    // The stat wedge under a local point (INDEX_NONE: off the ring).
    int32 RingStatAt(FVector2D Local) const;
    // A left press on a card or an option: a click when released in place, a drag once the pointer moves 8 px; while
    // dragging the held thing is Selected (or the dragged option), so the rows that take it light up.
    FHit PressHit;
    FVector2D PressAt=FVector2D::ZeroVector;
    bool bPressing=false;
    bool bDragging=false;
    bool bDragFromRow=false;
    FHit DraggedOption;
    int32 PinnedOver=INDEX_NONE;
    // The row under the held card (a probe's pin first), INDEX_NONE over none.
    int32 HeldOver() const;
    // The recipes the held card (dragged or picked up), else the hovered offered, library or shelf card, would complete.
    const TArray<LDRecipeView::FJoin>* ShownJoins(bool& bOutHeld) const;
    // The row the held card completes a recipe on right now, and since when.
    int32 JoinOver=INDEX_NONE;
    double JoinOverAt=-1.;
    void TrackJoin();
    void BeginDrag();
    void DropAt(const FHit& Target);
    // The rows a held card or option can go on (bit per host index), and the one it would go on by a click.
    uint8 HeldTargets(FName& OutDefinition) const;
    mutable FName FitMemoCard;
    mutable uint32 FitMemoModel=0;
    mutable uint8 FitMemoRows=0;
    // The tree under a row: the element of a card going onto it (from a batch's option or a library copy), or its delivery.
    struct FTree
    {
        enum class EKind : uint8 { None, Element, Delivery, Pair };
        EKind Kind=EKind::None;
        int32 HeldElement=INDEX_NONE,IncomingElement=INDEX_NONE;
        int32 Host=INDEX_NONE;
        FName Card;
        FGuid Offer;
        int32 Option=INDEX_NONE;
        FName Key;
        // The installed card a library copy replaces on a full build (put on that card), or none.
        FName Replacing;
        TArray<ELDDemoElement> Elements;
    };
    FTree Tree;
    // Opens the element tree on Host for the card Definition; true when the card offers elements (the tree is then open).
    bool AskElement(int32 Host,FName Definition,const FGuid& Offer,int32 Option,FName Key);
    void Choose(int32 Index);
    void PaintTree(LDRingPaint::FPainter& P) const;
    void PaintElementPair(LDRingPaint::FPainter& P) const;
    // The delivery choice of each Q/W/E skill (LDHUD::DeliveryPicker, memoized on ModelSerial), shown in its tree.
    const LDHUD::FDeliveryPicker* PickerOf(int32 HostIndex) const;
    mutable TArray<LDHUD::FDeliveryPicker> Pickers;
    mutable uint32 PickerMemo=0;
    // The install preview of a card on a Q/W/E row (LDHUD::CraftPreview, memoized on the card and ModelSerial).
    const LDHUD::FCraftSlotPreview* PreviewOn(FName Card,int32 HostIndex) const;
    mutable FName PreviewMemoCard;
    mutable uint32 PreviewMemoModel=0;
    mutable LDHUD::FCraftPreview PreviewMemo;
    bool bPinnedFormula=false;
    // What a card's own +1 stat point does once it is on (LDHUD::StatHoverPreview of one point of its stat over the own build):
    // the before → after values, the tier it unlocks and the stats its skill's numbers scale with. False for a card naming no stat.
    bool CardPointPreview(FName Card,LDHUD::FStatHoverPreview& Out) const;
    float TextScale=1.f;
    double OpenedAt=-1.;
    // The batches as last shown, for the deal.
    uint32 BatchKey=0;
    double BatchAt=-1.;
    bool bWantShown=false;
    bool bTakesPointer=false;
    void ApplyVisibility();
    // What the model was last built from; Rebuild builds again only when one of them differs. ModelSerial counts the builds.
    struct FModelKey
    {
        bool bBuilt=false;
        FLDProgressionView View;
        const FLDDemoContentDefinitions* Content=nullptr;
        TArray<FLDCombatAttributeRowView> Attributes;
        LDHUD::FCardStats Stats;
        LDHUD::FSlotKeys Keys;
        FString DashKey;
        TArray<int32> Points;
        int64 Unspent=0;
        int32 RestIndex=INDEX_NONE;
        bool bOwnStorage=false;
        bool bCanShop=false;
        // P3-F: built for a closed page (the batches' CraftPreview skipped, FInputs::bSkipBatchPreview).
        bool bSkipBatchPreview=false;
        TArray<FName> StoredCards;
        TBitArray<> StoredFresh;
        // P4-C Build Pin C1: the local pin the model was built with (LDBuildRing::FInputs::Pin).
        FLDBuildPin Pin;
    };
    FModelKey ModelKey;
    // P4-C Build Pin C1: the owner's local pin (ULDControlSettings::GetBuildPin), null while none is set.
    const FLDBuildPin* LocalPin() const;
    uint32 ModelSerial=0;
    // What an installed growth or conversion card does right now, from the owner's own combat view: a corner count
    // (INDEX_NONE: none) and a line for the hover card. False for a card whose live numbers the client is not sent.
    bool LiveOf(const LDBuildRing::FCard& Card,int32& Badge,FString& Line) const;
    double UiNow() const;
    float OpenAmount() const;
    // ---- Motion of cards and confirmed changes: painted only. The parts' boxes and the model never wait for it. ----
    // The card under the pointer lifts and the one before it settles; From is where either started.
    struct FLift
    {
        FHit Hit;
        double At=-1.;
        float From=0.f;
    };
    FLift Lifted,Lowered;
    FVector2D PointerLocal=FVector2D::ZeroVector;
    FHit LastCardCue;
    double LastCardCueAt=-1.;
    float LiftOf(const FHit& Hit) const;
    void TrackLift();
    // Where Box is drawn while Hit is lifted by up to Rise design px, leaning toward the pointer.
    FWidgetTransform RaisedBy(const FBox2D& Box,const FHit& Hit,float Rise,bool bFace) const;
    // Body painted lifted; a card face (bFace) also takes the thick white rule and one band of light.
    void PaintRaised(LDRingPaint::FPainter& P,const FBox2D& Box,const FHit& Hit,float Rise,bool bFace,TFunctionRef<void(LDRingPaint::FPainter&)> Body) const;
    // The card last sent from the page, so its picture starts from where the player let go of it: a batch's option or an
    // owned copy, and the drop place (invalid: from the part itself).
    struct FSent
    {
        FName Key;
        FGuid Offer;
        int32 Option=INDEX_NONE;
        FBox2D From=FBox2D(ForceInit);
        double At=-1.;
    };
    FSent Sent;
    void NotePick(const FGuid& Offer,int32 Option,const FBox2D& From);
    // A card's picture flying to the place the new build gives it (Host INDEX_NONE: the library).
    struct FFlight
    {
        FName Key;
        FName Definition;
        FString IconId,Name;
        ELDCardForm Form=ELDCardForm::Body;
        int32 Host=INDEX_NONE;
        FBox2D From=FBox2D(ForceInit);
        double At=0.;
    };
    TArray<FFlight> Flights;
    // The options of a batch that left: the taken one fades where it was (its picture flies), the others drop.
    struct FGhost
    {
        LDBuildRing::FOption Option;
        FBox2D Box=FBox2D(ForceInit);
        bool bOpen=false;
        bool bTaken=false;
        double At=0.;
    };
    TArray<FGhost> Ghosts;
    // A recipe just completed on Host (描金翻面): a gold line draws round its row, the icon turns over to the recipe's, the
    // name changes to gold italics and the link between its cards lights. All of it stays inside the row.
    struct FRecipeRun
    {
        int32 Host=INDEX_NONE;
        double At=0.;
        FString OldIcon,OldName;
        bool bCued=false;
        // Probes: held at this age instead of running (<0: it runs).
        double Held=-1.;
    };
    TArray<FRecipeRun> RecipeRuns;
    const FRecipeRun* RecipeRunOf(int32 Host) const;
    // Seconds into Host's recipe moment; past its end when none runs.
    double RecipeAge(int32 Host) const;
    // The row's gold edge (drawn once round while the recipe is new) and the lightning between each recipe's shown cards.
    void PaintRecipeEdge(LDRingPaint::FPainter& P,int32 Host) const;
    void PaintRecipeLinks(LDRingPaint::FPainter& P) const;
    // A card that completes a recipe with the installed ones: a light runs round its gold edge and the recipe's picture sits on
    // Badge.
    void PaintJoinMark(LDRingPaint::FPainter& P,const FBox2D& Box,const FBox2D& Badge,float Radius,const TArray<LDRecipeView::FJoin>& Joins) const;
    // The installed cards it goes with light up; over the right row, lightning runs to them from the held card at From.
    void PaintJoins(LDRingPaint::FPainter& P,FVector2D From) const;
    void PaintRecipes(LDRingPaint::FPainter& P) const;
    // The recipe picked on the 配方 tab: its cards are marked in the library, the shop, the offers and the rows.
    FName MarkedRecipe;
    bool IsMarked(FName Card) const;
    // Compares the build shown until now with the new one (the layout still describes the old one) and starts the above.
    void TrackMoves(const LDBuildRing::FView& Before);
    // The model the layout was computed for.
    uint32 LayoutModel=0;
    FBox2D PlaceOf(FName Key,int32 Host) const;
    FBox2D HomeOf(int32 Host) const;
    // 0 once a picture landed on one of these copies' place just now, rising to 1 at rest.
    float Landing(const TArray<FName>& Keys) const;
    void PaintMoves(LDRingPaint::FPainter& P) const;
    void TickMoves();
    // The shop: when each slot sold (its stamp), the shelf before the last refresh (it flips item by item) and the price a
    // press could not pay (ShakeRefresh: the refresh button's).
    static constexpr int32 ShakeRefresh=-2;
    TMap<int32,double> SoldAt;
    TArray<LDBuildRing::FShopItem> OldShelf;
    double ShelfAt=-1.;
    // A5: a reroll sent for RerollSent; its redrawn batch (RedrawnOffer) turns its cards over one by one from the old ones
    // (RedrawnOld), and a card that completes a recipe at once gets a gold sweep as it opens.
    FGuid RerollSent;
    FGuid RedrawnOffer;
    TArray<LDBuildRing::FOption> RedrawnOld;
    double RedrawnAt=-1.;
    int32 ShakeSlot=INDEX_NONE;
    double ShakeAt=-1.;
    float PriceShake(int32 ShopSlot) const;
    // The spendable points as drawn on the open page: they roll to the balance.
    mutable LDMotion::FRoll UnspentRoll;
    int64 RolledUnspent() const;
    // The figures of each row's costs and of the 属性 rows, rolling to the value or the preview shown.
    struct FRowRolls{LDWorkshop::FFigureRoll Cost,Cooldown,Windup;};
    mutable TArray<FRowRolls> RowRolls;
    mutable TArray<LDWorkshop::FFigureRoll> SheetRolls;
    // The shape's corners now and with the previewed points, each on its way to its value.
    mutable LDTween::FFollow ShapeNow[5],ShapeNext[5];
    void PaintStatShape(LDRingPaint::FPainter& P,const LDHUD::FStatSheet* Preview) const;
    mutable bool bSheetWaited=false;
    mutable double SheetAt=-1.;
    // The stat (design order) the pointed or held card gives a point of; INDEX_NONE: none.
    int32 CardStatShown() const;
    // The 属性 sheet with the pointed stat's next points (or the held card's point) on: the sheet's own projection of the same
    // preview the hover card states. Null without a preview.
    const LDHUD::FStatSheet* PreviewSheet() const;
    mutable LDHUD::FStatSheet PreviewSheetMemo;
    mutable int32 PreviewSheetStat=INDEX_NONE;
    mutable int32 PreviewSheetStep=0;
    mutable uint32 PreviewSheetModel=0;
    mutable uint64 PreviewSheetRevision=0;
    mutable int64 PreviewSheetSecond=0;
    // The field chip: dimmed in a fight, knocked by an arrival.
    bool bChipQuiet=false;
    LDTween::FTrack ChipDim;
    double ChipKnockAt=-1.;
    float ChipKnockFrom=1.25f;
    int32 LastBatches=0;
    void PaintChip(LDRingPaint::FPainter& P) const;
    void Rebuild();
    void ComputeLayout(const FGeometry& Geometry);
    void LayoutCard();
    FHit HitAt(FVector2D Local) const;
    void Click(const FHit& Hit,bool bRight);
    void Tell(const FString& Text) const;
    // A refusal: its line with the refusal cue.
    void TellRefusal(const FString& Text) const;
    // The chip's page key ("B 构筑") while the page is closed where the build can change; empty otherwise.
    FString BuildKeyChip() const;
    // A part whose click would change the build (refused on the read-only page).
    static bool ChangesBuild(EHit Kind);
    // The hit currently drawn as hovered (the pin, else the pointer, else the 属性 row a click pinned).
    FHit Focus() const
    {
        if(!Pinned.IsNone()){return Pinned;}
        if(!Hovered.IsNone()){return Hovered;}
        return Tab==ETab::Stats&&SheetPinned!=INDEX_NONE?FHit{EHit::Sheet,INDEX_NONE,SheetPinned}:FHit();
    }
    const LDBuildRing::FCard* SelectedCard() const;
    const LDBuildRing::FOption* OptionOf(const FHit& Hit) const;
    const LDBuildRing::FBatch* BatchOf(int32 ShownIndex) const;
    // The hover card for the focused part (empty name: none). A card's, wherever it is hovered: its name and kind, its
    // sentence's parts, the number block (Formula: only what the sentence does not state), the cost line, its recipes.
    struct FInfo
    {
        FString Name,Kind,Body;
        TArray<FString> Gains,Costs;
        // The recipes this row completes, or this installed card is part of: name and sentence, in gold italics under the title.
        TArray<LDRecipeView::FFormed> Recipes;
        // Craft costs a completed recipe frees the card of, struck through before 已免.
        FString Waived;
        // The element help: a line per element instead of prose.
        TArray<LDRecipeView::FElementRow> Elements;
        // A stat hover's before → after values (PV-02); ember.
        TArray<FString> Changes;
        TArray<FString> Formula;
        // Rule A: the parts of the card that do nothing on this skill (LDHUD::FCardFormula::Inert), one dim line.
        FString Inert;
        // P3-D: the card's foot (unless its body note already says it) and its supplementary line (LDHUD::FCardFaceView::Foot,
        // Detail), dim like Inert: the rule facts its short face sentence leaves out.
        TArray<FString> Details;
        // Some of the numbers show only their result (LDHUD::FCardFormula::bFolded): one dim line says Alt spells them out.
        bool bFolded=false;
        // A build card not installed yet: what it changes on each Q/W/E skill, or why it does not go there
        // (LDHUD::FCraftPreview::Lines).
        TArray<FString> Places;
        // The recipes and partners it goes with (LDHUD::CardSynergyLines), at the foot.
        TArray<FString> Synergy;
        // PV-04: the Formula lines that tell the current value under a permanent one (cyan, plain).
        TArray<int32> NowLines;
        // PV-03: a 属性 row's waterfall and its rule (the card then shows these instead of the other parts), in its ink.
        TArray<LDHUD::FStatSheetStep> Steps;
        FString Rule;
        LDHUD::ECardInk Ink=LDHUD::ECardInk::Plain;
        // What the pointer does with this part (click, drag, right click): one dim line at the foot of the hover card.
        FString Hint;
    };
    // An offered card's foot line: the fullest wording of its FRadar that fits Width; the last is ellipsised.
    FString RadarLine(const LDBuildRing::FRadar& Radar,float Width) const;
    // Alt held (or pinned by a probe): the hover card spells its equations out.
    bool ShowsFormula() const;
    FInfo InfoOf(const FHit& Hit) const;
    // The row preview while an option or a library card is hovered, held or dragged: its row and the install preview there.
    struct FRowPreview
    {
        int32 Host=INDEX_NONE;
        FName Card;
        FString IconId,Name;
        ELDCardForm Form=ELDCardForm::Body;
        const LDHUD::FCraftSlotPreview* Slot=nullptr;
    };
    FRowPreview PreviewOf() const;
    // Painting.
    void PaintLeft(LDRingPaint::FPainter& P) const;
    void PaintInstalled(LDRingPaint::FPainter& P) const;
    void PaintTabs(LDRingPaint::FPainter& P) const;
    void PaintBatches(LDRingPaint::FPainter& P) const;
    void PaintOption(LDRingPaint::FPainter& P,const FBox2D& Box,const LDBuildRing::FOption& Option,bool bOpen,bool bHot) const;
    void PaintPageBar(LDRingPaint::FPainter& P) const;
    void PaintLibrary(LDRingPaint::FPainter& P) const;
    void PaintStats(LDRingPaint::FPainter& P) const;
    void PaintShop(LDRingPaint::FPainter& P) const;
    void PaintShopItem(LDRingPaint::FPainter& P,const FBox2D& Box,const LDBuildRing::FShopItem& Item,bool bHot) const;
    void PaintSheet(LDRingPaint::FPainter& P) const;
    // PV-03: the 属性 tab's model (LDHUD::StatSheet, memoized on the model, the owner view's revision and the clock's second),
    // whether it shows the permanent values only, and the row a click pinned open (INDEX_NONE: none).
    const LDHUD::FStatSheet& Sheet() const;
    mutable LDHUD::FStatSheet SheetMemo;
    mutable bool bSheetMemo=false;
    mutable uint32 SheetMemoModel=0;
    mutable uint64 SheetMemoRevision=0;
    mutable int64 SheetMemoSecond=0;
    bool bPermanentOnly=false;
    int32 SheetPinned=INDEX_NONE;
    // PV-04: the card stats on the permanent build (LDHUD::PermanentAttributes; the current stats where it cannot project),
    // memoized on the model; the catalog snapshot the page projects with.
    const LDHUD::FCardStats& LastingStats() const;
    // A click on a skill row opens its damage breakdown under it (LDHUD::SkillDamageBreakdown on the permanent stats), or
    // closes it; memoized on the model and the owner view.
    int32 BreakdownHost=INDEX_NONE;
    const LDHUD::FDamageBreakdown* BreakdownOf(int32 HostIndex) const;
    mutable LDHUD::FDamageBreakdown BreakdownMemo;
    mutable int32 BreakdownMemoHost=INDEX_NONE;
    mutable uint32 BreakdownMemoModel=0;
    mutable uint64 BreakdownMemoRevision=0;
    void PaintBreakdown(LDRingPaint::FPainter& P) const;
    mutable LDHUD::FCardStats LastingMemo;
    mutable bool bLastingMemo=false;
    mutable uint32 LastingMemoModel=0;
    const FLDDemoContentSnapshot* SnapshotOf() const;
    void PaintCard(LDRingPaint::FPainter& P) const;
    void PaintClosed(LDRingPaint::FPainter& P) const;
    void PaintStatCell(LDRingPaint::FPainter& P,const FBox2D& Cell,int32 Stat,int32 CardStat) const;
    void PaintRing(LDRingPaint::FPainter& P) const;
    void PaintFlies(LDRingPaint::FPainter& P) const;
    // A card face: its icon (or the name's first character), the element strip, the 2 px rule (3 px white when held or
    // hovered), the body card's cut corner and the suggested place's tag.
    enum class ETile : uint8 { Plain, Hot, Dim, Ghost };
    void PaintTile(LDRingPaint::FPainter& P,const FBox2D& Box,const FString& IconId,const FString& Name,ELDCardForm Form,
        FName Definition,ETile State,const FString& Tag=FString(),bool bBigTag=false) const;
};

// The ground layer of the open page: the HUD places it under its band, minimap and chrome, so the scrims never cover them.
UCLASS()
class LOCKDOWN_API ULDWorkshopGround : public UUserWidget
{
    GENERATED_BODY()
public:
    TWeakObjectPtr<ULDWorkshop> Page;
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
};
