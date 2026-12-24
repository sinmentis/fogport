#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchTimeline.h"
#include "Audio/LDAudioCueTracker.h"
#include "Combat/LDDamageRecap.h"
#include "UI/LDWorldFeedback.h"
#include "UI/LDHUDModel.h"
#include "UI/LDHUDFx.h"
#include "UI/LDHudBeats.h"
#include "UI/LDHUDNext.h"
#include "AI/LDCampThreat.h"
#include "UI/LDTween.h"
#include "UI/LDUIPaint.h"
#include "Framework/LDPacingTypes.h"
#include "World/LDCampDecorMarker.h"
#include "LDHUD.generated.h"
class UBorder;
class UHorizontalBox;
class UCanvasPanelSlot;
class UTextBlock;
class URichTextBlock;
class UDataTable;
class UImage;
class UProgressBar;
class ULDPaintLayer;
class ALDAimDecalsActor;
namespace LDAimDecal { struct FMark; }
class USizeBox;
class UOverlay;
class ULDCommandButton;
class ULDMinimap;
class ULDPanel;

class ULDChoicesPanel;
class ULDComponentStorage;
class ULDStatBar;
class ULDWorkshop;
class ULDBrawlPick;
struct FLDBrawlBoardRow;
class ULDWorkshopGround;
class UVerticalBox;
class ULDDevTestPanel;
struct FLDDevTestResult;
class FLDDemoContentSnapshot;
struct FLDDemoContentDefinitions;
struct FLDCombatOwnerView;
class UTexture2D;

// One own status as painted over the own overhead bars (ULDWorldLabels): its tone rim, glyph (shown without an imported
// picture), stacks over 1, and the remaining fraction of a timed status (-1 for none). ViewIndex is its LDHUD::SelfIcons entry;
// StatusId its status (0 for a recovery), which gives its tone and its element disc (LDWorldLabels::StatusTone).
struct FLDOwnStatusMark
{
    FString Glyph;
    bool bPositive=true;
    uint8 StatusId=0;
    uint8 Stacks=1;
    float Remaining=-1.f;
    int32 ViewIndex=INDEX_NONE;
};

// The white damage trail behind a falling bar (local real time): it holds a moment, then falls to the bar; a rise snaps.
struct FLDHudTrail
{
    float Trail=-1.f;
    float Shown=-1.f;
    double HoldUntil=0.;
    double LastAt=0.;
    float Advance(float Fraction,double Now)
    {
        constexpr double Hold=.35,FallPerSecond=1.2;
        if(Trail<0.f||Fraction>=Trail){Trail=Fraction;Shown=Fraction;LastAt=Now;return Trail;}
        // A new loss restarts the hold, so a combo reads as one growing white run.
        if(Fraction<Shown-.0005f){HoldUntil=Now+Hold;}
        Shown=Fraction;
        if(Now>HoldUntil){Trail=FMath::Max(Fraction,Trail-float((Now-FMath::Max(LastAt,HoldUntil))*FallPerSecond));}
        LastAt=Now;
        return Trail;
    }
    void Reset(){*this=FLDHudTrail();}
};

// One Q/W/E/D entry: a world button that sends the same activation as its hotkey. It is enabled only while an intent can
// be submitted; execution limits colour it but never replace the server's decision. The face shows only the key,
// the icon and the momentum cost; the state is the frame and icon colour, and the tooltip keeps the words.
USTRUCT()
struct FLDHUDActionSlot
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<USizeBox> Box;
    UPROPERTY() TObjectPtr<ULDCommandButton> Button;
    UPROPERTY() TObjectPtr<UBorder> Frame;
    // The bound entry's icon (LDUIIcons) filling the square face (no rounding) on one constant ink backing in every state;
    // without the texture the square shows the name's first character instead.
    UPROPERTY() TObjectPtr<UBorder> Icon;
    UPROPERTY() TObjectPtr<UImage> Picture;
    UPROPERTY() TObjectPtr<UTextBlock> Glyph;
    // The key band under the face: orange while the entry can act, ink otherwise, live red on a refused press.
    UPROPERTY() TObjectPtr<UBorder> KeyBand;
    UPROPERTY() TObjectPtr<UTextBlock> Key;
    // The element the bound active applies (LDHUD::SkillElement) as a corner badge (T_icon_element_*, glyph fallback).
    UPROPERTY() TObjectPtr<UBorder> ElementChip;
    UPROPERTY() TObjectPtr<UImage> ElementPicture;
    UPROPERTY() TObjectPtr<UTextBlock> ElementGlyph;
    uint8 AppliedElement=255;
    // A crafted skill's main build card as an emblem on the face's lower left corner (LDHUD::ComposedIcon): its picture only;
    // while the picture is not imported the corner stays empty (no bare character over the icon).
    UPROPERTY() TObjectPtr<UBorder> EmblemChip;
    UPROPERTY() TObjectPtr<UImage> EmblemPicture;
    UPROPERTY() TObjectPtr<UTextBlock> EmblemGlyph;
    FString AppliedEmblem;
    // The face's colour (ULDHUD::PaintSlotFace): the main element (0: the neutral ink), and a completed recipe's gold rim.
    uint8 FaceElement=0;
    bool bFaceRecipe=false;
    // A charged skill's ready charges: the figure chip is no longer shown; the segmented lip over the face says them
    // (ULDHUD::PaintChargeLip, HUD motion 11): the charges and the track as last sent and the ready count's confirmed changes.
    UPROPERTY() TObjectPtr<UBorder> ChargeChip;
    UPROPERTY() TObjectPtr<UTextBlock> ChargeCount;
    int32 LipCharges=0;
    int64 LipReadyAtMs=0;
    int64 LipChargeMs=0;
    LDHudBeats::FChargeWatch ChargeWatch;
    UPROPERTY() TObjectPtr<UBorder> CostChip;
    UPROPERTY() TObjectPtr<UTextBlock> Cost;
    UPROPERTY() TObjectPtr<UBorder> ControlChip;
    UPROPERTY() TObjectPtr<UTextBlock> ControlBadge;
    // A skill is bound: only such a slot can be dragged onto another (#97).
    bool bHasSource=false;
    // Over the icon: the cooldown mask (a clock sweep shrinking with the remainder, its leading edge lit; a light sheen crossing
    // the face when it comes back), its remaining time and the ready flash.
    UPROPERTY() TObjectPtr<ULDPaintLayer> Cooldown;
    float CooldownFraction=0.f;
    // The cooldown left as last shown, for a refusal's figure beside the pointer.
    int64 CooldownLeftMs=0;
    // 分期: the extra cooldown's share still to run, painted momentum orange at the head of the sweep.
    float InstallmentFraction=0.f;
    // 脑子转得快 (LDHUD::FActionView::bQuickWitArc): cyan arcs crawl round the face while the cut waits for this slot.
    bool bQuickWitArc=false;
    // P3-A 一区一职 (LDHUD::SlotFace, LDHUD::SlotFaceLayout): the centre's one figure (cooldown seconds), the seconds beside a
    // control tag on the centre's compact row, and the bottom-right corner's state as last applied (LDHUD::ESlotCorner) and the badges' dim.
    UPROPERTY() TObjectPtr<UTextBlock> Countdown;
    UPROPERTY() TObjectPtr<UTextBlock> EdgeCountdown;
    UPROPERTY() TObjectPtr<UBorder> Flash;
    uint8 AppliedCorner=255;
    float AppliedDim=1.f;
    // A Q/W/E slot not open yet: the rest that opens it (R1, R2) in small grey.
    UPROPERTY() TObjectPtr<UTextBlock> LockLabel;
    // Local presentation only (real time): the applied look, the ready flash and the last rejected press of this slot.
    int32 AppliedLook=-1;
    FString AppliedIcon;
    int32 AppliedTint=-1;
    float AppliedOpacity=1.f;
    bool bCooling=false;
    uint32 CoolingMatch=0;
    uint32 CoolingLife=0;
    double FlashAt=-1;
    // A punch's free cast of this slot's skill (LDHUD::CardTriggerFlashesSlot): the next flash is gold instead of the ready
    // flash's ink. An encore's repeat flashes nothing (Phase 2E).
    bool bFlashGold=false;
    double RejectedAt=-1;
    // The control gates this slot answers to (ELDCombatControlBlock bits), as last presented.
    uint8 ControlMask=0;
    // The armed aim of this slot was cancelled without a cast: one short red flash.
    double CancelledAt=-1;
    // A quick cast with no target near the pointer: the slot shakes for ShakeSeconds; a momentum refusal shakes it for
    // LDHUD::SlotRefusalShakeSeconds and flashes the missing momentum in its cost corner meanwhile (GapShakeAt, P3-A).
    double ShakeAt=-1;
    double ShakeSeconds=.35;
    double GapShakeAt=-1;
    // P1-B 预输入上膛: the press of this slot the server holds in its pre-input queue (a gold run turning round the face).
    LDHUD::FSlotPrime Prime;
    // The slot's light (LDHUD.cpp HudPaintSlotLight): when its cooldown began (a cast), when it came back and when the
    // momentum bar last reached its cost again, in the bound skill's element ink (white without one).
    double CastAt=-1;
    double ReadyAt=-1;
    double AffordAt=-1;
    bool bShort=false;
    FLinearColor FxInk=FLinearColor::White;
};

// P3-F 工坊动静缓存拆离: the card stats the build page (ULDWorkshop) is presented with. Everything static (level, attributes,
// points, the scaling formula) passes through at once; the live current shield, which moves with every hit and decay, reaches
// the page only while it is visible. While the pick page is closed (or veiled) the shield of its last refresh stays, so a
// shield tick alone never changes the page's model key and never rebuilds the hidden batches' CraftPreview; on opening, the
// page sees the live shield again whenever the shield moved since (ShownRevision behind LiveRevision) and refreshes once.
struct FLDWorkshopStatsGate
{
    LDHUD::FCardStats Gate(const LDHUD::FCardStats& Live,bool bVisible)
    {
        if(!bSeen||Live.CurrentShieldP2!=LiveShield){LiveShield=Live.CurrentShieldP2;++LiveRevision;bSeen=true;}
        if(bVisible||ShownRevision==0){ShownShield=LiveShield;ShownRevision=LiveRevision;}
        LDHUD::FCardStats Out=Live;
        Out.CurrentShieldP2=ShownShield;
        return Out;
    }
    // Whether the shown shield lags the live one (a closed page that will refresh on opening).
    bool IsStale() const { return ShownRevision!=LiveRevision; }
    uint64 GetLiveRevision() const { return LiveRevision; }
    uint64 GetShownRevision() const { return ShownRevision; }
private:
    TOptional<int64> LiveShield;
    TOptional<int64> ShownShield;
    uint64 LiveRevision=0;
    uint64 ShownRevision=0;
    bool bSeen=false;
};

