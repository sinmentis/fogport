#pragma once

#include "CoreMinimal.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchTimeline.h"

class FLDDemoContentSnapshot;
struct FLDBuildProjectionInput;
struct FLDDemoProgressionDefinition;
struct FLDDemoContentParameters;
struct FLDDemoContentDefinitions;

// #198 persistent contender build owned by ALDDevelopmentDirector (PEE §3). Level is stored once here; points are
// derived from the level and XP (LDProgression::EarnedPoints), only their allocation is stored.
// The crafted delivery row a Q/W/E slot holds (LDProgression::CraftedSlot) and the slot's 攻击/非攻击 toggle.
struct FLDLearnedActive
{
    FName Id;
    // 0 = Q, 1 = W, 2 = E.
    uint8 Slot = 0;
    // 非攻击 (LDProgression::ApplySetNonAttack): the slot's skill deals no direct damage and takes its delivery's
    // compensation (LDSkillCraft::ApplyNonAttack/AddNonAttack). It stays with the slot when the delivery changes.
    bool bNonAttack = false;
};

// Spec §6.1: where an installed card sits (Kind None = in the library): one learned skill (by id), the D dash or the body
// (which carries the basic attack). Element is the chosen element of
// a card that offers element choices (Y25).
struct FLDCardTarget
{
    ELDCardTargetKind Kind = ELDCardTargetKind::None;
    FName Active;
    ELDDemoElement Element = ELDDemoElement::None;

    bool operator==(const FLDCardTarget& Other) const
    {
        return Kind == Other.Kind && Active == Other.Active && Element == Other.Element;
    }
    bool IsEmpty() const { return *this == FLDCardTarget(); }
};

// One owned card; copies of one definition are separate cards (each its own serial and capacity slot).
struct FLDCardInstance
{
    uint16 Serial = 0;
    FName Id;
    // The offer ordinal that gave it; 0 for a DEV fixture card.
    uint16 OfferOrdinal = 0;
    FLDCardTarget Target;

    bool IsInstalled() const { return Target.Kind != ELDCardTargetKind::None; }
};

// Spec §3.13 undo: the one step the next Undo command can revert, recorded by the commit of a ShopBuy of a shelf card or a
// SellCard and cleared by every other build command. Life and ShopStocks bind it to the life and the shop stock it was made
// in; Points is the price paid (ShopBuy) or the points received (SellCard).
struct FLDBuildUndo
{
    ELDBuildCommandKind Kind = ELDBuildCommandKind::None;
    uint32 Life = 0;
    uint32 ShopStocks = 0;
    int64 Points = 0;
    // ShopBuy: the card received, its shelf slot and the shop revision the purchase left.
    uint16 BoughtSerial = 0;
    uint8 ShopSlot = 0;
    uint64 ShopRevision = 0;
    // SellCard: the cards given up, as they were.
    TArray<FLDCardInstance> Sold;
};

struct LOCKDOWN_API FLDGrowthBuild
{
    uint8 Level = 1;
    // Allocated points, one count per stat in the stats' design order (StatsInDesignOrder; LDProgression::StartBuild sizes it).
    TArray<int32> StatPoints;
    // The crafted delivery of every unlocked Q/W/E slot (LDProgression::OpenSlots), sorted by slot.
    TArray<FLDLearnedActive> Actives;
    // Open Q/W/E slots: Q from the start, then one more in each of the rests R1 and R2 (ALDDevelopmentDirector::OpenRestSlots).
    uint8 SlotCount = 1;
    // Points paid by awards (the trending survival point, field rewards) and for skipping a card offer. Unspent until
    // allocated.
    int64 AwardedPoints = 0;
    // Spec §3.13: stat points paid in the rest shop. They leave the unspent points for good; a respec never returns them.
    int64 ShopSpentPoints = 0;
    // Owned cards sorted by serial; NextCardSerial is the serial of the next card received (never reused in a match).
    TArray<FLDCardInstance> Cards;
    uint16 NextCardSerial = 1;
    // Spec §3.13: build-card offers bought in the rest shop (at most SHOP.SkillPointMaxPerMatch per match).
    int32 BoughtBuildCards = 0;
    uint64 Revision = 1;
    FLDBuildUndo Undo;

    const FLDLearnedActive* FindActive(FName Id) const;
    // Index into Actives of the active in Slot, or INDEX_NONE.
    int32 ActiveInSlot(uint8 Slot) const;
    const FLDCardInstance* FindCard(uint16 Serial) const;
    FLDCardInstance* FindCard(uint16 Serial);
    // Sum of StatPoints; false on a negative count or an overflow.
    bool SpentPoints(int64& Out) const;
};

// Spec §6.4: the current card offer. Options are fixed until the offer is taken, skipped or rerolled (a reroll keeps the
// whole offer); Rerolls counts this ordinal's rerolls (its seed index).
struct FLDCardOfferState
{
    FGuid OfferId;
    uint16 Ordinal = 0;
    // The contender's level when the offer was drawn (the page names a level-up batch by it).
    uint8 Level = 0;
    ELDCardOfferSource Source = ELDCardOfferSource::None;
    TArray<FName> Options;
    uint64 Revision = 0;
    uint32 Rerolls = 0;
};

