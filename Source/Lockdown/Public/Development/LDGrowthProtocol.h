#pragma once

#include "CoreMinimal.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Development/LDDemoContentDefinitions.h"
#include "LDGrowthProtocol.generated.h"

// Growth protocol (GROWTH_TRANSACTIONS). Client-sent enums are decoded by an explicit whitelist; unknown values are
// rejected, never clamped to a neighbouring meaning. Retired values (the #144 shop family and trade reasons, the #198
// three-card choice family, rerolls and replacements) are never reused.

// Retired: 1 the three-card Choice family (#198), 2 the shop family (#144).
UENUM()
enum class ELDGrowthFamily : uint8 { None = 0, Build = 3 };

UENUM()
enum class ELDAdmissionStatus : uint8 { None = 0, AcceptedPending = 1, Final = 2, AdmissionRejected = 3 };

UENUM()
enum class ELDReceiptOutcome : uint8 { None = 0, Applied = 1, Rejected = 2 };

UENUM()
enum class ELDReceiptLookup : uint8 { None = 0, Pending = 1, Final = 2, NotFound = 3, ReceiptExpired = 4, InvalidContext = 5 };

// Build commands: allocate unspent points across the stats, change a slot's crafted delivery or its 攻击/非攻击 toggle; take, skip or reroll the current
// card offer and install or uninstall an owned card (spec §6). In a rest window also the rest shop (buy a shelf item or a
// build-card offer, refresh the shelf) and the respec of the allocated points.
UENUM()
enum class ELDBuildCommandKind : uint8
{
    // 10-13, 24 and 25 (the #198 component commands) and 20 (the skill merchant's BuyNpcOffer) are retired and never reused.
    None = 0, AllocatePoints = 3,
    Respec = 21,
    // Retired with the fixed actives (their offers, blueprints and ranks) and the final mods (FinalMod): always refused
    // (CommandRetired), never reused. Kept decodable so a stale client gets that reason.
    FinalMod = 27,
    ActiveChoice = 1, LearnBlueprint = 2, ReplaceActive = 22, ForgetActive = 23, SkipActiveOffer = 26, RankUpSkill = 28,
    SellBlueprint = 29,
    // Spec §6.4: take one card of the current offer (installed in the same commit when a legal target was named and a slot
    // is free), skip the offer, reroll it; install or uninstall an owned card. 33 is retired.
    PickCard = 30, SkipCards = 31, RerollCards = 32, InstallCard = 34, UninstallCard = 35,
    // Spec §3.13 rest shop (paid in stat points): buy shelf slot Slot (or a build-card offer, Slot ShopSkillPointSlot), refresh the
    // shelf. 38 (the card sale) and 39 (the pick ticket) are retired.
    ShopBuy = 36, ShopRefresh = 37,
    // Put the crafted delivery row Option (craft_<slot>_<delivery>) into Slot 0..2 (LDProgression::ApplySetDelivery).
    SetDelivery = 40,
    // The outlet for unused cards, where cards are installed: sell the library cards Serials for
    // CARDS.SellPoints stat points each; trade LDProgression::CardTradeCount library cards (Serials) for one
    // build-card offer.
    SellCard = 41, TradeCards = 42,
    // Set Slot 0..2 to 非攻击 (bNonAttack) or back to 攻击 (LDProgression::ApplySetNonAttack).
    SetNonAttack = 43,
    // Revert the last ShopBuy of a shelf card or the last SellCard (LDProgression::ApplyUndo); names nothing.
    Undo = 44
};

// What one rest shop slot holds (spec §3.13). 1 (a skill) is retired.
UENUM()
enum class ELDShopItemKind : uint8 { None = 0, Card = 2 };

// Spec §6.1: where an installed card sits: one learned Q/W/E skill (by id), the D dash or the body (which carries the basic
// attack). 1 (the former basic place) is retired.
UENUM()
enum class ELDCardTargetKind : uint8 { None = 0, Skill = 2, Dash = 3, Body = 4 };

