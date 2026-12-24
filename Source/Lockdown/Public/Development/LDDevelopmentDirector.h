#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDGrowthProtocol.h"
#include "Development/LDGrowthRequests.h"
#include "Development/LDProgressionRules.h"
#include "Framework/LDCaptureTypes.h"
#include "LDDevelopmentDirector.generated.h"

class ALDGameMode;
class FLDDemoContentSnapshot;
class FLDGameplayWritePermit;

// Prepared persistent growth change (PEE §4.2). Built by Prepare*, consumed once by ApplyPreparedGrowth
// inside the same uninterrupted composite commit; never stored across phases.
class FLDPreparedGrowthChange
{
public:
    FLDPreparedGrowthChange(FLDPreparedGrowthChange&&) = default;
    FLDPreparedGrowthChange& operator=(FLDPreparedGrowthChange&&) = default;
    FLDPreparedGrowthChange(const FLDPreparedGrowthChange&) = delete;
    FLDPreparedGrowthChange& operator=(const FLDPreparedGrowthChange&) = delete;

    const FGuid& Contender() const { return ContenderId; }
    const FLDGrowthBuild& Build() const { return NewBuild; }
    const FLDProgressionState& Progression() const { return NewProgression; }
    bool ChangesBuild() const { return NewBuild.Revision != ExpectedBuildRevision; }
    uint8 LevelBefore() const { return OldLevel; }
    // The card offers this change queued (one per level crossed, then a field reward's), as offer ordinals; First > Last when
    // none.
    uint16 CardOfferFirst() const { return OfferFirst; }
    uint16 CardOfferLast() const { return OfferLast; }
    // #198 G: the build part of a field reward this change installs (Result None when it carries none).
    const LDProgression::FFieldGrant& FieldGrant() const { return Field; }

    // Records what Combat will have installed once the caller applies its prepared projection.
    void SetCombatInstall(const FLDExpectedBuildVersions& Installed) { bCombatInstall = true; CombatInstall = Installed; }

private:
    friend class ALDDevelopmentDirector;
    FLDPreparedGrowthChange() = default;
    FGuid ContenderId;
    uint64 ExpectedBuildRevision = 0;
    uint64 ExpectedProgressionRevision = 0;
    uint8 OldLevel = 0;
    FLDGrowthBuild NewBuild;
    FLDProgressionState NewProgression;
    uint16 OfferFirst = 1;
    uint16 OfferLast = 0;
    LDProgression::FFieldGrant Field;
    bool bCombatInstall = false;
    FLDExpectedBuildVersions CombatInstall;
};

struct FLDPrepareGrowthResult
{
    TOptional<FLDPreparedGrowthChange> Value;
    ELDGrowthReason Reason = ELDGrowthReason::None;
    FString Message;
    bool IsSuccess() const { return Value.IsSet() && Reason == ELDGrowthReason::None; }
};

// A queued intent of this module, ordered by server arrival for the Transactions dispatch.
struct FLDPendingGrowthIntent
{
    enum class EKind : uint8
    {
        Build,
        // DEV test command of ALDGrowthDirector (LDDevTestProtocol.h).
        DevTest,
    };
    EKind Kind = EKind::Build;
    FGuid Contender;
    uint64 Arrival = 0;
};

// N04 growth owner (#198): level/XP, derived points, their allocation and the permanent rest spend, Q/W/E actives, pending
// blueprints, the active opportunity queue (level and NPC opportunities) with its one current offer, and (spec §6) the owned
// cards with their install targets and the card offer queue with its rerolls and lock. Contender records persist across deaths and are
// rebuilt only by a new match.
UCLASS()
class LOCKDOWN_API ALDDevelopmentDirector : public AActor
{
    GENERATED_BODY()

public:
    ALDDevelopmentDirector();

    bool BeginMatch(const FLDMatchContext& Match, const TArray<FGuid>& Roster,
        TSharedPtr<const FLDDemoContentSnapshot> Content, FString& Error);

