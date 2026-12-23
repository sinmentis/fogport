#include "Framework/LDGameMode.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Framework/LDPacingTypes.h"
#include "Core/LDLog.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "Development/LDDevelopmentDirector.h"
#include "Character/LDCharacterMovementComponent.h"
#include "Region/LDMapGeometry.h"
#include "Framework/LDPlayerController.h"
#include "Navigation/LDNavigationComponent.h"
#include "Region/LDMapRegistry.h"
#include "World/LDSpawnPlacement.h"
#include "World/LDCampDirector.h"
#include "World/LDCampMember.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "Region/LDMapGeometry.h"
#include "Misc/ScopeExit.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Evaluation/LDEvaluationSeeds.h"
#endif

// Rest phases (APP_SPEC §2.1). The pure FLDMatchTimeline schedules the rests and the field progress T; this file applies its
// transitions to lives, the world and the public read model.
//
// Rests happen on the city map. Every rest life shares one Combat isolation group: nobody damages or controls another
// contender, and the frozen world (camp members, Boss) is suspended in Combat and takes no motion, intent or contact.
//
// Phase boundaries: a field -> rest boundary retires every living field life (no death, kill or reward), ends the remaining
// field respawn waits, cancels every in-flight effect and control, and gives everyone a fresh rest life at full HP and
// MOMENTUM.Start with every cooldown ready, standing where the field life stood. At rest exit each timed field life stands
// where its rest life stood, with the shared LIFE.ProtectionSec; the final field uses its roster anchors. A spot that is
// not legal ground moves to the nearest legal offset, else to a planned field spawn. The field bodies are prepared jointly
// and stand only together; while any is blocked the entry holds (T waits), each attempt under a newer spawn identity, until
// REST.EntryReadyTimeoutSec ends it explicitly.
//
// P3-F: the R1-R3 camp transitions are time-sliced (ALDCampDirector, FLDCampTransitionSlices). At a mid rest entry every
// camp body freezes and the training groups stand up frozen over the next frames, joining the rest group together once all
// stand; the build window is not shortened (its clock started at the boundary). At a timed rest exit the camps retire and
// stand inside the same held entry as the contenders: the first attempt retires the rest lives (as before) and the camp
// slices then run over the next frames, so the entry holds a few frames past its boundary while T waits and the HUD shows
// the return countdown's last second; no camp or contender stands or acts in the field before all are ready, and the field
// segment keeps its full T. The final entry retires its camps in ClearForFinal, unsliced.

bool ALDGameMode::InitializeTimeline(FString& Error)
{
    FLDTimelineParameters Parameters;
    const bool bParameters = DemoContent && (IsBrawl()
        ? FLDTimelineParameters::FromBrawl(DemoContent->Get().Parameters, Parameters, Error)
        : FLDTimelineParameters::FromContent(DemoContent->Get().Parameters, Parameters, Error));
    if (!bParameters
        || !Timeline.Begin(Parameters, AuthorityNowMs, Error, IsVFXTestMode()))
    {
        if (Error.IsEmpty()) { Error = TEXT("The timeline needs the approved content parameters."); }
        return false;
    }
    TimelineRevision = 1;
    RestReady.Reset();
    PreviousFieldSpawns.Reset();
    PendingFieldSpawns.Reset();
    PendingRestSpots.Reset();
    PendingMapRecoveryPacks.Reset();
    RestLives.Reset();
    PendingPhasePlacement.Reset();
    bFieldReturnStarted = false;
    ReleasePhasePrepared(PreparedFieldReturn);
    UE_LOG(LogLDMatch, Display, TEXT("LD_TIMELINE_BEGIN generation=%u at_ms=%lld rest=0 build_ends_at_ms=%lld"),
        MatchContext.Generation, AuthorityNowMs, Timeline.GetStepEndsAtMs());
    Error.Reset();
    return true;
}

bool ALDGameMode::IsRestPhase(const FLDMatchContext& Context) const
{
    return IsGameplayWriteOpen(Context) && MatchPhase == ELDMatchPhase::Rest;
}

LDProgression::EMatchStage ALDGameMode::ReadBuildStage(const FLDMatchContext& Match) const
{
    if (!IsGameplayWriteOpen(Match) || !Timeline.IsActive()) { return LDProgression::EMatchStage::Closed; }
    if (MatchPhase == ELDMatchPhase::Rest)
    {
        return Timeline.IsRestBuildOpen() ? LDProgression::EMatchStage::Rest : LDProgression::EMatchStage::RestLocked;
    }
    return Timeline.GetStage() == ELDMatchStage::FinalField ? LDProgression::EMatchStage::FinalField : LDProgression::EMatchStage::Live;
}

int64 ALDGameMode::GetFieldNowMs() const
{
    return Timeline.IsActive() ? Timeline.FieldMsAt(AuthorityNowMs) : 0;
}

bool ALDGameMode::IsFieldRunning() const
{
    return IsGameplayWriteOpen(MatchContext) && MatchPhase != ELDMatchPhase::Rest && Timeline.IsFieldRunning();
}

int64 ALDGameMode::FieldDueAuthorityMs(int64 FieldAtMs) const
{
    return IsFieldRunning() ? Timeline.FieldDueAuthorityMs(AuthorityNowMs, FieldAtMs) : MAX_int64;
}

int64 ALDGameMode::NextTimelineDueMs() const
{
    return IsGameplayWriteOpen(MatchContext) && Timeline.IsActive() ? FMath::Min(Timeline.NextDueMs(), NextDailyVoteDueMs()) : MAX_int64;
}

int64 ALDGameMode::FieldRespawnWaitMs(int32 Level) const
{
    return DemoContent ? LDPacing::FieldRespawnWaitMs(DemoContent->Get().Parameters, Level) : 0;
}

bool ALDGameMode::IsInRestSpace(const FGuid& Contender) const
{
    return RestLives.Contains(Contender);
}

bool ALDGameMode::RestReadyAgreed(int32& Humans) const
{
    // APP_SPEC: every connected human ready ends the build early; a disconnected one holds nobody (as RematchAgreed).
    Humans = 0;
    bool bAllReady = true;
    for (const auto& Pair : Contenders)
    {
        const auto& Record = Pair.Value;
        if (Record.bLeft || Record.bDisconnected || Record.Kind != ELDContenderKind::Human || !RosterOrder.Contains(Record.State.ContenderId)) { continue; }
        ++Humans;
        bAllReady &= RestReady.Contains(Record.State.ContenderId);
    }
    return Humans > 0 && bAllReady;
}