// What filled one card offer slot of the queue (spec §6.4): the R0 opening offer, a level-up, or a field reward (an
// airdrop or the Boss build draw, an elite camp marker).
UENUM()
// Spec §10.3/§11.2/§11.3 (P6): the mid-field objectives, lockers, the dealer and the fridge and bonus affixes give their own
// offers, each with its content size (OBJECTIVE.*CardOffer, EXPLORE.*CardOffer, AFFIX.*CardOffer).
enum class ELDCardOfferSource : uint8
{
    None = 0, Opening = 1, LevelUp = 2, FieldReward = 3, MiniFlag = 4, Arena = 5, Locker = 6, Peddler = 7, CampFridge = 8, CampBonus = 9,
    // The bounty killer of a trending contender: a REWARD.BountyCardOffer offer.
    // The Boss kill: an ordinary offer, then a five-option build-card offer (BossBuildCard).
    Bounty = 10, PvPKill = 11, LeaderBounty = 12, BossKill = 13, BossBuildCard = 14,
    // An offer drawn from the build-form cards a learned crafted skill can carry (the shop's build-card item and the audit affix); an ordinary offer when no build card has a host at draw time.
    BuildCard = 15,
    // An element drop (ELEMENT.*DropChance): a build-card offer of element cards only, any build card
    // when no element card has a host, an ordinary offer when no build card has.
    ElementCard = 16,
    // Each mid-match rest: REST.BuildOffers build-card offers (Rest) and REST.MechanismOffers drawn from the build cards that produce a base mechanic
    // (displace, creation, element or self gain; RestMechanism), each falling back like BuildCard.
    Rest = 17, RestMechanism = 18,
    // 淫人王 plan v2: a brawl pick window's offers (ALDDevelopmentDirector::GrantBrawlOffers); BrawlLoser is the last duel
    // loser's first offer, one card larger (BRAWL.LoserOfferSize).
    Brawl = 19, BrawlLoser = 20,
    // The first pick of a brawl: three core cards, each standing for its family (FLDBrawlBuild::FamilyOfCore). Picking one
    // takes the family, its three deliveries and the card, installed. It cannot be skipped; the window's other offers are
    // drawn once it is picked.
    BrawlFamily = 21
};

// What a field reward's build part gave: a card offer queued for the recipient (only the bounty kill), attribute points
// (Points), or the Boss's REWARD.BossStatPoints in every stat (StatBonus). 1 and 6 (an active blueprint and a held one) and 2-5 (the #198
// component results) are retired.
UENUM()
enum class ELDFieldRewardResult : uint8 { None = 0, CardOffer = 7, Points = 8, StatBonus = 9 };

// The build part a map event pays (server-internal). BuildDraw: the Boss/airdrop build reward and CardOffer: the elite camp
// marker's, one card offer each; HighMarker: the high-tier camp marker's, one build-card offer.
// MiniFlagOffer..BonusOffer (P6): a card offer of that source's size. BuildCardOffer: the audit affix's build-card offer.
// FinalSpray: a completed spray on the final turf (App Spec §2.2), the only reward the final field pays.
// Phase 2D (all attribute points, never a card offer): ArenaFloor an arena entrant's floor share, Escort the F3 escort's
// delivery (Phase 2B), PointOrb one picked point orb, CommissionElite / CommissionMid a commission's points. Phase 2B:
// ColdLocker the F2 cold-zone locker (EXPLORE.ColdLockerPoints with its XP).
enum class ELDFieldRewardKind : uint8
{
    None = 0, BuildDraw = 1, HighMarker = 2, CardOffer = 3, MiniFlagOffer = 4, ArenaOffer = 5, LockerOffer = 6, PeddlerOffer = 7,
    FridgeOffer = 8, BonusOffer = 9, BountyOffer = 10, BossKill = 11, BuildCardOffer = 12, FinalSpray = 13,
    ArenaFloor = 14, Escort = 15, PointOrb = 16, CommissionElite = 17, CommissionMid = 18, ColdLocker = 19,
    Last = ColdLocker
};

enum class ELDRewardOutcome : uint8 { None = 0, Granted = 1, NoReward = 2, RetryableNotCommitted = 3, PermanentlyRejected = 4 };

