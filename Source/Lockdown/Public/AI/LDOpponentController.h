#pragma once

#include "CoreMinimal.h"
#include "AI/LDOpponentFrame.h"
#include "AI/LDOpponentPolicy.h"
#include "AI/LDOpponentRequests.h"
#include "Combat/LDCombatTypes.h"
#include "Development/LDGrowthProtocol.h"
#include "Framework/LDMatchProviders.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDOrderTypes.h"
#include "LDOpponentController.generated.h"

class ALDGameMode;
class FLDDemoContentSnapshot;
#if WITH_DEV_AUTOMATION_TESTS
struct FLDEvaluationRun;
#endif

// Requests one adapter sent in its match, counted where each leaves the adapter. Evidence that waits, refusals
// and retries stay bounded; never a policy input.
struct FLDOpponentRequestTally
{
    uint32 Orders = 0;
    uint32 OrdersRefused = 0;
    // Orders accepted on receipt that navigation then refused when it came to admit them (#160).
    uint32 OrdersRejected = 0;
    uint32 Stops = 0;
    uint32 Actions = 0;
    uint32 ActionsRefused = 0;
    // D19 evidence: innate dash activations among Actions, and those Combat finished (the body really moved).
    uint32 Dashes = 0;
    uint32 DashesLanded = 0;
    // D26 evidence: public airdrops this adapter's contender claimed, read from the public match view.
    uint32 AirdropClaims = 0;
    // Spec §13 path cost: ground walks sent to a detour waypoint around a visible enemy ground state.
    uint32 GroundDetours = 0;
    // D27 evidence: times this adapter's decisions turned to hunting a named 上热搜 leader.
    uint32 LeaderHunts = 0;
    // D26 evidence: times this adapter's decisions turned to stepping away from the Boss.
    uint32 BossAvoids = 0;
    // #198 build commands sent (active choices, blueprint learns and point allocations) and those refused on admission.
    uint32 Builds = 0;
    uint32 BuildsRefused = 0;
    // Final evidence (App Spec §2.2) from this adapter's own frames and decisions, dodges and steps out of enemy ground
    // left out: decisions taken while its own spray was on the turf, and those that walked out of the turf circle;
    // decisions taken while it carried the emblem, and those that walked anywhere but the delivery gate. SprayerAttacks
    // and CarrierAttacks count attack orders and actions aimed at a visible rival spraying inside the turf and at the
    // visible emblem carrier.
    uint32 SprayDecisions = 0;
    uint32 SprayExits = 0;
    uint32 CarryDecisions = 0;
    uint32 CarryStrays = 0;
    uint32 SprayerAttacks = 0;
    uint32 CarrierAttacks = 0;
    // P6 spec §10.3: decisions that turned to a live mini flag or the arena.
    uint32 Objectives = 0;
    uint32 BodyRequests() const { return Orders + Stops + Actions; }
};

// The decision cadence of one adapter. Its first scheduled decision falls Slot/SlotCount of an interval after Start, so a full
// room's adapters never all decide on the same authority step; each later one comes IntervalMs after the previous scheduled one
// (a long frame decides once, never replaying the missed ones). Urge adds one decision at the next tick (a life change) without
// moving that phase, so lives that change together never line the adapters up again.
struct LOCKDOWN_API FLDOpponentDecisionClock
{
    void Start(int64 NowMs, int32 Slot, int32 SlotCount, int64 InIntervalMs);
    // A life change decides at once. Before the first scheduled decision there is nothing to hurry: that decision reads the
    // newest life, and the opening's joins would otherwise put every adapter on the first step.
    void Urge() { bUrged = bFirstTaken; }
    // True when a decision is due at NowMs; it then counts as taken.
    bool Take(int64 NowMs);
    int64 NextAtMs() const { return NextScheduledMs; }
private:
    int64 NextScheduledMs = 0;
    int64 IntervalMs = 0;
    bool bUrged = false;
    bool bFirstTaken = false;
};

