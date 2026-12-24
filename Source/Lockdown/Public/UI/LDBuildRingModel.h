#pragma once
#include "CoreMinimal.h"
#include "Development/LDDemoContentDefinitions.h"
#include "Development/LDGrowthProtocol.h"
#include "UI/LDHUDModel.h"
#include "UI/LDRecipeView.h"
#include "UI/LDBuildPin.h"

struct FLDCombatAttributeRowView;

// The build page's read model (构筑页, APP_SPEC §7; the approved two-wing table, issue #406 B · 双翼表格): the left wing's skill
// table (one row per Q/W/E with its delivery, cards, 劲, cooldown and castability, and 本体), the right wing's banked card
// batches and library, and its stats and rest shop. Assembled from the own progression view, the card storage view, the own
// attribute projection and the approved catalog. Presentation only: legality, prices, capacity and every command stay with
// growth and the server.
namespace LDBuildRing
{
    // The page's own art (SourceData/UI, listed in ui_images.json with its provenance and imported by
    // Scripts\ImportDemoArt.ps1 -Mode ImportUI): the 本体 icon. A missing texture falls back to the painted name, logged once.
    enum class EArt : uint8 { Body, Count };
    struct FArt
    {
        const TCHAR* Id;
        const TCHAR* Package;
    };
    inline constexpr FArt Art[int32(EArt::Count)]={
        {TEXT("ring_body"),TEXT("/Game/Lockdown/Art/UI/Ring/T_RingBody")}};
    // The package of an art id ("" when the id is not one of Art).
    LOCKDOWN_API FString ArtPackage(const FString& Id);
    // Every scale of the page for a viewport PixelHeight tall: layout (H / 1080) and text (never under 2/3, so 15 px text keeps
    // 10 px and 18 px keeps 12 px, times the player's text size). Both convert design px to pixels.
    struct FScale
    {
        float Layout=1.f;
        float Text=1.f;
    };
    LOCKDOWN_API FScale ScaleFor(float PixelHeight,float TextScale);