// Travels as UPROPERTY uint16 Reason; read through LDGrowthWire::Reason. Retired numbers stay reserved: 66-68 and 160-166,
// 173 (the #198 component reasons), 40 NoOffer,
// 46 ReplacementRequired, 47 ReplacementMismatch, 49 NoReroll, 50 OfferAlreadyRerolled, 51 OpeningNoReroll (#198), 65
// ElementUnsupported (#198 B, water/electric before the #198 A element state), and 52 NotSafe (the build safe window) and
// 63 RestOnly (moves and uninstalls in a rest only), both retired when #222 opened the own build commands at all times.
// Retired with the fixed actives: 41 UnknownOffer, 43 OfferAlreadyCommitted, 48 ReplacementNotAllowed,
// 53 NoEmptySlot, 54 SlotOccupied, 55 NoBlueprint, 57 NoActiveOffer, 72 OfferOutstanding, 74 SlotEmpty, 180 NoSkillPoint,
// 181 BranchUnavailable, 182 SkillRanksRetired.
enum class ELDGrowthReason : uint16
{
    None = 0,
    InvalidRequest = 1, OldMatch = 2, OldLife = 3, LifePhaseChanged = 4, LeftMatch = 5, MatchClosed = 6,
    NotContender = 7, CatalogMismatch = 8, NotAuthority = 9, Dead = 10,
    RequestConflict = 20, OutOfOrder = 21, ReceiptExpired = 22, RequestInFlight = 23,
    InvalidOption = 42, OfferGuardStale = 44, BuildStale = 45,
    NotEnoughPoints = 56,
    // The match is outside the field segments and the rest steps (results and every other phase).
    PhaseClosed = 58,
    // Cards: NotOwned (no such card), AlreadyInstalled, NotInstalled, InvalidTarget (a target outside the card's form, an
    // unlearned skill or an element the card does not offer).
    NotOwned = 60, AlreadyInstalled = 61, NotInstalled = 62, InvalidTarget = 64,
    // WorkshopFull: every capacity slot of the level holds an installed card. 150 (TargetConflict) is retired.
    WorkshopFull = 151,
    // 淫人王 build rules (FLDBrawlBuild): SlotFull, the skill or the body already holds its cap; AmpFull, the skill already
    // holds its amplifier.
    SlotFull = 152, AmpFull = 153,
    // #198 rest: an NPC service in a rest step outside the build window (the return countdown); #222 keeps the own build
    // commands open there.
    BuildLocked = 70,
    // 71 (NpcPoolTooSmall, the retired skill merchant) is reserved.
    NothingToRespec = 73,
    // A rest rebuild (respec) or the shop outside a rest window. 76 (the retired rest NPC's proximity) is never reused.
    NotRestWindow = 75,
    // A living contender on the field: offers, cards and deliveries wait for a rest or the death wait (points stay open).
    FieldBuild = 80,
    // 淫人王: the build changes only in the pick window.
    BrawlFight = 81,
    DataNotReady = 78, StaleContext = 79,
    NumericUnderflow = 90, NumericDomain = 91, ArithmeticOverflow = 92, DataInvalid = 93, PrepareUnavailable = 94,
    AuthorityFault = 95, CapacityExceeded = 96,
    NoRewardNoOwner = 110, NoRewardSelf = 111, NoRewardOwnerLeft = 112, DeathConflict = 113, StaleDeath = 114,
    // AwardDuplicate: a point award identity paid twice. 140 (the retired PK arena no-reward) is reserved.
    AwardDuplicate = 141,
    // FieldRewardDuplicate: a map event paid twice.
    FieldRewardDuplicate = 167,
    // 170-179 (the final mods) are retired and never reused.
    // Card offers (spec §6.4, allocated 190-199): NoCardOffer (no current offer of that id), NoReroll (no reroll left),
    // NotInOffer (the card is not one of the offer's).
    NoCardOffer = 190, NoReroll = 191, NotInOffer = 192,
    // Spec §3.13 the rest shop (allocated 200-209; a price the unspent stat points cannot pay is NotEnoughPoints): ShopSoldOut
    // (the slot was bought already or holds nothing), ShopStale (the shelf was restocked since the command saw it),
    // BuildCardLimit (the match's bought build-card offers are all taken), NoShop (no shelf stocked yet: the opening rest has
    // none). 200 (the vouchers), 205 and 206 (the pick ticket), 207 (the card sale) and 208 (the medal limit) are retired.
    ShopSoldOut = 201, ShopStale = 202, BuildCardLimit = 203, NoShop = 204,
    // NothingToUndo: no shelf purchase or sale can be reverted any more (another build command, a new life or a restock came
    // after it, or there was none).
    NothingToUndo = 209,
    // Skill crafting (allocated 210-219): SlotLocked (SetDelivery into an empty slot the level has not unlocked yet,
    // LDProgression::UnlockedSlots); SkillWindingUp (the change would alter the skill whose release is winding up: its entry or
    // the cards on it, ALDCombatDirector::BuildChangeTouchesWindup); CommandRetired (a command of the retired fixed actives:
    // ActiveChoice, LearnBlueprint, ReplaceActive, ForgetActive, SkipActiveOffer, RankUpSkill, SellBlueprint).
    SlotLocked = 210, SkillWindingUp = 211, CommandRetired = 212
};