// Server-only opponent adapter (docs/systems/OPPONENT_AI.md §3). It has no local player, connection, input or
// UI. Each decision interval it reads only what the core and the domains publish for this contender, runs
// the pure policy once and submits at most one body and one build request through the same server entries
// a human reaches over its owning connection. Receipts advance only this adapter's cursors and the
// policy's bounded failure memory.
UCLASS(NotBlueprintable, Transient)
class LOCKDOWN_API ALDOpponentController : public ALDPlayerController
{
    GENERATED_BODY()
public:
    ALDOpponentController();
    // Called once by the OpponentAI provider after the core registered this controller for frozen roster slot RosterSlot of
    // RosterSlots; the slot sets the phase of its decision clock.
    bool BindRegisteredSelf(const FLDAIContenderBinding& InBinding, int32 RosterSlot, int32 RosterSlots, FString& Error);
    virtual void Tick(float DeltaSeconds) override;
    void HandleLifeCommitted(const FLDLifeNotice& Notice);
    void HandleMatchClosed(const FLDMatchClosed& Closed);
    // Stops all activity. The adapter destroys itself once the core retired its body and dropped its record.
    void HandleMatchReset(const FLDMatchReset& Reset);
    // Client RPCs run locally on a connectionless server controller: the AI never travels the host process.
    virtual void ClientTravelInternal_Implementation(const FString& URL, ETravelType TravelType, bool bSeamless,
        FGuid MapPackageGuid) override;
    const FLDOpponentRequestTally& GetRequestTally() const { return Tally; }
    // Reason of the latest decision; evidence for checkers only, never a policy input.
    ELDOpponentReason GetReportedReason() const { return ReportedReason; }
#if WITH_DEV_AUTOMATION_TESTS
    bool SetResearchPaused(bool bPaused, FString& Error);
    bool IsResearchPaused() const { return bResearchPaused; }
#endif

private:
    // One spatial order exactly as it was sent. The incumbent is the last order Navigation admitted; a newer
    // candidate replaces it only on admission, because a refused replacement leaves the incumbent running.
    struct FOrderTrack
    {
        bool bHas = false;
        bool bFinal = false;
        FLDOpponentBodyIntent Intent;
        FLDSpatialOrderRequest Request;
        ELDOpponentOrderStatus Status = ELDOpponentOrderStatus::None;
        int64 SentAtMs = 0;
        // Spec §13 path cost: this order walks to a detour waypoint; on completion the final leg to FinalGroundCm follows.
        bool bDetour = false;
        FVector FinalGroundCm = FVector::ZeroVector;
    };
    // A Stop awaiting the Actions phase that applies it; never re-sent for the same orders while unapplied.
    struct FStopTrack
    {
        bool bHas = false;
        FLDMoveIdentity Identity;
        int64 SentAtMs = 0;
        int32 Attempts = 0;
    };
    // The latest direct action; it owns the body until its receipt is final.
    struct FActionTrack
    {
        bool bHas = false;
        bool bFinal = false;
        FLDOpponentBodyIntent Intent;
        uint64 DirectSequence = 0;
        int64 SentAtMs = 0;
    };
    // 连珠炮 (Review1-A): a barrage skill sent at a visible target: until its last shot can fire the adapter keeps leading
    // that target from its own observation (its last sighting and the motion its sightings show) and syncs the lead as the
    // barrage's live aim (ALDCombatDirector::SubmitBarrageAim) every BarrageAimEveryMs.
    struct FBarrageTrack
    {
        bool bHas = false;
        uint64 DirectSequence = 0;
        uint32 Life = 0;
        FGuid Handle;
        uint32 Epoch = 0;
        ELDDemoTargetMode Mode = ELDDemoTargetMode::Self;
        double FlightSpeedCmPerSec = 0.;
        int64 FixedMs = 0;
        int64 UntilMs = 0;
        int64 NextAimAtMs = 0;
        FVector LastFootCm = FVector::ZeroVector;
        int64 LastSeenAtMs = -1;
        FVector VelocityCm = FVector::ZeroVector;
    };
    static constexpr int64 BarrageAimEveryMs = 50;
    // Slack past the windup and window for the request's admission and the authority step of the last shot.
    static constexpr int64 BarrageAimSlackMs = 250;
    void SteerBarrage(ALDGameMode& Mode, int64 NowMs);
    void TrackBarrage(const FLDOpponentDecisionFrame& Frame, const FLDOpponentBodyIntent& Intent, uint64 Sequence, uint32 Life,
        int64 NowMs);
    // The one build command awaiting its final receipt; a second build change is never sent meanwhile.
    struct FBuildTrack
    {
        bool bHas = false;
        FLDReceiptQuery Query;
        FLDOpponentRetryKey Key;
        int64 SentAtMs = 0;
    };
    // Authorized inputs of one decision, all read after the same completed publication.
    struct FReads
    {
        FLDOwnerState Owner;
        bool bCombat = false;
        FLDCombatCaller CombatCaller;
        FLDCombatOwnerView Combat;
        // D26: serial of the public airdrop this contender holds as claimed, zero when none.
        uint64 ClaimedAirdrop = 0;
    };