    // ---- Narrow server entries shared by the owning-connection adapter and server AI ----
    FLDProgressionView ReadProgression(const FGuid& ContenderId) const;
    // Admission only: shape, current Generation, membership and the request stream. Context, legality and versions are
    // re-checked by CommitPendingBuild in the Transactions phase.
    FLDSubmitResult QueueBuild(const FGuid& ContenderId, const FLDBuildCommand& Command);
    FLDBuildReceiptQueryResult QueryBuildReceipt(const FGuid& ContenderId, const FLDReceiptQuery& Query) const;
    bool ReadBuildRequestCursor(const FGuid& ContenderId, uint64& Next, uint64& Pending, FString& Error) const;

    // ---- Transactions phase (dispatched by ALDGrowthDirector::ProcessTransactions) ----
    void CollectPending(TArray<FLDPendingGrowthIntent>& Out) const;
    // Commits or rejects this contender's pending build command and finalizes its request sequence.
    // An AuthorityFault reason in the receipt means the boundary must fault.
    FLDBuildReceipt CommitPendingBuild(const FGuid& ContenderId, const FLDGameplayWritePermit& Permit);

    // ---- Composite-commit parts for rewards ----
    // Cumulative XP, level, one active opportunity per active_offer_levels entry reached (NPC purchases carry over) and one
    // card offer per level crossed (spec §6.4); BuildRevision advances only with the level. The points follow from the level
    // and XP.
    FLDPrepareGrowthResult PrepareExperience(const FGuid& ContenderId, int64 GrantXP) const;
    // #198 G: PrepareExperience(GrantXP) followed by the build part Kind of map event Event/Serial, drawn on the post-XP build
    // from private per-event random material (LDProgression::DrawFieldReward / ApplyFieldGrant) and recorded in the field
    // reward history; the build and progression revisions advance once. Kind None is PrepareExperience.
    FLDPrepareGrowthResult PrepareFieldReward(const FGuid& ContenderId, int64 GrantXP, ELDFieldRewardKind Kind, FName Event,
        uint64 Serial, int32 PointScale = 1, int32 FieldSegment = LDProgression::FieldSegmentNow) const;
    FLDPrepareGrowthResult PrepareDeathShare(const FGuid& ContenderId, int64 GrantXP, int64 BonusStatPoints,
        const TArray<ELDCardOfferSource>& ExtraOffers, int32 PvPKillSegment) const;
    // No-fail: installs the prepared build/progression and draws the queue head when one is due.
    void ApplyPreparedGrowth(FLDPreparedGrowthChange&& Prepared, const FLDGameplayWritePermit& Permit);