    // A card's group on the page: element cards, the other build cards, and the body (passive) cards.
    enum class ECardGroup : uint8 { Element, Build, Body };
    // The library's group heading (元素牌, 构筑牌, 被动牌).
    LOCKDOWN_API FString GroupTitle(ECardGroup Group);
    // One face: an installed group of copies or a stored group of copies (the library).
    struct FCard
    {
        FName Key;
        TArray<FName> Keys;
        FName Definition;
        int32 Copies=1;
        ELDCardForm Form=ELDCardForm::Body;
        ECardGroup Group=ECardGroup::Body;
        FString Name;
        FString IconId;
        // The card's effect sentence (one line on the library row).
        FString Text;
        // Where a plain click installs a stored card (LDProgression::DefaultCardTarget's host; INDEX_NONE: none takes it now).
        // Never drawn: a card relates to a skill only once installed.
        int32 TargetHost=INDEX_NONE;
        // P4-C Build Pin C1: TargetHost is the local pin's slot for this card (LDBuildPin), which takes it now.
        bool bPinned=false;
        bool bFresh=false;
        // The element its copies were installed with ("火"), empty when none was chosen.
        FString Element;
        // Copies on this row that pay no craft cost because a completed recipe asks for them.
        int32 Waived=0;
        // The recipes it would complete on a row it is not on (empty while FInputs::bSkipBatchPreview).
        TArray<LDRecipeView::FJoin> Joins;
    };
    // One row of the skill table: 本体, the Q/W/E slot of that server slot, or 冲刺 (no row: no card is a dash card).
    struct FHost
    {
        LDHUD::EStorageColumn Column=LDHUD::EStorageColumn::Body;
        FName Active;
        // The crafted skill's name (LDHUD::CraftedName), its delivery and icon.
        FString Name;
        FString IconId;
        ELDDemoTargetMode Mode=ELDDemoTargetMode::Self;
        // The key the player presses (the body has none).
        FString Key;
        bool bEmpty=false;
        // A Q/W/E slot not open yet, and the rest that opens it (R1 W, R2 E).
        bool bLocked=false;
        int32 UnlockRest=0;
        // The slot this rest opened (新).
        bool bFresh=false;
        // The crafted skill's 劲 cost, cooldown and windup (前摇) now, and whether its cards fit under the momentum bar
        // (LDSkillCraft::Castable).
        int64 CostP2=0;
        int64 CooldownMs=0;
        int64 WindupMs=0;
        // A release paid in health (build_blood_pact) takes no momentum.
        bool bHealthCost=false;
        bool bCastable=true;
        // The slot is set to 非攻击 (SetNonAttack).
        bool bNonAttack=false;
        TArray<FCard> Cards;
        ELDCardForm Form=ELDCardForm::Body;
        // A crafted skill: what it does now (LDHUD::CraftBehavior); empty when it does nothing more than its delivery.
        FString Behavior;
        // The named recipes the installed cards complete now, the one asking the most copies first.
        TArray<LDRecipeView::FFormed> Recipes;
    };
    struct FStat
    {
        FName Id;
        FString Name;
        FString IconId;
        int32 Points=0;
        // The installed cards' points of this stat and the milestone tier (0-3) Points plus them reach.
        int32 CardPoints=0;
        int32 Tier=0;
    };
    // One derived attribute of the own projection and the stat whose points raise it (the stat row's attribute line).
    struct FDerived
    {
        uint8 Attribute=0;
        FString Name;
        FString Value;
        int32 Source=INDEX_NONE;
    };
    // What the foot of an offered card says about the build it would join, most urgent first: no place takes it, it completes a
    // recipe, it leaves one a card short, or where it goes.
    enum class ERadar : uint8 { None, Refused, Completes, OneAway, Fits };
    struct FRadar
    {
        ERadar Kind=ERadar::None;
        // The same message from its fullest wording to its shortest; the face takes the first that fits its line.
        TArray<FString> Lines;
    };
    struct FOption
    {
        FName Id;
        FString Name;
        FString IconId;
        FString Text;
        // P3-D: the card's own foot line (LDHUD::FCardFaceView::Foot), shown on the option's foot after what it needs.
        FString Foot;
        ELDCardForm Form=ELDCardForm::Body;
        // The actual click suggestion. A suggested target can still fail CheckInstall and leave the card in the bag.
        int32 TargetHost=INDEX_NONE;
        bool bSuggestedFits=false;
        // P4-C Build Pin C1: TargetHost is the local pin's slot (LDBuildPin), which takes the card now; a plain pick goes there.
        bool bPinned=false;
        // A build card: the host terms it requires ("飞出去的东西"); whether any row takes it, or, when none does, why
        // ("缺少飞出去的东西").
        FString Needs;
        bool bFits=false;
        FString Miss;
        // A full build stores any new pick (FB-02).
        bool bToBag=false;
        // Its place, what raises it and what it costs (LDHUD::CardQuickTags), and how it meets the build (FRadar).
        LDHUD::FCardQuickTags Tags;
        FRadar Radar;
        // The recipes it completes with the installed cards, per row.
        TArray<LDRecipeView::FJoin> Joins;
    };
    // One banked card batch (the head first, then the banked ones in queue order): its source (Lv6, 击杀 …), its kind (牌 or
    // 构筑牌) and its options. Each is taken, rerolled or stashed on its own.
    struct FBatch
    {
        FGuid Offer;
        FString Source;
        FString Kind;
        // 淫人王's first pick: each option is the core card of a 打法族 and takes the whole family (ELDCardOfferSource::BrawlFamily).
        bool bFamily=false;
        TArray<FOption> Options;
    };
    struct FShopItem
    {
        // The shelf slot, or FLDBuildCommand::ShopSkillPointSlot for the build-card offer.
        int32 Slot=INDEX_NONE;
        ELDShopItemKind Kind=ELDShopItemKind::None;
        FName Id;
        FString Name;
        FString IconId;
        FString Note;
        int32 Price=0;
        bool bSold=false;
        // The points to spend cover the price (else the item greys and its hover says why).
        bool bAffordable=true;
        // Bought, it cannot be taken back (the build-card offer); a shelf card can, until the next build command.
        bool bFinal=false;
        LDHUD::FCardQuickTags Tags;
        FRadar Radar;
        TArray<LDRecipeView::FJoin> Joins;
    };
    struct FView
    {
        bool bValid=false;
        // 本体, Q, W, E, 冲刺 (LDHUD::EStorageColumn order).
        TArray<FHost> Hosts;
        // The stored cards by group: element cards, the other build cards, then body cards.
        TArray<FCard> Hand;
        TArray<FStat> Stats;
        TArray<FDerived> Derived;
        TArray<FBatch> Batches;
        // Rerolls left (one count for every batch).
        int32 Rerolls=0;
        // The stat points a skipped batch pays (CARDS.SkipPoints).
        int32 SkipPoints=0;
        // A stocked shop can be used in a planning window or in the final field.
        bool bShop=false;
        bool bShopOpen=false;
        TArray<FShopItem> Shop;
        // Every named recipe, the completed first, then by the copies missing (LDRecipeView::Book).
        TArray<LDRecipeView::FEntry> Recipes;
        int32 RefreshPrice=0;
        int32 Level=0;
        int32 Installed=0;
        int32 Capacity=0;
        int64 Unspent=0;
        // The points that open milestone tiers 1-3 (GROWTH.MilestoneTier<n>Points).
        int32 TierPoints[3]={};
        int32 Fresh=0;
        // P3-F: how many batch options this build ran LDHUD::CraftPreview for (0 while FInputs::bSkipBatchPreview).
        int32 BatchPreviews=0;
    };
    struct FInputs
    {
        const FLDProgressionView* Progression=nullptr;
        const LDHUD::FStorageView* Storage=nullptr;
        const FLDDemoContentDefinitions* Content=nullptr;
        const TArray<FLDCombatAttributeRowView>* Attributes=nullptr;
        LDHUD::FCardStats Stats;
        // The permanent stats (no temporary terms, PV-04) the pending cards' cost preview reads; null: Stats.
        const LDHUD::FCardStats* Lasting=nullptr;
        LDHUD::FSlotKeys Keys;
        FString DashKey;
        // The stat points shown (the view's plus the allocations on their way), in design order; empty: the view's.
        TArray<int32> Points;
        int64 Unspent=0;
        // The rest's index (R0..R3) while in a rest, else INDEX_NONE.
        int32 RestIndex=INDEX_NONE;
        bool bCanShop=false;
        // P3-F: the batches are not on screen (the pick page closed): a build card option skips its CraftPreview and reads
        // its suggested fit (bFits, no Miss) until the page opens and builds again. Nothing reads an option's fit meanwhile.
        bool bSkipBatchPreview=false;
        // P4-C Build Pin C1: the local pin (ULDControlSettings; null: none). A pinned card's TargetHost is its pinned Q/W/E row
        // or the body when that place takes it now (LDProgression::CheckInstall), else the default place; nothing else moves.
        const FLDBuildPin* Pin=nullptr;
    };
    LOCKDOWN_API FView Build(const FInputs& In);
    // The open skills' momentum costs added up, when they exceed the bar (MaxP2): "Q W E 劲耗合计 140 ＞ 劲条 100", then what
    // casting them back to back does: 分期 (Brains tier 2, LDMilestones) turns the shortfall into extra cooldown, otherwise the
    // next waits for momentum. Empty while the sum fits.
    LOCKDOWN_API FString MomentumBudgetHint(const FView& View, int64 MaxP2);
    // The five-stat rows' mapping, from the catalog's per-point bonuses (the attribute projection's own inputs): every
    // (stat in design order, ELDProjectedAttribute) pair a point of that stat raises, stat by stat in per-point order, each
    // attribute once.
    LOCKDOWN_API TArray<FIntPoint> StatAttributes(const FLDDemoContentDefinitions* Content);
    // The place a card is installed on (装在本体上 …).
    LOCKDOWN_API FString FormPlace(ELDCardForm Form);
    // A batch's source label (Lv6 for a level's batch, 击杀, Boss …) and its kind (构筑牌 for the build-card sources, else 牌).
    LOCKDOWN_API FString BatchSource(const FLDCardOfferView& Offer);
    LOCKDOWN_API FString BatchKind(ELDCardOfferSource Source);
}