// Fixed 64-byte UTF-8 definition identity shared with Combat: at most 63 content bytes, NUL terminated,
// zero padded, restricted to the approved [a-z][a-z0-9_]* subset before an FName is constructed.
USTRUCT()
struct LOCKDOWN_API FLDDefinitionWire
{
    GENERATED_BODY()

    UPROPERTY() uint8 Bytes[64] = {};

    static bool Encode(FName Id, FLDDefinitionWire& Out);
    bool Decode(FName& Out) const;
    bool operator==(const FLDDefinitionWire& Other) const { return FMemory::Memcmp(Bytes, Other.Bytes, sizeof(Bytes)) == 0; }
};

USTRUCT()
struct LOCKDOWN_API FLDReceiptQuery
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() ELDGrowthFamily Family = ELDGrowthFamily::None;
    UPROPERTY() uint64 RequestId = 0;
};

USTRUCT()
struct LOCKDOWN_API FLDPendingReceiptInfo
{
    GENERATED_BODY()

    UPROPERTY() uint32 OriginalLife = 0;
    UPROPERTY() ELDLifePhase OriginalLifePhase = ELDLifePhase::Unspawned;
};

// Applied receipts carry committed versions; Rejected ones only carry current guards as a sync hint.
USTRUCT()
struct LOCKDOWN_API FLDResultRevisions
{
    GENERATED_BODY()

    UPROPERTY() bool bHasProgression = false;
    UPROPERTY() uint64 ProgressionRevision = 0;
    UPROPERTY() bool bHasBuild = false;
    UPROPERTY() uint64 BuildRevision = 0;
    UPROPERTY() bool bHasOffer = false;
    UPROPERTY() uint64 OfferRevision = 0;
};

USTRUCT()
struct LOCKDOWN_API FLDGrowthReceiptHeader
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() ELDGrowthFamily Family = ELDGrowthFamily::None;
    UPROPERTY() uint64 RequestId = 0;
    UPROPERTY() uint32 OriginalLife = 0;
    UPROPERTY() ELDLifePhase OriginalLifePhase = ELDLifePhase::Unspawned;
    UPROPERTY() ELDReceiptOutcome Outcome = ELDReceiptOutcome::None;
    UPROPERTY() uint16 Reason = 0;
    UPROPERTY() bool bHasCommitBatch = false;
    // Authority boundary batch that committed or rejected the request.
    UPROPERTY() uint64 CommitBatch = 0;
    UPROPERTY() FLDResultRevisions Revisions;
};

// ---- Build (#198) -----------------------------------------------------------------------------

USTRUCT()
struct LOCKDOWN_API FLDStatPointsView
{
    GENERATED_BODY()

    UPROPERTY() FName StatId;
    UPROPERTY() int32 Points = 0;
};

USTRUCT()
struct LOCKDOWN_API FLDActiveSlotView
{
    GENERATED_BODY()

    // The slot's crafted delivery row.
    UPROPERTY() FName DefinitionId;
    // 0 = Q, 1 = W, 2 = E.
    UPROPERTY() uint8 Slot = 0;
    // The slot is set to 非攻击 (LDSkillCraft::ApplyNonAttack).
    UPROPERTY() bool bNonAttack = false;
};

// Spec §6.1: a card install target on the wire and in views (ELDCardTargetKind; unused fields zero/None).
USTRUCT()
struct LOCKDOWN_API FLDCardTargetView
{
    GENERATED_BODY()