UCLASS()
class LOCKDOWN_API ULDHUD : public UUserWidget
{
    GENERATED_BODY()
public:
    // The owning controller's sample: audio cues always, the read model only when LDHUD::FReadModelGate asks for it.
    void SampleReadModel();
    // Always rebuilds (probes that change what the HUD shows and read it back at once).
    void RefreshReadModel();
#if WITH_DEV_AUTOMATION_TESTS
    // DEV captures: pins the scoreboard open as its button does, and reads back whether the combat presentation left the
    // screen (no scoreboard or blur shade, no status row or status mark); Why names what stayed.
    void DevPinScoreboard(bool bPinned);
    // The rightmost shown action slot's box in this full-screen widget's own space (invalid before layout). 淫人王 seats its F
    // slot above it.
    FBox2D RightmostActionSlotBox() const;
    // The scoreboard key is held (or pinned) and the board would show now.
    bool IsScoreboardHeld() const {return ScoreHold==LDHUD::EScoreboardHold::Board;}
    bool DevCombatPresentationClear(FString& Why) const;
#endif
    bool ToggleArtPerformance();
#if WITH_DEV_AUTOMATION_TESTS
    TConstArrayView<LDHUD::FEventLine> VisibleEventFeed() const;
#endif
    // #337 §1.2: immediately suspends HUD, Minimap and world-preview sampling/painting when the world begins leaving/teardown.
    void FreezeForWorldTeardown();
    bool IsFrozenForTeardown() const { return bFrozenForTeardown; }
    bool PointerOverUI(bool bAllowMinimapHover=false) const;
    // Called by the hit-test-invisible world layer, below the HUD's panels.
    void PaintWorldPreviews(const FGeometry& Geometry,FSlateWindowElementList& Elements,int32 Layer) const;
    // This frame's aim decals (the same preview geometry the screen lines take), for ALDAimDecalsActor's tick before the scene draws.
    void CollectAimMarks(TArray<LDAimDecal::FMark>& Out) const;
    // The aim decals are laid and render: the ground passes leave their marks to them.
    bool AimDecalsLive() const;
    // The element (0..5) an own Q/W/E casts with (LDHUD::OwnSkillElement): its one colour everywhere (LDHudNext::OwnSkillInk).
    uint8 OwnEntryElement(ELDCombatEntry Entry) const;
    // The element of the own skill cast last (its ActionEntry while it ran): an own landing or flight whose public view carries
    // no elements takes it, so a skill keeps its colour from its aim to its landing.
    uint8 RecentOwnCastElement() const;
    mutable uint8 LastOwnCastElement=0;
    // The unit the own targeted skill's reticle stands on this frame (the aim decals live): the ground ink's older red hover
    // and attack clasps and the corner brackets round its body give way to the reticle (one lock language); its body outline stays.
    bool ShowsOwnLockOn(const FGuid& Handle) const;
    mutable FGuid OwnLockHandle;
    mutable uint64 OwnLockFrame=0;
    // A self skill fired on its press keeps its area up through its own windup and SelfAreaFadeSeconds after (the local
    // seconds of the press it belongs to, and when its windup was last seen running).
    static constexpr double SelfAreaFadeSeconds=.3;
    mutable double SelfAreaPressAt=-1.;
    mutable double SelfAreaWindupAt=-1.;
#if WITH_DEV_AUTOMATION_TESTS
    // Review captures: marks laid with this frame's (a monster's cone warning shown on demand).
    TArray<LDAimDecal::FMark> DevAimMarks;
    // Review captures: only DevAimMarks are laid (the enemy-view sequences replay the real marks on the prototype's timeline).
    bool bDevAimMarksOnly=false;
    // Review captures: no personal-lane notice is shown (a DEV request's "测试模式" line would land in some stills only).
    bool bDevQuietLane=false;
#endif
    TArray<FSlateRect> WorldLabelReservedAreas(const FGeometry& PaintGeometry) const;
    // The own status marks over the own overhead bars, empty while the band is hidden. Brush(Index) is the mark's picture,
    // null without an imported icon (the glyph stands in). The world layer reports the absolute rects it painted them at.
    const TArray<FLDOwnStatusMark>& GetOwnStatusMarks() const {return OwnStatusMarks;}
    const FSlateBrush* OwnStatusBrush(int32 Index) const
    {return OwnStatusTextures.IsValidIndex(Index)&&OwnStatusTextures[Index]&&OwnStatusBrushes.IsValidIndex(Index)?&OwnStatusBrushes[Index]:nullptr;}
    void ReportOwnStatusRects(TArray<FSlateRect> AbsoluteRects) const {OwnStatusHitRects=MoveTemp(AbsoluteRects);}
    // LDHUD::SelfIconsNotice: "状态同步中" in place of the marks while the own projection is missing; painted, never hit-tested.
    const FString& GetOwnStatusNotice() const {return OwnStatusNotice;}
    const LDHUD::FTurfDefense& GetTurfDefense() const {return TurfDefense;}
    // Phase 2F: the sonar's fading footprints, shared by the world labels and the minimap.
    const LDHUD::FSonarEchoes& GetSonarEchoes() const {return SonarEchoes;}
    UPROPERTY() TObjectPtr<ULDMinimap> Minimap;
    // The normal main panels (VISION_AND_UI navigation) with DevTestPanel below. The HUD owns them; ULDUIRoot opens one at a
    // time. ChoicesPanel is the 构筑 panel: open, the build ring is open; it holds the offer, rest service and shop commands.
    UPROPERTY() TObjectPtr<ULDChoicesPanel> ChoicesPanel;
    // #227: the card storage's install commands the build ring sends (ULDComponentStorage); not a main panel.
    UPROPERTY() TObjectPtr<ULDComponentStorage> Storage;
    // The build workshop (APP_SPEC §7 构筑): the full view of the 构筑 tray, open while the tray is open (ULDWorkshop).
    UPROPERTY() TObjectPtr<ULDWorkshop> Workshop;
    // 淫人王: the big-card pick page that stands in for the workshop while a batch waits in the pick window (ULDBrawlPick).
    UPROPERTY() TObjectPtr<ULDBrawlPick> BrawlPick;
    // The brawl board's word for it each frame (ULDUIRoot): bWanted while the build page is open in the pick window.
    void PresentBrawlPick(bool bWanted,bool bCovered,const FLDDemoContentDefinitions* Content,const FLDBrawlBoardRow* Me,int32 MySeat,const FLDBrawlBoardRow* Foe,int32 FoeSeat);
    bool IsBrawlPickShown() const;
    // The open build page's side scrims, under every HUD surface (ULDWorkshopGround).
    UPROPERTY() TObjectPtr<ULDWorkshopGround> WorkshopGround;
    // The own point-bought stats under the name in the band's identity block: hover a stat for its "+", one click commits
    // one point (ULDStatBar).
    UPROPERTY() TObjectPtr<ULDStatBar> StatBar;
    // The Workshop key: the same toggle as the 构筑 button, only while that button would accept a click or the workshop is open.
    void ToggleWorkshop();
    // Back: closes the build page's open tree (V05Back, after an armed preview).
    bool CancelStorage();
    // Selects spawn candidate Index (0-based) and pans the death camera there (#331).
    bool SelectSpawnCandidate(int32 Index);
    // The spawn button under the pointer (its candidate pulses on the minimap); INDEX_NONE when none.
    int32 HoveredSpawnCandidate() const {return HoveredSpawn;}
    // Contextual shortcuts routed from ALDPlayerController / ULDUIRoot (#331).
    bool HandleContextualKeyPress(const FKey& Key, bool bAlt, bool bCtrl, bool bShift);
    void SelectResultContender(const FGuid& ContenderId);
    FGuid GetInspectedResultContender() const;
    // DEV test session only (#78): the 测试 panel; its entry button and the 测试模式 marker show only in such a room.
    UPROPERTY() TObjectPtr<ULDDevTestPanel> DevTestPanel;
protected:
    virtual void NativeTick(const FGeometry& Geometry,float DeltaSeconds) override;
    virtual void NativeDestruct() override;
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    // Sees a left press on a filled Q/W/E slot before its button, so the press may become a drag (UpdateDrag).
    virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseWheel(const FGeometry& Geometry,const FPointerEvent& Event) override;
    // #97 drag to swap: a left press on a filled Q/W/E slot that moves a few units drags a ghost of it; letting go over
    // another Q/W/E slot swaps the two in the controller's local slot order.
    int32 DragFrom=INDEX_NONE;
    FVector2D DragStart=FVector2D::ZeroVector;
    bool bDragging=false;
    UPROPERTY() TObjectPtr<UBorder> DragGhost;
    UPROPERTY() TObjectPtr<UTextBlock> DragGhostGlyph;
    UPROPERTY() TObjectPtr<UImage> DragGhostPicture;
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> DragGhostSlot;
    void UpdateDrag();
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool Enabled) const override;
private:
    // #225 DEV probe reads the rendered HUD rows.
    friend class FLDDemoOpponentProbe;
    bool bFrozenForTeardown=false;
    // The aim preview's ground decals: a local carrier actor of their own (a controller is hidden, so its decals never render),
    // spawned by NativeTick and stamped in its own tick from CollectAimMarks.
    TWeakObjectPtr<ALDAimDecalsActor> AimDecals;
    void ReleaseAimDecals();
    // The world preview pass: with Elements it paints the screen lines (and, while the decals do not render, their marks as
    // lines); with Marks it only collects the decal marks. Both take the same geometry from the same state.
    void WorldPreviews(const FGeometry* Geometry,FSlateWindowElementList* Elements,int32 Layer,TArray<LDAimDecal::FMark>* Marks) const;
    // The combat presentation leaves the screen with play (Results, Lobby, a closed band): the scoreboard and its blur shade, the
    // status row over the band and its siblings, and every list they paint from.
    void LeaveCombatPresentation();
    friend class FLDHUDLeaveCombatPresentationTest;
    UPROPERTY() TObjectPtr<UBorder> NetSpikePanel;
    UPROPERTY() TObjectPtr<UTextBlock> NetSpikeText;
    double NetSpikeTickAt=-1., NetSpikeBadSince=-1., NetSpikeGoodSince=-1.;
    uint32 NetSpikeCorrections=0;
    TWeakObjectPtr<class ALDCharacter> NetSpikeBody;
    bool bNetSpikeShown=false, bNetSpikeLogged=false;
    UPROPERTY() TObjectPtr<UBorder> DiagnosticsPanel;
    UPROPERTY() TObjectPtr<UTextBlock> DiagnosticsText;
    UPROPERTY() TObjectPtr<UBorder> ArtPerformancePanel;
    UPROPERTY() TObjectPtr<UTextBlock> ArtPerformanceText;
    double NextArtSampleAt=0.;
    LDHUD::FFrameDiagnostics FrameDiagnostics;
    double DiagnosticsTickAt=-1, DiagnosticsSampleAt=0;
    uint32 DiagnosticsCorrections=0;
    TWeakObjectPtr<class ALDCharacter> DiagnosticsBody;
    // Top centre (on-air target card): the seat plate (a creature's tint block and first character for a camp), the name, the
    // public level and the health figure on one slab, the painted health bar with the public momentum under it.
    UPROPERTY() TObjectPtr<UBorder> TargetCard;
    // Its slot: the card takes the second top-centre row while the final's guidance strip holds the first.
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> TargetCardSlot;
    UPROPERTY() TObjectPtr<UWidget> TargetPortrait;
    UPROPERTY() TObjectPtr<UTextBlock> TargetGlyph;
    UPROPERTY() TObjectPtr<UTextBlock> TargetTitle;
    UPROPERTY() TObjectPtr<UTextBlock> TargetLevelText;
    UPROPERTY() TObjectPtr<UTextBlock> TargetHealth;
    UPROPERTY() TObjectPtr<UWidget> TargetBarSpot;
    struct FTargetPaint
    {
        bool bContender=false;
        int32 Seat=INDEX_NONE;
        FLinearColor CreatureInk=FLinearColor::Gray;
        bool bHealth=false;
        float Health=0.f;
        float Shield=0.f;
        FLinearColor HealthInk=FLinearColor::White;
        bool bMomentum=false;
        float Momentum=0.f;
    } TargetPaint;
    // The white damage trail behind the target's bar, kept for one target.
    mutable FLDHudTrail TargetTrail;
    // When this target took the card, when its health last fell, and the health that was seen then.
    double TargetAt=-1.,TargetHitAt=-1.;
    float TargetSeenHealth=-1.f;
    FGuid TargetTrailHandle;
    // P3-A compact card: only the target's key public states (LDHUD::KeyStatusChips: hard controls, 架招, 免控 / 站稳) as icon
    // squares, the rest in one "+N" square (no status wall): each tile, its picture, its fallback glyph and its stack count,
    // grown on demand and collapsed when unused.
    UPROPERTY() TObjectPtr<class UWrapBox> TargetStatusRow;
    UPROPERTY() TArray<TObjectPtr<UWidget>> TargetStatusTiles;
    UPROPERTY() TArray<TObjectPtr<UBorder>> TargetStatusRims;
    UPROPERTY() TArray<TObjectPtr<UImage>> TargetStatusIcons;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> TargetStatusGlyphs;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> TargetStatusStacks;
    // Each square's remaining share (-1 untimed) and whole seconds, painted as the status row's sweep and figure.
    TArray<float> TargetStatusLeft;
    TArray<FString> TargetStatusSecs;
    LDHUD::FStatusRings TargetStatusRings;
    // #328 §4.3: 2.5s 55%-alpha lost-vision snapshot on TargetCard, seamlessly resuming if the contender re-enters sight.
    LDHUD::FObservedCard LastTargetCard;
    FGuid LastTargetHandle,LastTargetContenderId;
    uint8 LastTargetCreatureId=0,LastTargetPresentation=0;
    bool bLastTargetContender=false,bHasTargetSnapshot=false;
    uint32 LastTargetMatch=0;
    double LastTargetSeenAtSec=-10.;
    // The visible contender's Q/W/E icon tiles (#198: an active has one level); the name's first character shows when the
    // icon is missing, and the key and name are the tile's tooltip.
    UPROPERTY() TObjectPtr<UWidget> TargetActivesRow;
    UPROPERTY() TArray<TObjectPtr<UBorder>> TargetActiveTiles;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> TargetActiveNames;
    UPROPERTY() TArray<TObjectPtr<UImage>> TargetActiveIcons;
    // Each tile's main element badge (FActiveChip::Element) on its upper left corner.
    UPROPERTY() TArray<TObjectPtr<UBorder>> TargetActiveElements;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> TargetActiveElementGlyphs;
    // P3-A (SC-06 public only): the contender's held milestone top tiers as gold pills ("★盾在人在"), at most a couple and a
    // "+N" pill whose tooltip names the rest.
    UPROPERTY() TObjectPtr<UHorizontalBox> TargetMilestoneRow;
    UPROPERTY() TArray<TObjectPtr<UBorder>> TargetMilestonePills;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> TargetMilestoneNames;
    UPROPERTY() TObjectPtr<UBorder> PhaseBanner;
    // The top-centre stack (the banner and the rest actions); the full workshop moves it to the top-right corner.
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> TopCentreSlot;
    // #331: the workshop auto-opens on entering R1-R3 Build (never on field death), and closes on respawn if manually
    // opened while dead, or when leaving an auto-opened full-screen Rest step.
    bool bWorkshopSeenDead=false;
    bool bWorkshopSeenRestBuild=false;
    bool bWorkshopOpenedDuringDeath=false;
    bool bWasAutoWorkshopPhase=false;
    // The open workshop was opened by its moment, not by the player: it closes again when the moment ends.
    bool bWorkshopAutoOpened=false;
    // The build page may open now: anywhere in play (the field opens it read-only).
    bool bBuildPageOpenable=false;
    // #198: the outer timeline over the capture line (LDHUD::TimelineBanner): the rest and its step, or the field segment.
    UPROPERTY() TObjectPtr<UTextBlock> TimelineText;
    UPROPERTY() TObjectPtr<UTextBlock> TimelineDetailText;
    // Under the banner during a rest's build step: the ready button; the last answer in this rest shows beside it.
    UPROPERTY() TObjectPtr<UBorder> RestActionsPanel;
    // The open arena's own line under the top centre (LDHUD::ArenaLine).
    UPROPERTY() TObjectPtr<UBorder> ArenaLinePanel;
    UPROPERTY() TObjectPtr<UTextBlock> ArenaLineText;
    UPROPERTY() TObjectPtr<ULDCommandButton> RestReadyButton;
    // Spec §3.13 undo: one button under the rest actions while the build page is open and a purchase or sale can be reverted.
    UPROPERTY() TObjectPtr<UBorder> UndoPanel;
    UPROPERTY() TObjectPtr<ULDCommandButton> UndoButton;
    // The ready button's caption (inside its painted block) and whether the own contender is ready (its block turns from
    // orange to a white-ruled panel).
    UPROPERTY() TObjectPtr<UTextBlock> RestReadyCaption;
    bool bRestReadyPrimary=false;
    UPROPERTY() TObjectPtr<UTextBlock> RestAnswerText;
    // A ready answer is pending (a Listen Host answers inside the call); its button stays disabled meanwhile.
    bool bRestReadyInFlight=false;
    // The last answer to a rest action and the rest it belongs to; another rest or match never shows it.
    FString RestAnswer;
    uint32 RestAnswerMatch=0;
    uint8 RestAnswerRest=0;
    void HandleRestReady(ELDRestReadyResult Result);
    void SubmitRestReady();
    void ShowRestAnswer(const FString& Text);
    // APP_SPEC §6: the field death's spawn choice, an owner intent the server decides (ALDPlayerController::SubmitSpawnChoice).
    UPROPERTY() TObjectPtr<UWidget> SpawnChoicePanel;
    UPROPERTY() TObjectPtr<UTextBlock> SpawnChoiceTitle;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> SpawnChoiceButtons;
    bool bSpawnChoiceInFlight=false;
    int32 HoveredSpawn=INDEX_NONE;
    void SubmitSpawnChoice(int32 Index);
    void HandleSpawnChoice(ELDSpawnChoiceResult Result);
    // APP_SPEC §2.1 hotspots. In the field: one gold badge beside the score clock while a hotspot rules the segment, its
    // full name (combat HUD review §5) and, for a hotspot that fires on a period (typhoon, swap), the countdown to the next
    // trigger; the rule is its tooltip.
    UPROPERTY() TObjectPtr<UWidget> DailyBadge;
    UPROPERTY() TObjectPtr<UTextBlock> DailyBadgeGlyph;
    // The hotspot's imported icon (T_icon_dm_*, LDUIIcons::DailyIcon) before its name; collapsed while the texture is missing.
    UPROPERTY() TObjectPtr<UImage> DailyBadgeIcon;
    UPROPERTY() TObjectPtr<UTextBlock> DailyBadgeClock;
    ELDDailyModifier ShownDailyBadge=ELDDailyModifier::None;
    FString ShownDailyBadgeTip;
    // 终局狂潮 (SHOWDOWN.OvertimeDailyRemainingSec): the final's second hotspot as a second slab of the same make beside the
    // first (icon, full name; the rule is its tooltip), shown while FLDDailyView::SecondaryActive rules.
    UPROPERTY() TObjectPtr<UWidget> SecondaryDailyBadge;
    UPROPERTY() TObjectPtr<UTextBlock> SecondaryDailyBadgeGlyph;
    UPROPERTY() TObjectPtr<UImage> SecondaryDailyBadgeIcon;
    ELDDailyModifier ShownSecondaryDailyBadge=ELDDailyModifier::None;
    // When the current closed vote's result (segment, modifier) was first shown centred, in real seconds (-1: not yet);
    // LDHUD::DailyResultPlace folds it into the badge after DailyResultCentreSec.
    double DailyResultSeenAtS=-1.;
    int32 DailyResultSeenSegment=INDEX_NONE;
    ELDDailyModifier DailyResultSeenModifier=ELDDailyModifier::None;
    // The vote band (menus redesign 2026-12-12, after/Vote): a band at the top centre while the vote of a rest's planning
    // window is open: the head (title, the segment it decides, the countdown), the time bar and the candidate cards (each
    // the ballot's button: glyph, name, key, rule with its numbers lit, voters and count). No shade: only the cards take the
    // pointer. The rest opens on the band alone; the build page comes once the own ballot is in or the vote ends, and the
    // Workshop key swaps between the two while the vote is open. Over the page only DailyVoteChip stays.
    UPROPERTY() TObjectPtr<UWidget> DailyVoteStage;
    UPROPERTY() TObjectPtr<USizeBox> DailyVoteWidth;
    UPROPERTY() TObjectPtr<UTextBlock> DailyVoteSegment;
    UPROPERTY() TObjectPtr<UTextBlock> DailyVoteClock;
    UPROPERTY() TArray<TObjectPtr<ULDCommandButton>> DailyVoteCards;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> DailyVoteGlyphs;
    // Each card's hotspot icon (LDUIIcons::DailyIcon); its one-character glyph chip shows only while the texture is missing.
    UPROPERTY() TArray<TObjectPtr<UImage>> DailyVoteIcons;
    UPROPERTY() TArray<TObjectPtr<UWidget>> DailyVoteGlyphChips;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> DailyVoteNames;
    UPROPERTY() TArray<TObjectPtr<UWidget>> DailyVoteKeys;
    UPROPERTY() TArray<TObjectPtr<URichTextBlock>> DailyVoteRules;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> DailyVoteCounts;
    // The rule lines' style set (LDPopup::NumberStyles), rebuilt with the text scale (ApplyRichScale).
    UPROPERTY() TObjectPtr<UDataTable> DailyVoteStyles;
    LDHUD::FDailyVoteView DailyVoteShown;
    // Each candidate's rule line (LDHUD::DailyDescription), in candidate order.
    TArray<FString> DailyVoteLines;
    // The pick keys cast the ballot now (FDailyVoteView::KeysVote).
    bool bDailyVoteKeys=false;
    // A ballot sent by key and not yet seen in the public vote (cleared by a refusal, the own ballot or the vote's end).
    bool bDailyBallotPending=false;
    int32 PendingBallot=INDEX_NONE;
    // The build page over an open vote: "投票 0:17" beside the score clock.
    UPROPERTY() TObjectPtr<UWidget> DailyVoteChip;
    UPROPERTY() TObjectPtr<ULDCommandButton> VoteBuildButton;
    UPROPERTY() TObjectPtr<UTextBlock> DailyVoteChipText;
    // This frame: the vote is open, it waits for the own ballot (the page does not open by itself), the band shows; and
    // the same of the last frame. The page opens once the ballot lands or the shown vote ends.
    bool bDailyOpenShown=false,bDailyHoldsPage=false,bDailyBandShown=false;
    bool bDailyHeldSeen=false,bDailyBandSeen=false;
    void SubmitDailyVote(int32 Index);
    void HandleDailyVote(ELDDailyVoteResult Result);
    // One hotspot as a strip (the closed vote's result under the rest actions, the field's stage title card): the glyph, the
    // head ("野外 2/3 的热点", empty on the title card), name, rule line, its voters' seats and the vote's tally.
    struct FDailyStrip
    {
        ELDDailyModifier Modifier=ELDDailyModifier::None;
        FString Head,Line,Tally;
        TArray<int32> Seats;
    };
    FDailyStrip DailyResultShown;
    // Absolute bottom of the strip where it was last painted, and that frame; cached geometry outlives a collapsed ancestor.
    FVector2D DailyStripPaintedBottom=FVector2D::ZeroVector;
    uint64 DailyStripPaintedFrame=0;
    // The stage countdown's digit (at its peak) and next-stage slab, absolute, where and when last painted.
    mutable FBox2D StageCountPainted=FBox2D(ForceInit);
    mutable uint64 StageCountPaintedFrame=0;
    UPROPERTY() TObjectPtr<UWidget> DailyResultStrip;
    // The field hotspot's live warnings for the world layer (PaintWorldPreviews) and the minimap: the typhoon's wind while a
    // gust is announced; the own swap partner, his seat, name, last known position and the warning's share still to run.
    struct FDailyWarning
    {
        bool bTyphoon=false;
        FVector2D Wind=FVector2D::ZeroVector;
        bool bSwap=false;
        int32 PartnerSeat=INDEX_NONE;
        FString PartnerName;
        bool bPartnerAt=false;
        FVector PartnerAt=FVector::ZeroVector;
        float Left=0.f;
        FString Seconds;
    };
    FDailyWarning DailyWarning;
    // The swap whose own warning line was told (its trigger time).
    int64 SwapToldAtMs=0;
