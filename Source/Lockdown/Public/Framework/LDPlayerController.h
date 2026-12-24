#pragma once
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Framework/LDMatchLifecycleTypes.h"
#include "Vision/LDViewTypes.h"
#include "Combat/LDCombatTypes.h"
#include "Combat/LDDamageRecap.h"
#include "Framework/LDCombatReceiptLog.h"
#include "Development/LDDevTestProtocol.h"
#include "Framework/LDPacingTypes.h"
#include "Templates/PimplPtr.h"
#include "Audio/LDMusicSelection.h"
#include "Character/LDCameraMotion.h"
class FLDDemoContentSnapshot;
#include "LDPlayerController.generated.h"

struct FInputActionValue;
// A chain hop's link as the world labels draw it over everything (LDMechanicFeel.cpp, LDWorldLabels.cpp): body to body in
// the element's own ink, from StartSec (world time) for LDMechanicFeel::LinkSeconds.
struct FLDMechanicLinkFlash
{
    FVector From = FVector::ZeroVector, To = FVector::ZeroVector;
    FLinearColor Ink = FLinearColor::White;
    double StartSec = 0.;
};
class ACameraActor;
class ULDUIRoot;
class FLDPlaytestTrace;
namespace LDDemoTests { class FAimCaptureProbe; }