    // Complete post-change projection input for Combat (PEE §4.2 / Combat PrepareBuildChange).
    FLDBuildProjectionInput MakeProjectionInput(const FLDGrowthBuild& Build) const;
    FLDCombatCaller MakeCaller(const FGuid& ContenderId) const;
    bool ReadCombatInstalled(const FGuid& ContenderId, FLDExpectedBuildVersions& Out) const;
    // Pays Points (>= 1) unspent attribute points to ContenderId under the business identity AwardId (one per award and
    // recipient; the trending survival point). Transactions permit; spends no regular choice, never touches XP or level.
    // AwardDuplicate when AwardId was already paid (nothing changes); AuthorityFault means the boundary must fault.
    ELDGrowthReason GrantAwardPoints(const FGuid& ContenderId, int64 Points, const FGuid& AwardId, const FLDGameplayWritePermit& Permit);
    // Spec §6.4: every mid-match rest adds CARDS.RerollsPerRest card rerolls to every contender (either world permit).
    bool GrantRestRerolls(const FLDGameplayWritePermit& Permit, FString& Error);
    // Each mid-match rest: every contender's Rest and RestMechanism offers (REST.BuildOffers, REST.MechanismOffers) join its card queue.
    bool GrantRestOffers(const FLDGameplayWritePermit& Permit, FString& Error);
    // 淫人王 plan v2: a pick window queues Offers[c] card offers for each contender c (the first a BrawlLoser offer for the
    // last duel's Losers, the rest Brawl offers) and adds Rerolls (+ LoserRerolls for a loser) card rerolls. Either world
    // permit; only the progression changes.
    bool GrantBrawlOffers(const TMap<FGuid, int32>& Offers, const TSet<FGuid>& Losers, int32 Rerolls, int32 LoserRerolls,
        const FLDGameplayWritePermit& Permit, FString& Error);
    // 淫人王: the pick window ended. Every offer Seats still hold is picked by the opponents' own scoring (SelectCard, toward the
    // roster entry's preset where the seat has one) and installed where it fits. Transactions, the board still in Pick.
    bool AutoPickBrawl(TConstArrayView<FGuid> Seats, const FLDGameplayWritePermit& Permit, FString& Error);
    // 淫人王: installs every contender's start build (BRAWL.Level, the spread points) into Combat before the first pick, so a
    // seat that never picks a card fights with the same life and stats as one that does. A world permit; once per match.
    // Families[c] is a roster opponent's own family, taken first (LDProgression::StartBrawlFamily): what a player gets by the
    // first pick, no more.
    bool InstallBrawlStartBuilds(const TMap<FGuid, FName>& Families, const FLDGameplayWritePermit& Permit, FString& Error);
    // Transactions in rest RestIndex: every build holds at least RestIndex + 1 open skill slots (R0 Q, R1 W, R2 E), each
    // with its default delivery. A slot whose skill is winding up opens at the next boundary.
    bool OpenRestSlots(uint8 RestIndex, const FLDGameplayWritePermit& Permit, FString& Error);
    // Every mid-match rest and final entry restocks all contenders' shops and resets their refresh price.
    bool StockRestShops(const FLDGameplayWritePermit& Permit, FString& Error);
    // An element drop chance (either world permit): ChanceBp (ELEMENT.*DropChance) seeded by the match secret, the contender and
    // Key; on a hit one ElementCard offer joins the card queue. Not a contender of this match, or a miss, gives nothing and
    // succeeds; false with Error only when the commit is refused.
    bool RollElementDrop(const FGuid& ContenderId, int64 ChanceBp, uint64 Key, const TCHAR* Cause, const FLDGameplayWritePermit& Permit,
        FString& Error);
    bool ReadResultGrowth(const FGuid& ContenderId,TArray<FLDResultGrowthPhase>& Out) const;
    const FLDGrowthBuild* FindBuild(const FGuid& ContenderId) const;
    const FLDProgressionState* FindProgression(const FGuid& ContenderId) const;

    // Build receipts finalized since the last publication, for the owning connection.
    void TakeFinalReceipts(const FGuid& ContenderId, TArray<FLDBuildReceipt>& Out);

#if WITH_DEV_AUTOMATION_TESTS
    ELDGrowthReason DevApplyResearchBuild(const FGuid& ContenderId, const struct FLDResearchBuild& Recipe,
        const FLDGameplayWritePermit& Permit, FString& Detail);
    // Prepared only; ALDGrowthDirector's evaluation-only entry and reward composite guard the actual commit.
    FLDPrepareGrowthResult DevPrepareEvaluationExperience(const FGuid& ContenderId, int64 GrantXP,
        const TArray<FName>& LevelCards) const;
    // DEV test AllocatePoints (LDDevTestProtocol.h, Transactions permit): Amount unspent points on one stat, one
    // revision-bumping build change installed like a build command, Alive or Dead. None when installed; otherwise nothing
    // changed, AuthorityFault meaning the boundary must fault.
    ELDGrowthReason DevAllocatePoints(const FGuid& ContenderId, FName StatId, int64 Amount, const FLDGameplayWritePermit& Permit,
        FString& Detail);
    // DEV test reset to the match start, prepared for ApplyPreparedGrowth inside one composite: level 1 with Q's default
    // delivery, zero XP, no cards, allocated or permanently spent points, and a fresh opening card offer drawn at Apply
    // exactly as BeginMatch draws it. Build, progression and offer revisions keep rising, so every in-flight command of the
    // old state is refused as stale; request streams and receipts stay.
    FLDPrepareGrowthResult DevPrepareReset(const FGuid& ContenderId) const;
    // DEV breakout preset (LDBreakoutPresets) on a match-start record (after DevPrepareReset): its max-level build installed
    // like a build command, no card offer pending.
    ELDGrowthReason DevApplyBreakoutPreset(const FGuid& ContenderId, FName PresetId, const FLDGameplayWritePermit& Permit,
        FString& Detail);
#endif
    // DEV free build: Count copies of a build or passive card into the library, committed like a build command.
    ELDGrowthReason DevGrantCard(const FGuid& ContenderId, FName CardId, int64 Count, const FLDGameplayWritePermit& Permit,
        FString& Detail);
    // DEV free building (LDDevTestProtocol.h SetSkill, InstallCard, UnlockSlots, ClearCards), committed like a build command
    // in any running stage and life phase that admits building: the field build lock and the rest-only window are lifted,
    // every legality rule of the build stays. None when installed; otherwise nothing changed.
    // Mode: 0 keeps the slot's 攻击/非攻击 toggle, 1 sets 攻击, 2 sets 非攻击.
    ELDGrowthReason DevSetSkill(const FGuid& ContenderId, uint8 Slot, FName Delivery, uint8 Mode, const FLDGameplayWritePermit& Permit,
        FString& Detail);
    // Pick: for a dash or body card that picks a skill, 0 = its default pick, 1..3 = the skill in Q/W/E.
    ELDGrowthReason DevInstallCard(const FGuid& ContenderId, FName CardId, uint8 Place, ELDDemoElement Element, uint8 Pick,
        const FLDGameplayWritePermit& Permit, FString& Detail);
    ELDGrowthReason DevUnlockSlots(const FGuid& ContenderId, uint8 Count, const FLDGameplayWritePermit& Permit, FString& Detail);
    ELDGrowthReason DevClearCards(const FGuid& ContenderId, const FLDGameplayWritePermit& Permit, FString& Detail);
    // A saved build's points spent beyond the level's (shop spending above its awards): Points come off the unspent pool as
    // shop spending. NotEnoughPoints when fewer are unspent.
    ELDGrowthReason DevSpendPoints(const FGuid& ContenderId, int64 Points, const FLDGameplayWritePermit& Permit, FString& Detail);

private:
    friend class FLDDemoGrowthBuildCommandsTest;