    UPROPERTY() ELDCardTargetKind Kind = ELDCardTargetKind::None;
    // Skill: the learned active the card sits on.
    UPROPERTY() FName Active;
    // A card that offers element choices (Y25): the chosen element.
    UPROPERTY() ELDDemoElement Element = ELDDemoElement::None;
};

// One owned card (spec §6.1): copies of one definition are separate cards with their own serial and slot.
USTRUCT()
struct LOCKDOWN_API FLDCardInstanceView
{
    GENERATED_BODY()

    // Unique within the build, never reused in a match.
    UPROPERTY() uint16 Serial = 0;
    UPROPERTY() FName DefinitionId;
    // The offer ordinal that gave it (0 for a DEV fixture card).
    UPROPERTY() uint16 OfferOrdinal = 0;
    // Kind None = in the library.
    UPROPERTY() FLDCardTargetView Target;

    bool IsInstalled() const { return Target.Kind != ELDCardTargetKind::None; }
};

// The current card offer (spec §6.4): up to CARDS.OfferSize distinct cards, fixed until it is taken, skipped or rerolled.
USTRUCT()
struct LOCKDOWN_API FLDCardOfferView
{
    GENERATED_BODY()

    UPROPERTY() FGuid OfferId;
    UPROPERTY() uint16 Ordinal = 0;
    UPROPERTY() uint64 OfferRevision = 0;
    UPROPERTY() ELDCardOfferSource Source = ELDCardOfferSource::None;
    // The level the offer was drawn at.
    UPROPERTY() uint8 Level = 0;
    UPROPERTY() TArray<FName> Options;
};

// Spec §3.13: one slot of the rest shop shelf: a card, its price and whether it was bought.
USTRUCT()
struct LOCKDOWN_API FLDShopSlotView
{
    GENERATED_BODY()

    UPROPERTY() ELDShopItemKind Kind = ELDShopItemKind::None;
    UPROPERTY() FName DefinitionId;
    UPROPERTY() int32 Price = 0;
    UPROPERTY() bool bSold = false;
};

// The owner's rest shop: the shelf (cards) of its current stock and the prices of its services. Stocked at
// every mid-match rest start; usable in the rest build window.
USTRUCT()
struct LOCKDOWN_API FLDShopView
{
    GENERATED_BODY()

    UPROPERTY() bool bStocked = false;
    // Advances with every restock and purchase; ShopBuy and ShopRefresh name it (OfferRevision).
    UPROPERTY() uint64 Revision = 0;
    UPROPERTY() TArray<FLDShopSlotView> Slots;
    UPROPERTY() int32 RefreshPrice = 0;
    // The build-card offer item (ShopSkillPointSlot): its price, the ones bought this match and the match limit.
    UPROPERTY() int32 SkillPointPrice = 0;
    UPROPERTY() int32 SkillPointsBought = 0;
    UPROPERTY() int32 SkillPointsMax = 0;
};

// #198 G: one field reward this contender received (owner-only history, oldest first; at most the room's 13 opportunities).
USTRUCT()
struct LOCKDOWN_API FLDFieldRewardView
{
    GENERATED_BODY()

    // airdrop, boss, camp_marker_high or camp_marker_elite, and its serial.
    UPROPERTY() FName Event;
    UPROPERTY() uint64 Serial = 0;
    UPROPERTY() int64 XP = 0;
    UPROPERTY() ELDFieldRewardResult Result = ELDFieldRewardResult::None;
    // Points: the attribute points it paid.
    UPROPERTY() int64 Points = 0;
};

// The owner's whole growth state. Opponents never receive it; they see only the public level and Q/W/E.
USTRUCT()
struct LOCKDOWN_API FLDProgressionView
{
    GENERATED_BODY()