public:
    const FDailyWarning& GetDailyWarning() const {return DailyWarning;}
private:
    // Local world rings, never replicated: the final showdown's street closure and the mid-field objective's circle.
    // Turf Rush: one painted ring per delivery gate.
    TArray<TWeakObjectPtr<class ALDShowdownRingMarker>> GateRings;
    TArray<TWeakObjectPtr<class ALDShowdownRingMarker>> ObjectiveRings;
    // Review1-B 加速带: one green ground ring of the pad radius per final pad (FLDShowdownView::BoostPadsCm).
    TArray<TWeakObjectPtr<class ALDShowdownRingMarker>> BoostRings;
    // Phase 2B 弹簧假人: the own sandbag's ring and the last push already told with its 叮.
    TWeakObjectPtr<class ALDShowdownRingMarker> RestDummyRing;
    uint32 RestDummyToldSerial=0;
    void SyncRestDummyRing(const FLDPublicMatchView& Public,const FLDRestDummyView* Dummy);
    uint32 RingFailedMatch=0;
    uint32 RingFailedKey=0;
    void SyncGateRings(const FLDPublicMatchView& Public,bool bOwnMatch);
    void SyncBoostRings(const FLDPublicMatchView& Public,bool bOwnMatch);
    void SyncObjectiveRing(const FLDPublicMatchView& Public,bool bOwnMatch);
    // 3C camp props: the affixed, bounty and commission camps' street props, on this machine only.
    TWeakObjectPtr<class ALDCampDecorMarker> CampDecor;
    LDCampDecor::FAffixMemory CampAffixSeen;
    void SyncCampDecor(class ALDPlayerController& PC,const FLDPublicMatchView& Public,bool bOwnMatch);
    // Keeps Ring built for (generation, key, centre) or destroys it; false when no ring can be shown.
    bool KeepRing(TWeakObjectPtr<class ALDShowdownRingMarker>& Ring,bool bShow,const FLDPublicMatchView& Public,uint32 Key,const FVector& Centre,const FLinearColor& Tint);