// Spec §3.13: one rest shop slot of the current stock.
struct FLDShopSlot
{
    ELDShopItemKind Kind = ELDShopItemKind::None;
    FName Definition;
    bool bSold = false;
};

// The contender's rest shop: the current stock (SHOP.CardSlots cards), drawn at every mid-match rest
// start and by each refresh; Refreshes counts this rest's refreshes (the price rises with them), Stocks every stock of the
// match (its seed index). Revision advances with every restock and purchase.
struct FLDShopState
{
    bool bStocked = false;
    uint64 Revision = 0;
    TArray<FLDShopSlot> Slots;
    int32 Refreshes = 0;
    uint32 Stocks = 0;
};

struct FLDProgressionState
{
    int64 CumulativeXP = 0;
    uint64 Revision = 1;
    // Spec §6.4 card offer queue: the sources of the earned and unresolved offers, head first; CardOffersEarned numbers them
    // (the head's ordinal is CardOffersEarned - CardQueue.Num() + 1).
    TArray<ELDCardOfferSource> CardQueue;
    uint16 CardOffersEarned = 0;
    TOptional<FLDCardOfferState> CardOffer;
    // The banked offers behind the head, drawn when they are queued so every batch shows at once: BankedOffers[i] is
    // CardQueue[i + 1]. Any of them can be picked, skipped or rerolled like the head; one resolving leaves the others in order.
    TArray<FLDCardOfferState> BankedOffers;
    uint64 LastCardOfferRevision = 0;
    // CARDS.FreeRerolls at match start plus CARDS.RerollsPerRest at each mid-match rest, and the ones used.
    int32 CardRerollsGranted = 0;
    int32 CardRerollsUsed = 0;
    // The 打法族 taken by the first pick of a brawl (FLDBrawlBuild::Families); None otherwise.
    FName Family;
    // #198 G: every field reward received, oldest first.
    TArray<FLDFieldRewardView> FieldRewards;
    // Spec §3.13 the rest shop.
    FLDShopState Shop;
    // Contender kills rewarded in each field segment: the first REWARD.KillPointsPerSegment pay one stat point each.
    uint8 PvPKillsInSegment[4] = {};
    // Phase 2D: the raw event points received in each timed field segment, the running total the event point soft cap
    // (FIELD.EventPointSoftCap) reads.
    int64 EventPointsInSegment[4] = {};
};

namespace LDProgression
{
    // The outlet for unused cards: a library card sells for CARDS.SellPoints stat points; CardTradeCount of them (the
    // 三换一 trade, named by its count) trade for one build-card offer.
    inline constexpr int32 CardTradeCount = 3;

    struct FRewardAmounts
    {
        int64 XP = 0;
    };

    struct FExperienceChange
    {
        int64 NewXP = 0;
        uint8 LevelBefore = 0;
        uint8 LevelAfter = 0;
    };

    // Where the match is for a build command (ALDGameMode::ReadBuildStage): Live on the timed fields; FinalField in the showdown; Rest in a rest
    // build window; RestLocked in the return countdown, which closes only the shop and the respec; Closed otherwise
    // (results and every other phase).
    // The VFX test field permits live loadout edits without offering rest-only services.
    // 淫人王 (StageForBrawl): BrawlPick is the pick window, where everything but the shop and the respec is open; BrawlFight
    // is every other stage of a running brawl, where the build is closed (BrawlFight).
    enum class EMatchStage : uint8 { Live, Rest, RestLocked, Closed, VFXTestField, FinalField, BrawlPick, BrawlFight };

    // The server's view of one contender when a build command commits.
    struct FBuildContext
    {
        EMatchStage Stage = EMatchStage::Closed;
        ELDLifePhase LifePhase = ELDLifePhase::Unspawned;
    };

    // True unless Id is a skill card and none of Build's currently learned skills can host it (an element build card may
    // take the body instead).
    LOCKDOWN_API bool HasValidSkillHost(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id);

    // Whether the body takes Id (CheckInstall without the capacity, which a replace frees).
    LOCKDOWN_API bool FitsBody(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id);
    // A mechanism build card, the first slot of a rest's mechanism offer (RestMechanism): it displaces, creates, adds an
    // element, gains for its caster or moves its caster (dash, leap, backstep), or it is a tactical guard or rebound
    // (guard_rebound, reflect_stance, control_guard, push_rebound; Phase 4 P4-A).
    LOCKDOWN_API bool IsMechanismBuild(const FLDDemoCardDefinition& Card);

    // Context is inside a rest build window, where the rest-only services and rebuilds are allowed.
    LOCKDOWN_API bool IsRestWindow(const FBuildContext& Context);
    // The stage a client or the AI reads from the public match view: the same rule as ALDGameMode::ReadBuildStage.
    LOCKDOWN_API EMatchStage StageForPublic(ELDMatchPhase Phase, const FLDTimelineView& Timeline);
    // The stage of a running brawl (FLDBrawlBoardView::Stage, ALDBrawlGameMode::EStage): the server, the HUD and the AI read it.
    LOCKDOWN_API EMatchStage StageForBrawl(uint8 BoardStage);