bool ALDGameMode::CanRestReady(const FGuid& Contender) const
{
    const FLDContenderRecord* Record = nullptr;
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.State.ContenderId == Contender) { Record = &Pair.Value; break; }
    }
    return Record && !Record->bLeft && Record->Kind == ELDContenderKind::Human && IsRestPhase(MatchContext)
        && Timeline.GetStep() == ELDRestStep::Build && AuthorityNowMs < Timeline.GetStepEndsAtMs()
        && RestLives.Contains(Contender);
}

ELDRestReadyResult ALDGameMode::SubmitRestReady(ALDPlayerController& Controller, uint32 Generation, uint8 RestIndex,
    int64 StartedAtMs, bool bReady)
{
    const FGuid Id = ContenderId(&Controller);
    if (!Id.IsValid() || !IsMemberPresent(Id)) { return ELDRestReadyResult::NotContender; }
    if (Generation != MatchContext.Generation) { return ELDRestReadyResult::StaleMatch; }
    const FLDTimelineView View = Timeline.MakeView(Generation, TimelineRevision);
    if (RestIndex != View.RestIndex || StartedAtMs != View.StepStartedAtMs) { return ELDRestReadyResult::StaleWindow; }
    if (!CanRestReady(Id)) { return ELDRestReadyResult::NotOpen; }
    if (bReady)
    {
        if (!RestReady.Contains(Id))
        {
            RestReady.Add(Id);
            PublishTimeline();
            SyncOwner(&Controller);
            UE_LOG(LogLDMatch, Display, TEXT("LD_REST_READY contender=%s rest=%u"), *LDLog::Id(Id), RestIndex);
        }
    }
    else
    {
        if (RestReady.Remove(Id) > 0)
        {
            PublishTimeline();
            SyncOwner(&Controller);
            UE_LOG(LogLDMatch, Display, TEXT("LD_REST_UNREADY contender=%s rest=%u"), *LDLog::Id(Id), RestIndex);
        }
        return ELDRestReadyResult::Withdrawn;
    }
    return ELDRestReadyResult::Accepted;
}

void ALDGameMode::PublishTimeline()
{
    if (TimelineRevision == MAX_uint64)
    {
        FaultAuthority(TEXT("Timeline revision exhausted."));
        return;
    }
    ++TimelineRevision;
    bPublicMatchDirty = true;
    bLobbyDirty = true;
}

bool ALDGameMode::AdvanceTimeline(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Timeline.IsActive())
    {
        Error = TEXT("The timeline advances only under the current RespawnsAndWorld permit of an active match.");
        return false;
    }
    // Prepared field bodies live only inside this boundary: whatever the entry did not commit is released.
    ON_SCOPE_EXIT { ReleasePhasePrepared(PreparedFieldReturn); };
#if WITH_DEV_AUTOMATION_TESTS
    if (bDevShowdownEntryPending)
    {
        bDevShowdownEntryPending = false;
        TArray<FLDTimelineEvent> FinalEntry;
        if (!Timeline.DevSkipToFinalRest(Permit.GetBoundary().AtMs, FinalEntry, Error)
            || !ApplyTimelineEvents(FinalEntry, Permit, Error)) { return false; }
        PublishTimeline();
    }
#endif
    // APP_SPEC §2.1: the planning window's hotspot vote opens with the window and closes on its own clock.
    if (!AdvanceDailyVote(Error)) { return false; }
    bool bBodiesReady = true;
    TArray<FLDTimelineEvent> Events;
    if (!Timeline.IsCountdownPaused() && IsRestPhase(MatchContext) && Timeline.GetStep() == ELDRestStep::Build && AuthorityNowMs < Timeline.GetStepEndsAtMs())
    {
        int32 Humans = 0;
        bool bChanged = false;
        // 淫人王: the pick window also ends once every human is ready, after the AI resolved its offers.
        if (RestReadyAgreed(Humans) && (!IsBrawl() || BrawlOffersResolved()))
        {
            if (!Timeline.FinishBuildEarly(AuthorityNowMs, bChanged, Error)) { return false; }
            if (bChanged) { PublishTimeline(); }
        }
    }
    if (!PrepareEntry(Permit, bBodiesReady, Error)
        || !Timeline.Advance(Permit.GetBoundary().AtMs, false, bBodiesReady, Events, Error)
        || !ApplyTimelineEvents(Events, Permit, Error)
        || !RetryPhasePlacements(Permit, Error)
        || !AdvanceRestDummies(Permit, Error))
    {
        return false;
    }
    if (!Events.IsEmpty()) { PublishTimeline(); }
    Error.Reset();
    return true;
}

