#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Framework/LDGameState.h"
#include "Framework/LDLifeAuthority.h"
#include "Framework/LDMatchTimeline.h"
#include "Development/LDProgressionRules.h"
#include "Development/LDCampGrowth.h"
#include "Framework/LDCaptureReducer.h"
#include "Framework/LDMatchProviders.h"
#include "World/LDCaptureCircle.h"
#include "World/LDAirdrop.h"
#include "World/LDFieldMarkers.h"
#include "World/LDFieldCommissions.h"
#include "World/LDWorldQueryTypes.h"
#include "World/LDLeaderNotice.h"
#include "World/LDFieldPacing.h"
#include "World/LDFieldEscort.h"
#include "World/LDRestDummy.h"
#include "Framework/LDPacingTypes.h"
#include "Vision/LDViewTypes.h"
#include "Core/LDLog.h"
#include "Framework/LDTurfRush.h"
#include "Navigation/LDBodyUnstuck.h"
#include "LDGameMode.generated.h"

class ALDVisionDirector;
enum class ELDControlKind : uint8;
class ALDCombatDirector;
class ALDPlayerController;
class ALDCharacter;
class FLDDemoContentSnapshot;
struct FWorldContext;
struct FLDNativeMotionBatch;
struct FLDCommittedDeath;
struct FLDReactionAssistView;
enum class ELDReactionAssistDelivery : uint8 { Sent, Unavailable, AuthorityFault };
struct FLDAggressiveIntent;
struct FLDProtectionReceipt;
struct FLDBodyCombatState;
// One camp member body prepared by the camp owner for a group-atomic life commit.
struct FLDCampMemberSpawn
{
    FGuid EntityId;
    ALDCharacter* Body=nullptr;
    FName MonsterId;
    uint8 CampStage=0; // #97 growth stage of this life; the Boss is always 0
    ELDCampAffix Affix=ELDCampAffix::None; // P6 spec §11.2: this camp spawn's affix
    bool bPeddler=false; // P6 spec §11.3: the second-hand dealer
    TArray<FLDCampCard> Cards; // the camp cards this spawn carries (Development/LDCampGrowth.h)
};
struct FLDContenderRecord
{
    FGuid Session;
    FLDOwnerState State;
    FString Name;
    ELDContenderKind Kind = ELDContenderKind::Human;
    uint64 ReadyRosterRevision = 0;
    FLDSessionRequestWindow SessionRequests;
    // Result accounting: kept after an ordinary leave until the room returns to the Lobby.
    bool bLeft = false;
    bool bDisconnected = false;
    FGuid ReconnectTicket;
    uint64 Kills = 0;
    uint64 Deaths = 0;
    uint64 Assists = 0;
};