private:
    // Top-left score bug (PhaseBanner): the LIVE tag, the beat's label and clock, the day's modifiers, the eight-beat match
    // bar and the eight seat plates (LDHUD::ScoreBug / SeatPlates), then the flagpole line under it.
    UPROPERTY() TObjectPtr<UTextBlock> ScoreLabelText;
    UPROPERTY() TObjectPtr<UTextBlock> ScoreClockText;
    UPROPERTY() TObjectPtr<UWidget> ScoreBeatSpot;
    UPROPERTY() TObjectPtr<UWidget> ScorePlateSpot;
    LDHUD::FScoreBugView ShownBug;
    TArray<LDHUD::FSeatPlateView> ShownPlates;
    UPROPERTY() TObjectPtr<UTextBlock> PhaseText;
    // Under the capture bar: the graffiti owner on the left, the guard state on the right.
    UPROPERTY() TObjectPtr<UWidget> PhaseFootRow;
    UPROPERTY() TObjectPtr<UTextBlock> PhaseOwnerText;
    UPROPERTY() TObjectPtr<UTextBlock> PhaseAsideText;
    UPROPERTY() TObjectPtr<UTextBlock> DevMarkerText;
    UPROPERTY() TObjectPtr<UWidget> CircleSpot;
    float CircleFraction=0.f;
    // Top-right feed (LDHUD::FEventFeed), painted as lower thirds: a kill as killer plate · cause · victim plate, every other
    // line as one slab, newest at the bottom; each wipes in and fades out on time.
    UPROPERTY() TObjectPtr<UBorder> EventFeedPanel;
    UPROPERTY() TObjectPtr<USizeBox> EventFeedSpot;
    LDHUD::FEventFeed EventFeed;
    TArray<LDHUD::FEventLine> LiveAlerts;
    // The own roster name: a feed row naming the player writes it in orange.
    FString FeedSelfName;
    // 事件播报: the public contest event callout under the top bar (LDHUD::FEventCallouts), its words with the compass word and
    // metres from the own feet (LDHUD::CalloutText) and its kind, painted by PaintMoments; the painted box (absolute) keeps the
    // world labels and edge marks off it (WorldLabelReservedAreas).
    LDHUD::FEventCallouts EventCallouts;
    FString CalloutWords;
    LDHUD::EPublicEvent CalloutKind=LDHUD::EPublicEvent::None;
    mutable FBox2D CalloutPainted=FBox2D(ForceInit);
    mutable uint64 CalloutPaintedFrame=0;
    void PaintFeed(const LDUIPaint::FContext& P) const;
    // #328 §4.4: the hold-Tab tactical scoreboard (seat plate, crown, last-seen level, final spray bar, K/D/A, Q/W/E icons, final mod),
    // painted from ScoreBoard by PaintScoreboard.
    UPROPERTY() TObjectPtr<UBorder> ScorePanel;
    UPROPERTY() TObjectPtr<UHorizontalBox> MatchLinks;
    UPROPERTY() TObjectPtr<ULDCommandButton> ScoreToggle;
    bool bBoardPinned=false;
    // The world shaded 40% under the open board (combat HUD review §7).
    UPROPERTY() TObjectPtr<UBorder> ScoreShade;
    // The final field: the 喷漆 and 徽章 columns have content and draw; before it they stay off.
    bool bScoreFinal=false;
    UPROPERTY() TObjectPtr<USizeBox> ScoreSpot;
    TArray<LDHUD::FTacticalScoreRow> ScoreBoard;
    // When the board opened, and each row's shown place by seat, so a change of rank glides.
    double ScoreOpenAt=-1.;
    struct FScoreRowMotion
    {
        LDTween::FTrack Place;
        int32 Rank=INDEX_NONE;
        int32 Moved=0;
        double MovedAt=-1.;
        // Kills, deaths, assists and the final's emblems, each rolling over when it changed.
        LDHudFx::FRollingText Figures[4];
    };
    mutable TMap<int32,FScoreRowMotion> ScoreRows;
    void PaintScoreboard(const LDUIPaint::FContext& P) const;
    TMap<FGuid,LDHUD::FTacticalSighting> ScoreSightings;
    uint32 ScoreSightingsMatch=0;
    UPROPERTY() TObjectPtr<UBorder> ResultPanel;
    UPROPERTY() TObjectPtr<class ULDResultReport> ResultReport;
    UPROPERTY() TObjectPtr<UTextBlock> ResultSyncText;
    UPROPERTY() TObjectPtr<ULDCommandButton> ReturnButton;
    UPROPERTY() TObjectPtr<ULDCommandButton> LeaveRoomButton;
    // FL-01: the open personal commission's strip on the minimap's top edge (LDHUD::CommissionStrip); the rewards are its
    // tooltip. It hides with the minimap.
    UPROPERTY() TObjectPtr<UWidget> CommissionBar;
    UPROPERTY() TObjectPtr<UTextBlock> CommissionClockText;
    UPROPERTY() TObjectPtr<UTextBlock> CommissionProgressText;
    FString ShownCommissionTip;
    // The Host's 「关闭房间」 ends the room for everyone: the first press arms it until this real time, the second closes.
    double CloseRoomArmedUntil=-1.;
    UPROPERTY() TObjectPtr<UBorder> DeathBanner;
    UPROPERTY() TObjectPtr<UTextBlock> DeathTitle;
    UPROPERTY() TObjectPtr<UTextBlock> DeathCauseText;
    // The killer's seat plate before the cause (a contender's kill only).
    UPROPERTY() TObjectPtr<UWidget> DeathKillerPlate;
    int32 DeathKillerSeat=INDEX_NONE;
    UPROPERTY() TObjectPtr<UTextBlock> DeathCountdown;
    // The ring beside the countdown: the share of the wait still to run (<0: unknown, no sweep).
    float DeathRingFraction=-1.f;
    // The recap of the death shown: the tally heading, the 控制来源 block, the timeline and the attacker list.
    UPROPERTY() TObjectPtr<UTextBlock> DeathRecapHeading;
    UPROPERTY() TObjectPtr<UWidget> DeathRecapContainer;
    UPROPERTY() TObjectPtr<ULDCommandButton> DeathWorkshopButton;
    // The attacker list and the control sources (LDRecapChain), painted from DeathAttackersShown and DeathTimelineShown at a
    // fixed readable size; each box takes the height of its rows at the current text scale (DeathAttackersH, DeathControlH).
    UPROPERTY() TObjectPtr<USizeBox> DeathAttackersBox;
    TArray<LDHUD::FDeathAttackerRow> DeathAttackersShown;
    float DeathAttackersH=-1.f;
    UPROPERTY() TObjectPtr<USizeBox> DeathControlBox;
    float DeathControlH=-1.f;
    // ST-03 (mock C1): the health-line timeline of the recap window, painted from DeathTimelineShown.
    UPROPERTY() TObjectPtr<UWidget> DeathTimelineChart;
    LDHUD::FDeathTimelineView DeathTimelineShown;
    bool bDeathViewShown=false;
    float RichStylesScale=0.f;
    void ApplyRichScale(float Scale);
    UPROPERTY() TObjectPtr<UBorder> MapColumn;
    UPROPERTY() TObjectPtr<USizeBox> MapFrame;
    // The elapsed match time (LDHUD::MatchTimer), centred right above the minimap frame; click-through.
    UPROPERTY() TObjectPtr<UTextBlock> MatchTimerText;
    // The bottom lower-third strip (APP_SPEC §7): the seat block (own jersey number in the seat ink, the basic attack's combo
    // ticks under it), level and experience, the health figure over its segmented bar, momentum,
    // then the Q/W/E and D slots over their key bands. The slabs and bars are painted (PaintStrip) on the widgets' layout.
    UPROPERTY() TObjectPtr<UBorder> Band;
    // The seat block; its brush colour keeps the own identity tint (the workshop reads it), it draws nothing itself.
    UPROPERTY() TObjectPtr<UBorder> Portrait;
    UPROPERTY() TObjectPtr<UTextBlock> LevelBadgeText;
    UPROPERTY() TObjectPtr<UWidget> HealthBarSpot;
    UPROPERTY() TObjectPtr<UWidget> MomentumBarSpot;
    // The 劲 label before the momentum bar; under the auto-empower experiment it names the empowered host (劲·Q).
    UPROPERTY() TObjectPtr<UTextBlock> MomentumLabel;
    UPROPERTY() TObjectPtr<UWidget> StripPanelSpot;
    struct FStripPaint
    {
        int32 Seat=INDEX_NONE;
        bool bHealth=false;
        float Health=0.f;
        float Shield=0.f;
        // 回本: the reclaimable HP drawn as a hollow band past the fill (fraction of the maximum; 0 = none).
        float Reclaim=0.f;
        FLinearColor HealthInk=FLinearColor::White;
        // One cut per 250 HP of the maximum (as a fraction; 0 = none).
        float HealthSegment=0.f;
        bool bMomentum=false;
        float Momentum=0.f;
        // A heavy cut every so much of the maximum (fraction; 0 = none), LDHUDStyle::HealthTicks.
        float HealthHeavy=0.f;
        // Each installed skill's momentum cost as a share of the bar: a threshold line on the momentum bar.
        TArray<float,TInlineAllocator<4>> Thresholds;
        // Auto-empower: the threshold notch (0..1, <0 = none) and a bar holding it (gold).
        float Notch=-1.f;
        bool bEmpowerReady=false;
        int32 Combo=0;
    } StripPaint;
    mutable FLDHudTrail StripTrail;
    // The band's answers to the own facts (LDHudFx::FOwnWatch), and the figures and bars that roll to their values.
    LDHudFx::FOwnWatch OwnFx;
    LDHudFx::FFigure HealthFigure,MomentumCount,TargetFigure;
    mutable LDMotion::FRoll HealthLead;
    LDMotion::FRoll LevelRoll;
    float LevelFraction=0.f;
    // The level column steps back in a fight (0 calm .. 1 quiet); so does the build page's field chip.
    UPROPERTY() TObjectPtr<UWidget> LevelColumn;
    float QuietMix=0.f;
    double FxTickAt=-1.;
    void RollFigure(UTextBlock* Text,LDHudFx::FFigure& Figure,double Now);
    // Every frame: the rolling figures, the band giving under a hit and sliding back at a respawn, the quiet corners.
    void AnimateCombatFx(double Now,bool bReduced);
    void PaintStrip(const LDUIPaint::FContext& P) const;
    // On-air moments, painted over the whole screen and never hit-tested (local real time, from real own events only):
    // an own kill (LDWorldFeedback Kill) wipes a compact K.O. plate with the own and the victim's plates in under the score
    // strip for KillMomentSeconds, the fight staying in view; a level-up flips an orange level card over the level column.
    static constexpr double KillMomentSeconds=1.4;
    static constexpr double LevelFlipSeconds=1.4;
    double KillMomentAt=-1.;
    // The own health is low (the strip's own threshold) while alive in play: PaintMoments shades the screen's edges in the
    // strip's low ink, so the warning is where the eye already is.
    bool bOwnLowHealth=false;
    FLinearColor OwnLowHealthInk=FLinearColor::Transparent;
    int32 KillMomentVictimSeat=INDEX_NONE;
    // What else the plate says: which own kill in a row it is (×2 and up beside it) and what a final-field kill paid.
    struct FKillShow
    {
        int32 Streak=1;
        LDHudNext::FKillPay Pay;
        // HUD motion 12: an own assist waiting in the same centre queue (its notice's serial, LDHudBeats::FAssistWatch).
        bool bAssist=false;
        uint64 AssistSerial=0;
    };
    FKillShow KillMomentShow;
    LDHudNext::FKillStreak KillStreak;
    // The names under the K.O.'s two plates (the own name, the victim's).
    FString KillMomentKillerName,KillMomentVictimName;
    double LevelFlipAt=-1.;
    int32 LevelFlipLevel=0;
    int64 LevelFlipPoints=0;
    // When the own body last gained experience: a K.O.'s points fly to the level bar only when they were paid.
    double ExperienceAt=-1.;
    // Stage change (field <-> rest, the final field): the stage last seen, when its title card began, and this frame's
    // countdown figure, beat (1 as a second lands, falling to 0), closing wipe (0..1) and the title of the stage ahead.
    static constexpr double StageCardSeconds=1.1;
    ELDMatchStage SeenStage=ELDMatchStage::None;
    uint32 SeenStageMatch=0;
    double StageWipeAt=-1.;
    FString StageWipeTitle,StageWipeSub,StageCount,StageNextTitle;
    // The hotspot ruling the field segment the title card opens (Modifier None: none), drawn as a strip under its band.
    FDailyStrip StageHot;
    // The final's goal, centred at the top while the flag is open: the holder's seat (INDEX_NONE: nobody), the holder's
    // name, the flag's state line (the circle head) and its bar.
    // The final field's top-centre broadcast spine (LDHUD::TurfBar, P3-A: one 36 px line), painted by PaintMoments; the live
    // hotspot's name and countdown to its next trigger at its right end (empty without one).
    LDHUD::FTurfBarView TurfBarView;
    // The field's one goal on the same spine (RefreshFieldGuide): the nearest open contest point, else the
    // nearest camp the own build beats. Shown only in a field segment with the field guide on.
    LDHUD::FTurfBarView GuideBarView;
    const LDHUD::FTurfBarView& SpineView() const {return TurfBarView.bShown?TurfBarView:GuideBarView;}
    void RefreshFieldGuide(const class ALDPlayerController& PC,const struct FLDPublicMatchView& Public,bool bOwnMatch,bool bClock,int64 NowMs);
    struct FFieldCamp
    {
        FName Id;
        FVector AtCm=FVector::ZeroVector;
        ELDDemoCampTier Tier=ELDDemoCampTier(0);
    };
    // The static camps of the loaded world and content, joined once per world revision.
    TArray<FFieldCamp> FieldCamps;
    FString FieldCampsKey;
    FName FieldGoal;
    uint32 FieldGoalMatch=0;
    FLDCampThreatCache FieldThreat;
    // The delivery's jump a kill gives (TURF.DeliverKillAdvanceSec).
    LDHudNext::FDeliveryJump DeliveryJump;
    FString DeliveryJumpText;
    // The own spray or delivery bar eases to its value; crossing one of its floors flashes it.
    mutable LDMotion::FRoll TurfRoll;
    mutable float TurfSeen=-1.f;
    mutable double TurfFloorAt=-1.;
    mutable uint8 TurfGoalSeen=255;
    // The painted box (this layer's units) of a widget of the HUD; invalid while it has none.
    FBox2D BoxOn(const LDUIPaint::FContext& P,const UWidget* Of) const;
    // The folded vote result on its way from the centre to the badge, and when it landed there.
    mutable FBox2D DailyStripPaintedBox=FBox2D(ForceInit);
    ELDDailyModifier DailyFlyModifier=ELDDailyModifier::None;
    double DailyFlyAt=-1.,DailyLandAt=-1.;
    bool bDailyStripShown=false;
    static constexpr double DailyFlySeconds=.42;
    // The vote: when the band was dealt, each card's count as last shown and when each voter's square landed on its card.
    TArray<int32> DailyVoteSeen;
    mutable TMap<int32,TPair<int32,double>> DailyVoterLanded;
    // The rest's ready answer: when it was accepted.
    double RestReadyAt=-1.;
    // The death panel: when its timeline began to draw, the seconds last beaten, and the rule gliding to the chosen spawn.
    double DeathTimelineAt=-1.;
    int32 DeathBeat=INDEX_NONE;
    int32 SpawnMark=INDEX_NONE;
    bool bSpawnLocked=false;
    double SpawnLockedAt=-1.;
    mutable LDTween::FTrack SpawnRule;
    void PaintSpawnRule(const LDUIPaint::FContext& P) const;
    // Final respawns a threatened gate sealed (LDHUD::FSpawnChoiceView::SealedMask), and when the newest seal fell.
    uint8 SpawnSealed=0;
    double SpawnSealedAt=-1.;
    // ---- ui-next-20 (LDHudNext, painted from LDHUDNext.cpp) ----
    // Every sample: the own control, a windup the dash cancelled, and the heart.
    void ObserveNext(class ALDPlayerController& PC);
    void SetHeart(bool bBeats);
    // Under the moments: the edges the hits came over, the incoming heavy casts and the own control's mark; over them: the
    // refusal beside the pointer.
    void PaintNext(const LDUIPaint::FContext& P,const FVector2D& Size,double Now) const;
    void PaintOffscreenThreats(const LDUIPaint::FContext& P,const FVector2D& Size,double Now) const;
    // A slot's face under its icon (the main element's colour) and what lies over the slot (the recipe's gold rim, the
    // cancelled windup's flash, word and recast ring).
    void PaintSlotFace(const LDUIPaint::FContext& P,int32 Index) const;
    void PaintSlotOver(const LDUIPaint::FContext& P,int32 Index,const FBox2D& Capsule) const;
    LDHudNext::FControlWatch ControlWatch;
    FString ControlName;
    LDHudNext::FDashCancelWatch DashCancel;
    // When each off-screen caster's wedge came in.
    mutable TMap<FGuid,double> IncomingSince;
    // S5: the newest own hit receipt's mark round the pointer, and the span each blink window was first seen with.
    int64 HitmarkSeenMs=0;
    uint8 HitmarkFlags=0;
    double HitmarkAt=-1.;
    int64 BlinkSeenUntilMs=0,BlinkSpanMs=0;
    LDHudNext::FPointerArcs PointerArcs;
    // S6: the own dash leaving a heavy release's shape just before it lands, and the dash launch last taken.
    LDHudNext::FPerfectDodgeWatch PerfectDodge;
    double PerfectDodgeLaunchSeen=-1.;
    void ObservePerfectDodge(const class ALDPlayerController& PC,double Now);
    // S3: each recipe's first landed blow this match names it over the head once.
    LDHudNext::FRecipeDebuts RecipeDebut;
    void ObserveRecipeDebut(const class ALDPlayerController& PC,FName DefinitionId,double Now);
    // S4: the newest own chain end of four steps or more, by the action bar.
    LDHudNext::FChainBadge ChainBadge;
    // A4: cards installed since the last sample fly from the offer into their slot (0..3 the action slots, 4 the body).
    LDHudNext::FInstallWatch InstallWatch;
    struct FSlotFlight { int32 Slot=INDEX_NONE; FVector2D FromAbs=FVector2D::ZeroVector; double At=-1.; bool bLanded=false; FLinearColor Ink=FLinearColor::White; };
    TArray<FSlotFlight> SlotFlights;
    double SlotLandedAt[5]={-1.,-1.,-1.,-1.,-1.};
    UWidget* InstallSlotWidget(int32 SlotIndex) const;
    void ObserveInstalls(const class ALDPlayerController& PC,double Now);
    // A6: the newest stat tier that opened (its ELDMilestoneStat index) and when.
    int32 TierRiseStat=INDEX_NONE;
    double TierRiseAt=-1.;
    // B2: the newest sonar pulse's place and when it came.
    FVector SonarWaveFrom=FVector::ZeroVector;
    double SonarWaveAt=-1.;
    // A1: the own delivery's last second ticks rising; the last quarter-second beat ticked.
    int32 DeliverUrgeBeat=-1;
    int64 HeartBeatSeen=-1;
    bool bHeartBeats=false;
    // The return countdown's whole span as first seen, its seconds last beaten, and the votes' places with when each landed.
    double RematchSpan=0.,RematchLeft=-1.;
    int32 RematchBeat=INDEX_NONE;
    int32 RematchRoom=0;
    TArray<int32> RematchSeats;
    mutable TMap<int32,double> RematchLanded;
    // 首局引导: the control the shown hint is about; a white frame beats round it, no word added.
    enum class EGuideFocus : uint8 { None, Build, Spawn, Turf };
    EGuideFocus GuideFocus=EGuideFocus::None;
    double GuideFocusAt=-1.;
    void FocusGuide(EGuideFocus On);
    // The lane's rows move between refreshes: each row's fade, rise and the glide to the place a new line pushed it to.
    void AnimateLane(double UiNow);
    // Wide screens: what hangs on the left and right edges keeps to the middle 16:9 (LDHUD.cpp HudSafeInset).
    float SafeInset=0.f;
    void ApplySafeInset();
    UPROPERTY() TArray<TObjectPtr<UCanvasPanelSlot>> SideSlots;
    TArray<float> SideRest;
    FString SpineHotClock;
    FString ChannelClock;
    uint64 ReadingEmblem=0;
    // Phase 2F: the sonar's footprints, and the own carry's overheat as last told (the notice on each change).
    LDHUD::FSonarEchoes SonarEchoes;
    uint32 SonarMatch=0;
    bool bToldOwnOverheat=false;
    LDHUD::FTurfDefense TurfDefense;
    // 盾在人在 on the own spray or delivery bar of the top-centre turf bar.
    LDHUD::EChannelShield TurfChannelShield=LDHUD::EChannelShield::None;
    // The match and field segment whose hotspot was announced (DailyReveal), and the own turf spray's playing loop.
    uint64 DailyToldKey=0;
    TWeakObjectPtr<class UAudioComponent> SprayLoop;
    // P1-C 圈界预警 (own body only): the delivery circle the own carrier stands in (the ground line from his feet to its
    // centre, the edge arc facing him), its frames (the snap), the snapped line's last ends and when it snapped (<0 none),
    // and the TurfSprayLoop take raised in pitch while he is within the warning of its edge.
    LDHUD::FRimTether RimView;
    LDHUD::FRimTetherWatch RimWatch;
    FVector RimSnapFeet=FVector::ZeroVector,RimSnapCentre=FVector::ZeroVector;
    double RimSnapAt=-1.;
    // P1-B legal ground: the own ground-cast preview's last landings (LDHUD::PreviewGroundLanding), each kept while its foot,
    // its aim and its reach hold within a couple of centimetres: the aim rings', an unpinned or pinned wall line's, and the
    // quick tap's mark.
    struct FLandingMemo
    {
        FVector Foot=FVector::ZeroVector,Aim=FVector::ZeroVector,At=FVector::ZeroVector;
        double ReachCm=-1.;
        // The registered map holds no standable ground back along this cast: a fanned landing the authority drops (LandFanSpots).
        bool bNoGround=false;
    };
    mutable FLandingMemo AimLanding,LineLanding,TapLanding;
    // 天女散花: the fanned landings after the aimed one, for the held aim and the quick tap's mark.
    mutable TArray<FLandingMemo,TInlineAllocator<4>> FanAimLandings,FanTapLandings;
    FVector LegalLandingOf(FLandingMemo& Memo,const class ALDCharacter& Self,const FVector& Foot,const FVector& Aim,double ReachCm) const;
    void FanLandingsOf(TArray<FLandingMemo,TInlineAllocator<4>>& Memos,const class ALDCharacter& Self,const FVector& Foot,const FVector& Landing,
        const struct FLDCombatEntryView& Source,TArray<FVector,TInlineAllocator<4>>& Out) const;
    TWeakObjectPtr<class UAudioComponent> RimLoop;
    float StageBeat=0.f,StagePreCover=0.f;
    // Which of the eight beats of the match the title card names (R0, field 1, R1, field 2, R2, field 3, R3, final field).
    int32 StageWipeBeat=0;
    void PaintMoments(const LDUIPaint::FContext& P) const;
    // DEV capture only (probes): a fixed age for the moments' clock (<0 releases it); the moments themselves still come
    // only from real events.
    float MomentFreezeAge=-1.f;
    TWeakObjectPtr<UWidget> ProbeHoverOver;