    bool BuildFrame(ALDGameMode& Mode, int64 NowMs, FReads& Reads, FLDOpponentDecisionFrame& Frame, FString& Error) const;
    // The final's static route rows (ALDGameMode::GetFinalRoutes) as the last frame took them: BuildFrame moves them into the
    // frame while they still equal the mode's and Tick takes them back after the decision, so a decision copies them only
    // when they changed.
    mutable TArray<FLDOpponentRoute> FinalRoutesMemo;
    bool ReadPathTo(const FVector& FootCm, const FVector& GoalCm, double& OutCm, FString& Error) const;
    // Turf Rush path lengths (FLDOpponentDecisionFrame::CapturePathCm/GatePathCm), reused for TurfPathRefreshMs.
    static constexpr int64 TurfPathRefreshMs = 1000;
    mutable TOptional<double> TurfPathCache;
    mutable TOptional<double> GatePathCache;
    mutable int64 TurfPathAtMs = MIN_int64;
    mutable uint32 TurfPathGeneration = 0;
    void SettleOrders(const FReads& Reads, const FLDOpponentDecisionFrame& Frame, int64 NowMs, FString& Problem);
    // Spec §13 path cost: the cheapest of the direct walk and one detour around each enemy ground state in the way, by
    // GroundWeightedCm over real registry paths. A direct walk that runs into a visible camp member within
    // BodyLookaheadCm is replaced by a detour around that body (B01 T03-02). True when a detour waypoint replaced the goal
    // (Out); false keeps it. bOnlyBodies: only a walk blocked by a body is replaced (a kept walk's later check).
    bool RouteAroundGrounds(const FLDOpponentDecisionFrame& Frame, const FVector& FootCm, const FLDSpatialOrderRequest& Request,
        FVector& Out, bool bOnlyBodies = false, const FLDOpponentUnit** OutWalling = nullptr) const;
    // Sends one ground-walk leg of Intent and makes it the candidate; false when refused on receipt or out of identities.
    bool SubmitWalk(const FReads& Reads, const FLDOpponentBodyIntent& Intent, FLDSpatialOrderRequest Request, bool bDetour,
        const FVector& FinalGroundCm, const FLDOpponentSelf& Self, int64 NowMs, FString& Problem);
    void FinishIncumbent(ELDOpponentSettle Settle, const FLDOpponentSelf& Self, int64 NowMs);
    void SettleDirectAction(ALDGameMode& Mode, const FReads& Reads, const FLDOpponentSelf& Self, int64 NowMs, FString& Problem);
    void SettleBuild(ALDGameMode& Mode, const FLDOpponentSelf& Self, int64 NowMs, FString& Problem);
    void ComposeFrame(FLDOpponentDecisionFrame& Frame) const;
    void DispatchBody(ALDGameMode& Mode, const FReads& Reads, const FLDOpponentDecisionFrame& Frame,
        const FLDOpponentBodyIntent& Intent, int64 NowMs, FString& Problem);
    void DispatchBuild(ALDGameMode& Mode, const FReads& Reads, const FLDOpponentDecisionFrame& Frame,
        const FLDOpponentBuildIntent& Intent, int64 NowMs, FString& Problem);
    void Learn(const FLDOpponentRetryKey& Key, ELDOpponentSettle Settle, const FLDOpponentSelf& Self, int64 NowMs);
    FLDOrderCaller OrderCaller(const FReads& Reads);
    void ForgetBodyWork();
    void Report(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision, const FString& Problem);
    void NoteContest(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision);
    // B01: one LD_AI_DODGE line per enemy warning that covered the own foot: when a dash out of it is sent, or when it
    // ends (landed or out of sight) undodged, with what held the dash back at the last decision inside its window.
    void WatchDodges(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision, int64 NowMs);
    // Phase 2F 终局遥测 (OPPONENT_AI.md「终局遥测」): one LD_AI_* line per final note of the decision, and the result of every
    // interrupt cast at a reading carrier as the public row shows it within BreakWatchMs (LD_AI_CHANNEL_BREAK state=result).
    void ReportFinalNotes(const FLDOpponentDecisionFrame& Frame, const FLDOpponentDecision& Decision, int64 NowMs);
    struct FBreakWatch
    {
        uint64 Serial = 0;
        bool bEscort = false;
        FGuid Carrier;
        uint8 Slot = 0;
        int64 AtMs = 0;
        // The least read time left seen while the read ran: a later, longer remainder means the progress was lost and the
        // carrier started over within one decision step (broken), which a pause and resume never does.
        int64 MinLeftMs = MAX_int64;
    };
    TArray<FBreakWatch> BreakWatches;
    static constexpr int64 BreakWatchMs = 2000;
    // A read left longer than the least seen by more than this restarted (clock steps and rounding stay below it).
    static constexpr int64 BreakRestartSlackMs = 200;
public:
    // LD_AI_CHANNEL_BREAK state=result: what the public row shows of a watched read now ("carrier_changed", "broken", "held"),
    // or null while it still runs (InOutMinLeftMs keeps the least read time left seen).
    static const TCHAR* ChannelBreakVerdict(const FGuid& WatchedCarrier, const FGuid& Carrier, int64 DueAtMs, bool bHeld,
        int64 NowMs, int64& InOutMinLeftMs);
private:
    void ReportTally();