    struct FRecord
    {
        FLDGrowthBuild Build;
        FLDProgressionState Progression;
        TLDGrowthRequestStream<FLDBuildCommand, FLDBuildReceipt> Builds;
        FLDExpectedBuildVersions CombatInstalled;
        TArray<FLDBuildReceipt> Unpublished;
        TArray<FLDResultGrowthPhase> Report;
    };

    FLDBuildReceipt RejectPending(FRecord& Record, const FLDBuildCommand& Command, ELDGrowthReason Reason,
        const FLDGameplayWritePermit* Permit);
    // The card offer queue's head (spec §6.4): drawn when none is current and one is queued.
    void DrawCardHead(const FGuid& ContenderId, FRecord& Record);
    // Installs NewBuild (and NewProgression when bProgressionChanged) with the next revisions and the Combat projection
    // when the build changes what Combat sees (level, points, learned actives or installed cards), all prepared before
    // anything is written,
    // then draws a due card offer. None when installed; a rejection reason when nothing changed; AuthorityFault when the domain
    // or the permit was lost before the install.
    ELDGrowthReason InstallBuild(const FGuid& ContenderId, FRecord& Record, FLDGrowthBuild&& NewBuild,
        FLDProgressionState&& NewProgression, bool bProgressionChanged, const FLDGameplayWritePermit& Permit);
    // The current result-report phase (rest index, or the final field after the last timed segment) of Record, sized on use.
    FLDResultGrowthPhase& ReportPhase(FRecord& Record) const;
    // Every delivery a slot took since Before joins the current report phase's skills, and every card definition whose owned
    // count the committed build raised over Before its acquired cards, whichever path committed it: a pick, a shop buy, an
    // element drop or a level reward.
    void NoteAcquired(FRecord& Record, const FLDGrowthBuild& Before) const;
    // The match stage (ALDGameMode::ReadBuildStage) and life phase of ContenderId now; false
    // (StaleContext) without a life read.
    bool ReadBuildContext(const FGuid& ContenderId, LDProgression::FBuildContext& Out, uint32& OutLife) const;
    ALDGameMode* Mode() const;

    FLDMatchContext Match;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    FGuid MatchSecret;
    TMap<FGuid, FRecord> Records;
    // Award identities already paid in this match.
    TSet<FGuid> PaidAwards;
};