UCLASS()
class LOCKDOWN_API ALDPlayerController : public APlayerController
{
    GENERATED_BODY()
public:
    ALDPlayerController();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void PawnLeavingGame() override;
    // Only the host and live network owners travel. Dummy and parked controllers belong to their old world.
    virtual bool ShouldParticipateInSeamlessTravel() const override { return Player != nullptr && !bParkedForReconnect; }
    virtual void SetupInputComponent() override;
    virtual void PlayerTick(float Delta) override;
    virtual void UpdateCameraManager(float DeltaSeconds) override;
    virtual void FlushPressedKeys() override;
    virtual bool InputKey(const struct FInputKeyEventArgs& Params) override;
    // Contextual in-match shortcuts (#331): 1/2/3 spawn choice, Q/W/E storage quick-equip, Alt+1/2/3 offers, Ctrl+Q/W/E & 1/2 skill rank-up.
    bool HandleContextualKeyPress(const FKey& Key, bool bAlt, bool bCtrl, bool bShift);
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
#if WITH_DEV_AUTOMATION_TESTS
    void SetDevArtCaptureCamera(ACameraActor* Camera);
#endif
    void SetMenuOpen(bool bOpen);
    void SetDemoReady(bool Ready);
    void SetDemoAICount(uint8 Count);
    void SetPracticeMode(bool bEnabled);
    void SetBrawlMode(bool bEnabled);
    // 淫人王: skip the round's results (the settle ends once every present human skipped it).
    void SkipBrawlSettle();
    // 淫人王: while watching, the next or previous ring still fighting.
    void CycleBrawlWatch(bool bNext);
    void ReturnFromPractice();
    void StartDemoMatch();
    // Host only: end the running match without a winner / take the room back to a new Lobby.
    void EndDemoMatch();
    void ReturnDemoToLobby();
    // Any present human on the results page: vote 再来一局 on the locked result, or withdraw the vote.
    void VoteRematch(bool bVote);
    // P4-B 等我十秒: a present human who has not voted asks once per result to extend the automatic return.
    void ExtendRematch();
    // P4-B 候补席 (server-set, owner-only like every controller property): this connection joined a started match and waits
    // bodiless for the next one, following BenchFocus, the one public focus whose legal view its relay mirrors.
    UPROPERTY(Replicated) bool bBenchSpectator=false;
    UPROPERTY(Replicated) FGuid BenchFocus;
    // This machine's view follows BenchFocus: a bench spectator, or a seated player without a body whose mode lets it watch
    // (淫人王: its own duel is decided, or it waits for the championship).
    bool IsWatching() const { return bBenchSpectator || (BenchFocus.IsValid() && !GetPawn()); }
    // The locked result while its winner moment (App Spec §7) runs on this machine: the public room names the moment's
    // end in server world seconds, so every client ends it together; Esc skips only the local one. Null otherwise.
    const struct FLDResultView* ActiveWinnerMoment() const;
    // Esc: ends the local winner moment early. False when none is running.
    bool SkipWinnerMoment();
    void LeaveDemoRoom();
    bool bParkedForReconnect=false;
    bool bExplicitRoomLeave=false;
    UFUNCTION(Client,Reliable) void ClientReconnectTicket(const FGuid& Ticket);
    UFUNCTION(Client,Reliable) void ClientReconnectChallenge();
    UFUNCTION(Server,Reliable) void ServerReconnectRoom(const FGuid& Ticket);
    UFUNCTION(Server,Reliable) void ServerLeaveDemoRoom();
    UFUNCTION(Server,Reliable) void ServerSkipBrawlSettle();
    UFUNCTION(Server,Reliable) void ServerCycleBrawlWatch(bool bNext);
    // 淫人王: this machine's effects are loaded and warmed for the arena, once per arena (ALDBrawlGameMode::NoteEffectsReady).
    UFUNCTION(Server,Reliable) void ServerBrawlEffectsReady();
    UFUNCTION(Client,Reliable) void ClientRestoreRequestCursors(uint32 Generation,uint64 BuildNext,uint64 BuildPending,
        uint64 DevNext,uint64 DevPending,uint64 DirectThrough,uint64 SessionThrough,uint32 MoveOrder,uint32 MoveEpoch);
    UFUNCTION(Server,Reliable) void ServerDemoSessionCommand(const FLDSessionRequest& Request);
    UFUNCTION(Client,Reliable) void ClientDemoSessionReceipt(const FLDSessionReceipt& Receipt);
    UFUNCTION(Client,Reliable) void ClientDemoRoomClosed(uint32 Generation,const FString& Reason);
    UFUNCTION(Client,Reliable) void ClientSeatDeparture(uint32 Generation,uint8 Seat,const FString& Name,bool bDisconnected);
    // Another seat of this match reconnected (its sound only; the roster shows the seat again).
    UFUNCTION(Client,Reliable) void ClientSeatReturn(uint32 Generation);
    // Local presentation queue, drained by the HUD once its match projection catches up.
    TArray<FLDSeatDepartureNotice> PendingSeatDepartures;
    // The Host's final admission check kicks a joiner that lost the race to the match start or the last slot.
    virtual void ClientWasKicked_Implementation(const FText& KickReason) override;
    void ClearControls(bool LifeChanged=false);
    bool CanWorldCommand() const;
    bool NavigationBindingsActive() const { return bNavigationContextActive; }
    UPROPERTY() TObjectPtr<class ULDControlSettings> Controls;
    UPROPERTY() TObjectPtr<class ULDControlsPanel> ControlsUI;
    UPROPERTY() TObjectPtr<class ULDHUD> HUDUI;
    // When the HUD read model was last rebuilt (LDHUD::ReadModelHz).
    double HUDRefreshedAt=-1;
    UPROPERTY() TObjectPtr<ULDUIRoot> RootUI;
    UPROPERTY(VisibleAnywhere) TObjectPtr<class ULDNavigationComponent> Navigation;
    // #198 §10 owner-only end-of-match build blueprint channel and its read-only viewer (LDBuildBlueprintComponent.h).
    UPROPERTY(VisibleAnywhere) TObjectPtr<class ULDBuildBlueprintComponent> BuildBlueprints;
    UPROPERTY(ReplicatedUsing=OnRep_OwnerState) FLDOwnerState OwnerState;
    UFUNCTION() void OnRep_OwnerState();
    void PresentBodyHitFx(ELDObservedBodyHitFx Kind, const FVector& Torso, const FGuid& Handle, uint32 Epoch, uint32 OwnLife);
    // 连珠炮's rising shots (presentation only): the shot of the current burst and when the last one sounded.
    int32 RapidFireStep = 0;
    double RapidFireAtSeconds = -1000.;
    UFUNCTION(Client,Reliable) void ClientBodyHitFx(ELDObservedBodyHitFx Kind, FVector_NetQuantize Torso, const FGuid& Handle, uint32 Epoch, uint32 OwnLife);
    UFUNCTION(Client,Reliable) void ClientPlayerDashFx(FVector_NetQuantize Centre, FVector_NetQuantizeNormal Direction);
    // A mechanic's presentation event (ELDMechanicFx; LDMechanicFeel.cpp). Handle/Epoch name the shown body it happened to,
    // OwnLife the own body; bYouPushed: this player's push caused it.
    UFUNCTION(Client,Unreliable) void ClientMechanicFx(ELDMechanicFx Kind, FVector_NetQuantize At, FVector_NetQuantize Other, uint8 Elements,
        uint8 Strength, const FGuid& Handle, uint32 Epoch, uint32 OwnLife, bool bYouPushed);
    void PresentMechanicFx(ELDMechanicFx Kind, const FVector& At, const FVector& Other, uint8 Elements, uint8 Strength,
        const FGuid& Handle, uint32 Epoch, uint32 OwnLife, bool bYouPushed);
    TArray<FLDMechanicLinkFlash> MechanicLinks;
    UFUNCTION(Client,Reliable) void ClientPlayerSpawnFx(FVector_NetQuantize Foot);
    UFUNCTION(Client,Reliable) void ClientLifeReceipt(const FLDOwnerState& State);
    UFUNCTION(Client,Reliable) void ClientIntentResult(uint32 Request,const FString& Reason);
    // Owner-only damage statistics (Combat/LDDamageRecap.h). DeathRecap is the newest accepted recap; it belongs to the
    // current death only while its Match and Life equal OwnerState's. DamageSummary belongs to the result whose
    // ResultId it names. A malformed or older view is dropped and the previous one stays.
    UFUNCTION(Client,Reliable) void ClientDeathRecap(const FLDDeathRecapView& Recap);
    UFUNCTION(Client,Reliable) void ClientDamageSummary(const FLDDamageSummaryView& Summary);
    FLDDeathRecapView DeathRecap;
    FLDDamageSummaryView DamageSummary;
    // Owner-only build statistics (Combat/LDDamageRecap.h); an older match's view is dropped.
    UFUNCTION(Client,Reliable) void ClientBuildStats(const FLDBuildStatsView& Stats);
    FLDBuildStatsView BuildStats;
    // Owner-only reaction assist prompts (Combat/LDDamageRecap.h), newest last, each stamped with a client-local Serial;
    // the HUD tells each once (a toast and an event feed line). A malformed prompt is dropped.
    UFUNCTION(Client,Reliable) void ClientReactionAssist(const FLDReactionAssistView& View);
    static constexpr int32 ReactionAssistsKept=6;
    TArray<FLDReactionAssistView> ReactionAssists;
    uint64 ReactionAssistSerial=0;
    // ---- Growth (growth module; implementation in LDPlayerGrowth.cpp) ----
    // #198 build commands (active choice, learn blueprint, allocate points). The caller fills Kind and its business
    // fields (ExpectedBuildRevision and CatalogDigest from ReadOwnProgression); Submit fills Generation, Life and
    // ExpectedLifePhase from the accepted OwnerState at call time, assigns the RequestId, records it in flight before the
    // RPC and returns it, or returns 0 with a local reason without sending anything. A Listen Host answers inside the
    // call, so a caller that must key its pending entry first reads PeekGrowthRequestId(Family) before submitting.
    uint64 SubmitBuild(const FLDBuildCommand& Command, ELDGrowthReason& OutLocalReason);
    uint64 PeekGrowthRequestId(ELDGrowthFamily Family) const;
    // Own accepted projection only; null while the view is invalid.
    const FLDProgressionView* ReadOwnProgression() const;
    FLDOnGrowthSubmit OnGrowthSubmit;
    FLDOnBuildReceipt OnBuildReceipt;
    UFUNCTION(Server,Reliable) void ServerGrowthBuild(const FLDBuildCommand& Command);
    UFUNCTION(Server,Reliable) void ServerQueryGrowthReceipt(const FLDReceiptQuery& Query);
    UFUNCTION(Client,Reliable) void ClientGrowthSubmit(const FLDSubmitResult& Result);
    UFUNCTION(Client,Reliable) void ClientBuildReceipt(const FLDBuildReceiptQueryResult& Result);
    // ---- end Growth ----
    // ---- #198 rest (Framework/LDPlayerRest.cpp) ----
    void SubmitRestReady(bool bReady);
    DECLARE_MULTICAST_DELEGATE_OneParam(FLDOnRestReady, ELDRestReadyResult);
    FLDOnRestReady OnRestReady;
    UFUNCTION(Server,Reliable) void ServerRestReady(uint32 Generation, uint8 RestIndex, int64 StartedAtMs, bool bReady);
    UFUNCTION(Client,Reliable) void ClientRestReady(ELDRestReadyResult Result);
    // APP_SPEC §2.1: votes for hotspot candidate Choice (0-based) of the open vote; a later ballot replaces the earlier one.
    void SubmitDailyVote(uint8 Choice);
    DECLARE_MULTICAST_DELEGATE_OneParam(FLDOnDailyVote, ELDDailyVoteResult);
    FLDOnDailyVote OnDailyVote;
    UFUNCTION(Server,Reliable) void ServerDailyVote(uint32 Generation, uint8 Segment, uint8 Choice);
    UFUNCTION(Client,Reliable) void ClientDailyVote(ELDDailyVoteResult Result);
    // ---- P6 (Framework/LDPlayerPacing.cpp): the death screen's spawn choice (spec §10.4). Results arrive as
    // OnSpawnChoice (a Listen Host inside the call). ----
    // Chooses candidate Index (0-based) of the own dead field life for its next life.
    void SubmitSpawnChoice(uint8 Index);
    DECLARE_MULTICAST_DELEGATE_OneParam(FLDOnSpawnChoice, ELDSpawnChoiceResult);
    FLDOnSpawnChoice OnSpawnChoice;
    UFUNCTION(Server,Reliable) void ServerChooseSpawn(uint32 Generation, uint32 Life, uint8 Index);
    UFUNCTION(Client,Reliable) void ClientChooseSpawn(ELDSpawnChoiceResult Result);
    // ---- end rest ----
    // ---- DEV test commands (#78; LDDevTestProtocol.h, implementation and console commands in LDPlayerDevTest.cpp) ----
    // Fills Generation, Life and the RequestId from the accepted OwnerState like SubmitBuild; one command in flight.
    // Returns the request ID, or zero on local refusal. The server applies this room's test permissions and
    // sends admission and committed results back to the owning player through OnDevTestResult.
    uint64 SubmitDevTest(ELDDevTestOp Op, int64 Amount, ELDGrowthReason& OutLocalReason, FName Definition = NAME_None,
        uint8 Slot = 0, uint8 Stat = 0, FVector CameraPosition = FVector::ZeroVector,
        const FLDResearchBuild& ResearchBuild = FLDResearchBuild(), FGuid ResearchTarget = FGuid());
    void ToggleDevFreeCamera();
    bool ToggleDevTestMenu();
    UPROPERTY(Replicated) bool bDevPeaceful = false;
    // The own DEV invulnerability as the authority committed it, so the test menu shows the real switch state.
    UPROPERTY(Replicated) bool bDevInvulnerable = false;
    void TickDevTestInput(float Delta);
    bool IsDevFreeCameraActive() const;
    UFUNCTION(Server,Reliable) void ServerEnableDevTest(uint32 Generation);
    FLDOnDevTestResult OnDevTestResult;
    UFUNCTION(Server,Reliable) void ServerDevTestCommand(const FLDDevTestCommand& Command);
    UFUNCTION(Client,Reliable) void ClientDevTestResult(const FLDDevTestResult& Result);
    // ---- end DEV test commands ----
    void RebuildV05Mappings();
    void RecordAppliedCameraZoom();
    void ToggleControlsPanel();
    void V05Back();
    FString BindingLabel(FName Action) const;
    FString ControlSummary() const;
    FKey BindingKey(FName Action) const;
    FVector2D CameraPanAxis() const;
    FString HeldInputLabel() const;
    void Inspect(FGuid Handle,uint32 ObservationEpoch);
    bool ObservedUnderPointer(FGuid& OutHandle,uint32& OutEpoch) const;
    // The nearest presented unit within TolerancePx screen pixels of the pointer (a model under it first).
    bool ObservedNearPointer(double TolerancePx,FGuid& OutHandle,uint32& OutEpoch) const;
    bool ReadInspected(FLDObservedUnitView& Out) const;
    bool IsFrontend() const;
    bool ReadDemoAuthorityTimeMs(int64& OutNowMs) const;
    class ALDWorldViewRelay* LocalView() const;
    FString IntentFeedback;
    uint32 FeedbackSerial() const { return IntentFeedbackSerial; }
    // The FeedbackSerial of the last room command the server or this client refused (0 = none): IntentFeedback is a
    // refusal while the two match.
    uint32 RefusedFeedbackSerial() const { return IntentRefusedSerial; }
    // A room command was sent and its receipt has not come back yet.
    bool IsRoomCommandPending() const { return DemoPendingSequence != 0; }
    // ---- Combat and orders (combat-orders module, Framework/LDPlayerOrders.cpp and LDPlayerInput.cpp) ----
    // CanWorldCommand (orders, Q/W/D, A, S, world and minimap clicks) is IsWorldLifeValid && !IsWorldInputSuppressed.
    // Life half: the current PublicMatch generation is running (Development/CaptureOpen) and this owner's accepted life
    // is Alive with its body. Only losing it ends accepted orders.
    bool IsWorldLifeValid() const;
    // Input half: the menu or Settings, a child confirmation or text edit, or keys still held since a menu, focus or
    // mapping change. It blocks new world commands only; accepted orders keep moving and sending heartbeats (MOVEMENT_INPUT_AND_CAMERA input ownership).
    bool IsWorldInputSuppressed() const;
    static constexpr double QuickCastHoldPreviewSeconds = 0.10;
    // Hotkeys and HUD icons share this entry. Self sends now; Unit/Direction arm and wait for a
    // left-click confirmation; right click or Back cancels the armed entry without a world command.
    // A resolved press aim uses the same confirmation path without requiring a mouse viewport (owning input probes).
    void ActivateCombatEntry(ELDCombatEntry Entry, const FLDCombatTarget* PressAim=nullptr, const FVector* AimCm=nullptr);
    bool ReadArmedCombatEntry(ELDCombatEntry& Out) const;
    // True when an armed entry or AttackMove should show its world aim preview and CastAim cursor: suppressed during a
    // < 0.18s keyboard QuickCast tap, and shown once held >= 0.18s (or whenever armed via non-QuickCast / HUD click).
    bool ShouldShowArmedPreview() const;
    // P1-B: a quick tap (released under QuickCastHoldPreviewSeconds) of a ground skill flashes where it lands for
    // LDOrderRules::TapImprintSeconds: the planned point (LDOrderRules::GroundCastPlan: the click, or the range's rim) and whether
    // the body walks there first; OutShare is how much of the flash has passed (0..1). False once it is over or without one.
    bool ReadTapImprint(FVector& OutPointCm, ELDCombatEntry& OutEntry, bool& bOutApproach, float& OutShare) const;
    // A self skill fired on its key's press (no aim shown) shows its area round the feet (the HUD holds it through the cast's
    // windup and fades it after): the entry and the seconds since the press (world real time), for up to SelfImprintSeconds.
    // False once that is over or without one.
    static constexpr double SelfImprintSeconds = 1.5;
    bool ReadSelfImprint(ELDCombatEntry& OutEntry, double& OutAgeSeconds) const;
    // The unit a quick cast of a unit skill strikes now (ExecuteQuickCastAim): within LDModelPicking::QuickCastSnapPx of the
    // pointer, else (no breakable prop under it) the latest own attack target. The aim preview locks the same one.
    bool ResolveQuickCastUnit(FGuid& OutHandle, uint32& OutEpoch, bool* bOutRecent=nullptr) const;
    // The armed skill last cancelled without a cast (a right click, S, Back, a menu, a new life) and how many were: the
    // HUD flashes that slot once per cancel.
    uint32 GetArmedCancelSerial() const { return ArmedCancelSerial; }
    ELDCombatEntry GetArmedCancelEntry() const { return ArmedCancelEntry; }
    // Counts quick casts dropped because no target stood near the pointer (the cancelled entry is GetArmedCancelEntry).
    uint32 GetNoTargetSerial() const { return NoTargetSerial; }
    // #97 local slot order (dragging a HUD slot onto another swaps them): SkillAtKey[i] is the combat entry the i-th skill
    // key (Skill1, Skill2, SkillE) and HUD skill slot fire and show. Local presentation and key routing only, like a key
    // binding: the server still sees entries Q/W/E. Each match starts in the default order.
    ELDCombatEntry SkillAtKey[3] = {ELDCombatEntry::Q, ELDCombatEntry::W, ELDCombatEntry::E};
    uint32 SlotOrderMatch = 0;
    void ResetSlotOrder(uint32 Match)
    {
        SkillAtKey[0] = ELDCombatEntry::Q; SkillAtKey[1] = ELDCombatEntry::W; SkillAtKey[2] = ELDCombatEntry::E;
        SlotOrderMatch = Match;
    }
    bool IsAttackMoveArmed() const { return bAttackMoveArmed; }
    void ArmAttackMove();
    // Clears any armed entry or attack-move without sending anything; true if something was armed.
    bool CancelArmedCombat();
    // A confirmed aim leaves its preview.
    bool ClearArmedAim();
    // Left-click confirmation of the armed entry or attack-move; false when nothing was armed. An armed attack-move on an
    // attackable visible unit under the pointer attacks that unit like a right click; elsewhere it attack-moves.
    bool ConfirmArmedCombat();
    // Confirms the armed Q/W entry on an explicit aim (an observed unit handle or a planar direction) instead of
    // the cursor's; ConfirmArmedCombat resolves the cursor aim and ends here. False when no entry was armed. AimCm is
    // the ground point a direction aim points at: a Shift confirmation queues it and the server re-aims from there.
    bool ConfirmArmedEntry(const FLDCombatTarget& Aim, const FVector* AimCm=nullptr);
    // A ground-point skill laying a wall or a tape: the longer line it lays as it would release now, which its press pins and
    // drags (FLDCombatEntryView::WallLengthCm/TapeLengthCm); 0 for any other entry.
    double LineAimLengthCm(ELDCombatEntry Entry) const;
    // Any held entry's wall and tape lengths (0 without one) and its target mode (Self for an empty or stale slot).
    ELDDemoTargetMode ReadLineLengths(ELDCombatEntry Entry, double& OutWallCm, double& OutTapeCm) const;
    // While a dragged release is held: the ground point it is pinned to (its centre); the pointer sets its line.
    bool ReadLineAnchor(FVector& OutAnchor) const;
    // While a dragged locked release is held: the observed feet of the body it pinned, where its line stands (the anchor
    // stays the press point the drag is measured from). False without a pinned body in the current observed frame.
    bool ReadLineUnitFeet(FVector& OutFeet) const;
    // Shift held (either side): the world command being issued joins the server's shift queue instead of replacing
    // the current order (ULDNavigationComponent, 2026-11-06 user decision). Fixed modifier, never a rebindable action.
    bool IsQueueModifierDown() const;
    // S: stop orders and cancel interruptible Direct actions issued so far.
    void StopCombatAndOrders();
    // One player-facing notice (a failure or a removed protection) for the HUD's single toast line; every post shows,
    // even when it repeats the previous text. Order progress and arrival are never posted (UI review P1).
    void PostIntentNotice(const FString& Text);
    uint32 GetParryRefusals() const { return ParryRefusals; }
    // A child confirmation or a text edit owns input (MOVEMENT_INPUT_AND_CAMERA input ownership): no new world command, armed preview or camera input
    // starts; accepted orders keep running.
    bool IsWorldInputCaptured() const;
    // Dead in the running match and waiting for the respawn: only the static-map camera stays usable.
    bool IsAwaitingRespawn() const;
    // Camera input (pan, zoom, recenter, follow): unsuppressed input over a valid life or the dead owner's static camera.
    bool CanCameraCommand() const;
    UFUNCTION(Server,Reliable) void ServerSubmitCombatAction(const FLDCombatActionRequest& Request);
    UFUNCTION(Server,Reliable) void ServerCancelCombatAction(const FLDCombatCancelRequest& Request);
    // Auto-empower: the owner's host choice (Basic, Q, W, E or D) under its own increasing sequence (a repeat changes
    // nothing); a refusal comes back as one toast.
    void RequestEmpowerHost(ELDCombatEntry Host);
    // The sequence of the last host request this owner sent, and of its last refused one (with the reason).
    uint64 SentEmpowerHostSequence() const { return EmpowerHostSequence; }
    uint64 RefusedEmpowerHostSequence(FString* OutReason=nullptr) const
    {
        if (OutReason) { *OutReason=EmpowerHostRefusal; }
        return EmpowerHostRefusedSequence;
    }
    UFUNCTION(Server,Reliable) void ServerSetEmpowerHost(uint32 Generation,uint64 Sequence,ELDCombatEntry Host);
    // 淫人王 step 2: the innate parry (F in a brawl; ALDCombatDirector::StartDuelParry). A refusal is only logged.
    UFUNCTION(Server,Reliable) void ServerDuelParry(uint32 Generation);
    // The parry was refused: Reason is posted as a notice and the F slot flashes (LDBrawlHud, ParryRefusals counts them).
    UFUNCTION(Client,Reliable) void ClientDuelParryRefused(const FString& Reason);
    // 连珠炮 (Review1-A): while the own barrage fires (CombatView.BarrageSequence / BarrageUntilMs) the owner client sends its
    // pointer heading and ground point every BarrageAimIntervalSeconds (SyncBarrageAim); the server takes it only for the
    // current life and barrage (ALDCombatDirector::SubmitBarrageAim). Never sent outside that window.
    UFUNCTION(Server,Unreliable) void ServerBarrageAim(uint32 Generation,uint32 Life,uint64 DirectSequence,FVector_NetQuantizeNormal Direction,
        FVector_NetQuantize Point);
    static constexpr double BarrageAimIntervalSeconds=.05;
    UFUNCTION(Client,Reliable) void ClientEmpowerHostRefused(uint64 Sequence,const FString& Reason);
    UFUNCTION(Client,Reliable) void ClientCombatReceipt(const FLDCombatActionReceipt& Receipt);
    UPROPERTY(ReplicatedUsing=OnRep_CombatView) FLDCombatOwnerView CombatView;
    UFUNCTION() void OnRep_CombatView();
    // Every receipt of the current match in arrival order; presenters keep their own cursor (LDCombatReceiptLog.h).
    FLDCombatReceiptLog CombatReceipts;
    // ---- Playtest log (Framework/LDPlayerTrace.cpp; docs/DEVELOPMENT.md, playtest troubleshooting) ----
    // The mark key (also the PlaytestMark console command): LD_PLAYER_MARK with the own state in this process's log, the
    // same mark in the Host log and a short HUD confirmation. Only inside a running match of this owner
    // (LDPlaytest::InRunningMatch); the server checks the match the mark was sent for again before the Host log records it.
    UFUNCTION(Exec) void PlaytestMark();
    UFUNCTION(Server,Reliable) void ServerPlaytestMark(uint32 Match,uint32 Sequence,int64 ClientAuthorityMs);
private:
    void SendDemoSessionCommand(ELDSessionCommand Command,bool Ready=false,uint8 AICount=0,FGuid ExpectedResult=FGuid());
    uint32 DemoRequestGeneration=0;
    uint64 DemoRequestSequence=0;
    uint64 DemoPendingSequence=0;
    // The last auto-empower host request sequence this owner sent.
    uint64 EmpowerHostSequence=0;
    // The last refused host request (its sequence and reason; 0 = none yet).
    uint64 EmpowerHostRefusedSequence=0;
    FString EmpowerHostRefusal;
    uint32 ParryRefusals=0;
    // 连珠炮 (Review1-A): the owner client's aim sync for its own open barrage, throttled (the next send no earlier than this
    // real time).
    void SyncBarrageAim();
    double NextBarrageAimSeconds=0.;
    void InitializeLocalUI();
    void UpdateV05Inputs(float Delta);
    void V05Pressed(FName Action);
    void V05Released(FName Action);
    void V05Zoom(const FInputActionValue& Value);
    TArray<TPair<uint32,FString>> SeenIntentResults;
    uint32 IntentFeedbackSerial=0;
    uint32 IntentRefusedSerial=0;
    // Posts a room command refusal as IntentFeedback under a new serial marked refused.
    void PostRoomRefusal(const FString& Reason);
    bool bControlsSuppressed=false;
    // The brawl board this machine reported its loaded effects for.
    TWeakObjectPtr<const AActor> EffectsReportedFor;
    void ReportBrawlEffects();
    UPROPERTY() TObjectPtr<class UInputMappingContext> NavigationInputContext;
    bool bNavigationContextActive=false;
    // Keys that were physically down when local input was released: each is ignored until it is let go once, so a
    // held key never fires again on its own while every other key and button keeps working.
    TSet<FKey> StaleKeys;
    TWeakObjectPtr<APawn> PreferencesPawn;
    // LocalView's last find; looked up again once that relay is gone or no longer owned by this controller.
    mutable TWeakObjectPtr<class ALDWorldViewRelay> FoundLocalView;
    TArray<uint32> V05BindingHandles;
    FGuid Inspected;
    uint32 InspectedGeneration=0,InspectedEpoch=0;
    // ---- Growth private request cursors (one in-flight request per family) ----
    struct FGrowthRequestCursor
    {
        uint32 Generation=0;
        uint64 Next=1;
        uint64 InFlight=0;
    };
    FGrowthRequestCursor BuildCursor;
    FGrowthRequestCursor DevTestCursor;
    uint64 BeginGrowthRequest(FGrowthRequestCursor& Cursor, ELDGrowthReason& OutLocalReason);
    void SettleGrowthRequest(FGrowthRequestCursor& Cursor, uint32 Generation, uint64 RequestId, bool bReserved, bool bFinal);
    // ---- end Growth ----
    FLDOwnerState LatestOwner;
    void UpdateLocalViewTarget();
    // Local music (#94): the track for the frontend, or for the room-public phase and authority clock, handed to the audio output;
    // and the ambience bed of the part of the map the local view is in (LDAudio::SelectAmbience).
    void UpdateMusic();
    // The level's ambience markers (ALDLayoutPoint with a place name or an ambience), read once in this world.
    TArray<FLDAmbienceMarker> AmbienceMarkers;
    bool bAmbienceMarkersRead=false;
    FTransform LastCameraPose;
    float LastCameraFOV=0.f;
    bool bHasCameraPose=false;
    UPROPERTY() TObjectPtr<class ACameraActor> WaitingCamera;
    // The winner moment's camera: it pushes from the last rendered pose toward the champion, then hands back.
    UPROPERTY() TObjectPtr<ACameraActor> WinnerCamera;
    FTransform WinnerCameraFrom;
    float WinnerCameraAge=0.f;
    FGuid WinnerMomentSkipped;
    // The champion as another machine shows them in the moment: a client-only body in their roster-slot look at the
    // recorded feet. The vision stream stops with the match, so no observed proxy can be relied on to show them.
    UPROPERTY() TObjectPtr<AActor> WinnerBody;
    bool bWinnerMomentHidesProxies=false;
    void ShowWinnerBody(const struct FLDResultView& Moment);
    void ClearWinnerBody();
    // True while it holds the view.
    bool UpdateWinnerCamera(float DeltaSeconds);
    // While the own body is down in play the view loses part of its colour (never its light: the fight stays readable), and
    // gets it back as the body stands again. It writes only the saturation of the camera being looked through.
    void UpdateDownedView(float DeltaSeconds);
    float DownedMix=0.f;
    TWeakObjectPtr<class UCameraComponent> DownedCamera;
    // 复活回场: the accepted owner state's Dead -> Alive (LDCameraMotion::FRespawnWatch, never predicted). The grey then leaves
    // as a circle growing from the own body (SweepView, LDCameraMotion::SweepMaterial; the whole-screen saturation when the
    // material is missing) and the own camera drops in (ALDCharacter::CalcCamera reads RespawnViewAge).
    LDCameraMotion::FRespawnWatch RespawnView;
    // The downed grey the view had when the body stood up again; the sweep carries it out.
    float SweepGrey=0.f;
    UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> SweepView;
    bool bSweepTried=false;
    TWeakObjectPtr<class UCameraComponent> SweepCamera;
    bool bRespawnBlur=false;
    // Writes the sweep material's parameters on Camera; false (nothing written) without the material.
    bool ApplySweep(class UCameraComponent& Camera,float Grey,double SweepAge);
public:
    // Seconds since the own body last stood up again (server-confirmed), negative before any in this match.
    double RespawnViewAge() const { return RespawnView.Age(FPlatformTime::Seconds()); }
    // 进场片花: when the bumper opened on the field (local seconds, ULDUIRoot); the own camera settles in from it.
    double EntryViewAt = -1.;
private:
    // P4-B 候补席: the bodiless bench view follows the followed focus's foot from its relay frame; false without a current
    // frame of a living focus (the waiting camera keeps the last pose).
    UPROPERTY() TObjectPtr<ACameraActor> BenchCamera;
    bool UpdateBenchCamera();
    UPROPERTY() TObjectPtr<ACameraActor> DevFreeCamera;
    TOptional<double> DevCameraGroundZ;
    uint32 DevCameraMatch = 0, DevCameraLife = 0;
    bool bDevMenuChordDown = false, bDevRepeatChordDown = false, bDevTeleportKeyDown = false, bDevMenuPending = false;
    uint64 DevTeleportRequest = 0;
    void EndDevFreeCamera();
#if WITH_DEV_AUTOMATION_TESTS
    TWeakObjectPtr<ACameraActor> DevArtCaptureCamera;
    friend class FLDFixedCameraTest;
    friend class LDDemoTests::FAimCaptureProbe;
#endif
    // ---- Combat and orders (combat-orders module, Framework/LDPlayerOrders.cpp and LDPlayerInput.cpp) ----
    // Ends every local gesture without touching an accepted order: the armed preview and the held recenter are
    // cleared and every key must be released before the next world command.
    void ReleaseLocalInput();
    // bQueue sends the request to the shift queue (no pre-input hold: the queue itself waits); AimCm as ConfirmArmedEntry.
    void SendCombatAction(ELDCombatEntry Entry, const FLDCombatTarget& Target, bool bQueue=false, const FVector* AimCm=nullptr);
    // The planar unit heading from the own foot to the ground under the pointer; zero without a body, ground under the
    // pointer, or a pointer within LDOrderRules::AimDeadzoneCm of the foot.
    FVector PointerHeading() const;
    // Pre-input (LDCombatPreInput): one Direct press held during the own ability windup, sent when it ends.
    struct FQueuedCombat
    {
        ELDCombatEntry Entry=ELDCombatEntry::None;
        FLDCombatTarget Aim;
        uint32 Match=0,Life=0;
        double QueuedAt=0;
        uint64 SourceRevision=0;
    };
#if WITH_DEV_AUTOMATION_TESTS
    friend class FLDControlFeelSourceBufferTest;
    friend class FLDControlFeelElevationAimAndClipTest;
#endif
    FQueuedCombat QueuedCombat;
    void FlushQueuedCombat();
    void SendCombatNow(ELDCombatEntry Entry, const FLDCombatTarget& Target);
    // The next Direct request of this life with the current source revision; false (and a notice) when exhausted.
    bool NextCombatRequest(ELDCombatEntry Entry, const FLDCombatTarget& Target, FLDCombatActionRequest& Out);
    ELDCombatEntry ArmedEntry=ELDCombatEntry::None;
    ELDCombatEntry ArmedCancelEntry=ELDCombatEntry::None;
    uint32 ArmedCancelSerial=0;
    uint32 NoTargetSerial=0;
    bool bAttackMoveArmed=false;
    struct FQuickCastSlotHold
    {
        bool bHolding=false;
        double PressSec=0.;
    };
    FQuickCastSlotHold QuickCastHolds[3];
    // The newest ground-point cast order sent (its Direct sequence, entry and aimed point), and a tap's landing flash.
    struct FLastGroundCast
    {
        uint64 Sequence=0;
        ELDCombatEntry Entry=ELDCombatEntry::None;
        FVector PointCm=FVector::ZeroVector;
    };
    FLastGroundCast LastGroundCast;
    struct FTapImprint
    {
        ELDCombatEntry Entry=ELDCombatEntry::None;
        FVector PointCm=FVector::ZeroVector;
        bool bApproach=false;
        double AtSeconds=0.;
    };
    FTapImprint TapImprint;
    void NoteTapImprint(ELDCombatEntry Entry, const FVector& PointCm);
    struct FSelfImprint
    {
        ELDCombatEntry Entry=ELDCombatEntry::None;
        double AtSeconds=0.;
    };
    FSelfImprint SelfImprint;
    static int32 QuickCastSlotIndex(ELDCombatEntry Entry);
    bool IsQuickCastHolding(ELDCombatEntry Entry, double* OutPressSec=nullptr) const;
    bool HasAnyQuickCastHold() const;
    // A right click while any Q/W/E key is held (once its aim shows; S and Esc at any time) cancels every held QuickCast press and
    // any unheld manual aim, so no held key fires on its release; true if any QuickCast hold was cancelled.
    // bShownOnly (a right click, which also walks): only holds whose aim already shows (QuickCastHoldPreviewSeconds) cancel.
    bool CancelQuickCastHolds(bool bShownOnly=false);
    void ClearQuickCastHold(ELDCombatEntry Entry);
    void ClearAllQuickCastHolds();
    void SyncArmedEntryFromQuickCastHolds();
    double QuickCastTestClockSec=-1.;
    double QuickCastClockSeconds() const;
    void ExecuteQuickCastAim(ELDCombatEntry Entry);
    // The approved Demo content of this process (vector-aim lookup), loaded on first use.
    TSharedPtr<const FLDDemoContentSnapshot> RuntimeContent;
    bool bRuntimeContentTried=false;
    bool LoadRuntimeContent();
    // A dragged ground or locked release, per Q/W/E slot (QuickCastSlotIndex): pinned where its press began (a left press on
    // an armed entry, or a QuickCast key press); its release lays the line from there toward the pointer. A locked release also
    // pins the body under the press (LineUnits), which it keeps as its target. Overlapping holds keep their own pins.
    TOptional<FVector> LineAnchors[3];
    struct FLineUnit { FGuid Handle; uint32 Epoch=0; };
    TOptional<FLineUnit> LineUnits[3];
    bool PinLineAnchor(ELDCombatEntry Entry);
    void ClearLineAnchor(ELDCombatEntry Entry);
    // Below this drag the line lies square to the throw instead (the server's default).
    static constexpr double LineDragDeadzoneCm=40.;
    // A skill key press activates at once; an aimed QuickCast press waits for its release (PressSkill).
    void PressSkill(ELDCombatEntry Entry);
    void ReleaseSkill(ELDCombatEntry Entry);
    uint64 NextDirectSequence=0;
    FLDCombatOwnerView LatestCombatView;
    // Local controller only: this process's playtest log (LDPlaytestTrace.h); created on first use.
    TPimplPtr<FLDPlaytestTrace> PlaytestTrace;
    FLDPlaytestTrace& Trace();
};

// A map change replaces each controller so input, HUD and per-match test state start fresh.
UCLASS()
class LOCKDOWN_API ALDVFXPlayerController : public ALDPlayerController
{
    GENERATED_BODY()
};