bool ALDGameMode::PrepareEntry(const FLDGameplayWritePermit& Permit, bool& bBodiesReady, FString& Error)
{
    bBodiesReady = true;
    if (!IsRestPhase(MatchContext) || !DemoContent) { Error.Reset(); return true; }
    const int64 AtMs = Permit.GetBoundary().AtMs;
    if (!Timeline.IsEntryDue(AtMs))
    {
        Error.Reset();
        return true;
    }
    const int64 TimeoutMs = DemoContent->Get().Parameters.RestEntryReadyTimeoutMs;
    const int64 HeldMs = AtMs - Timeline.GetStepEndsAtMs();
    if (!PrepareFieldReturn(Permit, bBodiesReady, Error)) { return false; }
    if (!bBodiesReady && HeldMs >= TimeoutMs)
    {
        Error = FString::Printf(TEXT("LD_REST_RETURN_UNREADY rest=%u: the field return could not stand every contender within %lld ms of its boundary."),
            Timeline.GetRestIndex(), TimeoutMs);
        return false;
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::LockTimelineBuild(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None || !Timeline.IsActive())
    {
        Error = TEXT("The build lock needs the current Transactions permit of an active match.");
        return false;
    }
    const int64 AtMs = Permit.GetBoundary().AtMs;
    // R0..R2 each open the next skill slot (Q, W, E) in their first Transactions; R3 only adjusts (淫人王: the same three).
    if (IsRestPhase(MatchContext) && (!Development || !Development->OpenRestSlots(Timeline.GetRestIndex(), Permit, Error)))
    {
        if (Error.IsEmpty()) { Error = TEXT("A rest has no development domain to open its skill slot."); }
        return false;
    }
    if (!Timeline.IsBuildLockDue(AtMs)) { return true; }
    TArray<FLDTimelineEvent> Events;
    // The lock enters Return, never a body entry, so no body readiness is claimed here.
    if (!Timeline.Advance(AtMs, true, false, Events, Error)) { return false; }
    for (const FLDTimelineEvent& Event : Events)
    {
        // The lock enters Return, which moves no body, so no RespawnsAndWorld work can be due here.
        if (Event.Kind == ELDTimelineEventKind::EnterRest || Event.Kind == ELDTimelineEventKind::EnterField)
        {
            Error = TEXT("A build lock cannot enter a rest or a field in the same Transactions phase.");
            return false;
        }
    }
    if (!ApplyTimelineEvents(Events, Permit, Error)) { return false; }
    PublishTimeline();
    return true;
}

bool ALDGameMode::ApplyTimelineEvents(const TArray<FLDTimelineEvent>& Events, const FLDGameplayWritePermit& Permit, FString& Error)
{
    for (const FLDTimelineEvent& Event : Events)
    {
        switch (Event.Kind)
        {
        case ELDTimelineEventKind::EnterRest:
            UE_LOG(LogLDMatch, Display, TEXT("LD_REST_ENTER generation=%u rest=%u at_ms=%lld field_t_ms=%lld"),
                MatchContext.Generation, Event.RestIndex, Event.AtMs, Event.Value);
            TRACE_BOOKMARK(TEXT("LD rest %u"), uint32(Event.RestIndex));
            // 淫人王: the round's field ended; the pick window for the next round opens.
            if (IsBrawl())
            {
                Brawl.EndRound();
                UE_LOG(LogLDMatch, Display, TEXT("LD_BRAWL_ROUND_SCORE generation=%u round=%d crown=%s seats=%s"), MatchContext.Generation,
                    Brawl.GetRound() + 1, *LDLog::Id(Brawl.GetCrown()), *Brawl.RoundScoresText());
                EnterBrawlPick(Event.RestIndex);
            }
            // The phase changes first: the retiring field lives leave the spray roster as a rest boundary.
            MatchPhase = ELDMatchPhase::Rest;
            if (!MoveContendersToRest(Permit, Error) || !EnterRestWorld(Permit, Error)) { return false; }
            // The workshop of this rest shows what each installed card did so far.
            SendBuildStats();
            // Spec §6.4: every rest after the opening one adds its card rerolls.
            if (Event.RestIndex > 0 && IsBrawl())
            {
                // 淫人王: the round's offers come with its level (GrowBrawlRound); no shop.
                if (!Development || !Development->GrantRestRerolls(Permit, Error)) { if (Error.IsEmpty()) { Error = TEXT("rest without a development domain"); } return false; }
            }
            else if (Event.RestIndex > 0)
            {
                if (!Development) { Error = TEXT("rest without a development domain"); return false; }
                if (!Development->GrantRestRerolls(Permit, Error)) { return false; }
                if (!Development->GrantRestOffers(Permit, Error)) { return false; }
                // Spec §3.13: each mid-match rest opens with a freshly stocked shop.
                if (!Development->StockRestShops(Permit, Error)) { return false; }
            }
            break;
        case ELDTimelineEventKind::EnterStep:
            UE_LOG(LogLDMatch, Display, TEXT("LD_REST_STEP generation=%u rest=%u step=%s at_ms=%lld"),
                MatchContext.Generation, Event.RestIndex, LDMatchTimeline::StepName(Event.Step), Event.AtMs);
            if (Event.Step == ELDRestStep::Build) { RestReady.Reset(); }
            break;
        case ELDTimelineEventKind::LockBuild:
            if (!CloseDailyVote(Error)) { return false; }
            UE_LOG(LogLDMatch, Display, TEXT("LD_REST_LOCK generation=%u rest=%u at_ms=%lld"), MatchContext.Generation, Event.RestIndex,
                Event.AtMs);
            break;
        case ELDTimelineEventKind::EnterField:
        {
            RestReady.Reset();
            // A vote still open when its window ended early settles before the segment starts.
            if (!CloseDailyVote(Error)) { return false; }
            // Phase 2B: the rest sandbags leave with the rest.
            if (!RetireRestDummies(Permit, Error)) { return false; }
            const bool bFinal = Event.FieldSegment >= Timeline.GetParameters().Segments;
            // Every field body was prepared jointly before the timeline entered the field; they stand together now, while
            // the phase is still Rest (the R0 return is every contender's spray-roster join). 淫人王's deciding round has no turf.
            if (bFinal && !IsBrawl())
            {
                if (!BeginShowdown(Permit, Error)) { return false; }
            }
            else if (!ExitRestWorld(Permit, Error)) { return false; }
            if (!CommitFieldReturn(bFinal, Permit, Error)) { return false; }
            if (IsBrawl()) { EnterBrawlRound(Event.FieldSegment, Event.AtMs); }
            else if (bFinal)
            {
                if (!Development) { Error = TEXT("final field without a development domain"); return false; }
                if (!Development->StockRestShops(Permit, Error)) { return false; }
            }
            MatchPhase = ELDMatchPhase::Development;
            UE_LOG(LogLDMatch, Display, TEXT("LD_FIELD_ENTER generation=%u segment=%u at_ms=%lld field_t_ms=%lld final=%d"),
                MatchContext.Generation, Event.FieldSegment, Event.AtMs, Event.Value, bFinal ? 1 : 0);
            TRACE_BOOKMARK(TEXT("LD field %u%s"), uint32(Event.FieldSegment), bFinal ? TEXT(" final") : TEXT(""));
#if WITH_DEV_AUTOMATION_TESTS
            if (Event.FieldSegment == 0 && LDEvaluationSeeds::Armed())
            {
                for (const FGuid& Contender : LockedAISlots)
                {
                    FLDCombatBodyRef Body;
                    FVector Foot;
                    if (ReadLivingBody(Contender, Body, Foot))
                    {
                        UE_LOG(LogLDTest, Display, TEXT("LD_EVAL_FIELD_SPAWN t=%lld generation=%u contender=%s life=%u pos=%s"),
                            Event.AtMs, MatchContext.Generation, *LDLog::Id(Contender), Body.Victim.Life, *LDLog::Cm(Foot));
                    }
                }
            }
#endif
            break;
        }
        }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::EnterRestWorld(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Combat || !Camps)
    {
        Error = TEXT("The rest world needs the current RespawnsAndWorld permit, Combat and the camp owner.");
        return false;
    }
    if (Combat->CancelAllForPhase(Permit) == INDEX_NONE)
    {
        Error = TEXT("Combat could not end the field's effects at the rest boundary.");
        return false;
    }
    RecoveryOrbs.Reset();
    if (Airdrop.Phase == ELDAirdropPhase::Landed)
    {
        // Its field expiry may still lie ahead, so the drop leaves the public view; the serial and point stay for the next draw.
        Airdrop.Phase = ELDAirdropPhase::None;
        bPublicMatchDirty = true;
    }
    for (FLDLockerState::FLocker& Locker : Lockers.Lockers)
    {
        Locker.Opener.Invalidate();
        Locker.ChannelSinceT = 0;
        if (Locker.LeaveT <= GetFieldNowMs()) { Locker.bShown = false; }
    }
    RefreshLockerOpeners();
    // #198 outer §5: the segment's unclaimed camp markers expire with it.
    if (!EndFieldMarkersForRest(Permit, Error)) { return false; }
    // #406: camps train in the mid rests R1-R3; the opening rest freezes them while they stand up.
    return Camps->FreezeForRest(Timeline.GetRestIndex() > 0, Permit, Error);
}

bool ALDGameMode::ExitRestWorld(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::RespawnsAndWorld) != ELDCommitReject::None || !Combat || !Camps)
    {
        Error = TEXT("The field world needs the current RespawnsAndWorld permit, Combat and the camp owner.");
        return false;
    }
    // Rest effects never reach the field.
    if (Combat->CancelAllForPhase(Permit) == INDEX_NONE)
    {
        Error = TEXT("Combat could not end the rest's effects at the field boundary.");
        return false;
    }
    RecoveryOrbs.Reset();
    FRandomStream Runes(int32(LDAirdrop::Mix(Airdrop.Schedule.Seed ^ (0x52554E45ULL + Timeline.GetFieldSegment()))));
    for (int32 Index = 0; Index < PendingMapRecoveryPacks.Num(); ++Index)
    {
        const auto Kind = Index < DemoContent->Get().Parameters.FieldMapRecoveryCount
            ? ELDFieldPickupKind::Recovery : DrawRune(Runes);
        AddFieldPickup(PendingMapRecoveryPacks[Index], Kind, MAX_int64);
    }
    return Camps->ThawAfterRest(Permit, Error);
}