    FLDAIContenderBinding Binding;
    TSharedPtr<const FLDDemoContentSnapshot> Content;
    TArray<FLDOpponentPOI> POIs;
    FLDOpponentPolicyState Policy;
    FOrderTrack Incumbent;
    FOrderTrack Candidate;
    FStopTrack StopTrack;
    FActionTrack Action;
    FBarrageTrack Barrage;
    FBuildTrack Build;
    FLDMoveIdentity LastIdentity;
    // Life whose body-scoped requests are tracked; a change drops them without teaching the policy.
    uint32 BodyLife = 0;
    // Match-wide: Combat keeps one direct high-water mark per contender across lives.
    uint64 DirectSequence = 0;
    // Build request ids from 1, consumed only when the domain reserved the sequence.
    uint64 BuildRequestId = 1;
    FLDOpponentDecisionClock DecisionClock;
    // The own projected attributes of the last frame, reused while their projection inputs are unchanged.
    mutable LDOpponentFrame::FOwnProjectionCache OwnProjection;
    // A detour waypoint whose leg completed and that routing round the same body picks again: that leg completes at once,
    // so the walk goes on to its goal instead of detouring there again every order query.
    TOptional<FVector> SpentDetourCm;
    // B01 T03-02: the camp member last found walling off the kept walk, published to the policy until UntilMs.
    struct FWalled
    {
        FGuid Handle;
        uint32 Epoch = 0;
        int64 UntilMs = 0;
    };
    // Renewed by ComposeFrame while the own attack on it is still under way.
    mutable FWalled Walled;
    struct FDodgeWatch
    {
        FName Source;
        int64 SeenAtMs = 0, ImpactAtMs = 0, LastRemainingMs = 0;
        bool bCovered = false, bEverCovered = false, bDashed = false;
        // What held the dash back at the last decision inside the dodge window ("early": none fell inside it).
        const TCHAR* Reason = TEXT("early");
    };
    // WatchDodges: the covering warnings of the current life by handle.
    TMap<FGuid, FDodgeWatch> DodgeWatch;
    uint32 DodgeLife = 0;
    bool bClosed = false;
#if WITH_DEV_AUTOMATION_TESTS
    bool bResearchPaused = false;
#endif
    bool bRetiring = false;
    bool bTallyReported = false;
    // The breakout goal is logged once it is drawn; its progress, from the last decided frame, closes the match summary.
    bool bGoalReported = false;
    int32 GoalCards = 0, GoalCardsTotal = 0;
    // The duel answer and threat of the last decision: a walk out of one threat spans many decisions and is logged once.
    uint8 LastDuelAnswer = 0, LastDuelThreat = 0;
    uint64 LastClaimedAirdrop = 0;
    // #153: drawn once per match from the core's server random stream: the moment after the countdown began from which
    // this adapter makes its countdown build decisions (1-4 s).
    int64 OpeningPickAfterMs = 0;
    FLDOpponentRequestTally Tally;
    // DEV A/B (-LDAILegacySeats, -LDAITacticsOff; OPPONENT_AI.md「同场对照」): the LDOpponentTactic bits this seat plays without.
    // Read once at bind; always 0 in shipping builds.
    uint32 TacticsOff = 0;
    // 战斗个性: this seat's archetype for the match, drawn at bind.
    ELDOpponentPersona Persona = ELDOpponentPersona::Balanced;
    // 淫人王 step 2: the authority ms of the last decision (a duel decides every FLDOpponentDuel::TickMs, and at a seen attack's
    // reaction moment).
    int64 LastDecisionMs = -1;
    static constexpr int64 DuelTickMs = 100;
#if WITH_DEV_AUTOMATION_TESTS
    // DEV build evaluation (-LDBuildEvaluation only): the profile the Host probe staged for this contender, taken at bind.
    // It replaces only the decision; frames, requests, receipts and failure memory stay this adapter's.
    TSharedPtr<FLDEvaluationRun> Evaluation;
    // WarningReactMs: true once (per warning) when a warning on the own foot, seen at every tick, has been in sight for the
    // reaction time and lands within LDOpponentPolicy::DodgeLeadMs, so the decision comes then, not at the next interval.
    bool EvaluationWarningDue(ALDGameMode& Mode, int64 NowMs);
    TSet<FGuid> WarningsDecided;
#endif
    FLDMatchContext RetiringMatch;
    ELDOpponentMode ReportedMode = ELDOpponentMode::Stopped;
    ELDOpponentReason ReportedReason = ELDOpponentReason::None;
    FString ReportedProblem;
};