    UPROPERTY() bool bValid = false;
    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint32 Life = 0;
    UPROPERTY() ELDLifePhase LifePhase = ELDLifePhase::Unspawned;
    UPROPERTY() uint8 Level = 0;
    UPROPERTY() uint8 MaxLevel = 0;
    UPROPERTY() int64 CumulativeXP = 0;
    UPROPERTY() int64 LevelThresholdXP = 0;
    UPROPERTY() bool bHasNextThreshold = false;
    UPROPERTY() int64 NextThresholdXP = 0;
    UPROPERTY() uint64 ProgressionRevision = 0;
    UPROPERTY() uint64 BuildRevision = 0;
    // The last build revision Combat installed; inventory-only revisions do not advance it.
    UPROPERTY() uint64 CombatInstalledRevision = 0;
    // Earned (opening, levels and the max-level XP grants) minus allocated minus permanently spent.
    UPROPERTY() int64 UnspentPoints = 0;
    // Spec §3.13: stat points the rest shop took (never returned), so earned = unspent + allocated + these.
    UPROPERTY() int64 ShopSpentPoints = 0;
    // One row per stat, in the stats' design order (FLDDemoContentDefinitions::StatsInDesignOrder).
    UPROPERTY() TArray<FLDStatPointsView> StatPoints;
    // The crafted delivery of every open Q/W/E slot, by slot.
    UPROPERTY() TArray<FLDActiveSlotView> Actives;
    // Owned cards sorted by serial, and the workshop capacity of the current level (CARDS.CapacityBase + growth).
    UPROPERTY() TArray<FLDCardInstanceView> Cards;
    UPROPERTY() int32 CardCapacity = 0;
    // The card offer queue (spec §6.4): earned and not yet resolved, the current offer included.
    UPROPERTY() uint16 QueuedCardOffers = 0;
    UPROPERTY() bool bHasCardOffer = false;
    UPROPERTY() FLDCardOfferView CardOffer;
    // The drawn offers behind it, in queue order: every banked batch shows at once and any of them can be picked or rerolled.
    UPROPERTY() TArray<FLDCardOfferView> BankedOffers;
    UPROPERTY() int32 CardRerolls = 0;
    // The family the contender took (FLDBrawlBuild::Families, a brawl only); None before the first pick.
    UPROPERTY() FName BrawlFamily;
    UPROPERTY() FLDDemoContentDigest CatalogDigest;
    // Spec §3.13 the rest shop.
    UPROPERTY() FLDShopView Shop;
    // #198 G: every field reward received, oldest first.
    UPROPERTY() TArray<FLDFieldRewardView> FieldRewards;
    // The step an Undo command would revert now (ShopBuy or SellCard; None when nothing can be): the cards it bought or sold
    // and the stat points that go back (the price) or leave again (the sale).
    UPROPERTY() ELDBuildCommandKind UndoKind = ELDBuildCommandKind::None;
    UPROPERTY() TArray<FName> UndoCards;
    UPROPERTY() int64 UndoPoints = 0;
    // The instance behind that step (the bought card, or the first one sold): tells two identical sales apart.
    UPROPERTY() uint16 UndoSerial = 0;
};

USTRUCT()
struct LOCKDOWN_API FLDBuildCommand
{
    GENERATED_BODY()

    // Slot of a command that names none (every kind but SetDelivery, SetNonAttack and ShopBuy).
    static constexpr uint8 AnySlot = 0xFF;

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint32 Life = 0;
    UPROPERTY() ELDLifePhase ExpectedLifePhase = ELDLifePhase::Unspawned;
    UPROPERTY() uint64 RequestId = 0;
    UPROPERTY() uint64 ExpectedBuildRevision = 0;
    UPROPERTY() FLDDemoContentDigest CatalogDigest;
    UPROPERTY() ELDBuildCommandKind Kind = ELDBuildCommandKind::None;
    // The card commands and ShopBuy/ShopRefresh: the offer (or shelf) they name. PickCard: the card Option; SetDelivery: the
    // crafted delivery row Option.
    UPROPERTY() FGuid OfferId;
    UPROPERTY() uint64 OfferRevision = 0;
    UPROPERTY() FLDDefinitionWire Option;
    // ShopBuy: one build-card offer instead of a shelf slot.
    static constexpr uint8 ShopSkillPointSlot = 0xFE;