UCLASS()
// The single owner of the match, its lives and the authority clock. Domains that need only a slice read it through
// ILDMatchAuthority / ILDLifeAuthority (Framework/LDMatchAuthority.h, Framework/LDLifeAuthority.h).
class LOCKDOWN_API ALDGameMode : public AGameModeBase, public ILDLifeAuthority
{
    GENERATED_BODY()
public:
    ALDGameMode();
    virtual bool IsVFXTestMode() const { return false; }
    // 淫人王 plan v2: the ruleset this match plays (LDRuleset.h). The classic match is Classic.
    virtual ELDRuleset GetRuleset() const { return ELDRuleset::Classic; }
    // A match that starts straight on its field, with no timeline rests, pacing, airdrops or world camps: the practice field
    // and the brawl arena, each of which adds its own flow. Exactly IsVFXTestMode() before the brawl existed.
    bool IsDirectFieldMode() const { return GetRuleset() != ELDRuleset::Classic; }
    bool IsBrawlMode() const { return GetRuleset() == ELDRuleset::Brawl; }
    // The opponent AI names of Slots against the humans in this room (LDMatchLifecycle::ResolveOpponentAINames).
    TArray<FString> OpponentAINames(TConstArrayView<FGuid> Slots) const;
    virtual void InitGame(const FString& MapName,const FString& Options,FString& ErrorMessage) override;
    virtual void StartPlay() override;
    virtual void RestartPlayer(AController* NewPlayer) override;
    virtual int32 GetNumPlayers() override;
    virtual void PreLogin(const FString& Options,const FString& Address,const FUniqueNetIdRepl& UniqueId,FString& ErrorMessage) override;
    virtual FString InitNewPlayer(APlayerController* NewPlayerController,const FUniqueNetIdRepl& UniqueId,const FString& Options,const FString& Portal=TEXT("")) override;
    virtual void PostLogin(APlayerController* NewPlayer) override;
    virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
    virtual void Logout(AController* Exiting) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    // ---- ILDMatchAuthority ----
    virtual const FLDMatchContext& GetMatchContext() const override { return MatchContext; }
    bool IsDemoRoom() const { return bDemoWorld && bEntryAccepted; }
    virtual bool IsGameplayWriteOpen(const FLDMatchContext& Context) const override;
    bool CanParkDisconnectedMember(ALDPlayerController& Controller) const;
    bool ParkDisconnectedMember(ALDPlayerController& Controller, FString& Error);
    bool ResumeRoomMember(ALDPlayerController& Controller, const FGuid& Ticket, FString& Error);
    void LeaveRoomMember(ALDPlayerController& Controller);
    // A match is being played (rest, field or final field) with exactly one human still in the room: its menu may pause it.
    bool IsSoloPlay() const;
    static bool SoloPlay(ELDMatchPhase Phase, TConstArrayView<FLDContenderRecord> Records);
    // ---- #198 rest phases and field clock (Framework/LDGameModeRest.cpp) ----
    // A rest of the current match is running (any step); the world (camps, Boss, airdrop, leader) is frozen.
    bool IsRestPhase(const FLDMatchContext& Context) const;
    // Build-command stage for the growth domain: Live in the field, Rest in the open rest steps (build/training and the
    // payout), RestLocked in every other rest step, Closed otherwise.
    virtual LDProgression::EMatchStage ReadBuildStage(const FLDMatchContext& Match) const;
    // Field progress T (ms) at the current authority instant; frozen outside the field, 0 before the first field.
    int64 GetFieldNowMs() const;
    bool IsFieldRunning() const;
    virtual bool IsShowdown() const override { return Timeline.GetStage() == ELDMatchStage::FinalField; }
    int64 NextShowdownDueMs() const;
    // The authority ms at which T reaches FieldAtMs inside the running segment; MAX_int64 when the field is not running,
    // it is already reached, or it lies after this segment's end. For driver step planning.
    int64 FieldDueAuthorityMs(int64 FieldAtMs) const;
    // Next timeline boundary (rest step end or segment end); MAX_int64 in the final field or outside a match.
    int64 NextTimelineDueMs() const;
    const FLDMatchTimeline& GetTimeline() const { return Timeline; }
    // Spec §10.4: the field respawn wait of a contender dying at Level (6 + 0.5 x level s; exam week adds its bonus).
    int64 FieldRespawnWaitMs(int32 Level) const;
    // RespawnsAndWorld: settles every timeline transition due at this boundary except the build lock, which waits for
    // the same boundary's Transactions so operations committed at the deadline count. False only on an authority fault.
    bool AdvanceTimeline(const FLDGameplayWritePermit& Permit, FString& Error);
    // Transactions (after the growth commands of the boundary): opens the rest's skill slot and locks the build when due.
    bool LockTimelineBuild(const FLDGameplayWritePermit& Permit, FString& Error);
    // The field world pauses at a field -> rest boundary and resumes at rest -> field (RespawnsAndWorld permit). Other
    // world owners (charms, ...) add their own rest entry/exit here.
    bool EnterRestWorld(const FLDGameplayWritePermit& Permit, FString& Error);
    bool ExitRestWorld(const FLDGameplayWritePermit& Permit, FString& Error);
    // Whether a contender currently has a rest life (combat-free, on the city map), not a field life.
    virtual bool IsInRestSpace(const FGuid& Contender) const override;
    static FGuid RestIsolationGroup() { return FGuid(0x198, 0x52455354, 0x4c4f554e, 0x47450001); }
    bool IsRestReady(const FGuid& Contender) const { return RestReady.Contains(Contender); }
    bool CanRestReady(const FGuid& Contender) const;
    ELDRestReadyResult SubmitRestReady(ALDPlayerController& Controller, uint32 Generation, uint8 RestIndex, int64 StartedAtMs, bool bReady);
    // The current living body of a contender and its committed foot; false when it has none.
    virtual bool ReadLivingBody(const FGuid& Contender, FLDCombatBodyRef& OutBody, FVector& OutFootCm) const override;
    // Inside an authority step, after Motion: the native motion the contender's living body completed in this step;
    // null when it has none.
    const FLDNativeMotionBatch* ReadStepMotion(const FGuid& Contender) const;
    virtual bool IsContenderPresent(const FGuid& Contender) const override { return IsMemberPresent(Contender); }
    const TArray<FGuid>& GetRosterOrder() const { return RosterOrder; }
    virtual const FLDAuthorityStep& GetAuthorityStep() const override { return AuthorityStep; }
    virtual double GetAuthorityNowSeconds() const override { return AuthorityNowSeconds; }
    virtual int64 GetAuthorityNowMs() const override { return AuthorityNowMs; }
    virtual ELDCommitReject ValidateWritePermit(const FLDGameplayWritePermit& Permit, ELDCommitPhase Phase) const override;
    ELDCommitReject ValidateMotionStep(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body) const;
    virtual ELDCommitReject ResolveBody(const FLDMatchContext& Match, const FLDCombatBodyRef& Body, ALDCharacter*& Out) const override;
    virtual bool ReadBodyRef(const ALDCharacter& Body, FLDCombatBodyRef& Out) const override;
    bool CaptureIncomingTime(int64& NotBeforeMs, FString& Error) const;
    virtual bool ReportAuthorityFault(const FLDMatchContext& Match, const FString& Diagnostic) override;
    void ShowPlayerDashFx(const ALDCharacter& Actor, const FVector& Direction);
    void ShowPlayerWallImpact(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, const FVector& Contact);
    // Mechanic presentation (LDGameModeMechanicFx.cpp): to everyone who sees the body (it is named to its own player, Pusher's
    // player is told it pushed), or who sees the point (Involved always hears of it).
    void ShowBodyMechanicFx(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, ELDMechanicFx Kind, const FVector& At, const FVector& Other,
        uint8 Elements, uint8 Strength, const FGuid& Pusher);
    void ShowPointMechanicFx(ELDMechanicFx Kind, const FVector& At, const FVector& Other, uint8 Elements, uint8 Strength, const FGuid& Involved);
    void ShowChainHop(const FGuid& Chainer, const FVector& From, const FVector& To, uint8 Elements)
    { ShowPointMechanicFx(ELDMechanicFx::ChainHop, From, To, Elements, 0, Chainer); }
    void ShowReflectFlash(const FGuid& Holder, const FVector& At, const FVector& Out, bool bFlight)
    { ShowPointMechanicFx(bFlight ? ELDMechanicFx::FlightReflect : ELDMechanicFx::BodyTurned, At, At + Out.GetSafeNormal2D() * 100., 0, 0, Holder); }
    void ShowBodyHitFx(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, ELDObservedBodyHitFx Kind, const FGuid& ConsumedFlight = FGuid());
    virtual bool ReadContenderLife(const FLDMatchContext& Match, const FGuid& ContenderId, FLDContenderLifeRead& Out, FString& Error) const override;
    bool ReadObservedPublicFacts(const FLDMatchContext& Match, const FLDCombatBodyRef& Body,
        FLDObservedPublicFacts& Out, FString& Error) const;
    bool ReadBodyMotionStream(const FLDMatchContext& Match, const FLDCombatBodyRef& Body, FGuid& Out, FString& Error) const;
    FLDLobbyView ReadLobby() const;
    FLDSessionReceipt ProcessSessionCommand(ALDPlayerController* Controller, const FLDSessionRequest& Request);
    FLDOwnerState* StateFor(ALDPlayerController* Controller);
    FGuid ContenderId(ALDPlayerController* Controller) const;
    void SyncOwner(ALDPlayerController* Controller);
    bool IsPlaying() const;
    bool IsFinished() const;
    // --- Capture, result and match lifecycle (capture/endgame module) ---
    // Next integer boundary the authority driver must stop at; MAX_int64 when none.
    int64 NextCaptureDueMs() const;
    // D21 (#79): the public dorm disks of this match; empty outside a running match.
    // D26 (#79): the current airdrop of this match; inactive outside a running match.
    const FLDAirdropState& GetAirdrop() const { return Airdrop; }
    // RespawnsAndWorld: announces and lands the scheduled drop. False only on an authority fault.
    bool AdvanceAirdrop(const FLDGameplayWritePermit& Permit, FString& Error);
    // Transactions (growth applies only there or in DeathsAndRewards): the first living contender inside the pickup disk
    // of a landed drop claims it through the growth reward composite. False only on an authority fault.
    bool ClaimAirdrop(const FLDGameplayWritePermit& Permit, FString& Error);
    // One drop's claim: the first unprotected toucher of a landed drop takes the airdrop reward Event (LDFieldRewardEvent).
    bool ClaimDrop(FLDAirdropState& Drop, FName Event, const FLDGameplayWritePermit& Permit, FString& Error);
    // A whole camp clear leaves a recovery orb on its anchor; the first living contender to touch it takes it.
    void DropCampPickups(const FVector& PositionCm, FName CampId, ELDDemoCampTier Tier);
    bool ClaimRecoveryOrbs(const FLDGameplayWritePermit& Permit, FString& Error);
    const TArray<FLDRecoveryOrbView>& GetRecoveryOrbs() const { return RecoveryOrbs; }
    // Driver step planning: the next airdrop announcement or landing boundary, MAX_int64 when none.
    int64 NextAirdropDueMs() const;
    // #198 outer §5 camp markers (World/LDFieldMarkers.h, Framework/LDGameModeFieldMarkers.cpp), keyed to field progress T.
    const FLDFieldMarkerState& GetFieldMarkers() const { return FieldMarkers; }
    // D3 personal commissions (World/LDFieldCommissions.h), driven beside the markers: assigned at the F2/F3 marker reveal,
    // advanced by the same camp clears, expired at the same rest entry. Owners read only their own (FLDOwnerPacingView).
    const FLDFieldCommissionState& GetFieldCommissions() const { return FieldCommissions; }
    // RespawnsAndWorld, only while a field segment runs: reveals the segment's markers when due. False only on a fault.
    bool AdvanceFieldMarkers(const FLDGameplayWritePermit& Permit, FString& Error);
    // RespawnsAndWorld at a field-to-rest boundary: the segment's unclaimed markers expire without any reward.
    bool EndFieldMarkersForRest(const FLDGameplayWritePermit& Permit, FString& Error);
    int64 NextFieldMarkerDueMs() const;
    // DeathsAndRewards (camp owner, after the death that cleared CampId at field progress FieldMs): the first clear of a
    // revealed marker's camp gives its credit owner the marker reward once. Without an eligible contender owner it stays open.
    bool ConsumeCampClear(FName CampId, const FGuid& ClearOwner, int64 FieldMs, const FLDGameplayWritePermit& Permit, FString& Error);
    // DeathsAndRewards or Transactions: pays one map event reward (#198 G) through the growth composite. A retryable
    // refusal stays owed and is retried at each later Transactions boundary; any other refusal is an authority fault.
    bool PayFieldReward(const FGuid& Recipient, FName Event, uint64 Serial, int64 XP, ELDFieldRewardKind Kind,
        const FLDGameplayWritePermit& Permit, FString& Error, int32 PointScale = 1);
    // Transactions: retries every owed map event reward once.
    bool RetryFieldRewards(const FLDGameplayWritePermit& Permit, FString& Error);
    // RespawnsAndWorld: retires a living camp body (the Boss leaving the field) without a death: no kill credit, reward
    // or refresh. The camp owner destroys its actor afterwards.
    bool RetireCampBody(const FLDCombatBodyRef& Body, const FLDGameplayWritePermit& Permit, FString& Error);
    // D27 (#79) 上热搜: RespawnsAndWorld names the leader at each refresh boundary. False only on an authority fault.
    bool AdvanceLeaderNotice(const FLDGameplayWritePermit& Permit, FString& Error);
    int64 NextLeaderDueMs() const;
    const FLDLeaderState& GetLeaderNotice() const { return LeaderNotice; }
    // ---- P6 field pacing (Framework/LDGameModePacing.cpp; World/LDFieldPacing.h) ----
    // APP_SPEC §2.1: the hotspot ruling the running field segment (None in a rest or before a vote decided it), or the final's
    // second hotspot 终局狂潮 (SecondaryDaily) once it joined.
    virtual bool HasDaily(ELDDailyModifier Modifier) const override { return LDPacing::DailyHas(ActiveDaily(), SecondaryDaily(), Modifier); }
    virtual int64 ArenaCooldownHasteBp(const FGuid& Contender) const override;
    ELDDailyModifier ActiveDaily() const;
    // 终局狂潮 (SHOWDOWN.OvertimeDailyRemainingSec): the final's second hotspot, None before it joined or outside the final.
    // It is always one the final may offer, so the timed-field hotspot machinery (typhoon, swap, bounty, potato, rain,
    // tether), which reads ActiveDaily alone, never needs it.
    ELDDailyModifier SecondaryDaily() const;
    // RespawnsAndWorld, only in the final field: picks the second hotspot once the final has
    // SHOWDOWN.OvertimeDailyRemainingSec left. False only on an authority fault.
    bool AdvanceOvertimeDaily(const FLDGameplayWritePermit& Permit, FString& Error);
    // The hotspot each segment was voted (None until decided); index 3 is the final.
    const TArray<ELDDailyModifier>& GetSegmentDaily() const { return SegmentDaily; }
    ELDDailyVoteResult SubmitDailyVote(ALDPlayerController& Controller, uint32 Generation, uint8 Segment, uint8 Choice);
    const FLDObjectiveState& GetObjective() const { return Objective; }
    // The one-way rail applies to contender bodies on the field, never to projectiles, monsters or read-only traces.
    const FLDObjectiveView* ArenaFenceFor(const FLDCombatBodyRef& Body) const;
    // Where Body's own leap or reel From -> To may go: held by the one-way rail, and in 淫人王 by the ring's standing rails.
    FVector BoundTravel(const FLDCombatBodyRef& Body, const FVector& From, const FVector& To) const;
    bool ArenaBlocksTeleport(const FLDCombatBodyRef& Body, const FVector& FromFoot, const FVector& ToFoot) const;
    const FLDLockerState& GetLockers() const { return Lockers; }
    const FLDPeddlerPlan& GetPeddler() const { return Peddler; }
    // Driver step planning: the next objective, locker, dealer, rain or typhoon boundary (MAX_int64 when none).
    int64 NextPacingDueMs() const;
    // RespawnsAndWorld, only while a timed field segment runs: objective phases, the dealer's arrival and departure, the
    // rain and the typhoon. False only on an authority fault.
    bool AdvanceFieldPacing(const FLDGameplayWritePermit& Permit, FString& Error);
    // Transactions: mini flag spray and win, the settled arena winner's reward, locker channels and openings, each paid through the growth
    // composite. False only on an authority fault.
    bool ClaimFieldPacing(const FLDGameplayWritePermit& Permit, FString& Error);
    // Combat (Effects): one committed contender-on-contender hit; the open arena counts it when both stand inside.
    void NoteContenderDamage(const FGuid& Attacker, const FGuid& Victim, int64 DamageP2);
    // 烫手山芋: a basic punch of Attacker landed on contender Victim (the bomb passes on).
    void NoteBasicContenderHit(const FGuid& Attacker, const FGuid& Victim);
    // 悬赏: how many kills a kill of Victim scores now (DAILY.BountyKillScoreScale on the bounty target, else 1).
    uint64 KillScoreOf(const FGuid& Victim) const;
    // 烫手山芋: a contender died, killed by Killer (invalid when unowned); the bomb he carried passes on.
    void NoteDailyDeath(const FGuid& Victim, const FGuid& Killer);
    // The capture path's hard control on a living contender (spec §10.3 mini flag, §11.3 locker interruption).
    // A hard control on a field contender; bSprayHeld when 盾在人在 keeps his mini flag spray (a locker channel still breaks).
    void NotePacingControl(const FGuid& Contender, bool bSprayHeld = false)
    {
        PacingControlled.Add(Contender);
        if (!bSprayHeld) { PacingSprayBroken.Add(Contender); }
    }
    // Spec §10.4: the dead contender's candidate spawns and its choice; null without one.
    const FLDSpawnChoice* FindSpawnChoice(const FGuid& Contender) const { return SpawnChoices.Find(Contender); }
    ELDSpawnChoiceResult SubmitSpawnChoice(ALDPlayerController& Controller, uint32 Generation, uint32 Life, uint8 Index);
    // Spec §13 (AI): the AI's choice, the candidate nearer the nearest public goal; in the final while a rival carries the
    // emblem, the respawn ahead of his public marker on the main route (LDOpponentPolicy::InterceptRespawn, Phase 2F).
    ELDSpawnChoiceResult ChooseSpawnForAI(const FGuid& Contender);
    // Phase 2F: the final's routes from the turf to each gate (main and side), as BeginShowdown extracted them from the
    // static map (public geometry every opponent reads, OPPONENT_AI.md).
    const TArray<LDFieldEscort::FRoutePair>& GetFinalRoutes() const { return Chase.Routes; }
    // Spec §10.4: whether a committed death was a trending contender's (its killer and assisters take the bounty).
    bool IsBountyDeath(const FLDDeathKey& Key) const { return BountyDeaths.Contains(Key); }
    // Phase 2D bounty pool: the points a trending contender's death pays its killer, its saved pool clamped to
    // REWARD.BountyPoints..BountyMaxPoints (0 for any other death).
    int64 BountyPointsOf(const FLDDeathKey& Key) const;
    // Phase 2D: the bounty pool a trending contender has saved up now (LEADER.SurvivalPointSec per point), 0 for anyone else.
    int32 BountyPoolOf(const FGuid& Contender) const;
    // Phase 2D 饥饿猎场 (World/LDCampActivation.h): the camps that stand in timed field segment Segment (0-based); null when
    // the match plans none (the test field stands every camp).
    const TArray<FName>* ActiveCampsOf(uint8 Segment) const;
    // Phase 2D headline events: pays Recipient the headline (XP and Kind's points) through PayFieldReward, then bursts Orbs
    // point orbs (属性回血球) around CentreCm onto legal ground; one contender picks at most PickLimit of them (0: any).
    bool PayEventHeadline(const FGuid& Recipient, FName Event, uint64 Serial, int64 XP, ELDFieldRewardKind Kind,
        const FVector& CentreCm, int32 Orbs, int32 PickLimit, const FLDGameplayWritePermit& Permit, FString& Error, int32 PointScale = 1);
    // Bursts Count point orbs of the event (Event, Serial) around CentreCm, at most PickLimit per contender (0: any). DelayMs
    // of field progress later when positive (the Boss's fall), else now.
    void BurstPointOrbs(FName Event, uint64 Serial, const FVector& CentreCm, int32 Count, int32 PickLimit, int64 DelayMs = 0);
    // Whether a contender of this match is an opponent AI (AI.XPBonus scales its XP).
    bool IsOpponentAI(const FGuid& ContenderId) const;
    // A world owner (the camp director's Boss) changed what the public match view shows.
    void MarkPublicMatchDirty() { bPublicMatchDirty = true; }
    // Driver phase entries, called in order after Transactions with the matching permit.
    bool ExecuteCapturePhase(const FLDGameplayWritePermit& Permit, FString& Error);
    // Locks the unique result and closes the write gate before any cleanup or publication.
    bool ExecuteClosePhase(const FLDGameplayWritePermit& Permit, FString& Error);
    // Permit-free cleanup and public projection after Close, also when Close shut the gate.
    bool ExecuteCapturePublish(const FLDAuthorityBoundary& Boundary, FString& Error);
    // Motion phase: the native batch just accepted for this body.
    ELDCommitReject PublishCaptureMotion(const FLDGameplayWritePermit& Permit, const FLDNativeMotionBatch& Batch);
    // Life provider: Joined/Respawned/ProtectionEnded/Died facts; Left is core-only.
    ELDCommitReject PublishCaptureEligibility(const FLDGameplayWritePermit& Permit, const FLDCaptureEligibilityEvent& Event);
    // Committed root, stun, taunt, silence or knockback interrupts spray. Only a stun also interrupts delivery.
    ELDCommitReject PublishCaptureInterrupt(const FLDGameplayWritePermit& Permit, const FLDCombatBodyRef& Body, ELDControlKind Kind);
    void NotifyLifeCommitted(const FLDLifeNotice& Notice);
    FLDPublicMatchView ReadPublicMatch() const;
    FLDAIRegistrationResult RegisterAIContender(AController& Controller, uint8 RosterSlot, const FLDMatchContext& Match);
    FLDAISelfReadResult ReadAISelf(const FLDAIContenderBinding& Binding) const;
    // Server-only opening timing: draws once while a registered opponent binds during match preparation (#198: the moment
    // from which it makes its countdown build decisions). Seed records the stream state before the draw, so the plan can
    // be replayed without a new RNG.
    bool DrawOpponentOpeningPlan(const FLDAIContenderBinding& Binding, int64& AfterMs, int32& Seed, FString& Error);
    // ---- Playtest log (Framework/LDGameModeTrace.cpp; docs/DEVELOPMENT.md, playtest troubleshooting) ----
    // After each authority advance: one LD_HEARTBEAT line per contender once per authority second (LogLDTrace only), and
    // one LD_CAST line for each Q/W/E release Combat's build ledger counted since the previous advance (and at the result).
    void LogPlaytestHeartbeat();
    // A human's mark key reached the Host (ALDPlayerController::ServerPlaytestMark): LD_PLAYER_MARK when Match is the running
    // match (LDPlaytest::InRunningMatch), otherwise LD_PLAYER_MARK_REJECTED; at most one line per second per contender.
    void LogPlaytestMark(ALDPlayerController& Controller, uint32 Match, uint32 Sequence, int64 ClientAuthorityMs);
    UPROPERTY() TObjectPtr<ALDVisionDirector> Vision;
    virtual ALDVisionDirector* GetVisionAuthority() const override { return Vision; }
    UPROPERTY() TObjectPtr<ALDCombatDirector> Combat;
    // ---- Growth domain directors (spawned and retired by ALDGrowthDirector) ----
    UPROPERTY() TObjectPtr<class ALDGrowthDirector> Growth;
    UPROPERTY() TObjectPtr<class ALDDevelopmentDirector> Development;
    // ---- end Growth ----
    // ---- Combat and life (combat-orders module, Framework/LDGameModeLife.cpp) ----
    // The only protection-removal entry: an admitted aggressive intent removes protection before
    // the action itself is checked; a later action rejection never restores it.
    FLDProtectionReceipt EndProtectionForAggressiveIntent(AController& Caller, const FLDMatchContext& Match,
        const FLDCombatBodyRef& Body, const FLDAggressiveIntent& Intent, const FLDGameplayWritePermit& Permit);
    // Current contender controller binding (human or registered opponent AI); never a camp member.
    ALDPlayerController* FindContenderController(const FGuid& ContenderId) const;
    // Life-domain protection (immune to damage and control); Combat reads it at the hit point. A parked disconnected
    // contender (IsContenderParked) is protected too.
    virtual bool IsContenderProtected(const FGuid& ContenderId) const override;
    // ---- P4-B 断线 3 秒清算 + 脱战保护 (Framework/LDGameModeSession.cpp) ----
    // A human whose connection dropped unexpectedly and who has not resumed (its parked controller holds the seat).
    bool IsContenderDisconnected(const FGuid& ContenderId) const;
    // Past its settlement window (LIFE.DisconnectSettleSec after the disconnect) the living body is parked: untargetable,
    // undamageable, out of crowds and objectives, publicly 重连中, until the same process resumes it in place.
    bool IsContenderParked(const FGuid& ContenderId) const;
    // The authority ms at which a disconnected contender's park begins; 0 when none is pending.
    int64 DisconnectParkAtMs(const FGuid& ContenderId) const { const int64* At = ParkAtMs.Find(ContenderId); return At ? *At : 0; }
    // ---- P4-B 候补席 (Framework/LDGameModeSession.cpp) ----
    // The one public focus a bench spectator follows: the final's emblem carrier, then the escort box's carrier, then the
    // public trending leader (alive), then the Lobby Host. Invalid outside a match.
    virtual FGuid ReadBenchFocus() const;
    // The connected bench spectators (bodiless late joiners), in arrival order.
    void ReadBenchViewers(TArray<ALDPlayerController*>& Out) const;
    bool IsBenchViewer(const ALDPlayerController* Controller) const;
    int32 BenchCount() const { return Bench.Num(); }
    // Camps: registers members on first use and commits one whole group's new lives atomically
    // inside RespawnsAndWorld (no partial group). Bodies are prepared, hidden and unpossessed by camps.
    bool SpawnCampMembers(const TArray<FLDCampMemberSpawn>& Spawns, const FLDGameplayWritePermit& Permit,
        TArray<FLDCombatBodyRef>& OutBodies, FString& Error);
    // Combat provider hooks (Combat\LDCombatProvider.cpp): close cancels live orders; reset drops
    // old-match owner views and camp lives before the core retires bodies and the driver.
    void CloseCombatMatch(const FLDMatchClosed& Closed);
    bool ResetCombatMatch(const FLDMatchReset& Reset, FString& Error);
    // Camps: spawned and destroyed by the Camps match provider (World/LDCampDirector.cpp).
    UPROPERTY() TObjectPtr<class ALDCampDirector> Camps;
    // DEV panel: the hotspot every vote of the next match settles on where it is allowed (None: vote as usual).
    ELDDailyModifier DevDailyPreset = ELDDailyModifier::None;
    // Scene probes: the next match opens no hotspot vote and plays every segment without a hotspot.
    bool bDevDailyOff = false;
#if WITH_DEV_AUTOMATION_TESTS
    void EnableRuntimeDevTest();
    bool IsRuntimeDevTestEnabled() const { return bRuntimeDevTest; }
    virtual bool IsDevPeaceful(const FGuid& Contender) const override { return DevPeaceful.Contains(Contender); }
    virtual bool IsDevInvulnerable(const FGuid& Contender) const override { return DevInvulnerable.Contains(Contender); }
    bool DevSetInvulnerable(const FGuid& Contender, bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Error);
    bool DevSetCountdownPaused(bool bPaused, const FLDGameplayWritePermit& Permit, FString& Error);
    bool DevAdvanceCountdown(int64 SkipMs, const FLDGameplayWritePermit& Permit, FString& Error);
    bool DevDecideMatch(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error);
    // The champion DecideMatch named at this boundary; its Capture phase turns it into the pending proposal.
    TOptional<FGuid> DevDecidedWinner;
    bool DevSetPeaceful(const FGuid& Contender, bool bEnabled, const FLDGameplayWritePermit& Permit, FString& Error);
    bool DevSkipPreparation(const FLDGameplayWritePermit& Permit, FString& Error);
    // A dead field life waiting for its respawn timer respawns at the next boundary.
    bool DevRevive(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error);
    bool DevTeleport(const FGuid& Contender, const FVector& CameraPosition, const FLDGameplayWritePermit& Permit, FString& Error);
    FGuid DevResearchAI(const FGuid& Target) const;
    bool DevControlResearchAI(const FGuid& Target, bool bPaused, const FLDGameplayWritePermit& Permit, FString& Error);
    bool DevResearchSpeed(int64 Percent, const FLDGameplayWritePermit& Permit, FString& Error);
    void DevRestoreResearchSpeed();
#endif
    // A body moved outside its native motion (a teleport such as a swap): its life's motion stream continues from the new
    // foot and support, and a contender's capture presence is judged again there. A failure is an authority fault.
    bool RebaseBodyMotion(const FLDCombatBodyRef& Body, int64 AtMs, ELDCommitPhase Phase, FString& Error);
    // RespawnsAndWorld of a running field or final field: probes each living contender body's route to the main navmesh at
    // LDBodyUnstuck::ProbeIntervalMs and relocates a body without any route for LDBodyUnstuck::NoRouteRelocateMs.
    bool AdvanceBodyUnstuck(const FLDGameplayWritePermit& Permit, FString& Error);
#if WITH_DEV_AUTOMATION_TESTS
    // DEV test session: queues the final rest/return under the next world permit; arena entry and unlock stay real.
    // bOutsideDevelopment when the match is in another phase; false with Detail when nothing changed.
    bool DevOpenCaptureNow(const FLDGameplayWritePermit& Permit, bool& bOutsideDevelopment, FString& Detail);
    // DEV telemetry only: the current match's reduced spray and guard changes; empty outside a match.
    const FLDCaptureDevTally& DevCaptureTally() const { return CaptureReducer.DevTally(); }
#endif
private:
    friend class ALDVFXTestGameMode;
    friend class ALDBrawlGameMode;
#if WITH_DEV_AUTOMATION_TESTS
    bool bDevShowdownEntryPending = false;
    bool bRuntimeDevTest = false;
    TOptional<float> ResearchOriginalSpeed;
    TSet<FGuid> DevPeaceful;
    TSet<FGuid> DevInvulnerable;
#endif
    friend class FLDDemoSessionTest;
    friend class FLDGroundBossBodyTest;
    friend class FLDOwnerViewTeardownTest;
    friend class FLDCaptureSessionTest;
    friend class FLDDemoCoreTest;
    friend class FLDReconnectProtectionTest;
    friend class FLDPartySessionTest;
    friend class FLDPartyParkTest;
    friend class FLDControlFeelElevationAimAndClipTest;
    friend bool LDTestRunDashOrderRetention(class FAutomationTestBase&);
    friend class FLDDemoCoreProbe;
    friend class FLDRewardSettlementTest;
    friend class FLDCaptureInsideStepTest;
    friend class FLDCaptureCombatInterruptTest;
    friend class FLDDemoMechanicsEffectLifetimesTest;
    friend class FLDPlaytestLogHitVampTest;
    friend class FLDCombatCommitControlTest;
    friend class FLDDemoDevTestCommandsTest;
    friend class FLDDemoAssistSettlementTest;
    friend class FLDDemoGrowthBuildCommandsTest;
    friend class FLDGrowthRestOffersTest;
    friend struct FLDGrowthTestAuthority;
    friend struct FLDBuildPrimitivesAccess;
friend struct FLDChaseAccess;
    friend class FLDRestPhaseTest;
    friend class FLDRestCampTrainingTest;
    friend class FLDDevSceneToolsTest;
    friend class FLDDemoOpponentProbe;
    friend class ALDCombatDirector;
    friend class ULDCharacterMovementComponent;
    struct FLDLifeRecord
    {
        ELDVictimKind Kind = ELDVictimKind::Contender;
        ELDLifePhase Phase = ELDLifePhase::Unspawned;
        uint32 Life = 0;
        uint32 RetiredThroughLife = 0;
        uint64 Revision = 0;
        FLDCombatBodyRef Body;
        TWeakObjectPtr<ALDCharacter> Actor;
        int64 RespawnAtMs = 0;
        int64 RespawnDurationMs = 0;
        int64 ProtectedUntilMs = 0;
        uint64 CompletedMotionStep = 0;
        uint64 SpawnSequence=0;
        uint32 SpawnForLife=0;
        FName SpawnAnchor;
        int32 SpawnOffset=INDEX_NONE;
        // Public identity slot (locked roster position 0..7) for every body of this contender in this match.
        uint8 PresentationSlot=MAX_uint8;
        FGuid MotionStreamId;
        FLDCombatBodyRef MotionBody;
        uint64 MotionThroughSequence=0;
        uint64 MotionAckStep=0;
        uint64 MotionAckSequence=0;
        FVector MotionLastFoot=FVector::ZeroVector;
        bool MotionGrounded=false;
        TWeakObjectPtr<class UPrimitiveComponent> MotionFloor;
        TArray<TSharedPtr<const FLDNativeMotionBatch>> NativeMotion;
    };
    TMap<FGuid, FLDLifeRecord> Lives;
#if WITH_DEV_AUTOMATION_TESTS
    TFunction<void(ALDGameMode&)> DevFieldReturnCommitted;
#endif
    TSharedPtr<const FLDDemoContentSnapshot> DemoContent;
    FLDAuthorityStep AuthorityStep;
    FLDAuthorityBoundary AuthorityBoundary;
    double AuthorityOriginWorldSeconds = 0;
    double LastWorldClockSample = 0;
    double AuthorityNowSeconds = 0;
    int64 AuthorityNowMs = 0;
    uint64 GateRevision = 1;
    const FLDGameplayWritePermit* ActiveWritePermit = nullptr;
    bool bAuthorityInitialized = false;
    bool bAuthorityStepOpen = false;
    bool bAuthorityPhaseExecuted = false;
    // A settlement boundary repeats the instant of a held capture completion: DeathsAndRewards retries, then Close.
    bool bSettlementStep = false;
    ELDCommitPhase LastAuthorityPhase = ELDCommitPhase::Session;
    bool InitializeAuthorityCore(FString& Error);
    bool AvailableAuthorityTime(int64& ThroughMs, FString& Error);
    ELDCommitReject BeginAuthorityStep(ALDCombatDirector& Driver, const FLDMatchContext& Match, int64 EndAtMs);
    // Opens the settlement boundary of a held capture completion at the same authority instant.
    ELDCommitReject BeginSettlementStep(ALDCombatDirector& Driver, const FLDMatchContext& Match);
    bool ExecuteAuthorityPhase(ALDCombatDirector& Driver, ELDCommitPhase Phase,
        TFunctionRef<bool(const FLDGameplayWritePermit&)> Execute, FString& Error);
    bool FinishAuthorityStep(ALDCombatDirector& Driver, FString& Error);
    bool PublishAuthorityClock(FString& Error);
    ELDCommitReject CompleteNativeMotion(const FLDAuthorityStep& Step, const FLDCombatBodyRef& Body,
        const FLDGameplayWritePermit& Permit, TSharedPtr<const FLDNativeMotionBatch> Batch);
    bool AcknowledgeNativeMotion(const FLDMatchContext& Match, const FLDCombatBodyRef& Body,
        uint64 ThroughStep, uint64 ThroughSequence, FString& Error);
    bool SpawnInitialContenders(const FLDGameplayWritePermit& Permit, FString& Error);
    void FaultAuthority(const FString& Error);
    bool IsMemberPresent(const FGuid& EntityId) const;
    bool ProjectLife(ALDPlayerController& Controller, FLDOwnerState& Out, FString& Error) const;
    void RemoveLifeBinding(const FGuid& EntityId);
    FLDMatchContext MatchContext;
    ELDMatchPhase MatchPhase = ELDMatchPhase::Faulted;
    uint64 RosterRevision = 0;
    uint64 LobbyPublicRevision = 0;
    bool bDemoWorld = false;
    bool bEntryAccepted = false;
    FString EntryFailure;
    FString EntryCatalogDigest;
    TArray<FGuid> RosterOrder;
    TArray<FGuid> LobbyAISlots;
    // The frontend's "创建房间" asks for its default opponents (?LDOpponents=); they join the room once its Host is admitted.
    uint8 HostDefaultOpponents = 0;
    // The opponents the room held before it travelled to the brawl arena (?LDRoomAI=), handed back with the room (BeginRoomTravel).
    uint8 RoomOpponents = 0;
    FGuid PreviousLobbyResultId;
    TMap<FGuid, FGuid> PreviousLobbyAI;
    // ---- the results page (App Spec §7, Framework/LDGameModeSession.cpp) ----
    // The present humans' 再来一局 votes on the locked result and the winner moment's end in server world seconds (0 when
    // the match content gave none). The room goes back once every present human votes, when the Host returns it, or (P4-B
    // 柔性回房) when the automatic return that lit once half of them voted runs out.
    TSet<FGuid> RematchVotes;
    double WinnerMomentEndsAt = 0;
    FTimerHandle RematchVoteTimer;
    // P4-B: the automatic return's end in server world seconds (0 while it does not count down), who asked 等我十秒 for
    // this result, and the timer that fires at its end.
    double RematchReturnAt = 0;
    TSet<FGuid> RematchExtenders;
    FTimerHandle RematchCountdownTimer;
    // Starts the winner moment of the result that just locked.
    void OpenRematch();
    void ClearRematch();
    // Every present, connected human voted 再来一局 (and there is at least one).
    bool RematchAgreed() const;
    // P4-B: the present connected humans and how many of them voted.
    void CountRematch(int32& OutHumans, int32& OutVotes) const;
    // Lights, keeps or ends the automatic return from the current votes (before a lobby publication reads it).
    void RefreshRematchCountdown();
    // The automatic return is lit, still has its majority and its end is reached.
    bool RematchCountdownDue() const;
    void ScheduleRematchCountdown();
    // P4-B 断线: the authority ms each disconnected contender's park begins (its settlement window's end).
    TMap<FGuid, int64> ParkAtMs;
    // The settlement window of a disconnect (LIFE.DisconnectSettleSec), from the match content.
    int64 DisconnectSettleMs() const;
    // A disconnect: the window starts now and the contender leaves the spray at once; a resume ends both.
    void BeginDisconnectPark(const FGuid& ContenderId);
    void EndDisconnectPark(const FGuid& ContenderId);
    // Tells the spray reducer that a disconnected contender stopped (or a resumed one again) counts as inside the turf,
    // at the receipt instant; its motion keeps the physical track either way.
    void QueueCapturePresence(const FGuid& ContenderId, bool bInside);
    // ---- P4-B 候补席: bodiless late joiners of a started match, seated at the next return to the room ----
    struct FLDBenchRecord
    {
        FString Name;
        uint64 Order = 0;
    };
    TMap<TWeakObjectPtr<ALDPlayerController>, FLDBenchRecord> Bench;
    uint64 NextBenchOrder = 0;
    // Humans holding a seat of this match: connected or disconnected, not left.
    int32 SeatedHumans() const;
    // Whether a late joiner can wait on the bench now; Code and Reason (Chinese) when it cannot.
    bool CanAdmitBench(const TCHAR*& OutCode, FString& OutReason) const;
    bool AdmitBenchMember(ALDPlayerController* Controller, FString& Reason);
    // The room is back in the Lobby: every bench spectator takes a real seat, each retiring one AI slot when any is left.
    void SeatBenchMembers();
    // The rest build step ends early once every connected human on the roster is ready (FL-09: a disconnected human holds
    // nobody); Humans counts them, false with none.
    bool RestReadyAgreed(int32& Humans) const;
    // Takes the room back to the Lobby when Result is still the locked result and every present human still wants another
    // round; anything older, or a vote withdrawn since, does nothing.
    void ReturnForRematch(FGuid Result);
    bool AdmitRoomMember(ALDPlayerController* Controller, FString& Reason, bool bFromRoomTravel = false);
    bool BeginPracticeTravel(bool bEntering, FString& Detail);
    // 淫人王 plan v2: the room's selected ruleset for its next start (Classic by default). The selection travels with the
    // room (?LDRoomRuleset= on the return travel) so a room that played the brawl comes back with it selected.
    ELDRuleset RoomRuleset = ELDRuleset::Classic;
    bool IsPracticeRoomSelected() const { return RoomRuleset == ELDRuleset::Practice; }
    bool IsBrawlRoomSelected() const { return RoomRuleset == ELDRuleset::Brawl; }
    // Leaves a match world for the room (L_Demo) or, from the room, enters the brawl arena; seamless, every member along.
    bool BeginRoomTravel(ELDRuleset Target, FString& Detail);
public:
    // Back to the room after the results page (the return button or the rematch vote): the classic room retires the match
    // in place; a match played on its own map (the brawl arena) travels the room back to L_Demo.
    virtual bool ReturnToRoom(FString& Error);
    // 淫人王 plan v2 hooks, read by the shared authority on the brawl arena only (classic: nothing happens).
    // RespawnsAndWorld: the mode's own world step (ALDBrawlGameMode: rounds, balls, resets).
    virtual bool AdvanceModeWorld(const FLDGameplayWritePermit& Permit, FString& Error) { Error.Reset(); return true; }
    // Transactions, after the growth commands: the mode's own build work (ALDBrawlGameMode: the picks nobody made in time).
    virtual bool AdvanceModeTransactions(const FLDGameplayWritePermit& Permit, FString& Error) { Error.Reset(); return true; }
    // Whether a contender may act now (attack, cast, dash, parry). Closed, every such request is refused as NotStarted before
    // it costs anything (its protection included), and the contender cannot be hurt.
    virtual bool ModeActionsOpen(const FGuid& Contender) const { return true; }
    // Effects: a contender's hit took AmountP2 from another contender (life and shield together).
    virtual void NoteModeDamage(const FGuid& Source, const FGuid& Victim, int64 AmountP2, int64 VictimMaxHpP2) {}
    // Close: the mode's own result (ALDBrawlGameMode: the champion once the placement round is played).
    virtual bool CloseModeIfDue(const FLDGameplayWritePermit& Permit, FString& Error) { Error.Reset(); return true; }
    // DeathsAndRewards: a contender death the mode scores (after EndContenderLife committed it).
    virtual void NoteModeDeath(const FLDCommittedDeath& Fact, const FGuid& Killer) {}
    // Presentation of a contender's fall in the mode's own way, as its body is about to leave the world (false: the shared one).
    virtual bool PresentModeFall(uint8 Seat, const FVector& FloorCm, float YawDeg, const FVector& Away) { return false; }
    // Close: what the mode's own rules add to the result before it locks (ALDBrawlGameMode: places and records).
    virtual void FillModeResult(FLDResultView& View) const {}
    // The contender a seated one without a living body watches now (its relay carries that one's legal view, as a bench
    // spectator's does); invalid: none, it sees only its own last place.
    virtual FGuid ModeWatchFocus(const FGuid& Contender) const { return FGuid(); }
    // The authority instant the mode needs a boundary at (MAX_int64: none).
    virtual int64 NextModeDueMs() const { return MAX_int64; }
    // Where a body the shared flow would draw a spawn for stands instead (false: the shared draw).
    virtual bool ModeSpawnPoint(const FGuid& Contender, FVector& OutFootCm, FName& OutSurface, FRotator& OutRotation) const { return false; }
    // The combat isolation group of a contender between lives (false: the shared rule, the rest room or none).
    virtual bool ModeIsolationGroup(const FGuid& Contender, FGuid& OutGroup) const { return false; }
private:
    bool bRoomTravelPending = false;
    TMap<TWeakObjectPtr<ALDPlayerController>,FTimerHandle> PendingReconnects;
    bool AdvanceRoster(FString& Reason, bool bClearReady = true);
    void PublishLobby();
    bool CheckDemoStartInputs(FString& Reason) const;
    TWeakObjectPtr<ALDPlayerController> LobbyHost;
    TMap<TWeakObjectPtr<ALDPlayerController>,FLDContenderRecord> Contenders;
    // The Listen Host leaving closes the room for every member. Its map change shuts the net driver down before its
    // controller logs out, so the room closes when that map change begins, while the members' connections still exist.
    void HostWorldUnloading(const FWorldContext& Context, const FString& Map);
    void CloseRoomForHostDeparture(const ALDPlayerController* Host);
    FDelegateHandle HostTravelHandle;
    FRandomStream SpawnRandom;
    // ---- Combat and life (combat-orders module, Framework/LDGameModeLife.cpp) ----
    // Locked Combat death -> life ends once; the body leaves combat and the capture set, growth is kept.
    bool EndContenderLife(const FLDCommittedDeath& Fact, const FLDGameplayWritePermit& Permit, FString& Error);
    bool EndCampMemberLife(const FLDCommittedDeath& Fact, const FLDGameplayWritePermit& Permit, FString& Error);
    // Session: natural protection expiry at ProtectedUntilMs (half-open), before this boundary's hits.
    bool ExpireProtections(const FLDGameplayWritePermit& Permit, FString& Error);
    // RespawnsAndWorld: due contenders draw one of the ten anchors with equal probability.
    bool RespawnDueContenders(const FLDGameplayWritePermit& Permit, FString& Error);
    // Earliest future protection expiry or respawn, for the driver's step boundaries.
    int64 NextLifeDueMs() const;
    struct FLDPlacedBody
    {
        FGuid Contender;
        uint32 Life=0;
        TWeakObjectPtr<ALDPlayerController> Controller;
        TWeakObjectPtr<ALDCharacter> Body;
        TSharedPtr<const class FLDSpawnReservation> Reservation;
    };
    // A respawn draw, an authored phase anchor, or an exact point in a joint field deployment.
    struct FLDPlacementTarget
    {
        enum class EKind : uint8 { Draw, Anchor, Exact };
        EKind Kind = EKind::Draw;
        FName Anchor;
        FVector FootCm = FVector::ZeroVector;
        FName Surface;
    };
    // Draws, reserves and physically places one contender body without committing any life state.
    bool PlaceContenderBody(const FGuid& Contender, uint32 ProposedLife, const FLDGameplayWritePermit& Permit,
        FLDPlacedBody& Out, FString& Error, const FLDPlacementTarget& Target = FLDPlacementTarget());
    void ReleasePlacedBody(FLDPlacedBody& Placed);
    // Life commit after every preparation succeeded; a failure here is an authority fault, never a retry.
    bool CommitPlacedLife(FLDPlacedBody& Placed, FLDBodyCombatState&& CombatState, int64 ProtectedUntilMs,
        const FLDGameplayWritePermit& Permit, FString& Error);
    bool ActivatePlacedBody(FLDPlacedBody& Placed, const FLDGameplayWritePermit& Permit, FString& Error);
    // Installs one committed life's motion stream at its placed foot.
    void BeginLifeMotion(FLDLifeRecord& Life, const FLDCombatBodyRef& Ref, ALDCharacter& Body);
    // Capture eligibility fact of a contender life change. Published before the life mutation where the
    // change can still be refused; a refusal after a committed life is an authority fault.
    bool PublishEligibility(const FLDGameplayWritePermit& Permit, const FLDCaptureEligibilityEvent& Event, FString& Error);
    void ForEachBodyFxViewer(const FLDCombatBodyRef& Body, const ALDCharacter& Actor, TFunctionRef<void(ALDPlayerController&)> Show);
    void NotifyLife(const FLDCombatBodyRef& Body, ELDLifeChange Change, uint64 LifeRevision, int64 AtMs);
    // Public cause of a contender death for the kill feed and K/D.
    bool KillCauseOf(const FLDCommittedDeath& Fact, ELDKillCause& OutCause, FGuid& OutCredit, FString& Error) const;
    // Start of each step: native batches of earlier steps were consumed when accepted (capture reads them
    // synchronously; camp members have no consumer), so the retained prefixes are released.
    void ReleaseConsumedMotion();
    static int32 PhaseOrder(ELDCommitPhase Phase);
    // --- Capture, result and match lifecycle (capture/endgame module) ---
    struct FLDCaptureTrack
    {
        FLDCombatBodyRef Body;
        bool bInside = false;
        uint64 RegisteredStep = 0;
        uint64 LastStep = 0;
    };
    FLDCaptureReducer CaptureReducer;
    // Turf Rush (App Spec §2.2): the final's only turf is the main flagpole circle.
    FLDCaptureCircle CaptureCircle;
    FLDTurfRush TurfRush;
    // The registered floor height of the turf and of each delivery gate (their public 3D centres).
    double TurfFloorZ = 0;
    TArray<double> GateFloorZ;
    // A completed spray's attribute points (within the cap; its shield lands at the mint), settled at the next
    // Transactions boundary or the settlement boundary of a close waiting on them; no result locks before.
    struct FLDMintReward { FGuid Sprayer; uint64 Emblem = 0; uint32 Spray = 0; };
    TArray<FLDMintReward> PendingMintRewards;
    bool SettleMintRewards(const FLDGameplayWritePermit& Permit, FString& Error);
    // Each contender's last living foot: where a carried emblem falls when he dies or leaves.
    TMap<FGuid, FVector> TurfLastFoot;
    // The public carrier markers (emblem serial -> foot), refreshed every LDTurfRush::MarkerRefreshMs.
    TMap<uint64, FVector> TurfMarkerCm;
    // 掏兜: carriers a full pickpocket stack (from Source) knocked down at an instant, settled by the next StepTurfRush.
    struct FLDEmblemKnock { FGuid Carrier; int64 AtMs = 0; FGuid Source; };
    TArray<FLDEmblemKnock> PendingEmblemKnocks;
    // TURF.DeliverKillAdvanceSec: a reading carrier's kill of a contender standing in his gate (bKill), or his push or pull
    // that moved one out of it, advances his read at the next StepTurfRush.
    struct FLDDeliveryAdvance { FGuid Carrier; FGuid Victim; bool bKill = false; };
    TArray<FLDDeliveryAdvance> PendingDeliveryAdvances;
    void NoteDeliveryKill(const FGuid& Killer, const FGuid& Victim, const FVector& VictimFootCm);
    // The last push or pull each contender took (Source: its credited contender) and the end of its window; the bodies
    // StepTurfRush sampled at its last boundary and that boundary's instant (negative: none yet).
    struct FLDTurfShove { FGuid Source; int64 UntilMs = 0; };
    TMap<FGuid, FLDTurfShove> TurfShoves;
    void NoteTurfShove(const FGuid& Victim, const FGuid& Source, int64 UntilMs);
    TMap<FGuid, FLDTurfBodySample> TurfPrevBodies;
    int64 TurfPrevStepAtMs = -1;
    // SHOWDOWN.RespawnGate*: seals the respawns of a dead contender's final choice beside a gate under threat
    // (LDTurfRush::GuardRespawns; FLDSpawnChoice::Seal): all five stay listed, his pick stays while it is open and else moves
    // to the first open one; true when the seals changed.
    bool GuardFinalSpawnChoice(const FGuid& Contender);
    // 跑没影: each carried emblem's feet since its pickup, the source of its carrier's delayed public marker.
    LDTurfRush::FEmblemTrails CarrierTrails;
    // The winner moment's delivery: each contender's latest delivered emblem number.
    TMap<FGuid, int32> TurfLastDelivery;
    // The winner moment's facts of a result about to lock (decider, emblem, where the champion stood).
    void FillResultDecider(FLDResultView& View) const;
    // 画地: the bodies a zone of another contender holds on the turf, published before the turf closes the boundary.
    bool PublishZoneHolds(int64 AtMs, FString& Error);
    // 画地 for the owner: the circles (FLDOwnerPacingView::ZoneContestMask) a zone of the contender's own contests now; a
    // changed mask syncs its owner.
    uint8 ZoneContestMaskOf(const FGuid& Contender, int64 AtMs) const;
    void RefreshZoneContestMasks(int64 AtMs);
    TMap<FGuid, uint8> ZoneContestMasks;
    // The open arena as each contender reads it (FLDObjectiveState::OwnArena), refreshed at every pacing step; an owner
    // whose row changes is synced (FLDOwnerPacingView's arena fields).
    void RefreshOwnArenas();
    TMap<FGuid, FLDObjectiveState::FOwnArena> OwnArenas;
    // The contenders channelling a delivery locker as last projected (FLDOwnerPacingView::bLockerOpening); a contender who
    // starts or stops channelling is synced.
    void RefreshLockerOpeners();
    TArray<FGuid> LockerOpeners;
    // 接盘: the takeovers each contender made this match on the turf and the mid-field objective.
    uint32 TakeoversOf(const FGuid& Contender) const;
    TMap<FGuid, uint32> ObjectiveTakeovers;
    bool IsTurfRushActive() const { return CaptureReducer.IsActive() && TurfRush.IsActive(); }
    // After the turf closed this boundary: the mint, drops, pickups and deliveries; a winning score proposes the result,
    // and a closed turf whose emblem is gone schedules its reopening.
    bool StepTurfRush(const FLDGameplayWritePermit& Permit, int64 AtMs, TOptional<FLDTurfWin>& Proposal, bool& bOutChanged, FString& Error);
    void LogTurfEvents(const TArray<FLDTurfEvent>& Events) const;
    // The objective standing of every present contender (deliveries, when reached, completed sprays).
    void FillTurfStandings(TArray<FLDTurfStanding>& Rows) const;
    // Every eligibility, interruption and leave fact reaches the turf; Joined and Respawned carry their initial presence.
    bool EnqueueCaptureFact(const FLDCaptureEvent& Fact, const FVector* InitialFootCm,
        const FLDNativeSupportSample* InitialSupport, FString& Error);
    // A discontinuous foot (DEV teleport) judged against the turf at one instant.
    bool RejudgeCapturePresence(const FGuid& Contender, const FLDCombatBodyRef& Body, const FVector& FootCm,
        const FLDNativeSupportSample& Support, const FLDCaptureEventTime& Time, ELDCommitPhase Phase, FString& Error);
    FLDAirdropState Airdrop;
    TArray<FLDRecoveryOrbView> RecoveryOrbs;
    uint64 RecoveryOrbSerial = 0;
    // #198 outer §5 camp markers of this match; inactive outside a running match.
    FLDFieldMarkerState FieldMarkers;
    // D3 personal commissions of this match; inactive outside a running match.
    FLDFieldCommissionState FieldCommissions;
    // D3: assigns the revealed segment's commissions when due and expires the ended ones (RespawnsAndWorld).
    void AdvanceFieldCommissions(int64 FieldMs);
    // D3: logs the commission changes and republishes the owner views they touch.
    void PublishCommissionEvents(TConstArrayView<FLDCommissionEvent> Events, int64 FieldMs);
    // Whether the camp is cleared and waiting for its refresh now.
    // LDFieldCommissions availability: 0 standing, 1 cleared awaiting its respawn, 2 empty for the rest of the segment.
    uint8 CampAvailability(FName CampId) const;
    // The current segment's public marker camps.
    TArray<FName> MarkedCampIds() const;
    // Map event rewards refused as retryable, paid at the next Transactions boundaries.
    struct FLDOwedFieldReward
    {
        FGuid Recipient;
        FName Event;
        uint64 Serial = 0;
        int64 XP = 0;
        ELDFieldRewardKind Kind = ELDFieldRewardKind::None;
        int32 PointScale = 1;
        // The soft cap's segment, fixed when the reward is earned (LDProgression::NoFieldSegment outside a timed segment).
        int32 FieldSegment = LDProgression::NoFieldSegment;
    };
    TArray<FLDOwedFieldReward> OwedFieldRewards;
    bool CommitOwedFieldReward(const FLDOwedFieldReward& Reward, const FLDGameplayWritePermit& Permit, FString& Error);
    FLDLeaderState LeaderNotice;
    // LEADER.SurvivalPointSec (Phase 2D bounty pool): each trending contender's unbroken run (field ms it began, pool points
    // saved so far); leaving the trending set or dying ends the run. RespawnsAndWorld counts them.
    struct FTrendingRun { int64 SinceMs = 0; int32 Counted = 0; };
    TMap<FGuid, FTrendingRun> TrendingRuns;
    // Phase 2D: a trending contender's run saves one bounty pool point per LEADER.SurvivalPointSec (FTrendingRun::Counted);
    // its death latches the pool here for the killer's reward.
    TMap<FLDDeathKey, int32> BountyPools;
    // Phase 2D 饥饿猎场: the plan of each timed field segment (index 0..2): its active camps (id order), its hotspot
    // centres and the hot zone radius, and when its hotspot opens (field T) for the minimap's smoke column.
    struct FCampPlan
    {
        TArray<FName> Active;
        // The active camps' anchors (draw order; Phase 2B's cold-zone locker reads where the segment's camps gather).
        TArray<FVector> ActiveCm;
        TArray<FVector> Hotspots;
        double HotRadiusCm = 0;
        int64 HotspotOpensT = 0;
    };
    TArray<FCampPlan> CampPlans;
    bool PlanCampActivation(FString& Error);
    // Phase 2D point orbs: the event each live orb (by serial) belongs to (World/LDFieldPacing.h FLDPointOrbEvent); a burst
    // waiting for its field T (the Boss's fall).
    TArray<FLDPointOrbEvent> PointOrbEvents;
    TMap<uint64, int32> PointOrbOwners;
    struct FPendingOrbBurst
    {
        int64 DueT = 0;
        FName Event;
        uint64 Serial = 0;
        FVector CentreCm = FVector::ZeroVector;
        int32 Count = 0;
        int32 PickLimit = 0;
    };
    TArray<FPendingOrbBurst> PendingOrbBursts;
    void BurstPointOrbsNow(const FPendingOrbBurst& Burst);
    // Phase 2D arena: the entrants (besides the winner) whose damage inside reached the floor at the close, paid their
    // floor share at the next Transactions boundary.
    TArray<FGuid> ArenaFloorOwed;
    // ---- P6 field pacing state (Framework/LDGameModePacing.cpp) ----
    // APP_SPEC §2.1 hotspots: the voted hotspot of each segment, the vote of the current (or last) rest, and the periodic
    // triggers of the running segment.
    TArray<ELDDailyModifier> SegmentDaily;
    struct FDailyVote
    {
        uint8 Segment = 0;
        TArray<ELDDailyModifier> Candidates;
        TMap<FGuid, uint8> Ballots;
        int64 ClosesAtMs = 0;
        // Held: a vote for Segment was opened in this match (open or closed).
        bool bHeld = false;
        bool bOpen = false;
        ELDDailyModifier Result = ELDDailyModifier::None;
    };
    FDailyVote DailyVote;
    // Typhoon wind of the running segment; swap pairs announced for the next swap; livestream marks and their refresh.
    FVector2D DailyWind = FVector2D::ZeroVector;
    TArray<FGuid> DailySwapPairs;
    TArray<FVector> DailySwapAtCm;
    // 连体婴: the ropes as last published (the combat director owns them).
    TArray<FLDDailyTetherView> DailyTethers;
    TArray<FLDDailyMarkView> DailyMarks;
    // 悬赏: the target. 天降横财: the segment's own drop schedule. 烫手山芋: the holder, when the bomb goes off (field T), when
    // the next one is handed out (field T, -1 none due), the last passer's immunity (authority ms) and the segment served.
    FGuid DailyBounty;
    FLDAirdropState RainDrop;
    int32 RainSegment = -1;
    FGuid PotatoHolder;
    int64 PotatoExplodeT = -1;
    int64 PotatoNextT = -1;
    FGuid PotatoPasser;
    int64 PotatoPasserUntilMs = 0;
    int32 PotatoSegment = -1;
    uint64 PotatoSerial = 0;
    bool AdvanceDailyPotato(int64 T, const TArray<LDAirdrop::FCandidate>& Feet);
    void RefreshDailyMarks(int64 T, const TArray<LDAirdrop::FCandidate>& Feet);
    // 天降横财: pays a landed rain drop to its first toucher (Transactions), like the field airdrop.
    bool ClaimRainDrop(const FLDGameplayWritePermit& Permit, FString& Error);
    // Field T of the last livestream refresh, of the last fired typhoon gust or swap, and of the trigger last warned of.
    int64 DailyMarksAtMs = -1;
    int64 DailyFiredT = -1;
    int64 DailyWarnedT = -1;
    bool bDailyArmed = false;
    // 终局狂潮: the final's second hotspot (None until it joined) and the authority instant it joined.
    ELDDailyModifier OvertimeDaily = ELDDailyModifier::None;
    int64 OvertimeDailyAtMs = 0;
    // Human contenders still in the match, and how many of them hold a ballot in the open vote.
    void CountDailyVoters(int32& Humans, int32& Voted) const;
    // The timed segment the field T belongs to and its bounds; false in the final field or outside the timed field.
    bool DailySegmentBounds(int64 T, int64& Start, int64& End) const;
    void OpenDailyVote(uint8 Segment);
    // Closes the open vote now (its deadline, every human voted, or the window ended). False only on an authority fault.
    bool CloseDailyVote(FString& Error);
    bool AdvanceDailyVote(FString& Error);
    int64 NextDailyVoteDueMs() const;
    // Field T of the next typhoon gust or swap in the running segment, and that trigger's warning (MAX_int64 when none).
    int64 NextDailyTriggerT(int64 T) const;
    bool AdvanceDailyField(int64 T, const FLDGameplayWritePermit& Permit, FString& Error);
    void BuildDailyView(FLDDailyView& Out) const;
    FLDObjectiveState Objective;
    // Phase 2B F3: the black-box escort (a second FLDTurfRush beside the final's), opened with the third segment's objective.
    FLDEscortState Escort;
    // Phase 2B: steps the escort (Transactions): opens the box with its row, drops, knocks, pickups, the dock read, the
    // public marker and the delivery's headline reward.
    bool StepEscort(const FLDGameplayWritePermit& Permit, int64 T, FString& Error);
    void LogEscortEvents(const TArray<FLDTurfEvent>& Events, int64 T) const;
    void LogObjectiveRowForEscort(const FLDObjectiveView& View, int64 T) const;
    // ---- Phase 2F carrier chase (LDGameModeChase.cpp, APP_SPEC §2.2): one sonar pulse rule, one stall overheat, the final's
    // 画地为牢 holds, 加速带 pads and two routes. Every distance is a complete map-registry walk, never a straight line.
    struct FLDChaseFinal
    {
        // Each carried emblem's public ping and its carrier's overheat watch (by emblem serial).
        TMap<uint64, FLDCarrierPing> Pings;
        TMap<uint64, FLDCarrierHeat> Heats;
        TMap<uint64, int64> PathSampledAtMs;
        // A walk that could not be measured pauses the stall clock until the next one can.
        TMap<uint64, bool> PathBlind;
        FLDZoneChannelHolds ZoneHolds;
        // 加速带: the pads (final_boost_*, none when the level places none) and the pad each body stood on at the last boundary.
        struct FPad { FName Id; FVector CentreCm = FVector::ZeroVector; };
        TArray<FPad> Pads;
        double PadRadiusCm = 0;
        TMap<FGuid, int32> OnPad;
        // The turf -> gate main and side routes (one per gate), for the opponents and the telemetry.
        TArray<LDFieldEscort::FRoutePair> Routes;
    };
    FLDChaseFinal Chase;
    int64 EscortPathSampledAtMs = 0;
    bool bEscortPathBlind = false;
    FLDCarrierLocator ChaseLocator() const;
    FLDCarrierHeatParams ChaseHeatParams() const;
    // The complete walk between two feet at the content capsule (false: none) and an aim's walkable foot.
    bool ChaseWalk(const FVector& FromCm, const FVector& ToCm, TArray<FVector>& OutPoints) const;
    bool ChaseFoot(const FVector& AimCm, FVector& OutFootCm) const;
    // The walk from a foot to a goal in cm (negative: no walk).
    double ChaseWalkCm(const FVector& FromCm, const FVector& ToCm) const;
    // The field navigation linked to TurfCm as the traversal audit's route grid (false: no navigation there).
    bool ReadFieldRouteGrid(const FVector& TurfCm, LDFieldEscort::FRouteGrid& Out) const;
    // Review1-B 切北坡: a foot's distance to the nearest final side route (negative: none); its walk left along a side route
    // whose corridor (CHASE.RouteSeparationCm) it stands in (negative: off every corridor); whether it is on a side route's
    // own stretch (in its corridor and out of the main route's).
    double ChaseSideOffCm(const FVector& FootCm) const;
    double ChaseSideLeftCm(const FVector& FootCm) const;
    bool ChaseOnSideRoute(const FVector& FootCm) const;
    // Showdown entry: the pads and the routes of the registered final (no pad is fine: 加速带 off).
    void BeginChase(const TArray<FLDTurfGate>& Gates);
    // Clears the per-match turf transients (feet, deliveries, markers, knocks, shoves, mint rewards, trails); TurfRush itself
    // is left to the caller, so a final that already began keeps its rush.
    void ResetTurfTransients();
    // Capture, before the rush steps: the 画地为牢 holds on the gates (FLDTurfBodySample::bZoneHeld) and the 加速带 pads.
    bool StepChaseBeforeRush(const FLDGameplayWritePermit& Permit, int64 AtMs, TArray<FLDTurfBodySample>& Bodies, FString& Error);
    // After the rush stepped: the carriers' overheat (its faster emblem life) and their sonar pings (the public markers).
    void StepChaseAfterRush(int64 AtMs, bool& bInOutChanged);
    // The escort's overheat watch at its dock and its life burn (Transactions, before the box's marker refreshes).
    void StepEscortHeat(int64 AtMs);
    // The overheat of a carrier of the final's emblem or the escort's box (掏兜 then knocks at one stack).
    bool IsCarrierOverheated(const FGuid& Contender) const;
    // Phase 4R: a sandbox carrier outside the final (the practice field's 模拟持章冲圈 AI) takes the final's own D0 breaks:
    // 掏兜 stacks count on him (ALDCombatDirector::NotePickpocket) and an unheld stun is reported (InterruptSpray).
    virtual bool IsSandboxCarrier(const FGuid& Contender) const { return false; }
    virtual void NoteSandboxStun(const FGuid& Contender) {}
    int64 NextChaseDueMs() const;
    // Phase 2B: plans F1's flag pair and F3's dock from the semantic layout and complete walks (InitializePacing), and the
    // F2 cold-zone locker from the camp plan (after PlanCampActivation).
    bool PlanObjectiveActs(const TArray<LDFieldPacing::FPoint>& Flags, const TArray<LDFieldPacing::FPoint>& LockerPoints,
        FLDObjectiveState::FPlan& Out, FString& Error) const;
    bool PlanColdLocker(FString& Error);
    TArray<LDFieldPacing::FPoint> PacingLockerPoints;
    FLDLockerState Lockers;
    FLDPeddlerPlan Peddler;
    TMap<FGuid, FLDSpawnChoice> SpawnChoices;
    // Contenders a hard control landed on since the last Transactions boundary, and those of them whose mini flag spray it
    // broke (盾在人在 holds the spray).
    TSet<FGuid> PacingControlled;
    TSet<FGuid> PacingSprayBroken;
    // 摸底: the camp layer of the last refresh and its authority ms (-1: none this match).
    TArray<FLDScoutCampView> ScoutCamps;
    int64 ScoutCampsAtMs = -1;
    // The authority ms of the last Transactions pacing pass (damage since then interrupts a locker).
    int64 PacingCheckedAtMs = 0;
    TSet<FLDDeathKey> BountyDeaths;
    // The arena winner and distinct entrant count lock at close, before the next Transactions boundary.
    bool bObjectiveRewardOwed = false;
    int32 ObjectiveRewardScale = 1;
    // Draws the daily modifiers and plans the objectives, lockers and dealer of a new match. False on a fault.
    bool InitializePacing(FString& Error);
    void ResetPacing();
    // Spec §10.4: draws the candidate spawns of a field death (RespawnsAndWorld/DeathsAndRewards, from the life commit).
    void OpenSpawnChoice(const FGuid& Contender, uint32 Life, int64 AtMs, int64 RespawnAtMs);
    void BuildPacingPresence(TArray<LDFieldPacing::FPresence>& Out) const;
    TMap<FGuid, FLDCaptureTrack> CaptureTracks;
    TOptional<FLDTurfWin> PendingCapture;
    // The boundary whose Capture decided PendingCapture.
    int64 PendingCaptureAtMs = 0;
    TSet<FLDDeathKey> CountedDeaths;
    TArray<FLDKillNotice> KillNotices;
    uint64 NextKillSerial = 0;
    bool bKillFeedDirty = false;
    FLDResultView ResultView;
    bool bResultLocked = false;
    bool bResultPublished = false;
    bool bPublicMatchDirty = false;
    bool bLobbyDirty = false;
    uint64 PublicMatchRevision = 0;
    // The authority instant the match started (R0 begins); the result duration and the public clock count from here.
    // Field-progress timers (camp growth/refresh, Boss, airdrop, leader notice, field respawn waits) use T instead.
    int64 MatchStartedAtMs = 0;
    FLDShowdownView Showdown;
    FLDShowdownParameters ShowdownRules;
    bool bShowdownClosePending = false;
    bool BeginShowdown(const FLDGameplayWritePermit& Permit, FString& Error);
    bool CloseShowdownIfDue(const FLDGameplayWritePermit& Permit, FString& Error);
    // ---- #198 rest phases (Framework/LDGameModeRest.cpp) ----
    FLDMatchTimeline Timeline;
    uint64 TimelineRevision = 0;
    TSet<FGuid> RestReady;
    TMap<FGuid, FVector> PreviousFieldSpawns;
    TMap<FGuid, FLDLegalGround> PendingFieldSpawns;
    // Rests happen on the city map: each contender's rest life (and the next field life) stands where the contender
    // stood, at the nearest legal ground; a contender without a body or legal ground nearby takes a planned field spawn.
    // Blocked rest placements wait here until they stand; a spot a body holds moves (MoveBlockedRestSpot).
    TMap<FGuid, FLDLegalGround> PendingRestSpots;
    // Phase 2B 弹簧假人: each rest life's own sandbag (owner -> its body, home ground, judge and whether one of the owner's
    // skills hit it since the last step); the mid rests (R1-R3) stand them, the field entry retires them.
    struct FRestDummyRow
    {
        FLDCombatBodyRef Body;
        FLDLegalGround Home;
        FLDRestDummyState Judge;
        bool bSkillHit = false;
        int64 RetryAtMs = 0;
        // Grounds this rest refused because the sandbag would not settle there (Phase 4R); never picked again this rest.
        TArray<FVector> RefusedCm;
    };
    TMap<FGuid, FRestDummyRow> RestDummies;
    bool AdvanceRestDummies(const FLDGameplayWritePermit& Permit, FString& Error);
    bool RetireRestDummies(const FLDGameplayWritePermit& Permit, FString& Error);
    bool PlaceRestDummy(const FGuid& Holder, const FVector& HolderFootCm, FLDLegalGround& Out) const;
public:
    // Combat (Effects): a hit of the owner's own skill landed on the rest sandbag DummyEntity.
    void NoteRestDummyHit(const FGuid& DummyEntity, int64 AtMs);
    const FLDRestDummyView* RestDummyViewOf(const FGuid& Holder) const
    { const FRestDummyRow* Row = RestDummies.Find(Holder); return Row ? &Row->Judge.View : nullptr; }
private:
    bool PlanStandSpots(uint8 Segment, TConstArrayView<FGuid> Order, TMap<FGuid, FLDLegalGround>& Out, FString& Error) const;
    // The nearest legal stand spot to FootCm (the foot first, then the registered spawn offsets) clear of the Taken feet;
    // bAvoidPawns also skips a spot a body stands on now (a camp member that stood up on a planned field point).
    bool StandSpotNear(const FVector& FootCm, TConstArrayView<FVector> Taken, FLDLegalGround& Out, bool bAvoidPawns = false) const;
    TArray<FVector> PendingMapRecoveryPacks;
    bool PlanFieldSpawns(uint8 Segment, TConstArrayView<FGuid> Order, TMap<FGuid, FLDLegalGround>& Out, FString& Error) const;
    void AddFieldPickup(const FVector& PositionCm, ELDFieldPickupKind Kind, int64 ExpiresAtMs);
    ELDFieldPickupKind DrawRune(FRandomStream& Random) const;
    bool PlanMapRecoveryPacks(uint8 Segment, TArray<FVector>& Out, FString& Error) const;
    // Contenders whose current life is a rest life (private rest space, no capture eligibility).
    TSet<FGuid> RestLives;
    // Contenders still waiting for a rest placement that was blocked at its boundary (retried every boundary of the rest).
    TSet<FGuid> PendingPhasePlacement;
    // LDBodyUnstuck: per contender, the current body's continuous no-route run (RespawnsAndWorld of a running field).
    TMap<FGuid, LDBodyUnstuck::FTracker> UnstuckTrackers;
    bool RelocateStuckBody(const FGuid& Contender, const FString& Reason, const FLDGameplayWritePermit& Permit, FString& Error);
    // A phase body prepared but not committed: approved §8 joint allocation verifies every body of an entry before any
    // of them stands.
    struct FLDPhasePrepared
    {
        FLDPlacedBody Placed;
        TSharedPtr<FLDBodyCombatState> CombatState;
    };
    struct FLDPhaseTarget
    {
        FGuid Contender;
        FLDPlacementTarget Where;
    };
    // Prepares the next life of a bodiless contender at Where without committing it. bBlocked (nothing kept, the reason in
    // BlockedReason) when the placement is not free or the retired body's motion is not consumed yet. False only on a
    // fault.
    bool PreparePhaseBody(const FLDPhaseTarget& Target, const FLDGameplayWritePermit& Permit, FLDPhasePrepared& Out,
        bool& bBlocked, FString& BlockedReason, FString& Error);
    // Commits and activates a prepared life; any failure is an authority fault.
    bool CommitPhaseBody(FLDPhasePrepared& Prepared, int64 ProtectedUntilMs, const FLDGameplayWritePermit& Permit, FString& Error);
    void ReleasePhasePrepared(TArray<FLDPhasePrepared>& Prepared);
    // The contender's pending spawn request for its next life never replays: the next attempt (another anchor, or the
    // same entry tried again) uses a newer request identity.
    bool WithdrawPhaseRequest(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error);
    // Prepares every target in order. When one is blocked every prepared body is released, every target's request is
    // withdrawn and bBlocked names the first blocked contender's reason; Out is then empty.
    bool PrepareJointPhase(const TArray<FLDPhaseTarget>& Targets, const FLDGameplayWritePermit& Permit,
        TArray<FLDPhasePrepared>& Out, bool& bBlocked, FString& BlockedReason, FString& Error);
    // The return to the field of the current Return step: started (every rest life retired) when it first fell due, its
    // bodies prepared jointly at the boundary that enters the field and committed there together.
    bool bFieldReturnStarted = false;
    TArray<FLDPhasePrepared> PreparedFieldReturn;
    // RespawnsAndWorld, before the timeline advances: for a due field entry, reports whether its bodies stand ready. A
    // field return still unready REST.EntryReadyTimeoutSec after its boundary is an explicit fault.
    bool PrepareEntry(const FLDGameplayWritePermit& Permit, bool& bBodiesReady, FString& Error);
    bool PrepareFieldReturn(const FLDGameplayWritePermit& Permit, bool& bReady, FString& Error);
    bool CommitFieldReturn(bool bFinalField, const FLDGameplayWritePermit& Permit, FString& Error);
    bool ApplyTimelineEvents(const TArray<FLDTimelineEvent>& Events, const FLDGameplayWritePermit& Permit, FString& Error);
    bool MoveContendersToRest(const FLDGameplayWritePermit& Permit, FString& Error);
    // Ends a living contender life without a death (phase boundary): no K/D, kill feed, reward or respawn wait.
    bool RetireLifeForPhase(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error);
    // Places the next life at the contender's PendingRestSpots spot.
    bool PlaceRestLife(const FGuid& Contender, const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error);
    // After a blocked rest placement: a spot a body stands on moves to the nearest spot no body holds (else one by a planned
    // field spawn); any other block keeps the spot.
    bool MoveBlockedRestSpot(const FGuid& Contender, FString& Error);
    bool RetryPhasePlacements(const FLDGameplayWritePermit& Permit, FString& Error);
    void PublishTimeline();
    bool InitializeTimeline(FString& Error);
    TArray<FGuid> LockedAISlots;
    bool InitializeCaptureMatch(FString& Error);
    FString StartGateBlocker() const;
    bool StartDemoMatch(ELDSessionReject& Reject, FString& Detail);
    bool RetireMatch(bool bAbortedStart, FString& Error);
    void RetireAuthorityCore();
    void RetireMatchDomains();
    // A locked death whose reward was refused as retryable is still owed; no result may lock over it.
    bool HasPendingRewardRetries() const;
    // Between steps: a completed capture whose boundary still owed a reward waits for its settlement boundary.
    bool IsCloseAwaitingSettlement() const { return (PendingCapture.IsSet() || bShowdownClosePending) && !bAuthorityStepOpen; }
    bool TryCloseMatch(ELDMatchEndReason Reason, const FGuid& Winner, int64 EndedAtMs, FString& Error);
    void PublishMatchOutcome();
    void NotifySeatDeparture(ALDPlayerController& Departing, bool bDisconnected);
    // The other connected human members hear a disconnected seat come back.
    void NotifySeatReturn(ALDPlayerController& Returning);
    // #198 §10 (Framework/LDGameModeBlueprint.cpp): once the result is published, each present human contender's own
    // build blueprint (or the explicit reason it has none) goes to that contender's owning connection only.
    void PublishBuildBlueprints();
    // Owner-only damage statistics (Framework/LDGameModeDamageStats.cpp): the recap of a field death goes to the dead
    // contender's owning connection, and once the result is published each present human contender gets its own
    // per-source damage totals. Nobody receives another player's list.
    void SendDeathRecap(const FLDCommittedDeath& Fact);
    // The owner's sampled binding and current sight must both authorize the consumed body; the trigger is named only
    // when it passes the same check. Stamps the current life and distinguishes unavailable sight from authority faults.
    ELDReactionAssistDelivery SendReactionAssist(const FGuid& Setter, const FLDCombatBodyRef& ConsumedBody,
        const FLDCombatBodyRef& TriggerBody, const FLDReactionAssistView& View, FLDReactionAssistView& Sent, FString& Error);
    void PublishDamageSummaries();
    // Every present human gets its own build statistics so far (damage per source, triggers per card); called when a rest
    // begins, so the workshop shows what each installed card did.
    void SendBuildStats();
    uint32 BuildStatsSerial = 0;
    void PublishPublicMatch();
    void QueueLeaveFact(const FGuid& ContenderId);
    FLDContenderRecord* FindContender(const FGuid& ContenderId);
    // Playtest log: header and roster at the start, every contender's final state at the result.
    void LogPlaytestRoster() const;
    void LogPlaytestSummary(const FLDResultView& View) const;
    LDLog::FPeriodicGate HeartbeatGate{1000};
    // Q/W/E releases of each contender this match already written as LD_CAST (the build ledger's ability_casts).
    TMap<FGuid, int64> LoggedAbilityCasts;
    void LogPlaytestCasts();
    TMap<FGuid, double> LastMarkAt;
};