bool ALDGameMode::RetireLifeForPhase(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error)
{
    FLDLifeRecord* Life = Lives.Find(Contender);
    if (!Life || Life->Kind != ELDVictimKind::Contender || Life->Phase != ELDLifePhase::Alive || Life->Revision == MAX_uint64)
    {
        Error = TEXT("A phase boundary retires exactly a living contender life.");
        return false;
    }
    const FLDCombatBodyRef Body = Life->Body;
    // A rest life never joined the spray roster.
    if (!RestLives.Contains(Contender))
    {
        // A field life leaves the spray roster without a kill, a death count or a reward.
        FLDCaptureEligibilityEvent Retired;
        Retired.Body = Body;
        Retired.Change = ELDCaptureEligibilityChange::PhaseRetired;
        if (!FLDCaptureEventTime::FromMs(AuthorityNowMs, Retired.Time, Error) || !PublishEligibility(Permit, Retired, Error))
        {
            return false;
        }
    }
    auto* Controller = FindContenderController(Contender);
    if (Controller) { Controller->Navigation->EndLifeOrders(); }
    Combat->RetireBodyForPhase(Body);
    Life->Phase = ELDLifePhase::Dead;
    Life->RetiredThroughLife = Life->Life;
    ++Life->Revision;
    Life->ProtectedUntilMs = 0;
    Life->RespawnAtMs = 0;
    Life->RespawnDurationMs = 0;
    bPublicMatchDirty = true;
    Life->Body = {};
    if (auto* Actor = Life->Actor.Get())
    {
        if (Controller && Controller->GetPawn() == Actor) { Controller->UnPossess(); }
        Actor->Destroy();
    }
    Life->Actor.Reset();
    // This step's batches of the retired body were consumed when accepted (capture reads them synchronously); release
    // them now, like the next step would, so the next life can be placed at this boundary.
    if (!Life->NativeMotion.IsEmpty())
    {
        Life->MotionAckStep = Life->NativeMotion.Last()->Step.StepSerial;
        Life->MotionAckSequence = Life->NativeMotion.Last()->ThroughSequence;
        Life->NativeMotion.Reset();
    }
    RestLives.Remove(Contender);
    if (Controller) { SyncOwner(Controller); }
    NotifyLife(Body, ELDLifeChange::PhaseRetired, Life->Revision, AuthorityNowMs);
    Error.Reset();
    return true;
}