    // SetDelivery and SetNonAttack: the slot 0..2; ShopBuy: the shelf slot or ShopSkillPointSlot. Respec and ShopRefresh leave
    // it at AnySlot.
    UPROPERTY() uint8 Slot = AnySlot;
    // SetNonAttack: true sets the slot to 非攻击, false back to 攻击; false for every other kind.
    UPROPERTY() bool bNonAttack = false;
    // AllocatePoints: one count per stat in the stats' design order, at least one point in total.
    UPROPERTY() TArray<uint8> PointCounts;
    // PickCard, SkipCards and RerollCards name the offer by OfferId/OfferRevision; PickCard the card by Option.
    // PickCard: install the card in the same commit on CardTarget when it is legal and a slot is free, else keep it.
    UPROPERTY() bool bInstallIfPossible = false;
    // InstallCard / UninstallCard: the owned card; InstallCard and PickCard: the target.
    UPROPERTY() uint16 CardSerial = 0;
    UPROPERTY() ELDCardTargetKind CardTarget = ELDCardTargetKind::None;
    UPROPERTY() FLDDefinitionWire TargetDefinition;
    UPROPERTY() ELDDemoElement Element = ELDDemoElement::None;
    // InstallCard only: an installed card taken off in the same commit to make room; 0 = a plain install.
    UPROPERTY() uint16 ReplacingSerial = 0;
    // SellCard and TradeCards: the distinct library cards given up; empty for every other kind.
    UPROPERTY() TArray<uint16> Serials;

    bool SameTerms(const FLDBuildCommand& Other) const;
};

USTRUCT()
struct LOCKDOWN_API FLDBuildReceipt
{
    GENERATED_BODY()

    UPROPERTY() FLDGrowthReceiptHeader Header;
    UPROPERTY() ELDBuildCommandKind Kind = ELDBuildCommandKind::None;
    // The card commands: the offer they named.
    UPROPERTY() FGuid OfferId;
    // ShopBuy: the card received (also CardSerial/CardId); SetDelivery: the delivery row now in LearnedSlot.
    UPROPERTY() FName DefinitionId;
    // SetDelivery and SetNonAttack: its slot (0 = Q, 1 = W, 2 = E).
    UPROPERTY() uint8 LearnedSlot = 0;
    // SetNonAttack: the slot's toggle after the commit.
    UPROPERTY() bool bNonAttack = false;
    // AllocatePoints: the points spent per stat, in the stats' design order.
    UPROPERTY() TArray<uint8> PointsSpent;
    UPROPERTY() int64 UnspentPointsAfter = 0;
    // Card kinds: the card (its serial and definition), whether it is installed after the commit, and (PickCard stored
    // without install) why not; None when not asked.
    UPROPERTY() uint16 CardSerial = 0;
    UPROPERTY() FName CardId;
    UPROPERTY() bool bCardInstalled = false;
    UPROPERTY() uint16 InstallStoredReason = 0;
    // RerollCards: rerolls left after the commit.
    UPROPERTY() int32 CardRerollsAfter = 0;
    UPROPERTY() bool bHasNextOffer = false;
    UPROPERTY() FGuid NextOfferId;
    // SetDelivery: the crafted row the slot held before (None for an empty slot).
    UPROPERTY() FName ForgottenId;
    // Respec: the allocated points returned to the unspent ones.
    UPROPERTY() int64 PointsRefunded = 0;
    // Stat points this commit awarded (an offer skip) or the shop took (negative).
    UPROPERTY() int64 PointsDelta = 0;
    // InstallCard with ReplacingSerial, SetDelivery and SetNonAttack: the cards that went back to the library.
    UPROPERTY() TArray<uint16> UninstalledCards;
};

USTRUCT()
struct LOCKDOWN_API FLDSubmitResult
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() ELDGrowthFamily Family = ELDGrowthFamily::None;
    UPROPERTY() uint64 RequestId = 0;
    UPROPERTY() ELDAdmissionStatus Status = ELDAdmissionStatus::None;
    UPROPERTY() uint16 Reason = 0;
    UPROPERTY() bool bSequenceReserved = false;
    UPROPERTY() bool bHasBuildReceipt = false;
    UPROPERTY() FLDBuildReceipt BuildReceipt;
};

USTRUCT()
struct LOCKDOWN_API FLDBuildReceiptQueryResult
{
    GENERATED_BODY()