    // Highest level whose cumulative threshold XP has reached; thresholds are strictly increasing from 0.
    LOCKDOWN_API ELDGrowthReason LevelForXP(const FLDDemoProgressionDefinition& Progression, int64 XP, uint8& OutLevel);
    // XP is cumulative int64 and keeps accumulating past the top level; CurrentLevel must follow CurrentXP.
    LOCKDOWN_API ELDGrowthReason PlanExperience(const FLDDemoProgressionDefinition& Progression, int64 CurrentXP,
        uint8 CurrentLevel, int64 Grant, FExperienceChange& Out);
    // REWARD.LevelGapXP: BaseXP scaled by the clamped level-gap factor, rounded down.
    LOCKDOWN_API ELDGrowthReason LevelGapXP(const FLDDemoContentParameters& Parameters, int64 BaseXP, uint8 KillerLevel,
        uint8 VictimLevel, int64& Out);
    // Review1-C 温和逆风追赶: how many whole levels Level stands below the median of Levels (the levels of the contenders in
    // the match, Level's own among them; an even count takes the mean of the middle two); 0 at or above it.
    LOCKDOWN_API int32 LevelsBehindMedian(uint8 Level, TConstArrayView<uint8> Levels);
    // The final's AI level floor: the highest contender level - 2, never below 1 nor above the cap. FloorTopUpXP is the exact
    // XP a contender at CumulativeXP needs to reach FloorLevel; 0 at or above it (or for a threshold the content lacks).
    LOCKDOWN_API int32 ShowdownFloorLevel(const FLDDemoProgressionDefinition& Progression, int32 MaxContenderLevel);
    LOCKDOWN_API int64 FloorTopUpXP(const FLDDemoProgressionDefinition& Progression, int32 FloorLevel, uint8 Level, int64 CumulativeXP);
    // The catch-up XP share in bp for a contender LevelsBehind levels below the median: 0 under REWARD.CatchupXPMinLevelGap,
    // else REWARD.CatchupXPRatioPerLevel for that gap and each level past it, capped at REWARD.CatchupXPRatioMax.
    LOCKDOWN_API int64 CatchupXPBp(const FLDDemoContentParameters& Parameters, int32 LevelsBehind);
    // REWARD.PlayerXP at the frozen victim level.
    LOCKDOWN_API ELDGrowthReason ContenderKillReward(const FLDDemoContentParameters& Parameters, uint8 MaxLevel,
        uint8 VictimLevel, FRewardAmounts& Out);
    // CAMP.<tier>.RewardXP of the monster definition, once per member life. #97: the XP grows with the stage that life
    // spawned with (Development/LDCampGrowth.h). The Boss only takes stage 0.
    LOCKDOWN_API ELDGrowthReason MonsterKillReward(const FLDDemoContentSnapshot& Catalog, FName MonsterId, uint8 Stage,
        FRewardAmounts& Out);

