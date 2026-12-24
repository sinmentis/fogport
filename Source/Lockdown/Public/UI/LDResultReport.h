#pragma once
#include "CoreMinimal.h"
#include "UI/LDMotionTokens.h"
#include "Blueprint/UserWidget.h"
#include "Combat/LDDamageRecap.h"
#include "Framework/LDCaptureTypes.h"
#include "UI/LDHUDModel.h"
#include "UI/LDResultAwards.h"
#include "LDResultReport.generated.h"

struct FLDDemoContentDefinitions;
class FLDDemoContentSnapshot;
struct FLDDamageSummaryView;
class UTexture2D;

// The match's result page (积分榜, approved candidate B): a header with FINAL, the verdict and the own standing; one standings
// table of every seat in the match's own order (delivered emblems, then completed sprays; the champion's row gold, the own row
// framed orange) with delivered emblems, completed sprays, damage to players, damage taken and K/D/A; under it the own damage
// to players by Q / W / E slot beside the picked seat's (left, 终局技能输出) and the own build beside the picked seat's (right): the winner by
// default, a click on any table row picks another. The footer strip is left to the HUD's actions (leaving, 构筑蓝图,
// votes, 再来一局). Painted at one fixed 1920 x 1080 design layout scaled to the widget, so it never re-lays out and never
// scrolls. Before the page, the winner moment (App Spec §7) paints only its banner over the world. Reads the frozen public
// result, the damage summary of that result and the display catalog only.
UCLASS()
class LOCKDOWN_API ULDResultReport : public UUserWidget
{
    GENERATED_BODY()
public:
    // Rebuilds the page's model when the result, the own seat, the summary or the catalog changed; otherwise nothing.
    // Snapshot (optional) gives each seat's base and level attributes, so the hover cards read bonus terms exactly.
    void Present(const FLDResultView& Result,const FGuid& Self,const FLDDamageSummaryView& Summary,const FLDDemoContentDefinitions* Content,
        const FLDDemoContentSnapshot* Snapshot=nullptr);
    // The seat whose build and damage stand beside the own ones (a result row's contender); unknown ids are ignored.
    void Compare(const FGuid& Contender);
    const FGuid& Compared() const {return CompareWith;}
    // A seat's largest damage sources of the whole match as the page keeps them beside its slot damage (tests read them):
    // names and percents, largest first; false when the seat has no statistic.
    bool SourcesOf(const FGuid& Contender,TArray<FString>& OutNames,TArray<FString>& OutPercents,TArray<float>* OutWidths=nullptr) const;
    // 终局技能输出 (Q / W / E): one seat's effective damage to other contenders by slot, in the order Q, W, E and 普/他 (basic
    // attacks, the dash, body cards and the rest; LDDamageRecap::SkillSlotOf). The final field's when any seat of the result
    // dealt damage there, else the whole match's (bWholeMatch: the match ended before the final field or without a fight in
    // it), so every column of one page reads the same span. Shares are of the seat's own total of that span.
    struct FSkillDamage
    {
        bool bAvailable=false;
        bool bWholeMatch=false;
        int64 TotalP2=0;
        int64 P2[LDDamageRecap::SkillSlots]={};
        float Share[LDDamageRecap::SkillSlots]={};
    };
    static FSkillDamage SkillDamageOf(const FLDDamageSummaryView& Summary,const FLDResultView& Result,const FGuid& Contender);
    // The panel's title and its honest subtitle for the span shown.
    static void SkillDamageHeading(bool bWholeMatch,FString& OutTitle,FString& OutSubtitle);
    // One slot row's figure and share: "4,280 · 52%", "12.4k · 61%", "0 · 0%".
    static FString SkillDamageText(int64 P2,float Share);
    // The slot damage the page holds for a seat (tests read it); false when the seat has no statistic.
    bool SkillsOf(const FGuid& Contender,FSkillDamage& Out) const;
    // Fades the page in from the result's arrival (seconds since): the rows line up by place and their figures count up, all
    // at rest within RevealSeconds; <0 shows it whole.
    void SetAge(float Age){if(Age>=0.f&&Reveal<0.f){RevealedAt=FPlatformTime::Seconds()-Age;StampsHeard=0;}Reveal=Age;}
    static constexpr float RevealSeconds=.48f;
    // How far (0..1) the row at Place has come in and how far the figures have counted, Age seconds into the reveal (<0: 1).
    static float RowIn(float Age,int32 Place);
    static float CountIn(float Age);
    // B6: the slot panel's own roll (SkillRollSeconds, eased) and the slot that led a seat's skill damage (the highest positive
    // figure, the first on ties; INDEX_NONE when nothing was dealt), which gets the gold sweep once rolled up.
    static constexpr float SkillRollSeconds=.55f;
    static float SkillRollIn(float Age);
    static int32 TopSkillSlot(const FSkillDamage& Skills);
    // The winner moment's banner instead of the page, Age seconds into it (<0: the page).
    void SetMoment(float Age);
    bool IsShowingMoment() const {return MomentAge>=0.f;}
    // The banner's lines for a result (tests read them): the title, the champion's name (empty without one) and the reason:
    // the winning delivery's number (交了第N枚徽章), or the timeout criterion that decided (score, earlier score, sprays).
    static void MomentLines(const FLDResultView& Result,FString& OutTitle,FString& OutName,FString& OutReason);
    // A2: the seal slammed down for SealSeconds before the winner banner: a delivery that decided it 「绝杀交章 · 定局！」,
    // any other crowned end 「终局落定！」, none without a champion.
    static FString SealOf(const FLDResultView& Result);
    static constexpr float SealSeconds=float(LDMotionTokens::Wave);
    // The page header's verdict before the gold 淫人王 (bCrowned) for a result and its champion's name.
    static FString VerdictOf(const FLDResultView& Result,const FString& WinnerName,bool& bOutCrowned);
    // The design-space table rows the comparison picks from (probes press them through the real hit test).
    int32 ComparePlateCount() const {return PickRects.Num();}