    UPROPERTY() FLDReceiptQuery Query;
    UPROPERTY() ELDReceiptLookup Lookup = ELDReceiptLookup::None;
    UPROPERTY() bool bHasPending = false;
    UPROPERTY() FLDPendingReceiptInfo Pending;
    UPROPERTY() bool bHasReceipt = false;
    UPROPERTY() FLDBuildReceipt Receipt;
};

// One owner-only publication inside FLDOwnerState: level, XP, points, actives, cards and offers always move together.
USTRUCT()
struct LOCKDOWN_API FLDGrowthOwnerView
{
    GENERATED_BODY()

    UPROPERTY() uint32 Generation = 0;
    UPROPERTY() uint64 PublishRevision = 0;
    UPROPERTY() FLDProgressionView Progression;
    // D26: the serial of the current 天降外卖 when this contender claimed it; 0 otherwise. Owner-only: the public
    // view never names the claimer.
    UPROPERTY() uint64 AirdropClaimedSerial = 0;
};

// Local presentation notifications on the owning controller; listeners never write gameplay state.
DECLARE_MULTICAST_DELEGATE_OneParam(FLDOnGrowthSubmit, const FLDSubmitResult&);
DECLARE_MULTICAST_DELEGATE_OneParam(FLDOnBuildReceipt, const FLDBuildReceiptQueryResult&);

// ---- Server-internal death reward result ------------------------------------------------------

// One assister's part of a contender kill reward, committed in the same composite as the killer's part.
struct LOCKDOWN_API FLDRewardShareReceipt
{
    FGuid Recipient;
    int64 XPDelta = 0;
    uint8 LevelBefore = 0;
    uint8 LevelAfter = 0;
    // Card offers queued by the levels crossed (one each), as offer ordinals; First > Last when none.
    uint16 CardOfferFirst = 1;
    uint16 CardOfferLast = 0;
};

struct LOCKDOWN_API FLDRewardReceipt
{
    FLDDeathKey Key;
    // SHA-256 of the canonical committed-death fact; a different fact under the same key conflicts.
    uint8 Fingerprint[32] = {};
    ELDRewardOutcome Outcome = ELDRewardOutcome::None;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    // The killer (or the only recipient of a camp, map event or DEV reward); the fields below are their part.
    FGuid Recipient;
    int64 XPDelta = 0;
    uint8 LevelBefore = 0;
    uint8 LevelAfter = 0;
    // Card offers queued by the levels crossed or the field reward, as offer ordinals; First > Last when none.
    uint16 CardOfferFirst = 1;
    uint16 CardOfferLast = 0;
    // #198 G: the build part of a field reward (None for a death or a reward without one).
    ELDFieldRewardResult FieldResult = ELDFieldRewardResult::None;
    int64 FieldPoints = 0;
    FLDResultRevisions Revisions;
    // Assisters of a contender kill in the fact's order, each with the part granted in the same commit.
    TArray<FLDRewardShareReceipt> Assists;
};

namespace LDGrowthWire
{
    inline ELDGrowthReason Reason(uint16 Raw) { return static_cast<ELDGrowthReason>(Raw); }
    inline uint16 Raw(ELDGrowthReason Reason) { return static_cast<uint16>(Reason); }
    LOCKDOWN_API bool IsKnownFamily(ELDGrowthFamily Family);
    // Whitelists of client-sent enums: build command kinds, card target kinds and elements.
    LOCKDOWN_API bool IsKnownBuildKind(ELDBuildCommandKind Kind);
    // A kind of the retired fixed actives (their offers, blueprints and ranks): known, always refused with CommandRetired.
    LOCKDOWN_API bool IsRetiredBuildKind(ELDBuildCommandKind Kind);
    LOCKDOWN_API bool IsKnownCardTarget(ELDCardTargetKind Kind);
    LOCKDOWN_API bool IsKnownElement(ELDDemoElement Element);
    // An optional definition field: all-zero bytes are None (true); anything else must decode.
    LOCKDOWN_API bool DecodeOptional(const FLDDefinitionWire& Wire, FName& Out);
    // Only an Alive or Dead contender may send a build command; Unspawned/Left never can.
    LOCKDOWN_API bool IsBuildLifePhase(ELDLifePhase Phase);
    LOCKDOWN_API const TCHAR* ReasonName(ELDGrowthReason Reason);
}