    // Points earned by a contender at Level with cumulative XP: GROWTH.OpeningPoints, GROWTH.PointsPerLevel for every level
    // crossed, at the top level GROWTH.MaxLevelPoints for every overflow step past its threshold (OverflowGrants).
    LOCKDOWN_API ELDGrowthReason EarnedPoints(const FLDDemoContentDefinitions& Content, uint8 Level, int64 XP, int64& Out);
    // Phase 2D overflow ladder: the k-th grant (1-based) needs FirstXP + (k - 1) x StepXP more XP than the one before
    // (1,500 / 3,000 / 4,500 ...). OverflowStepStartXP: the overflow XP at which grant Grant + 1's step starts (0 for the
    // first, saturating). OverflowGrants: how many grants OverflowXP past the top threshold has paid.
    LOCKDOWN_API int64 OverflowStepStartXP(int64 FirstXP, int64 StepXP, int64 Grant);
    LOCKDOWN_API int64 OverflowGrants(int64 FirstXP, int64 StepXP, int64 OverflowXP);
    // Phase 2D event point soft cap (FIELD.EventPointSoftCap / EventPointOverflowRatio): the points a contender keeps of Raw
    // more event points in a segment where it already received Before raw ones; past Cap the running total pays OverBp of
    // itself, rounded down over the total.
    LOCKDOWN_API int64 CapEventPoints(int64 Before, int64 Raw, int64 Cap, int64 OverBp);
    // The soft cap's segment of a field reward: a timed field segment (0..), NoFieldSegment (no segment: paid uncapped), or
    // FieldSegmentNow (the segment the timeline is in when the reward is prepared). A reward owed across boundaries carries
    // the segment it was earned in, so its retry counts against that segment's ledger.
    inline constexpr int32 NoFieldSegment = INDEX_NONE;
    inline constexpr int32 FieldSegmentNow = -2;
    // Earned (with the awarded points) minus allocated and minus what the shop took; AuthorityFault when they exceed what was
    // earned.
    LOCKDOWN_API ELDGrowthReason UnspentPoints(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int64 XP,
        int64& Out);
    // The level-1 build of a match start: Q holds its default delivery; no cards or allocated points.
    LOCKDOWN_API FLDGrowthBuild StartBuild(const FLDDemoContentDefinitions& Content, uint8 InitialSlots = 1);
    // Actives by slot and cards by serial, the order ValidateBuild requires.
    LOCKDOWN_API void NormalizeBuild(FLDGrowthBuild& Build);
    // Build has the shape this catalog allows: one point count per stat, at most one crafted delivery per unlocked slot (its
    // own slot's row), and known cards with
    // distinct serials below NextCardSerial, sorted, each installed on a target of its form (CardTargetReason), no more installed
    // than CardCapacity of its level.
    LOCKDOWN_API ELDGrowthReason ValidateBuild(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // Whether Context may change the build now: in a rest or the final field alive or dead, on a timed field (Live) only in
    // the death wait (FieldBuild for a living contender), in a brawl only in the pick window (BrawlFight). PhaseClosed or
    // LifePhaseChanged otherwise.
    LOCKDOWN_API ELDGrowthReason LearnGate(const FBuildContext& Context);
    // The legality matrix of one command kind (GROWTH_TRANSACTIONS). AllocatePoints is open in Live, Rest and RestLocked,
    // alive or dead; SetDelivery, SetNonAttack and the card commands follow LearnGate. The rest shop and Respec keep the rest window:
    // NotRestWindow on a timed field, BuildLocked in RestLocked and Dead for a dead rest contender. FinalField opens all
    // active build and shop commands, including during respawn waits. Closed: PhaseClosed. The retired
    // kinds (the fixed actives' offers, blueprints and ranks) are CommandRetired.
    LOCKDOWN_API ELDGrowthReason CommandGate(ELDBuildCommandKind Kind, const FBuildContext& Context);

    // ---- Crafted deliveries (COMBAT_AND_GROWTH 白板技能合成) ----
    // A crafted delivery row craft_<q|w|e>_<delivery> belongs to one slot; the slot, not the delivery, is the skill. The rows
    // of a slot share its cooldown family, so changing the slot's delivery keeps its cooldown.

    // The slot 0..2 a crafted row belongs to; INDEX_NONE for an unknown native id.
    LOCKDOWN_API int32 CraftedSlot(const FLDDemoAbilityDefinition& Ability);
    // The crafted row of Slot whose delivery is Mode (GroundPoint, DirectionProjectile, Unit or Self); None when there is none.
    LOCKDOWN_API FName CraftedRow(const FLDDemoContentDefinitions& Content, uint8 Slot, ELDDemoTargetMode Mode);
    // The delivery a slot holds by default: Q targeted, W ground, E directional.
    LOCKDOWN_API FName DefaultDelivery(const FLDDemoContentDefinitions& Content, uint8 Slot);
    // The open slots of Build (its SlotCount, at most progression.active_slots).
    LOCKDOWN_API uint8 UnlockedSlots(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // Every open slot without a delivery takes its DefaultDelivery (match start and each rest that opens a slot);
    // DataInvalid when the catalog has none for it.
    LOCKDOWN_API ELDGrowthReason OpenSlots(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build);
    // SetDelivery: the crafted row Delivery (which must belong to Slot) into Slot. The slot is empty and unlocked, or holds
    // another crafted row: that row leaves (OutReplaced) and every card on it that the new delivery can carry moves over, the
    // rest back to the library (OutReclaimed). InvalidRequest for a slot outside 0..2, InvalidOption for another slot's row
    // or the row already there, SlotLocked for an empty locked slot.
    LOCKDOWN_API ELDGrowthReason ApplySetDelivery(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint8 Slot, FName Delivery, const FBuildContext& Context, FLDGrowthBuild& Out, FName& OutReplaced,
        TArray<uint16>& OutReclaimed);
    // ApplySetDelivery's swap itself, without its build check and command gate: what the slot, its cards and the library
    // become (the delivery picker and the opponent read it before asking). The same reasons after the gate.
    LOCKDOWN_API ELDGrowthReason SwapSlotDelivery(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint8 Slot, FName Delivery, FLDGrowthBuild& Out, FName& OutReplaced, TArray<uint16>& OutReclaimed);
    // SetNonAttack: Slot's toggle to bNonAttack (the same gate as SetDelivery). To 非攻击, the cards on the slot's skill that
    // require the damage term go back to the library, from the last one that followed (OutReclaimed); back to 攻击 nothing is
    // reclaimed (a cost past the bar folds into cooldown, LDSkillCraft::FoldOverBar). InvalidRequest for a slot outside 0..2,
    // SlotLocked for a locked slot, InvalidOption when the slot already holds that toggle.
    LOCKDOWN_API ELDGrowthReason ApplySetNonAttack(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint8 Slot, bool bNonAttack, const FBuildContext& Context, FLDGrowthBuild& Out, TArray<uint16>& OutReclaimed);
    // Whether the learned skill Active of Build sits in a 非攻击 slot.
    LOCKDOWN_API bool IsNonAttack(const FLDGrowthBuild& Build, FName Active);

    // Unspent points allocated across the stats in one step: one count per stat (design order) summing to at least one and at
    // most the unspent points (NotEnoughPoints), gated by CommandGate.
    LOCKDOWN_API ELDGrowthReason ApplyAllocation(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        int64 XP, const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out);

    // ---- Workshop rebuilds (#198 §4.4/§5), open in a rest window or the final field; none changes Revision ----

    // Allocated stat points back to the unspent ones: every one with empty PointCounts, else PointCounts[i] of stat i (design
    // order, each at most what it holds, at least one in all; the workshop's single-point refund). NotRestWindow outside a
    // rest window or the final field (on timed fields points only go in), NothingToRespec when nothing (or less than asked) is allocated,
    // InvalidRequest for a malformed count list.
    LOCKDOWN_API ELDGrowthReason ApplyRespec(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current, int64 XP,
        const TArray<uint8>& PointCounts, const FBuildContext& Context, FLDGrowthBuild& Out, int64& OutRefunded);

    // ---- Cards (spec §6) ----

    // Whether a card may be installed, uninstalled or rebound now: LearnGate.
    LOCKDOWN_API ELDGrowthReason InstallGate(const FBuildContext& Context);

    // Workshop capacity at Level: CARDS.CapacityBase + floor((Level - 1) / CARDS.LevelsPerSlot); 0 for a broken table.
    LOCKDOWN_API int32 CardCapacity(const FLDDemoContentParameters& Parameters, uint8 Level);
    // Installed cards: each takes one place of the shared workshop capacity.
    LOCKDOWN_API int32 InstalledCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // The ELDCardVocab bits of the build: its installed cards and learned skills.
    LOCKDOWN_API uint32 BuildVocab(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build);
    // Whether Target is a legal install of the card Id on Build: its form's target kind, a learned skill for a skill card (of a
    // delivery the card names and one that controls when it asks for that), and one of its element choices exactly when it
    // offers them (InvalidTarget otherwise).
    LOCKDOWN_API ELDGrowthReason CardTargetReason(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
        const FLDCardTarget& Target);
    // The one install rule the server (ApplyInstallCard), the HUD preview and drops, and the AI share: why an install of
    // card Id on Target would be refused, in this order. Target: CardTargetReason refuses it (Delivery when it is a build card
    // whose crafted host's delivery cannot carry its payload, LDSkillCraft::Fits). On a crafted skill, with every card on it
    // plus this one: MissingTerms (MissingTerms: the ELDSkillClause bits the offending card requires that no card or the
    // blank provides; Broken: a card already there that this one leaves without its terms, None when it is this card) when
    // LDSkillCraft::Legal refuses the set. Full past the shared capacity. Product decision 2026-12: nothing else refuses a
    // card whose prerequisites hold: copies of any card stack, any cards share a skill (no exclusive key or exclusion), a
    // composed cost past the bar folds into cooldown (LDSkillCraft::FoldOverBar; CostP2 reports the cost before the fold), a
    // health cost is held at LDSkillCraft::MaxCastHealthBp and a stacked term at its domain. Serial (an owned copy) leaves its
    // place first, so a move or a re-target counts only once. Reason: what the server returns (None when it Fits).
    // SlotFull and AmpFull: a ruleset's limits of one place (FLDBrawlBuild::SlotCaps, AmpsPerSkill), off in the classic match.
    enum class EInstallFit : uint8 { Fits, Target, Delivery, MissingTerms, Full, SlotFull, AmpFull };
    // The place takes the card once a card leaves it (or the workshop): what a replace frees.
    inline bool IsRoomShort(EInstallFit Fit) { return Fit == EInstallFit::Full || Fit == EInstallFit::SlotFull || Fit == EInstallFit::AmpFull; }
    struct FInstallCheck
    {
        EInstallFit Fit = EInstallFit::Fits;
        ELDGrowthReason Reason = ELDGrowthReason::None;
        uint16 MissingTerms = 0;
        // The self move the offending card misses is a dash or a leap (LDSkillCraft::NeedsRam): a recoil does not carry it.
        bool bNeedsRam = false;
        // The offending card is paid with the skill's momentum cost (梭哈) and the skill costs none (LDSkillCraft::CostsNothing).
        bool bNoCost = false;
        FName Broken;
        // The composed momentum cost with the card on the skill, before the part past the bar folds into cooldown (0 off a
        // skill, or before the cost is reached).
        int64 CostP2 = 0;
        // SlotFull, AmpFull: what the place holds and its limit.
        int32 Held = 0, Limit = 0;
    };
    LOCKDOWN_API FInstallCheck CheckInstall(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
        const FLDCardTarget& Target, uint16 Serial = 0);
    // The place a picked card goes when the picker names none: its form's only place, or for a skill card the learned skill it
    // suits best (shared vocabulary with the delivery counts double, with the build cards already there once; ties go to the
    // skill holding fewer build cards, then Q/W/E order);
    // a Y25 card takes its first element. False when no legal place exists now (a skill card without a learned skill).
    LOCKDOWN_API bool DefaultCardTarget(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Id,
        FLDCardTarget& Out);
    // Up to Size distinct cards (CardOfferSize of the offer's source), deterministic in Seed, each a legal card (a build card
    // only when a learned skill takes it, CheckInstall with the capacity aside), weighted per slot (spec §4.4): the first by
    // synergy (a build card: the clauses and vocabulary keys it shares with what its best host already provides; a passive: the
    // keys it shares with the build), the second by novelty (a build card: the clauses no learned skill provides and the keys
    // the build lacks that it adds; a passive: those keys), each point adding CARDS.OfferScoreWeight to 10000; the rest by
    // CardDrawWeight. The Rerolls-th reroll of the offer keeps (CARDS.RerollWeightFade - Rerolls) / RerollWeightFade of
    // every bonus, none from the RerollWeightFade-th on.
    // A card's weight in a draw for Build: 0 for a card no learned skill can host; else 10000 (every card draws alike),
    // VocabWeight for one shared vocabulary key, 1.5x that for two or more.
    LOCKDOWN_API int64 CardDrawWeight(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDDemoCardDefinition& Card, uint32 Vocab, int64 VocabWeightBp);
    LOCKDOWN_API ELDGrowthReason DrawCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Size,
        uint64 Seed, uint32 Rerolls, TArray<FName>& Out);
    // Every card DrawCardOffer may offer Build and its weight in Slot (0-based; from 2 on every later slot) on the Rerolls-th
    // reroll of an offer.
    LOCKDOWN_API ELDGrowthReason CardOfferWeights(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, int32 Slot,
        uint32 Rerolls, TMap<FName, int64>& Out);
    // The offer of Source, from passive and build cards only: BuildCard, BossBuildCard and Rest up to their size of build cards
    // a learned skill can carry (fewer when fewer can); ElementCard and RestMechanism one element or mechanism build card first,
    // then build cards; the ordinary draw when no build card can be carried; otherwise the ordinary draw at the source's size.
    LOCKDOWN_API ELDGrowthReason DrawCardOfferForSource(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        ELDCardOfferSource Source, uint64 Seed, uint32 Rerolls, TArray<FName>& Out, FName Family = NAME_None);
    // The first offer of a match: Opening, or BrawlFamily when the ruleset has families.
    LOCKDOWN_API ELDCardOfferSource OpeningSource(const FLDDemoContentDefinitions& Content);
    // Whether one more copy of Card completes a recipe (配方) of a learned skill that takes it, or of the body ("差这一张").
    // A brawl offer weighs such a card double.
    LOCKDOWN_API bool CompletesRecipe(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, FName Card);
    // Takes a brawl family: its three deliveries, its core card (received as OfferOrdinal and installed on its default place)
    // and the family itself on Progression. No gate: ApplyPickCard asks CommandGate first, the match start needs none.
    LOCKDOWN_API ELDGrowthReason TakeBrawlFamily(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDBrawlFamily& Family, uint16 OfferOrdinal, FLDGrowthBuild& Out, FLDProgressionState& Progression, uint16& OutSerial,
        bool& bOutInstalled);
    // An opponent's family at the match start: TakeBrawlFamily, resolving its waiting BrawlFamily offer.
    LOCKDOWN_API ELDGrowthReason StartBrawlFamily(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, FName Family, FLDGrowthBuild& Out, FLDProgressionState& OutProgression);
    // Private random material of one card offer ordinal and its Reroll-th reroll.
    LOCKDOWN_API uint64 CardOfferSeed(const FGuid& MatchSecret, const FGuid& Contender, uint16 Ordinal, uint32 Reroll);
    // Count more offers of Source join the queue; OutFirst..OutLast are their ordinals. CapacityExceeded past the uint16 range.
    LOCKDOWN_API ELDGrowthReason QueueCardOffers(FLDProgressionState& Progression, ELDCardOfferSource Source, int32 Count,
        uint16& OutFirst, uint16& OutLast);
    // Draws every queued offer not drawn yet: the head when none is current (the first banked one moves up instead when there
    // is one), then each banked offer behind it (bOutDrawn when any was); each takes the next card offer revision.
    LOCKDOWN_API ELDGrowthReason RefreshCardOffer(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool& bOutDrawn);
    // The drawn offer OfferId names (the head or a banked one); null for none.
    LOCKDOWN_API const FLDCardOfferState* FindCardOffer(const FLDProgressionState& Progression, const FGuid& OfferId);
    LOCKDOWN_API int32 CardRerollsLeft(const FLDProgressionState& Progression);
    // A new card of definition Id in the library (OfferOrdinal 0 for DEV); OutSerial is its serial.
    LOCKDOWN_API ELDGrowthReason ReceiveCard(const FLDDemoContentDefinitions& Content, FLDGrowthBuild& Build, FName Id,
        uint16 OfferOrdinal, uint16& OutSerial);

    struct FCardPickOutcome
    {
        uint16 Serial = 0;
        bool bInstalled = false;
        // Stored after bInstallIfPossible: why it was not installed; None when not asked.
        ELDGrowthReason StoredReason = ELDGrowthReason::None;
    };
    // PickCard: Option of the current offer OfferId goes to the library (installed on Target in the same commit when asked,
    // legal and a slot is free); the offer resolves. NoCardOffer, NotInOffer.
    LOCKDOWN_API ELDGrowthReason ApplyPickCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, const FGuid& OfferId, FName Option, bool bInstallIfPossible, const FLDCardTarget& Target,
        const FBuildContext& Context, FLDGrowthBuild& Out, FLDProgressionState& OutProgression, FCardPickOutcome& Outcome);
    // SkipCards: the current offer resolves without a card and awards CARDS.SkipPoints stat points. NoCardOffer.
    LOCKDOWN_API ELDGrowthReason ApplySkipCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDProgressionState& Progression, const FGuid& OfferId, const FBuildContext& Context, FLDGrowthBuild& OutBuild,
        FLDProgressionState& OutProgression);
    // RerollCards: one reroll spent and the whole offer redrawn (new OfferId and revision). NoCardOffer,
    // NoReroll.
    LOCKDOWN_API ELDGrowthReason ApplyRerollCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDProgressionState& Progression, const FGuid& OfferId, const FGuid& MatchSecret, const FGuid& Contender,
        const FBuildContext& Context, FLDProgressionState& OutProgression);
    // InstallCard: the owned card Serial onto Target. NotOwned, AlreadyInstalled, InvalidTarget, WorkshopFull. A non-zero
    // Replacing (another installed card) goes back to the library in the same commit and frees its slot (OutUninstalled).
    LOCKDOWN_API ELDGrowthReason ApplyInstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint16 Serial, const FLDCardTarget& Target, const FBuildContext& Context, FLDGrowthBuild& Out, uint16 Replacing = 0,
        TArray<uint16>* OutUninstalled = nullptr);
    // UninstallCard: the installed card back to the library. NotOwned, NotInstalled.
    LOCKDOWN_API ELDGrowthReason ApplyUninstallCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        uint16 Serial, const FBuildContext& Context, FLDGrowthBuild& Out);
    // SellCard: one or more distinct library cards leave the build for CARDS.SellPoints awarded points each.
    // InvalidRequest (none or a repeat), NotOwned, AlreadyInstalled.
    LOCKDOWN_API ELDGrowthReason ApplySellCard(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const TArray<uint16>& Serials, const FBuildContext& Context, FLDGrowthBuild& Out);
    // Undo (spec §3.13): reverts Current.Undo while it holds the life Life and the shop stock it was made in and the reverted
    // command's own gate still admits it. A shelf card bought leaves the library (still uninstalled), its price returns and its
    // slot is for sale again (that shop revision only); cards sold come back with their serials and the points they paid leave
    // the unspent ones. A build-card offer bought and a trade are never recorded, so never reverted.
    // NothingToUndo, NotOwned, AlreadyInstalled, NotEnoughPoints (the sale's points are spent), the reverted kind's gate.
    LOCKDOWN_API ELDGrowthReason ApplyUndo(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, uint32 Life, const FBuildContext& Context, FLDGrowthBuild& Out,
        FLDProgressionState& OutProgression);
    // TradeCards: CardTradeCount distinct library cards leave the build and one BuildCard offer is queued.
    // InvalidRequest (wrong count or a repeat), NotOwned, AlreadyInstalled.
    LOCKDOWN_API ELDGrowthReason ApplyTradeCards(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, const TArray<uint16>& Serials, const FBuildContext& Context, FLDGrowthBuild& Out,
        FLDProgressionState& OutProgression);

    // ---- The rest shop (spec §3.13): prices in stat points ----

    // A fresh shelf for Build: SHOP.CardSlots distinct cards, the first SHOP.VocabCardSlots weighted SHOP.VocabWeight for a card sharing
    // the build's vocabulary, the rest uniform; deterministic in Seed.
    LOCKDOWN_API ELDGrowthReason DrawShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build, uint64 Seed,
        TArray<FLDShopSlot>& Out);
    LOCKDOWN_API uint64 ShopSeed(const FGuid& MatchSecret, const FGuid& Contender, uint32 Stock);

    // ---- Element drops: a chance (ELEMENT.*DropChance) of one ElementCard offer ----

    // The seed of one element drop chance: the match secret, the contender and the event's own key (a level, a death, a reward).
    LOCKDOWN_API uint64 ElementDropSeed(const FGuid& MatchSecret, const FGuid& Contender, uint64 Key);
    // Whether a ChanceBp (0..10000) chance hits for Seed.
    LOCKDOWN_API bool ElementDropHits(uint64 Seed, int64 ChanceBp);
    // The levels in (Before, After] that queue no card offer (CARDS.OfferEveryLevels does not divide them): each rolls
    // ELEMENT.LevelDropChance.
    LOCKDOWN_API TArray<int32> ElementDropLevels(const FLDDemoCardParameters& Cards, int32 Before, int32 After);
    // Draws the next stock into Progression.Shop; bRestStart resets the rest's refresh count (every
    // mid-match rest start).
    LOCKDOWN_API ELDGrowthReason StockShop(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        FLDProgressionState& Progression, const FGuid& MatchSecret, const FGuid& Contender, bool bRestStart);
    // SHOP.RefreshPrice + SHOP.RefreshStep per refresh already made this rest (0 when free, also on a sale day).
    LOCKDOWN_API int32 ShopRefreshPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop);
    // The price of a shelf item of Kind (and the build-card offer, ShopBuildCardPrice) in Shop (sale day halves it, rounded up).
    LOCKDOWN_API int32 ShopPrice(const FLDDemoContentParameters& Parameters, ELDShopItemKind Kind, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopCardPrice(const FLDDemoContentDefinitions& Content, FName CardId, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopSlotPrice(const FLDDemoContentDefinitions& Content, const FLDShopSlot& Slot, const FLDShopState& Shop);
    LOCKDOWN_API int32 ShopBuildCardPrice(const FLDDemoContentParameters& Parameters, const FLDShopState& Shop);

    // What a shop purchase gave.
    struct FShopOutcome
    {
        int32 PointsPaid = 0;
        ELDShopItemKind Kind = ELDShopItemKind::None;
        FName Definition;
        uint16 CardSerial = 0;
    };
    // ShopBuy: Slot of the current stock (Revision) or one build-card offer (FLDBuildCommand::ShopSkillPointSlot, at most
    // SHOP.SkillPointMaxPerMatch per match). A card goes to the library, the build-card item queues one BuildCard offer
    // (OutProgression). CommandGate(ShopBuy) reasons; NoShop before the first stock, ShopStale, ShopSoldOut, BuildCardLimit,
    // NotEnoughPoints (the unspent stat points pay).
    LOCKDOWN_API ELDGrowthReason ApplyShopBuy(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Current,
        const FLDProgressionState& Progression, uint8 Slot, uint64 Revision, const FBuildContext& Context, FLDGrowthBuild& Out,
        FLDProgressionState& OutProgression, FShopOutcome& Outcome);
    // ShopRefresh: pays ShopRefreshPrice stat points and draws a new stock. NoShop, ShopStale, NotEnoughPoints.
    LOCKDOWN_API ELDGrowthReason ApplyShopRefresh(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        const FLDProgressionState& Progression, uint64 Revision, const FGuid& MatchSecret, const FGuid& Contender,
        const FBuildContext& Context, FLDGrowthBuild& OutBuild, FLDProgressionState& OutProgression, int32& OutPaid);

    // ---- Field rewards (spec §6.4, outer parameters §5) ----

    // The growth state an FLDProgressionView publishes, as a build (level, allocated stats, actives and cards with their
    // install targets), so a client or the AI evaluates installs with the server's own rules. Revision and the shop's bought
    // counts are copied; nothing else is invented.
    LOCKDOWN_API FLDGrowthBuild BuildFromView(const FLDDemoContentDefinitions& Content, const FLDProgressionView& View);
    // The complete Combat input for a growth build, including whether the selected final rule still has its source.
    LOCKDOWN_API FLDBuildProjectionInput CombatProjectionInput(const FLDDemoContentDefinitions* Content, const FLDGrowthBuild& Build);
    // What one field reward's build part gives (decided before anything installs).
    struct FFieldGrant
    {
        ELDFieldRewardResult Result = ELDFieldRewardResult::None;
        // CardOffer: the source the queued offer carries (its size).
        ELDCardOfferSource OfferSource = ELDCardOfferSource::FieldReward;
        // Points: the attribute points the reward adds to the awarded ones (after the Phase 2D event point soft cap; zero
        // when the cap kept none), and RawPoints what the event paid before that cap.
        int64 Points = 0;
        int64 RawPoints = 0;
    };
    // The number of cards an offer of Source shows: CARDS.OfferSize, or a P6 source's own size.
    // Card offers queued by levelling from Before to After: one per level crossed that CARDS.OfferEveryLevels divides.
    LOCKDOWN_API int32 LevelUpCardOffers(const FLDDemoCardParameters& Cards, int32 Before, int32 After);
    // The sources of every offer levelling from Before to After queues, in order: one LevelUp offer per level crossed that
    // CARDS.OfferEveryLevels divides.
    LOCKDOWN_API TArray<ELDCardOfferSource> LevelUpOfferSources(const FLDDemoContentParameters& Parameters, int32 Before, int32 After);
    LOCKDOWN_API int32 CardOfferSize(const FLDDemoContentParameters& Parameters, ELDCardOfferSource Source);
    // Kind's build part for Build: one card offer of the kind's source (BuildDraw, HighMarker and CardOffer the ordinary
    // field reward offer). DataInvalid for None.
    // For the arena PointScale is the distinct entrants locked at close; for other rewards it multiplies points.
    LOCKDOWN_API ELDGrowthReason DrawFieldReward(const FLDDemoContentDefinitions& Content, const FLDGrowthBuild& Build,
        ELDFieldRewardKind Kind, uint64 Seed, FFieldGrant& Out, int32 PointScale = 1);
    // Private per-event random material of one recipient's field reward.
    LOCKDOWN_API uint64 FieldRewardSeed(const FGuid& MatchSecret, const FGuid& Contender, FName Event, uint64 Serial);
    // Installs one drawn field grant on Build/Progression (Revision untouched) and records it in Progression.FieldRewards: a
    // card offer as one more queued offer. DataInvalid for an empty grant.
    LOCKDOWN_API ELDGrowthReason ApplyFieldGrant(const FLDDemoContentDefinitions& Content, const FFieldGrant& Grant, FName Event,
        uint64 Serial, int64 XP, FLDGrowthBuild& Build, FLDProgressionState& Progression);
}