    // P3-E layout (design px, 1920 x 1080, never scrolls): the top bar ends at TopBarBottom; the 44 px final-wave strip sits
    // under it; the table's heading, its rule and its rows run down to TableBottom; the two lower panels from LowerTop are
    // unchanged. Eight seats get rows of exactly 51 px (56.75 before the strip).
    static constexpr float TopBarBottom=104.f;
    static constexpr float StripTop=122.f;
    static constexpr float StripHeight=44.f;
    static constexpr float HeadY=194.f;
    static constexpr float RuleTop=218.f;
    static constexpr float TableTop=222.f;
    static constexpr float TableBottom=630.f;
    static constexpr float LowerTop=640.f;
    static float TableRowHeight(int32 Rows){return FMath::Min(76.f,(TableBottom-TableTop)/float(FMath::Max(1,Rows)));}
    // P3-E: the final-wave strip of a result for the own seat SelfId, from its frozen waves. Each authoritative ending reads
    // differently: Decisive (the winning delivery: every wave's hand-change chain, the winning one starred), TimeoutCount
    // (time ran out: most emblems, the closing wave and what it still lacked), TimeoutTie (equal emblems: the exact earlier
    // delivery, or the sprays), ZeroEmblems (nobody delivered: the sprays compared, each wave's end) and Factual (a host stop
    // or no champion: one factual line, never a statistic of fights).
    enum class EStripEnding : uint8 { None, Decisive, TimeoutCount, TimeoutTie, ZeroEmblems, Factual };
    struct FWaveChip
    {
        FString Text;
        // Phase 4 A7: the same words with every name cut to StripChipNameMax characters and "…" (Text itself when no name is
        // longer), drawn once the full names would push the last wave off the strip (FitStrip).
        FString ShortText;
        int32 Wave=0;
        // The winning delivery's wave (gold), and a wave whose emblem the own seat lost (outlined orange).
        bool bDecisive=false;
        bool bOwnLost=false;
    };
    struct FWaveStrip
    {
        EStripEnding Ending=EStripEnding::None;
        FString Lead;
        TArray<FWaveChip> Chips;
    };
    static FWaveStrip WaveStrip(const FLDResultView& Result,const FGuid& SelfId);
    static constexpr int32 StripChipNameMax=6;
    // Phase 4 A7: which chips the strip draws from X to Right (ChipW: a chip's or the "前 N 波" count's width with its padding,
    // Gap: the space after each): the latest that fit after the count of the earlier ones, and the last wave (the deciding
    // or closing one) always. Once the full names would not let the last one fit, every chip shows its ShortText.
    struct FStripFit
    {
        int32 First=0;
        bool bShort=false;
    };
    static FStripFit FitStrip(const FWaveStrip& InStrip,float X,float Right,float Gap,TFunctionRef<float(const FString&)> ChipW);
    // The strip as the page holds it for its result (tests read it).
    const FWaveStrip& ShownStrip() const {return Strip;}
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual int32 NativePaint(const FPaintArgs& Args,const FGeometry& Geometry,const FSlateRect& Culling,FSlateWindowElementList& Elements,int32 Layer,const FWidgetStyle& Style,bool bEnabled) const override;
    virtual void NativeTick(const FGeometry& Geometry,float DeltaSeconds) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual FReply NativeOnMouseMove(const FGeometry& Geometry,const FPointerEvent& Event) override;
    virtual void NativeOnMouseLeave(const FPointerEvent& Event) override;
private:
    // A skill, card or final mod drawn as a tile: its icon and what the hover card reads it from.
    enum class EItem : uint8 { None, Card, Active };
    struct FItem{FString IconId;FName Id;EItem Kind=EItem::None;uint8 Level=1;int32 Seat=INDEX_NONE;};
    static constexpr float SourceTrack=250.f-44.f-58.f;
    struct FSource{FString IconId,Glyph,Name,Percent;float Width=0.f;};
    struct FSeat
    {
        FGuid Id;
        int32 Seat=0;
        FString Name;
        bool bWinner=false,bSelf=false,bLeft=false;
        double Damage=0.,Taken=0.;
        int64 Kills=0,Deaths=0,Assists=0;
        // Completed sprays on the final turf (the last timeout criterion).
        int64 Sprays=0;
        uint8 Level=0;
        bool bCombat=false,bBuild=false;
        // The build: per host (Q, W, E, D, 本体) the learned active (W/E/Q only) and the installed cards' icon ids.
        FItem HostActive[5];
        TArray<FItem> HostCards[5];
        // Turf Rush: emblems delivered.
        int32 TurfScore=0;
        // 淫人王: the final place (0: not a brawl), the round robin's record in words and its net knockouts.
        int32 BrawlPlace=0,BrawlNetKOs=0;
        FString BrawlRecord;
        // P3-E: the frozen style title beside the name (empty without one).
        FString StyleTitle;
        TArray<int32> Points;
        // The seat's final attributes from the result (its frozen projection), for the hover cards' numbers.
        LDHUD::FCardStats Stats;
        bool bStats=false;
        // Where the seat's damage came from (its largest sources); bSources false when no statistic arrived for it.
        bool bSources=false;
        TArray<FSource> Sources;
        // 终局技能输出: the seat's slot damage, and each Q/W/E slot's skill as its build stood at the end: the composed icon
        // (LDHUD::ComposedIcon: the base and the main build card's emblem) and the crafted or recipe name (LDHUD::CraftedName).
        FSkillDamage Skills;
        FString SlotIcon[3],SlotEmblem[3],SlotName[3];
    };
    TArray<FSeat> Seats;
    bool bBrawl=false;
    // Seat indices in the match's own order: the champion, then delivered emblems, then completed sprays (LDHUD::StandsBefore).
    TArray<int32> Order;
    // The place of each row of Order (ties share one, LDHUD::StandingPlaces).
    TArray<int32> Places;
    // The emblems that win (TURF.WinScore): the table's diamonds; none drawn without content.
    int32 WinScore=0;
    int32 Self=INDEX_NONE;
    FGuid CompareWith;
    FString Verdict,Duration;
    FWaveStrip Strip;
    // 终局技能输出 shows the whole match instead of the final field (FSkillDamage::bWholeMatch).
    bool bSkillsWhole=false;
    bool bCrowned=false;
    // The frozen result the page was built from (the winner moment reads it).
    FLDResultView ShownView;
    float MomentAge=-1.f;
    FString MomentTitle,MomentName,MomentReason,MomentSeal;
    int32 WinnerSeat=INDEX_NONE;
    TArray<FString> StatNames;
    // The points that open milestone tiers 1-3.
    int32 TierPoints[3]={};
    float Reveal=-1.f;
    // When the page last started to reveal (<0: it never did, and the gold stamps stand): the stamps land after the figures.
    double RevealedAt=-1.;
    int32 StampsHeard=0;
    TArray<LDResultAwards::FAward> Awards() const;
    // What the model was built from.
    FGuid ShownResult;uint64 ShownSerial=0;FGuid ShownSelf;uint64 ShownSummary=0;const void* ShownContent=nullptr;
    // The table's rows as painted (design space), for the click.
    mutable TArray<TPair<FBox2D,FGuid>> PickRects;
    // The tiles as painted (design space) and the one under the pointer (its hover card is painted over the page).
    mutable TArray<TPair<FBox2D,FItem>> ItemRects;
    FVector2D Pointer=FVector2D(-1.,-1.);
    // The row under the pointer and the seat the comparison showed before this one, each with when it changed (local
    // seconds): the new pick is the comparison at once, only its drawing crosses over.
    FGuid HoverRow;
    double HoverRowAt=-10.;
    FGuid ComparedBefore;
    double ComparedAt=-10.;
    const FLDDemoContentDefinitions* Catalog=nullptr;
    mutable FVector2D Origin=FVector2D::ZeroVector;
    mutable float Scale=1.f;
    // Textures by icon id or seat (held so the brushes stay valid).
    UPROPERTY() TMap<FString,TObjectPtr<UTexture2D>> Textures;
    TMap<FString,TSharedPtr<FSlateBrush>> Brushes;
    const FSlateBrush* Brush(const FString& Key,const FString& Asset);
    const FSeat* SeatOf(const FGuid& Id) const;
};