bool ALDGameMode::PreparePhaseBody(const FLDPhaseTarget& Target, const FLDGameplayWritePermit& Permit, FLDPhasePrepared& Out,
    bool& bBlocked, FString& BlockedReason, FString& Error)
{
    bBlocked = false;
    BlockedReason.Reset();
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    const FLDLifeRecord* Life = Lives.Find(Target.Contender);
    if (!Registry || !Combat || !Life || Life->Phase != ELDLifePhase::Dead || Life->Life == MAX_uint32)
    {
        Error = TEXT("A phase placement needs a bodiless contender, its next life and the registered world.");
        return false;
    }
    if (!Life->NativeMotion.IsEmpty())
    {
        // The retired body's last motion is consumed next step; the placement is tried again then.
        bBlocked = true;
        BlockedReason = TEXT("the retired body's last motion is not consumed yet");
        Error.Reset();
        return true;
    }
    const uint32 NewLife = Life->Life + 1;
    Out.Placed = {};
    Out.CombatState = MakeShared<FLDBodyCombatState>();
    if (!PlaceContenderBody(Target.Contender, NewLife, Permit, Out.Placed, Error, Target.Where)
        || !Combat->PrepareContenderBody(*Out.Placed.Body.Get(), {ELDVictimKind::Contender, Target.Contender, NewLife}, Permit,
            *Out.CombatState, Error)
        || !Registry->ValidateSpawnReservation(Out.Placed.Reservation, Permit, Out.Placed.Body.Get(), Error))
    {
        ReleasePlacedBody(Out.Placed);
        Out.CombatState.Reset();
        if (!Error.StartsWith(TEXT("SpawnBlocked"))) { return false; }
        bBlocked = true;
        BlockedReason = MoveTemp(Error);
        Error.Reset();
        return true;
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::CommitPhaseBody(FLDPhasePrepared& Prepared, int64 ProtectedUntilMs, const FLDGameplayWritePermit& Permit,
    FString& Error)
{
    if (!Prepared.CombatState.IsValid())
    {
        Error = TEXT("A phase body was committed without its prepared combat state.");
        FaultAuthority(Error);
        return false;
    }
    if (!CommitPlacedLife(Prepared.Placed, MoveTemp(*Prepared.CombatState), ProtectedUntilMs, Permit, Error)
        || !ActivatePlacedBody(Prepared.Placed, Permit, Error))
    {
        FaultAuthority(Error);
        return false;
    }
    Prepared.CombatState.Reset();
    // The body now belongs to its committed life: releasing this entry later must not touch it.
    Prepared.Placed.Body.Reset();
    PendingPhasePlacement.Remove(Prepared.Placed.Contender);
    Error.Reset();
    return true;
}

void ALDGameMode::ReleasePhasePrepared(TArray<FLDPhasePrepared>& Prepared)
{
    for (FLDPhasePrepared& Entry : Prepared) { ReleasePlacedBody(Entry.Placed); }
    Prepared.Reset();
}

bool ALDGameMode::WithdrawPhaseRequest(const FGuid& Contender, const FLDGameplayWritePermit& Permit, FString& Error)
{
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    FLDLifeRecord* Life = Lives.Find(Contender);
    if (!Registry || !Life || Life->Life == MAX_uint32)
    {
        Error = TEXT("A phase spawn request is withdrawn only for a registered contender of the registered world.");
        return false;
    }
    // No request was issued for the next life yet.
    if (Life->SpawnForLife != Life->Life + 1 || Life->SpawnSequence == 0)
    {
        Error.Reset();
        return true;
    }
    if (!Registry->WithdrawSpawnRequest({MatchContext, Contender, Life->SpawnForLife, Life->SpawnSequence}, Permit, Error)) { return false; }
    // The next attempt for this life issues a newer sequence (PlaceContenderBody).
    Life->SpawnForLife = 0;
    Error.Reset();
    return true;
}

bool ALDGameMode::PrepareJointPhase(const TArray<FLDPhaseTarget>& Targets, const FLDGameplayWritePermit& Permit,
    TArray<FLDPhasePrepared>& Out, bool& bBlocked, FString& BlockedReason, FString& Error)
{
    ReleasePhasePrepared(Out);
    bBlocked = false;
    BlockedReason.Reset();
    for (const FLDPhaseTarget& Target : Targets)
    {
        FLDPhasePrepared Entry;
        FString Reason;
        if (!PreparePhaseBody(Target, Permit, Entry, bBlocked, Reason, Error))
        {
            ReleasePhasePrepared(Out);
            return false;
        }
        if (bBlocked)
        {
            BlockedReason = FString::Printf(TEXT("contender=%s %s"), *LDLog::Id(Target.Contender), *Reason);
            break;
        }
        Out.Add(MoveTemp(Entry));
    }
    if (!bBlocked)
    {
        Error.Reset();
        return true;
    }
    // Nobody stands until everybody can: every prepared body is released, and each target tries again later under a newer
    // spawn identity (another anchor or the same one; a withdrawn identity never replays).
    ReleasePhasePrepared(Out);
    for (const FLDPhaseTarget& Target : Targets)
    {
        if (!WithdrawPhaseRequest(Target.Contender, Permit, Error)) { return false; }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::StandSpotNear(const FVector& FootCm, TConstArrayView<FVector> Taken, FLDLegalGround& Out, bool bAvoidPawns) const
{
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    FCollisionShape Capsule;
    FString Error;
    if (!DemoContent || !Registry || !Registry->GetGeometry() || Registry->GetGeometry()->Surfaces.IsEmpty()
        || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error))
    {
        return false;
    }
    const FName Surface(*Registry->GetGeometry()->Surfaces[0].Id);
    // The own foot first, then the registered spawn offsets around it, nearest first.
    TArray<FVector> Offsets;
    Offsets.Add(FVector::ZeroVector);
    for (const auto& Value : Registry->GetGeometry()->SpawnOffsetsCm)
    {
        FVector Offset;
        if (Value.ToVector(Offset, Error)) { Offsets.Add(FVector(Offset.X, Offset.Y, 0)); }
    }
    Offsets.StableSort([](const FVector& A, const FVector& B) { return A.SizeSquared2D() < B.SizeSquared2D(); });
    const double Separation = 2. * Capsule.GetCapsuleRadius();
    for (const FVector& Offset : Offsets)
    {
        const FVector Foot = FootCm + Offset;
        if (Taken.ContainsByPredicate([&](const FVector& Other) { return FVector::DistSquared2D(Other, Foot) < Separation * Separation; }))
        {
            continue;
        }
        FLDLegalGround Candidate;
        ELDWorldQueryFailure Failure;
        if (!Registry->QueryGround(Registry->Revision(), Foot, Capsule, Surface, Candidate, Failure, Error)
            || LDSpawnPlacement::OverlapsStatic(*GetWorld(), LDSpawnPlacement::StandingOrigin(Candidate), Capsule)
            || (bAvoidPawns && GetWorld()->OverlapAnyTestByObjectType(LDSpawnPlacement::StandingOrigin(Candidate), FQuat::Identity,
                FCollisionObjectQueryParams(ECC_Pawn), Capsule, FCollisionQueryParams(SCENE_QUERY_STAT(LDStandSpot)))))
        {
            continue;
        }
        Out = MoveTemp(Candidate);
        return true;
    }
    return false;
}

bool ALDGameMode::PlanStandSpots(uint8 Segment, TConstArrayView<FGuid> Order, TMap<FGuid, FLDLegalGround>& Out, FString& Error) const
{
    // 淫人王: every phase change stands the roster spread on the arena ring.
    if (IsBrawl()) { return PlanBrawlSpots(Order, Out, Error); }
    Out.Reset();
    TArray<FVector> Taken;
    TArray<FGuid> Planned;
    for (const FGuid& Id : Order)
    {
        const FLDLifeRecord* Life = Lives.Find(Id);
        FLDLegalGround Ground;
        if (Life && Life->Phase == ELDLifePhase::Alive && StandSpotNear(Life->MotionLastFoot, Taken, Ground))
        {
            UE_LOG(LogLDMatch, Display, TEXT("LD_STAND_SPOT contender=%s segment=%u from=%s to=%s moved=%d"), *LDLog::Id(Id),
                uint32(Segment), *LDLog::Cm(Life->MotionLastFoot), *LDLog::Cm(Ground.FootCm),
                Ground.FootCm.Equals(Life->MotionLastFoot, 1.) ? 0 : 1);
            Taken.Add(Ground.FootCm);
            Out.Add(Id, MoveTemp(Ground));
            continue;
        }
        Planned.Add(Id);
    }
    if (Planned.IsEmpty()) { Error.Reset(); return true; }
    // No body or no legal ground nearby: a planned field spawn, kept apart from the spots already taken.
    TMap<FGuid, FLDLegalGround> Fallback;
    if (!PlanFieldSpawns(Segment, Planned, Fallback, Error)) { return false; }
    for (const FGuid& Id : Planned)
    {
        FLDLegalGround Ground = Fallback.FindChecked(Id);
        FLDLegalGround Free;
        if (StandSpotNear(Ground.FootCm, Taken, Free)) { Ground = MoveTemp(Free); }
        UE_LOG(LogLDMatch, Display, TEXT("LD_STAND_SPOT contender=%s segment=%u planned=1 to=%s"), *LDLog::Id(Id), uint32(Segment),
            *LDLog::Cm(Ground.FootCm));
        Taken.Add(Ground.FootCm);
        Out.Add(Id, MoveTemp(Ground));
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::MoveBlockedRestSpot(const FGuid& Contender, FString& Error)
{
    const FLDLegalGround* Spot = PendingRestSpots.Find(Contender);
    FCollisionShape Capsule;
    if (!Spot || !DemoContent || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("A blocked rest life has no planned spot on the map."); }
        return false;
    }
    const FLDLegalGround Held = *Spot;
    // Only a body on the spot moves it; any other block (a retired body's motion not consumed yet) retries in place.
    if (!GetWorld()->OverlapAnyTestByObjectType(LDSpawnPlacement::StandingOrigin(Held), FQuat::Identity,
        FCollisionObjectQueryParams(ECC_Pawn), Capsule, FCollisionQueryParams(SCENE_QUERY_STAT(LDRestSpotHeld))))
    {
        Error.Reset();
        return true;
    }
    TArray<FVector> Taken;
    for (const auto& Pair : PendingRestSpots)
    {
        if (Pair.Key != Contender) { Taken.Add(Pair.Value.FootCm); }
    }
    FLDLegalGround Free;
    bool bMoved = StandSpotNear(Held.FootCm, Taken, Free, true) && !Free.FootCm.Equals(Held.FootCm, 1.);
    if (!bMoved)
    {
        TMap<FGuid, FLDLegalGround> Planned;
        const FGuid Single[] = {Contender};
        if (!PlanFieldSpawns(Timeline.GetRestIndex(), Single, Planned, Error)) { return false; }
        if (const FLDLegalGround* Spawn = Planned.Find(Contender); Spawn && StandSpotNear(Spawn->FootCm, Taken, Free, true))
        {
            bMoved = !Free.FootCm.Equals(Held.FootCm, 1.);
        }
    }
    if (bMoved)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_STAND_SPOT contender=%s segment=%u from=%s to=%s moved=1 occupied=1"),
            *LDLog::Id(Contender), uint32(Timeline.GetRestIndex()), *LDLog::Cm(Held.FootCm), *LDLog::Cm(Free.FootCm));
        PendingRestSpots.Add(Contender, MoveTemp(Free));
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::PlaceRestLife(const FGuid& Contender, const FLDGameplayWritePermit& Permit, bool& bBlocked, FString& Error)
{
    bBlocked = false;
    const FLDLegalGround* Spot = PendingRestSpots.Find(Contender);
    if (!Spot)
    {
        Error = TEXT("A rest life has no planned spot on the map.");
        return false;
    }
    FLDPhaseTarget Target;
    Target.Contender = Contender;
    Target.Where.Kind = FLDPlacementTarget::EKind::Exact;
    Target.Where.FootCm = Spot->FootCm;
    Target.Where.Surface = Spot->SurfaceId;
    FLDPhasePrepared Prepared;
    FString Reason;
    if (!PreparePhaseBody(Target, Permit, Prepared, bBlocked, Reason, Error)) { return false; }
    if (bBlocked)
    {
        if (!PendingPhasePlacement.Contains(Contender))
        {
            UE_LOG(LogLDMatch, Warning, TEXT("LD_PHASE_PLACEMENT_BLOCKED contender=%s rest=1 %s"), *LDLog::Id(Contender), *Reason);
        }
        PendingPhasePlacement.Add(Contender);
        // The next attempt issues a newer spawn identity.
        if (!WithdrawPhaseRequest(Contender, Permit, Error)) { return false; }
        // A body standing on the spot may hold it for the whole rest (camp members stay as training dummies): the next
        // attempt takes the nearest spot no body holds, else one by a planned field spawn; only with neither it stays.
        if (!MoveBlockedRestSpot(Contender, Error)) { return false; }
        Error.Reset();
        return true;
    }
    if (!CommitPhaseBody(Prepared, 0, Permit, Error)) { return false; }
    PendingRestSpots.Remove(Contender);
    const FLDLifeRecord& Committed = Lives.FindChecked(Contender);
    const FLDCombatBodyRef Body = Committed.Body;
    RestLives.Add(Contender);
    if (!Combat->SetRestIsolation(Body, true, Permit, Error)) { return false; }
    NotifyLife(Body, ELDLifeChange::Respawned, Committed.Revision, AuthorityNowMs);
    UE_LOG(LogLDMatch, Display, TEXT("LD_PHASE_PLACED contender=%s life=%u rest=1 at=%s protected_until_ms=0"),
        *LDLog::Id(Contender), Committed.Life, *LDLog::Cm(Committed.MotionLastFoot));
    return Combat->ReadyAllForPhase(Contender, Permit, Error);
}

bool ALDGameMode::MoveContendersToRest(const FLDGameplayWritePermit& Permit, FString& Error)
{
    TArray<FGuid> Order = RosterOrder;
    Order.RemoveAll([this](const FGuid& Id) { return !IsMemberPresent(Id); });
    Order.Sort();
    // Every rest life stands where its field life stood; the spots are read before any field body leaves.
    if (!PlanStandSpots(Timeline.GetRestIndex(), Order, PendingRestSpots, Error)) { return false; }
    // Every field body is retired before any rest body is placed.
    for (const FGuid& Id : Order)
    {
        PendingPhasePlacement.Remove(Id);
        FLDLifeRecord& Life = Lives.FindChecked(Id);
        if (Life.Phase == ELDLifePhase::Alive)
        {
            if (!RetireLifeForPhase(Id, Permit, Error)) { return false; }
        }
        else
        {
            // The rest ends the remaining field respawn wait.
            Life.RespawnAtMs = 0;
            Life.RespawnDurationMs = 0;
            bPublicMatchDirty = true;
        }
    }
    for (const FGuid& Id : Order)
    {
        bool bBlocked = false;
        if (!PlaceRestLife(Id, Permit, bBlocked, Error)) { return false; }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::PrepareFieldReturn(const FLDGameplayWritePermit& Permit, bool& bReady, FString& Error)
{
    bReady = false;
    if (!DemoContent)
    {
        Error = TEXT("The field return needs the approved content.");
        return false;
    }
    const uint8 Segment = Timeline.GetRestIndex();
    const bool bFinal = Segment == Timeline.GetParameters().Segments;
    // 淫人王: every round, the deciding one included, starts spread on the arena ring (PlanStandSpots).
    const bool bBrawl = IsBrawl();
    TArray<FGuid> Order = RosterOrder;
    Order.RemoveAll([this](const FGuid& Id) { return !IsMemberPresent(Id); });
    Order.Sort();
    if (!bFieldReturnStarted)
    {
        // A static scene error must be reported while the current bodies still exist.
        auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
        // Each timed field life stands where its rest life stands now.
        if (!Registry || (bBrawl && !PlanStandSpots(Segment, Order, PendingFieldSpawns, Error))
            || (!bBrawl && bFinal && !Registry->ValidateFieldSpawnPaths(true, Error))
            || (!bBrawl && !bFinal && (!PlanStandSpots(Segment, Order, PendingFieldSpawns, Error)
                || !PlanMapRecoveryPacks(Segment, PendingMapRecoveryPacks, Error))))
        {
            if (Error.IsEmpty()) { Error = TEXT("入场检查失败：地图未就绪，角色保留在原处"); }
            return false;
        }
        // Every rest life leaves first (no death, nothing of the rest reaches the field); the field bodies then stand
        // only together.
        for (const FGuid& Id : Order)
        {
            if (Lives.FindChecked(Id).Phase == ELDLifePhase::Alive && !RetireLifeForPhase(Id, Permit, Error)) { return false; }
        }
        PendingPhasePlacement.Reset();
        bFieldReturnStarted = true;
    }
    if (!bFinal && !bBrawl)
    {
        bool bCampsReady = false;
        if (!Camps || !Camps->ResetForFieldSegment(Segment, Permit, bCampsReady, Error)) { return false; }
        if (!bCampsReady) { return true; }
    }
    TArray<FLDPhaseTarget> Targets;
    for (const FGuid& Id : Order)
    {
        FLDPhaseTarget& Target = Targets.AddDefaulted_GetRef();
        Target.Contender = Id;
        if (bFinal && !bBrawl)
        {
            Target.Where.Kind = FLDPlacementTarget::EKind::Anchor;
            Target.Where.Anchor = FName(*FString::Printf(TEXT("final_spawn_%d"), RosterOrder.IndexOfByKey(Id)));
        }
        else
        {
            const FLDLegalGround& Ground = PendingFieldSpawns.FindChecked(Id);
            Target.Where.Kind = FLDPlacementTarget::EKind::Exact;
            Target.Where.FootCm = Ground.FootCm;
            Target.Where.Surface = Ground.SurfaceId;
        }
    }
    bool bBlocked = false;
    FString Reason;
    if (!PrepareJointPhase(Targets, Permit, PreparedFieldReturn, bBlocked, Reason, Error)) { return false; }
    if (bBlocked && !Timeline.IsEntryHeld())
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_REST_RETURN_HELD generation=%u rest=%u at_ms=%lld %s"), MatchContext.Generation,
            Timeline.GetRestIndex(), Permit.GetBoundary().AtMs, *Reason);
    }
    if (bBlocked && !bFinal && !bBrawl)
    {
        // A camp member that stood up on a planned field point keeps it: that contender takes the nearest spot no body
        // holds, and the next boundary tries the joint return again. Any other blocker holds the return as before.
        FCollisionShape Capsule;
        FString CapsuleError;
        if (!DemoContent || !ULDMapRegistry::ContentCapsule(*DemoContent, Capsule, CapsuleError)) { Error = CapsuleError; return false; }
        const auto CampHolds = [this, &Capsule](const FLDLegalGround& Ground)
        {
            TArray<FOverlapResult> Hits;
            GetWorld()->OverlapMultiByObjectType(Hits, LDSpawnPlacement::StandingOrigin(Ground), FQuat::Identity,
                FCollisionObjectQueryParams(ECC_Pawn), Capsule, FCollisionQueryParams(SCENE_QUERY_STAT(LDReturnCampHold)));
            return Hits.ContainsByPredicate([](const FOverlapResult& Hit) { return Cast<ALDCampMemberCharacter>(Hit.GetActor()) != nullptr; });
        };
        TArray<FVector> Taken;
        for (const FGuid& Id : Order) { Taken.Add(PendingFieldSpawns.FindChecked(Id).FootCm); }
        for (const FGuid& Id : Order)
        {
            FLDLegalGround& Ground = PendingFieldSpawns.FindChecked(Id);
            FLDLegalGround Free;
            Taken.RemoveSingle(Ground.FootCm);
            if (CampHolds(Ground))
            {
                // No free spot around it (a ledge, a crowded corner): a planned field spawn instead, so a camp that stood
                // up on the point can never hold the return until its timeout.
                bool bMoved = StandSpotNear(Ground.FootCm, Taken, Free, true) && !Free.FootCm.Equals(Ground.FootCm, 1.);
                if (!bMoved)
                {
                    TMap<FGuid, FLDLegalGround> Planned;
                    const FGuid Single[] = {Id};
                    if (!PlanFieldSpawns(Segment, Single, Planned, Error)) { return false; }
                    // Only a spot clear of statics, bodies and every other contender's planned foot is taken.
                    if (const FLDLegalGround* Spawn = Planned.Find(Id); Spawn && StandSpotNear(Spawn->FootCm, Taken, Free, true))
                    {
                        bMoved = !Free.FootCm.Equals(Ground.FootCm, 1.);
                    }
                }
                if (bMoved)
                {
                    UE_LOG(LogLDMatch, Display, TEXT("LD_STAND_SPOT contender=%s segment=%u from=%s to=%s moved=1 occupied=1"),
                        *LDLog::Id(Id), uint32(Segment), *LDLog::Cm(Ground.FootCm), *LDLog::Cm(Free.FootCm));
                    Ground = MoveTemp(Free);
                }
            }
            Taken.Add(Ground.FootCm);
        }
    }
    bReady = !bBlocked;
    Error.Reset();
    return true;
}

bool ALDGameMode::CommitFieldReturn(bool bFinalField, const FLDGameplayWritePermit& Permit, FString& Error)
{
    int64 ProtectedUntil = 0;
    if (!bFieldReturnStarted || !DemoContent
        || !LDMatchLifecycle::AddDurationMs(AuthorityNowMs, DemoContent->Get().Parameters.ProtectionMs, ProtectedUntil, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The field entry has no jointly prepared return."); }
        return false;
    }
    // Every body was verified free together; they all stand now, with the shared protection, and the field starts after.
    for (FLDPhasePrepared& Prepared : PreparedFieldReturn)
    {
        if (!CommitPhaseBody(Prepared, ProtectedUntil, Permit, Error)) { return false; }
    }
    for (const FLDPhasePrepared& Prepared : PreparedFieldReturn)
    {
        const FGuid Contender = Prepared.Placed.Contender;
        const FLDLifeRecord& Committed = Lives.FindChecked(Contender);
        if (!bFinalField) { PreviousFieldSpawns.Add(Contender, Committed.MotionLastFoot); }
        // The first field life (the R0 return) joins the spray roster; every later one returns to it.
        FLDCaptureEligibilityEvent Fact;
        Fact.Body = Committed.Body;
        Fact.Change = CaptureReducer.IsCommittedMember(Contender) ? ELDCaptureEligibilityChange::Respawned
            : ELDCaptureEligibilityChange::Joined;
        Fact.ProtectedUntilMs = Committed.ProtectedUntilMs;
        Fact.InitialFootCm = Committed.MotionLastFoot;
        Fact.InitialSupport.Grounded = Committed.MotionGrounded;
        Fact.InitialSupport.Floor = Committed.MotionFloor;
        if (!FLDCaptureEventTime::FromMs(AuthorityNowMs, Fact.Time, Error) || !PublishEligibility(Permit, Fact, Error))
        {
            return false;
        }
        NotifyLife(Committed.Body, Fact.Change == ELDCaptureEligibilityChange::Joined ? ELDLifeChange::Joined
            : ELDLifeChange::Respawned, Committed.Revision, AuthorityNowMs);
        UE_LOG(LogLDMatch, Display, TEXT("LD_PHASE_PLACED contender=%s life=%u rest=0 anchor=%s protected_until_ms=%lld at=%s"),
            *LDLog::Id(Contender), Committed.Life, *Committed.SpawnAnchor.ToString(), ProtectedUntil, *LDLog::Cm(Committed.MotionLastFoot));
        if (!Combat->ReadyAllForPhase(Contender, Permit, Error)) { return false; }
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (DevFieldReturnCommitted) { DevFieldReturnCommitted(*this); }
#endif
    const int32 Placed = PreparedFieldReturn.Num();
    PreparedFieldReturn.Reset();
    PendingFieldSpawns.Reset();
    PendingMapRecoveryPacks.Reset();
    bFieldReturnStarted = false;
    UE_LOG(LogLDMatch, Display, TEXT("LD_REST_RETURN generation=%u final=%d protected_until_ms=%lld placed=%d"),
        MatchContext.Generation, bFinalField ? 1 : 0, ProtectedUntil, Placed);
    Error.Reset();
    return true;
}

bool ALDGameMode::RetryPhasePlacements(const FLDGameplayWritePermit& Permit, FString& Error)
{
    // Only rest lives wait here; the field return stands its bodies jointly.
    if (PendingPhasePlacement.IsEmpty() || !IsRestPhase(MatchContext) || bFieldReturnStarted) { return true; }
    TArray<FGuid> Pending = PendingPhasePlacement.Array();
    Pending.Sort();
    for (const FGuid& Id : Pending)
    {
        const FLDLifeRecord* Life = Lives.Find(Id);
        if (!IsMemberPresent(Id) || !Life || Life->Phase != ELDLifePhase::Dead)
        {
            PendingPhasePlacement.Remove(Id);
            continue;
        }
        bool bBlocked = false;
        if (!PlaceRestLife(Id, Permit, bBlocked, Error)) { return false; }
    }
    Error.Reset();
    return true;
}