public:
    void FreezeMoments(float Age){MomentFreezeAge=Age;}
    // DEV capture only (probes, WITH_DEV_AUTOMATION_TESTS; inert otherwise): the widget of the action band the pointer is
    // taken to be over for its hover cards, instead of the OS cursor (null: the OS cursor). It never moves the cursor and
    // takes no part in input.
    void ProbeHover(UWidget* Over)
    {
#if WITH_DEV_AUTOMATION_TESTS
        ProbeHoverOver=Over;MarkReadModelDirty();
#endif
    }
    // When the last own-kill moment began (local seconds), <0 before the first.
    double MomentKillAt() const {return KillMomentAt;}
    // The own windup and its break by the dash, for the cast bar under the own overhead bars (ULDWorldLabels).
    const LDHudNext::FDashCancelWatch& OwnWindup() const {return DashCancel;}
    // The own health is low right now (the world layer turns the own overhead bar to the same ink).
    bool IsOwnHealthLow() const {return bOwnLowHealth;}
    // When the last stage title card began (local seconds), <0 before the first; whether a stage countdown shows now.
    double MomentStageAt() const {return StageWipeAt;}
    bool HasStageCount() const {return !StageCount.IsEmpty();}
    bool HasMomentLevelUp() const {return LevelFlipAt>=0.;}
    // 进场片花 (LDUIRoot, HUD motion batch 3): the field shows; the HUD's blocks enter one after another and each seat plate of
    // the bumper (its absolute box, by seat) flies into its place on the score bug's seat strip.
    void PlayEntrance(TArray<TPair<int32,FBox2D>> PlatesFrom);
private:
    // ---- HUD motion batch 3 (LDHudBeats; PO 2026-12-19, every item at the bold tier) ----
    // 01: the seats on the score bug ordered by delivered emblems (the final field's public scores), and their tags.
    LDHudBeats::FScoreRace ScoreRace;
    TArray<LDHudBeats::FSeatScore> ShownScores;
    bool bScoreTags=false;
    // 02: the emblem changing hands (only a carrier change under the same serial), the seats it left and reached, and the
    // spine's carrier plate as last painted (where the old plate breaks).
    LDHudBeats::FEmblemWatch EmblemWatch;
    int32 HandoffFromSeat=INDEX_NONE,HandoffToSeat=INDEX_NONE;
    mutable FBox2D SpinePlateBox=FBox2D(ForceInit);
    mutable int32 SpinePlateSeat=INDEX_NONE;
    FBox2D HandoffBreakBox=FBox2D(ForceInit);
    mutable FString SpineHeadShown;
    mutable LDHudFx::FRollingText SpineHeadRoll;
    // 03: a camp reward's motes: when it was paid, the camp it came from (its feet), how many, the level bar's share before
    // it, whether momentum came with it, and the camp members of the last frame (feet and health) the source is found among.
    double CampRewardAt=-1.;
    FVector CampRewardFromCm=FVector::ZeroVector;
    int32 CampRewardMotes=0;
    float CampRewardFromFraction=0.f;
    bool bCampRewardMomentum=false,bCampRewardPopped=false,bCampRewardLevelUp=false;
    TMap<FGuid,TPair<FVector,int64>> CampMembersSeen;
    // 04: the own spray frozen and thawed, and the floor it crossed last.
    mutable LDHudBeats::FFreezeWatch SprayFreeze;
    mutable float TurfFloorCrossed=-1.f;
    // 05: the vote closed: when, which card won, and whether the band still holds for the stamp.
    double DailyRevealAt=-1.;
    int32 DailyRevealWinner=INDEX_NONE;
    bool bDailyRevealing=false;
    // 07: the segment clock's flips and beats, the delivery's beat changes and the own delivery landing.
    UPROPERTY() TObjectPtr<UWidget> ScoreClockSlab;
    mutable LDHudBeats::FClockFlip ClockFlip;
    mutable int32 ClockFlipLeft=-1;
    double DeliverBeatAt=-1.,DeliverDoneAt=-1.;
    int64 ShownDeliverMs=0;
    int32 OwnTurfScoreSeen=-1;
    // 09: a stat point earned at the maximum level.
    LDHudBeats::FOverflowWatch Overflow;
    // 06: the HUD's entrance after the bumper and the bumper's plates on their way to the seat strip.
    double EntranceAt=-1.;
    TArray<TPair<int32,FBox2D>> EntrancePlates;
    UPROPERTY() TObjectPtr<UWidget> BandBlock;
    // The own feet on this layer (false without a body or projection).
    bool OwnFeetOn(const LDUIPaint::FContext& P,const FVector2D& Size,FVector2D& Out) const;
    void PaintBeats(const LDUIPaint::FContext& P,const FVector2D& Size,double Now) const;
    // ---- HUD motion 11/12 (PO 2026-12-19, bold tier) ----
    // 11: the lip over slot Index (the cancel capsule's band above its face; the capsule wins while it shows) and the face's
    // spend and return answers, UiNow in world real seconds.
    void PaintChargeLip(const LDUIPaint::FContext& P,int32 Index,const FBox2D& Capsule,double UiNow) const;
    // 12: the own assists (public notices naming the own contender) and the growth each really paid; the assist plate in the
    // centre queue: when it began, its victim and its notice; the orange motes that have knocked the points chip.
    LDHudBeats::FAssistWatch AssistWatch;
    double AssistMomentAt=-1.;
    int32 AssistMomentVictimSeat=INDEX_NONE;
    FString AssistMomentVictimName;
    uint64 AssistMomentSerial=0;
    int32 AssistPointsKnocked=0;
    // A plain assist's REWARD.AssistPoints, only to tell a bounty share from it in the real pay (never shown as a figure).
    int64 AssistPlainPoints=0;
    const LDHudBeats::FAssistWatch::FPay* AssistMomentPay() const {return AssistMomentSerial!=0?AssistWatch.Find(AssistMomentSerial):nullptr;}
    // The pay known this many plate seconds in (<=0: before it opened); a large figure while it is not known.
    double AssistPaidAge() const;
    void PaintAssistMoment(const LDUIPaint::FContext& P,const FVector2D& Size,double Age) const;
    // 设置 · 减少战斗特效: the splinters, trails, dips and presses stay off.
    bool ReducedFx() const;
    // Spec §12: the own life line (protection, death) above the seat block; plain alive shows none.
    UPROPERTY() TObjectPtr<UTextBlock> LifeText;
    // The own statuses (LDHUD::SelfIcons) are painted by ULDWorldLabels above the own overhead bars, as LoL-style icons
    // (OwnStatusMarks). The HUD builds the marks with the band's gate, keeps their textures alive and their remaining-time
    // spans (SelfIconRings); the world layer reports where it painted them, so a hovered mark opens the slot popup
    // (LDHUD::SelfIconDetail).
    TArray<LDHUD::FSelfIconView> SelfIconViews;
    TArray<FLDOwnStatusMark> OwnStatusMarks;
    FString OwnStatusNotice;
    TArray<FSlateBrush> OwnStatusBrushes;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> OwnStatusTextures;
    mutable TArray<FSlateRect> OwnStatusHitRects;
    LDHUD::FStatusRings SelfIconRings;
    // The action bar's status row (combat HUD review C, PO 2026-12-12): the own statuses and the permanent stacking passives
    // (LDHUD::PassiveStackIcons) over the health column, harmful left, helpful right, passives last (LDHUD::StatusRowLayout),
    // wrapping upward. Each icon: a ring sweep for the time used, the seconds above, the stacks at the bottom right. A hovered
    // icon opens the slot popup (LDHUD::SelfIconDetail).
    UPROPERTY() TObjectPtr<USizeBox> BarStatusSpot;
    TArray<LDHUD::FSelfIconView> BarStatusItems;
    TArray<TArray<int32>> BarStatusRows;
    TArray<float> BarStatusLeft;
    TArray<FString> BarStatusSecs;
    UPROPERTY() TArray<TObjectPtr<UTexture2D>> BarStatusTextures;
    // Each painted icon's absolute box and its BarStatusItems index (hover).
    mutable TArray<TPair<FSlateRect,int32>> BarStatusHits;
    void PaintBarStatus(const LDUIPaint::FContext& P) const;
    // Each status icon's own motion by its key: it lands, knocks when its stacks rise, blinks at the end and shrinks away.
    mutable TMap<FName,LDHudFx::FStatusTile> BarStatusMotion;
    // The authority instant and the local second the row was last read at: its last two seconds run on between refreshes.
    int64 BarStatusAsOfMs=0;
    double BarStatusAsOf=0.;
    UPROPERTY() TObjectPtr<UTextBlock> HealthText;
    UPROPERTY() TObjectPtr<UTextBlock> HealthMaxText;
    UPROPERTY() TObjectPtr<UTextBlock> MomentumText;
    UPROPERTY() TObjectPtr<UTextBlock> HealthRegenText;
    UPROPERTY() TObjectPtr<UProgressBar> LevelBar;
    FString LevelTip;
    // The seat block's box: the storage's body column follows it.
    UPROPERTY() TObjectPtr<USizeBox> BodySlot;
    UPROPERTY() TArray<FLDHUDActionSlot> ActionSlots;
    friend class FLDCombatRefusalFeedbackTest;
    friend class FLDCombatPrimeAndRefusalFlashTest;
    friend class FLDHUDSlotRefusalShakeTest;
    void ShowSkillRefusal(const FLDCombatActionReceipt& Receipt,int32 Index,const FString& Key,
        TConstArrayView<FLDCombatStatusView> Statuses,double Now);
    // The hovered slot's full description (#328 §3 live skill tooltip + Alt/C expandable formula breakdown).
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> ActionDetailSlot;
    UPROPERTY() TObjectPtr<UTextBlock> ActionDetailName;
    UPROPERTY() TObjectPtr<UTextBlock> ActionDetailSummary;
    UPROPERTY() TObjectPtr<UTextBlock> ActionDetailBody;
    UPROPERTY() TObjectPtr<UBorder> ActionFormulaPanel;
    UPROPERTY() TObjectPtr<URichTextBlock> ActionFormulaText;
    // The formula panel's attribute inks (LDHUD::FormulaInkTag rows) and line kinds (LDHUD::FormulaKindTag rows), built at
    // runtime at the local text scale (FormulaFont is that size's plain font, which the panel's wrapping measures).
    UPROPERTY() TObjectPtr<UDataTable> ActionFormulaStyles;
    FSlateFontInfo FormulaFont;
    void BuildFormulaStyles(float TextScale);
    UPROPERTY() TObjectPtr<UTextBlock> ActionDetailFooter;
    // P1-E: the amber 折算 chip over the popup's top right (FLiveSkillTooltip::FoldCorner); collapsed when nothing folds.
    UPROPERTY() TObjectPtr<UBorder> ActionDetailFoldChip;
    UPROPERTY() TObjectPtr<UTextBlock> ActionDetailFold;
    // The explanation's placed box (HUD local), invalid while none shows: the personal lane yields above it.
    FBox2D ExplainBox=FBox2D(ForceInit);
    // The TurfBar as last painted (absolute), so world labels keep off it; cleared whenever the bar is not shown.
    mutable FBox2D TurfBarAbsolute=FBox2D(ForceInit);
    UPROPERTY() TMap<FName,TObjectPtr<ULDCommandButton>> Commands;
    // The bottom-right key plate (测试 in a DEV test room); the stat rows and the batches' count are the build page's field chip.
    UPROPERTY() TObjectPtr<UBorder> PromptFrame;
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> PromptSlot;
    // APP_SPEC §7 通知三层 ②: the personal lane right above the action bar's stack. One column, the newest at the bottom; when
    // it is full the oldest row of the lowest keep rank leaves (LDHUD::LaneEvictIndex) or the incoming line is not told, and a
    // line already shown counts up (×N) and moves to the newest row instead of taking a new one. Each
    // row is a lead block (the tone's ink, or a first-match hint's key cap) and one line on an ink slab (local real time).
    // Layer ① is PaintMoments (stage title card, own K.O., the winner moment), layer ③ the event feed.
    enum class ENoticeTone : uint8 { Info, Gain, Milestone, Reject, Guide, Card, Stage };
    // A build card trigger: at most this many rows of the lane, so triggers never push other lines out.
    static constexpr int32 PersonalLaneCardRows=2;
    // The newest card trigger receipt already told (LDHUD::FreshCardTriggers), for the match generation that numbered it.
    uint32 CardTriggerTold=0;
    uint32 CardTriggerToldMatch=0;
    struct FPersonalNotice
    {
        FString Text;
        FString Lead;
        ENoticeTone Tone=ENoticeTone::Info;
        int32 Count=1;
        // When it entered the lane (its rise) and when it was last told (its time runs from there).
        double BornAt=0.;
        double At=0.;
        // Its place from the lane's foot as last shown, the glide from the old one (rows, +down) and when a repeat knocked it.
        int32 Place=INDEX_NONE;
        float From=0.f;
        double MovedAt=-1.;
        int32 Knocked=1;
    };
    static constexpr int32 PersonalLaneRows=4;
    TArray<FPersonalNotice> PersonalNotices;
    // 淫人王: the refusal thud sounds at most once in this many seconds.
    static constexpr double BrawlThudGapSeconds=1.5;
    double BrawlThudAt=-10.;
    // In combat (LDHUD::LaneInCombat) the lines that wait for the calm (LDHUD::NoticeWaitsForCalm), told when it comes: the
    // gains merged into one line, each hint on its own.
    struct FCalmNotice
    {
        FString Text;
        FString Lead;
        ENoticeTone Tone=ENoticeTone::Info;
    };
    TArray<FCalmNotice> CalmNotices;
    bool bLaneInCombat=false;
    void ReleaseCalmNotices();
    UPROPERTY() TObjectPtr<UVerticalBox> PersonalLaneBox;
    UPROPERTY() TObjectPtr<UCanvasPanelSlot> PersonalLaneSlot;
    UPROPERTY() TArray<TObjectPtr<UWidget>> PersonalLaneLines;
    UPROPERTY() TArray<TObjectPtr<UBorder>> PersonalLaneLeads;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PersonalLaneLeadTexts;
    UPROPERTY() TArray<TObjectPtr<UTextBlock>> PersonalLaneTexts;
    // The action bar's stack (stat bar, life line, band): the lane stands on it.
    UPROPERTY() TObjectPtr<UWidget> BandStackBox;
    void PushNotice(const FString& Text,ENoticeTone Tone=ENoticeTone::Info,const FString& Lead=FString());
    // The build page's lines (Workshop, Storage, Choices, StatBar): a 没有提交 line is a refusal, the rest plain.
    void PushBuildNotice(const FString& Text);
    void PresentPersonalLane(double UiNow,bool bShown);
    // 首局引导 (LDFirstMatchGuide): each hint once per match while the guide is active; the Results phase seen once per match.
    uint32 GuideMatch=0;
    // P3-D 首局三幕: the acts told this match (LDFirstMatchGuide::NextAct's mask).
    uint8 GuideActsTold=0;
    bool bGuideDeathTold=false;
    FString DeathGuide;
    LDHUD::FStageHints StageHints;
    uint32 GuideFinishedMatch=0;
    // Layer ①: own K.O.s waiting for the centre (a stage title card or an earlier K.O. holds it), by victim seat.
    TArray<int32> PendingKillSeats;
    // The victims' roster names, alongside PendingKillSeats.
    TArray<FString> PendingKillNames;
    TArray<FKillShow> PendingKillShows;
    // FL-10: the own kills seen in the current field segment (key: match << 8 | segment).
    uint64 OwnKillSegmentKey=0;
    int64 OwnKillsInSegment=0;
    // The winner moment (APP_SPEC §7 胜者时刻, ALDPlayerController::ActiveWinnerMoment) owns the screen: layers ①②③ and the
    // death panel stand aside while it runs.
    bool WinnerMomentActive() const;

    // ALDPlayerController::GetArmedCancelSerial already shown as a slot flash.
    uint32 SeenArmedCancel=0;
    uint32 SeenNoTarget=0;
    // Set when a field death begins; spent when the build page opens by itself for a waiting card batch.
    UPROPERTY() TArray<TObjectPtr<UBorder>> HitPanels;
    // The controller's intent feedback already handed to the personal lane.
    FString SeenIntent;
    uint32 SeenFeedback=0;
    uint32 SeenCombatReceipt=0;
    uint64 ToldProtectionLifeRevision=0;
    // Stat milestones: the tiers the unlock line last spoke of (per match).
    FLDMilestoneTiers ToldMilestones;
    // Whether the hold-Tab scoreboard was shown when its cue last sounded.
    bool bScoreboardSounded=false;
    LDHUD::EScoreboardHold ScoreHold=LDHUD::EScoreboardHold::None;
    uint32 ToldMilestoneMatch=0;
    // The milestone notice counts already told this match (游斗, 接盘, 掏兜).
    LDHUD::FMilestoneNoticeCounts ToldNotices;
    uint32 ToldNoticeMatch=0;
    // D10/#198: the growth panel opens by itself for a new offer or new points; a refused open is retried for a short
    // while (the root may still be leaving the lobby) unless the player's own panel or captured input ends the chance.
    LDHUD::FGrowthAutoOpen GrowthAutoOpen;
    double AutoOpenSince=-1;
    // #198 G: each new field reward of the own view is told once (LDHUD::FieldRewardNotice) in the personal lane.
    LDHUD::FFieldRewardWatch FieldRewardWatch;
    // Own-body hits (the same health and shield losses the world feedback floats), which fold the growth panel.
    LDWorldFeedback::FTracker OwnHitWatch;
    void HandleGrowthSubmit(const FLDSubmitResult& Result);
    void HandleBuildReceipt(const FLDBuildReceiptQueryResult& Result);
    void RefreshScoreboard(const class ALDGameState& Public,const FLDOwnerState& Own);
    // Authority time at which the current life was first seen alive; the death banner takes its cause only from notices
    // at or after it, so a previous death never stands in while this one's notice is still on its way.
    uint32 LifeSeenMatch=0;
    uint32 LifeSeenLife=0;
    int64 LifeSeenAliveMs=0;
    FGuid ShownResultId;
    uint64 ShownResultSerial=0;
    // Spec §6.5: the last chain end of the own view this HUD handed to the codex, per match.
    uint32 ChainMatch=0;
    uint32 ChainSerial=0;
    // The result enters winner first, then the rows one by one, then its buttons (real seconds; -1 when settled).
    double ResultShownAt=-1.;
    UPROPERTY() TObjectPtr<UWidget> ResultActionsBox;
    void AnimateResult();
    // The results page's 再来一局 (App Spec §7): the vote button and its line (votes of the present humans, the automatic
    // return countdown); whether the result still moves with time (the winner moment, the countdown).
    UPROPERTY() TObjectPtr<ULDCommandButton> RematchButton;
    UPROPERTY() TObjectPtr<UTextBlock> RematchLine;
    // One plate per present human: a vote lights its seat, the rest stay blank.
    UPROPERTY() TObjectPtr<USizeBox> RematchPlates;
    // The results table's shape while its rows are still on their way.
    UPROPERTY() TObjectPtr<UWidget> ResultSyncPage;
    // P4-B 等我十秒: shown beside 再来一局 while the automatic return counts down, for a present human who has not voted
    // and has not asked yet.
    UPROPERTY() TObjectPtr<ULDCommandButton> RematchWaitButton;
    // P4-B: the top-right session notice under the match links: the non-blocking reconnect countdown once the Host has been
    // silent for LDMatchLifecycle::SignalHintAfterSeconds (the engine's own timeouts unchanged), and a bench spectator's line.
    UPROPERTY() TObjectPtr<UBorder> SessionNoticePanel;
    UPROPERTY() TObjectPtr<UTextBlock> SessionNoticeText;
    bool bSignalHintLogged=false;
    void RefreshSessionNotice(const class ALDPlayerController& PC);
    // P4-B 重连中 over every presented contender parked for reconnect (LDObservation::Reconnecting).
    void PaintReconnectTags(const FGeometry& Geometry,FSlateWindowElementList& Elements,int32 Layer) const;
    bool bResultTicking=false;
    // The local winner moment was showing at the last refresh: the page fades in from its end.
    bool bMomentShown=false;
    float AppliedScale=0;
    // The last known owner level and stats for the growth panel's card numbers (#147).
    LDHUD::FCardStats ChoiceStats;
    // P3-F: the build page's view of ChoiceStats (the live shield only while the page shows).
    FLDWorkshopStatsGate WorkshopStatsGate;
    // The player asked for the build page itself (the pick page's own button), until it closes.
    bool bBrawlArrange=false;
    // Approved public definitions used only for display labels; loaded once per widget.
    TSharedPtr<const FLDDemoContentSnapshot> DisplayContent;
    bool bDisplayContentTried=false;
    const FLDDemoContentDefinitions* DisplayDefinitions();
    void RefreshEventFeed(const class ALDGameState& Public,const FLDOwnerState& Own,const FLDDemoContentDefinitions* Content,bool bClock,int64 NowMs);
    void RefreshResult(class ALDPlayerController& PC,const class ALDGameState& Public);
    bool IsUIAt(FVector2D Absolute,bool bAllowMinimapHover=false) const;
    TArray<ULDPanel*,TInlineAllocator<4>> MainPanels() const;
    void HandleDevTestResult(const FLDDevTestResult& Result);
    // ---- Audio: local 2D cues from the same public DTOs and own projection/receipts this HUD reads ----
    FLDAudioCueTracker AudioCues;
    uint32 AudioCombatReceipt=0;
    bool bAudioPrimed=false;
    void ObserveAudio(class ALDPlayerController& PC,const class ALDGameState& Public);
    void PlayAudioCues(const TArray<ELDAudioCue>& Cues);
    // ---- Read model gate (SampleReadModel) ----
    void RebuildReadModel(class ALDPlayerController& PC,const class ALDGameState& GS);
    void RebuildReadModelSections(class ALDPlayerController& PC,const class ALDGameState& GS);
    // The action slots' pass of a build (their cooldowns, flashes, presses, shakes and charges, the combo pips and the own
    // body's knocks): the part of the HUD that moves with time on most samples. It runs in every full build and alone on a
    // sample whose only reason to rebuild is that this pass was live (SampleReadModel).
    struct FSlotPassScope
    {
        const FLDOwnerState* Owner=nullptr;
        const FLDCombatOwnerView* OwnCombat=nullptr;
        const FLDProgressionView* Progression=nullptr;
        const FLDDemoContentDefinitions* Content=nullptr;
        bool bOwnMatch=false,bPlaying=false,bAlive=false,bClock=false,bInputSuppressed=false,bDetailsHeld=false,bOwnHit=false;
        int64 NowMs=0;
        double UiNow=0.;
    };
    // What the full build's hover popup reads of the pass: the hovered slot and its live tooltip.
    struct FSlotPassOut
    {
        FVector2D Pointer=FVector2D(-1,-1);
        bool bExpandFormula=false;
        int32 DetailIndex=INDEX_NONE;
        LDHUD::FActionDetailView DetailView;
        LDHUD::FLiveSkillTooltip LiveSkillDetail;
        bool bHasLiveSkillDetail=false;
    };
    FSlotPassScope SlotPassScopeOf(class ALDPlayerController& PC,const class ALDGameState& GS,bool bOwnHit) const;
    void PresentActionSlots(class ALDPlayerController& PC,const FSlotPassScope& Scope,FSlotPassOut& Out);
    // The last full build's split of its live mark: the slot pass's own, everything else's, and whether a slot was hovered
    // (its popup is built by the full build only).
    bool bReadModelSlotsLive=false;
    bool bReadModelOtherLive=false;
    bool bReadModelSlotHovered=false;
    // UI-01 (mock B3): after each build, the in-match menu card lets the centre layers step aside (LDHUD::MenuCover).
    void ApplyMenuCover(const class ALDPlayerController& PC);
    // Set while the in-match menu card covers the centre layers; the painted centre moments read it.
    bool bMenuCardCover=false;
    LDHUD::FReadModelKey ReadModelKey(class ALDPlayerController& PC,const class ALDGameState& GS);
    LDHUD::FReadModelGate ReadModelGate;
    // Set by a build in which something on screen moves with time, so the next sample rebuilds as well.
    bool bReadModelLive=false;
    // The build under way is sampled with a clock bucket (LDHUD::ReadModelClock): the gate rebuilds at least
    // ReadModelClockHz times a second without a live mark.
    bool bReadModelClocked=false;
    // Bumped by the HUD's own answers and notices (server results routed here, personal notices, local toggles).
    uint64 ReadModelLocal=0;
    void MarkReadModelDirty(){++ReadModelLocal;}
    // The projections the read model consumes, as last seen; any difference advances ReadModelViews. Those without a
    // revision every writer advances (the Listen Host writes them in place) are kept and compared by value.
    uint64 ReadModelViews=0;
    // Dev builds with ld.HUD.RebuildCauses 1: why the read model rebuilt, logged as LD_HUD_REBUILD_CAUSES every 5 s (each
    // compared projection that changed, down to the struct field; each key input; the gate's live, settle and clock reasons;
    // the source line of each live mark of a build). Off, and in Shipping, nothing is counted.
    TMap<FString,int32> DevRebuildCauses;
    int32 DevSamples=0,DevFullBuilds=0,DevSlotPasses=0;
    double DevCausesSince=-1.;
    bool DevCausesOn() const;
    void DevNoteCause(const FString& Cause);
    void DevNoteRebuild(const LDHUD::FReadModelKey& Key,bool bSlotPassOnly);
    bool DevLive(int32 Line,bool bLive);
    struct FReadModelSeen
    {
        FLDOwnerState Owner;
        uint32 PublicGeneration=0;
        uint64 PublicRevision=0;
        uint64 LobbyRevision=0;
        uint64 RosterRevision=0;
        FLDKillFeedView Kills;
        FLDResultView Result;
        FLDDeathRecapView Recap;
        FLDDamageSummaryView Summary;
        uint64 ReactionAssistSerial=0;
        uint32 CombatGeneration=0;
        uint32 CombatLife=0;
        uint64 CombatRevision=0;
        bool bCombatBody=false;
        TWeakObjectPtr<const AActor> Body;
        int32 Presentation=-1;
        const void* Content=nullptr;
    } ReadModelSeen;
};
