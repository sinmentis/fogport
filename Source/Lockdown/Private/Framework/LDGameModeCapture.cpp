#include "Framework/LDGameMode.h"
#include "Framework/LDVFXTestGameMode.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "Core/LDLog.h"
#include "World/LDCampDirector.h"
#include "Framework/LDPlayerController.h"
#include "Character/LDCharacter.h"
#include "Combat/LDCombatDirector.h"
#include "Development/LDDevelopmentDirector.h"
#include "Development/LDDemoContentCatalog.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Region/LDMapRegistry.h"
#include "Engine/World.h"

// Capture/endgame module: the unique spray zone and graffiti guard, the locked result and the
// public projections. The authority driver calls Capture -> Close -> Publish after Transactions.

int64 ALDGameMode::NextCaptureDueMs() const
{
    if (!IsGameplayWriteOpen(MatchContext)) { return MAX_int64; }
    return CaptureReducer.NextDueMs();
}

bool ALDGameMode::EnqueueCaptureFact(const FLDCaptureEvent& Fact, const FVector* InitialFootCm,
    const FLDNativeSupportSample* InitialSupport, FString& Error)
{
    const bool bInitial = InitialFootCm && InitialSupport;
    FLDCaptureEvent Main = Fact;
    if (bInitial) { Main.bInside = CaptureCircle.Contains(*InitialFootCm, *InitialSupport); }
    if (!CaptureReducer.Enqueue(Main, Error)) { return false; }
    Error.Reset();
    return true;
}

bool ALDGameMode::RejudgeCapturePresence(const FGuid& Contender, const FLDCombatBodyRef& Body, const FVector& FootCm,
    const FLDNativeSupportSample& Support, const FLDCaptureEventTime& Time, ELDCommitPhase Phase, FString& Error)
{
    FLDCaptureEvent Fact;
    Fact.Kind = ELDCaptureEventKind::Presence;
    Fact.Body = Body;
    Fact.Phase = Phase;
    Fact.Time = Time;
    if (FLDCaptureTrack* Track = CaptureTracks.Find(Contender))
    {
        Fact.bInside = CaptureCircle.Contains(FootCm, Support);
        // P4-B: a disconnected contender keeps its physical track but no longer counts on the turf.
        if (Track->bInside != Fact.bInside && !IsContenderDisconnected(Contender) && !CaptureReducer.Enqueue(Fact, Error)) { return false; }
        Track->bInside = Fact.bInside;
        const uint64 Pushes = Combat ? Combat->ReadKnockbackSerial(Body) : 0;
        TurfRush.NoteFoot(Contender, FootCm, Pushes);
        if (Escort.IsRunning()) { Escort.Rush.NoteFoot(Contender, FootCm, Pushes); }
    }
    Error.Reset();
    return true;
}

bool ALDGameMode::InitializeCaptureMatch(FString& Error)
{
    auto* Registry = GetWorld()->GetSubsystem<ULDMapRegistry>();
    if (!DemoContent || !Registry)
    {
        Error = TEXT("Capture initialization requires the approved content and the Demo world registry.");
        return false;
    }
    if (!LDCaptureCircle::Resolve(*Registry, *DemoContent, CaptureCircle, Error)) { return false; }
    // #198: the match starts with the opening rest R0; the flagpole opens only when the final field begins, an instant
    // the timeline schedules (FLDCaptureReducer::ScheduleOpen), so the reducer starts unscheduled.
    MatchStartedAtMs = AuthorityNowMs;
    if (!FLDShowdownParameters::FromContent(DemoContent->Get().Parameters, ShowdownRules, Error) || !InitializeTimeline(Error)
        || !CaptureReducer.Begin(MAX_int64, ShowdownRules.SprayMs, Error))
    {
        if (Error.IsEmpty()) { Error = TEXT("The approved timeline or spray duration is invalid."); }
        MatchStartedAtMs = 0;
        Timeline.Reset();
        CaptureCircle = {};
        return false;
    }
    CaptureTracks.Reset();
    TurfRush.Reset();
    ResetTurfTransients();
    Chase = {};
    EscortPathSampledAtMs = 0;
    bEscortPathBlind = false;
    ZoneContestMasks.Reset();
    OwnArenas.Reset();
    LockerOpeners.Reset();
    Showdown = {};
    bShowdownClosePending = false;
    PendingCapture.Reset();
    CountedDeaths.Reset();
    KillNotices.Reset();
    NextKillSerial = 0;
    ResultView = {};
    bResultLocked = false;
    bResultPublished = false;
    bKillFeedDirty = true;
    bPublicMatchDirty = true;
    Error.Reset();
    return true;
}

FLDContenderRecord* ALDGameMode::FindContender(const FGuid& ContenderId)
{
    for (auto& Pair : Contenders)
    {
        if (Pair.Value.Session == ContenderId) { return &Pair.Value; }
    }
    return nullptr;
}

bool ALDGameMode::IsOpponentAI(const FGuid& ContenderId) const
{
    for (const auto& Pair : Contenders)
    {
        if (Pair.Value.Session == ContenderId) { return Pair.Value.Kind == ELDContenderKind::OpponentAI; }
    }
    return false;
}

ELDCommitReject ALDGameMode::PublishCaptureMotion(const FLDGameplayWritePermit& Permit, const FLDNativeMotionBatch& Batch)
{
    const auto Permission = ValidateWritePermit(Permit, ELDCommitPhase::Motion);
    if (Permission != ELDCommitReject::None) { return Permission; }
    if (!CaptureReducer.IsActive() || !CaptureCircle.IsValid()) { return ELDCommitReject::WrongPhase; }
    auto* Track = CaptureTracks.Find(Batch.Body.Victim.EntityId);
    if (!Track || Track->Body != Batch.Body || !CaptureReducer.IsCommittedAliveBody(Batch.Body))
    { return ELDCommitReject::UnknownBody; }
    if (!(Batch.Step == AuthorityStep) || Track->LastStep == Batch.Step.StepSerial) { return ELDCommitReject::StaleStep; }
    // Buckets stay inside (last closed boundary, this boundary]; the step end is exact.
    const int64 AtMs = Permit.GetBoundary().AtMs;
    const int64 FirstOpenMs = FMath::Max<int64>(CaptureReducer.GetClosedThroughMs() + 1, 0);
    FString Error;
    // P4-B: a disconnected contender's crossings keep its physical track; the spray reducer already counts it outside.
    const bool bQuiet = IsContenderDisconnected(Batch.Body.Victim.EntityId);
    // The turf's crossings of this batch, enqueued in order.
    const auto Publish = [&](const FLDCaptureCircle& Circle, FLDCaptureReducer& Reducer, bool& InOutInside)
    {
        TArray<FLDCaptureCrossing> Crossings;
        if (!LDCaptureCircle::Extract(Circle, Batch, InOutInside, Crossings, Error)) { return false; }
        if (bQuiet) { return true; }
        for (const FLDCaptureCrossing& Crossing : Crossings)
        {
            FLDCaptureEvent Fact;
            Fact.Kind = ELDCaptureEventKind::Presence;
            Fact.Body = Batch.Body;
            Fact.Phase = ELDCommitPhase::Motion;
            Fact.bInside = Crossing.bInside;
            Fact.Time.Seconds = Crossing.Seconds;
            int64 Bucket = AtMs;
            if (Crossing.Seconds < Batch.Step.EndServerSeconds
                && !LDMatchLifecycle::AuthoritySecondsToEventMs(Crossing.Seconds, Bucket, Error)) { return false; }
            Fact.Time.BucketMs = FMath::Clamp(Bucket, FirstOpenMs, AtMs);
            if (!Reducer.Enqueue(Fact, Error)) { return false; }
        }
        return true;
    };
    bool Inside = Track->bInside;
    if (!Publish(CaptureCircle, CaptureReducer, Inside))
    {
        UE_LOG(LogLDMatch, Error, TEXT("LD_CAPTURE_MOTION_REJECTED %s"), *Error);
        return ELDCommitReject::GeometryUnavailable;
    }
    Track->bInside = Inside;
    Track->LastStep = Batch.Step.StepSerial;
    const FGuid& Id = Batch.Body.Victim.EntityId;
    const uint64 Pushes = Combat ? Combat->ReadKnockbackSerial(Batch.Body) : 0;
    if (TurfRush.GetDeliveries().Contains(Id))
    {
        // The gate is a convex XY disk. A segment cannot leave it if both ends stay in, but a later segment can return.
        for (const auto& Record : Batch.Records) { TurfRush.NoteFoot(Id, Record.ToFootCm, Pushes); }
    }
    if (Escort.IsRunning() && Escort.Rush.GetDeliveries().Contains(Id))
    {
        for (const auto& Record : Batch.Records) { Escort.Rush.NoteFoot(Id, Record.ToFootCm, Pushes); }
    }
    return ELDCommitReject::None;
}

ELDCommitReject ALDGameMode::PublishCaptureEligibility(const FLDGameplayWritePermit& Permit,
    const FLDCaptureEligibilityEvent& Event)
{
    const ELDCommitPhase Phase = Permit.GetPhase();
    ELDCaptureEventKind Kind = ELDCaptureEventKind::Joined;
    bool PhaseAllowed = false;
    switch (Event.Change)
    {
    case ELDCaptureEligibilityChange::Joined:
        Kind = ELDCaptureEventKind::Joined;
        // The normal match joins after R0; a test field starts immediately with the first life.
        PhaseAllowed = Phase == ELDCommitPhase::RespawnsAndWorld && (MatchPhase == ELDMatchPhase::Rest
            || (IsVFXTestMode() && MatchPhase == ELDMatchPhase::Starting));
        break;
    case ELDCaptureEligibilityChange::Respawned:
        Kind = ELDCaptureEventKind::Respawned;
        PhaseAllowed = Phase == ELDCommitPhase::RespawnsAndWorld;
        break;
    case ELDCaptureEligibilityChange::PhaseRetired:
        // #198: a field life retired by a field -> rest boundary leaves the spray roster like a death, without a kill.
        Kind = ELDCaptureEventKind::Died;
        PhaseAllowed = Phase == ELDCommitPhase::RespawnsAndWorld && MatchPhase == ELDMatchPhase::Rest;
        break;
    case ELDCaptureEligibilityChange::ProtectionEnded:
        Kind = ELDCaptureEventKind::ProtectionEnded;
        PhaseAllowed = Phase == ELDCommitPhase::Session || Phase == ELDCommitPhase::Actions;
        break;
    case ELDCaptureEligibilityChange::Died:
        Kind = ELDCaptureEventKind::Died;
        PhaseAllowed = Phase == ELDCommitPhase::DeathsAndRewards;
        break;
    default:
        // Left is published by the core's leave path only.
        return ELDCommitReject::InvalidRequest;
    }
    const auto Permission = ValidateWritePermit(Permit, Phase);
    if (Permission != ELDCommitReject::None) { return Permission; }
    if (!PhaseAllowed) { return ELDCommitReject::WrongPhase; }
    if (!CaptureReducer.IsActive() || !CaptureCircle.IsValid()) { return ELDCommitReject::WrongPhase; }
    const FGuid& Id = Event.Body.Victim.EntityId;
    if (Event.Body.Victim.Kind != ELDVictimKind::Contender || !Event.Body.IsValid() || !FindContender(Id))
    { return ELDCommitReject::UnknownBody; }
    if (!FMath::IsFinite(Event.Time.Seconds) || Event.Time.BucketMs < 0 || Event.Time.BucketMs > Permit.GetBoundary().AtMs)
    { return ELDCommitReject::TimeRegression; }
    FLDCaptureEvent Fact;
    Fact.Kind = Kind;
    Fact.Body = Event.Body;
    Fact.Time = Event.Time;
    Fact.Phase = Phase;
    Fact.ProtectedUntilMs = Event.ProtectedUntilMs;
    if (Kind == ELDCaptureEventKind::Respawned)
    {
        const auto* Range = Cast<ALDVFXTestGameMode>(this);
        Fact.bUnprotectedTestRespawn = Range && Range->IsDummy(Id);
    }
    const bool bInitial = Kind == ELDCaptureEventKind::Joined || Kind == ELDCaptureEventKind::Respawned;
    if (bInitial)
    {
        if (Event.InitialFootCm.ContainsNaN()) { return ELDCommitReject::GeometryUnavailable; }
        Fact.bInside = CaptureCircle.Contains(Event.InitialFootCm, Event.InitialSupport);
    }
    const FLDDeathKey DeathKey{MatchContext.LedgerMatch, Event.Body.Victim};
    FLDContenderRecord* Killer = nullptr;
    TArray<FLDContenderRecord*> Assisters;
    const bool bKill = Kind == ELDCaptureEventKind::Died && Event.Change == ELDCaptureEligibilityChange::Died;
    if (Kind == ELDCaptureEventKind::Died && !bKill
        && (Event.DeathKey.IsValid() || Event.CreditContender.IsValid() || !Event.Assisters.IsEmpty()))
    { return ELDCommitReject::InvalidRequest; }
    if (bKill)
    {
        Killer = Event.CreditContender.IsValid() ? FindContender(Event.CreditContender) : nullptr;
        if (!(Event.DeathKey == DeathKey) || CountedDeaths.Contains(DeathKey)
            || uint8(Event.KillCause) > uint8(LDCapture::LastKillCause)
            || (Event.KillCause == ELDKillCause::Contender) != Event.CreditContender.IsValid()
            || Event.CreditContender == Id || (Event.CreditContender.IsValid() && !Killer)
            || (!Killer && !Event.Assisters.IsEmpty()))
        { return ELDCommitReject::InvalidRequest; }
        for (int32 Index = 0; Index < Event.Assisters.Num(); ++Index)
        {
            const FGuid& Assister = Event.Assisters[Index];
            FLDContenderRecord* Record = Assister.IsValid() ? FindContender(Assister) : nullptr;
            if (!Record || Assister == Id || Assister == Event.CreditContender
                || (Index > 0 && !(Event.Assisters[Index - 1] < Assister)))
            { return ELDCommitReject::InvalidRequest; }
            Assisters.Add(Record);
        }
        if (NextKillSerial == MAX_uint64) { return ELDCommitReject::CounterExhausted; }
        Fact.Killer = Event.CreditContender;
        // 接盘: the killer's physique top tier takes a share of the victim's unfinished spray on the turf.
        if (Combat && DemoContent && Combat->MilestoneTierOf(Event.CreditContender, ELDMilestoneStat::Physique) >= LDMilestones::TopTier)
        {
            Fact.TakeoverBp = DemoContent->Get().Parameters.Milestone.TakeoverSprayBp;
        }
    }
    FString Error;
    if (!EnqueueCaptureFact(Fact, bInitial ? &Event.InitialFootCm : nullptr, bInitial ? &Event.InitialSupport : nullptr, Error))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_CAPTURE_FACT_REJECTED %s"), *Error);
        return ELDCommitReject::InvalidRequest;
    }
    if (bInitial)
    {
        FLDCaptureTrack& Track = CaptureTracks.FindOrAdd(Id);
        Track = {Event.Body, Fact.bInside, AuthorityStep.StepSerial, 0};
        // P4-B: a disconnected contender's new life (a respawn, a phase move) starts outside the spray wherever it stands.
        if (Fact.bInside && IsContenderDisconnected(Id))
        {
            FLDCaptureEvent Out;
            Out.Kind = ELDCaptureEventKind::Presence;
            Out.Body = Event.Body;
            Out.Time = Event.Time;
            Out.Phase = Phase;
            Out.bInside = false;
            if (!CaptureReducer.Enqueue(Out, Error))
            {
                UE_LOG(LogLDMatch, Warning, TEXT("LD_CAPTURE_FACT_REJECTED %s"), *Error);
                return ELDCommitReject::InvalidRequest;
            }
        }
    }
    else if (bKill)
    {
        CountedDeaths.Add(DeathKey);
        ++FindContender(Id)->Deaths;
        // 悬赏: the bounty target's kill scores DAILY.BountyKillScoreScale kills.
        if (Killer)
        {
            const uint64 Score = KillScoreOf(Id);
            Killer->Kills += Score;
            if (Score > 1)
            {
                UE_LOG(LogLDMatch, Display, TEXT("LD_DAILY_BOUNTY_KILL victim=%s killer=%s score=%llu"), *LDLog::Id(Id),
                    *LDLog::Id(Event.CreditContender), Score);
            }
        }
        NoteDailyDeath(Id, Killer ? Event.CreditContender : FGuid());
        for (FLDContenderRecord* Assister : Assisters) { ++Assister->Assists; }
        // D27: the shown leader's death spends the notice and ends its survival run.
        TrendingRuns.Remove(Id);
        if (LeaderNotice.LeaderDied(Id, GetFieldNowMs()))
        {
            bPublicMatchDirty = true;
            UE_LOG(LogLDMatch, Display, TEXT("LD_LEADER_DOWN leader=%s killer=%s"), *Id.ToString(),
                *Event.CreditContender.ToString());
        }
        FLDKillNotice& Notice = KillNotices.AddDefaulted_GetRef();
        Notice.Serial = ++NextKillSerial;
        Notice.Victim = Id;
        Notice.Killer = Event.CreditContender;
        Notice.Assisters = Event.Assisters;
        Notice.Cause = Event.KillCause;
        Notice.CreatureName = Event.CreatureName;
        Notice.Source = Event.KillSource;
        Notice.Reaction = Event.KillReaction;
        Notice.OccurredAtMs = Event.Time.BucketMs;
        while (KillNotices.Num() > LDCapture::MaxKillNotices) { KillNotices.RemoveAt(0); }
        bKillFeedDirty = true;
    }
    return ELDCommitReject::None;
}

ELDCommitReject ALDGameMode::PublishCaptureInterrupt(const FLDGameplayWritePermit& Permit, const FLDCombatBodyRef& Body, ELDControlKind Kind)
{
    const ELDCommitPhase Phase = Permit.GetPhase();
    if (Phase != ELDCommitPhase::Actions && Phase != ELDCommitPhase::Effects) { return ELDCommitReject::WrongPhase; }
    const auto Permission = ValidateWritePermit(Permit, Phase);
    if (Permission != ELDCommitReject::None) { return Permission; }
    if (!CaptureReducer.IsActive() || !CaptureCircle.IsValid()) { return ELDCommitReject::WrongPhase; }
    if (Body.Victim.Kind != ELDVictimKind::Contender || !CaptureReducer.IsCommittedAliveBody(Body))
    { return ELDCommitReject::UnknownBody; }
    FLDCaptureEvent Fact;
    Fact.Kind = ELDCaptureEventKind::Interrupted;
    Fact.Body = Body;
    Fact.Phase = Phase;
    FString Error;
    // The control lands at this boundary instant: before any spray completion due at the same instant.
    if (!FLDCaptureEventTime::FromMs(Permit.GetBoundary().AtMs, Fact.Time, Error) || !EnqueueCaptureFact(Fact, nullptr, nullptr, Error))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_CAPTURE_FACT_REJECTED %s"), *Error);
        return ELDCommitReject::InvalidRequest;
    }
    if (Kind != ELDControlKind::Stun) { return ELDCommitReject::None; }
    TArray<FLDTurfEvent> Events;
    TurfRush.Interrupt(Body.Victim.EntityId, Permit.GetBoundary().AtMs, Events);
    LogTurfEvents(Events);
    bPublicMatchDirty |= !Events.IsEmpty();
    // Phase 2B F3: the same D0 rule breaks the escort's dock read (a stun 盾在人在 did not hold; never a pin).
    if (Escort.IsRunning())
    {
        TArray<FLDTurfEvent> EscortEvents;
        Escort.Rush.Interrupt(Body.Victim.EntityId, Permit.GetBoundary().AtMs, EscortEvents);
        LogEscortEvents(EscortEvents, GetFieldNowMs());
        bPublicMatchDirty |= !EscortEvents.IsEmpty();
    }
    return ELDCommitReject::None;
}

void ALDGameMode::QueueLeaveFact(const FGuid& ContenderId)
{
    // A contender outside the capture roster (no committed join) has no eligibility to revoke.
    if (!IsGameplayWriteOpen(MatchContext) || !CaptureReducer.IsActive() || !CaptureReducer.IsCommittedMember(ContenderId))
    { return; }
    FLDCaptureEvent Fact;
    Fact.Kind = ELDCaptureEventKind::Left;
    Fact.Phase = ELDCommitPhase::Session;
    const FLDCaptureTrack* Track = CaptureTracks.Find(ContenderId);
    Fact.Body = Track ? Track->Body : FLDCombatBodyRef{{ELDVictimKind::Contender, ContenderId, 0}, FGuid()};
    // The leave happens at its actual receipt instant, after the last closed boundary.
    const double WorldNow = GetWorld()->GetTimeSeconds();
    double LeaveSeconds = WorldNow - AuthorityOriginWorldSeconds;
    if (!FMath::IsFinite(LeaveSeconds) || LeaveSeconds < AuthorityNowSeconds) { LeaveSeconds = AuthorityNowSeconds; }
    FString Error;
    if (!FLDCaptureEventTime::FromSeconds(LeaveSeconds, Fact.Time, Error))
    {
        FaultAuthority(Error);
        return;
    }
    Fact.Time.BucketMs = FMath::Max(Fact.Time.BucketMs, CaptureReducer.GetClosedThroughMs() + 1);
    if (!EnqueueCaptureFact(Fact, nullptr, nullptr, Error))
    {
        FaultAuthority(TEXT("A leave could not reach the capture reducer: ") + Error);
        return;
    }
    CaptureTracks.Remove(ContenderId);
}

void ALDGameMode::QueueCapturePresence(const FGuid& ContenderId, bool bInside)
{
    if (!IsGameplayWriteOpen(MatchContext) || !CaptureReducer.IsActive()) { return; }
    const FLDCaptureTrack* Track = CaptureTracks.Find(ContenderId);
    // A dead or retired body has no presence to change; its next life starts its own (PublishCaptureEligibility).
    if (!Track || !CaptureReducer.IsCommittedAliveBody(Track->Body)) { return; }
    FLDCaptureEvent Fact;
    Fact.Kind = ELDCaptureEventKind::Presence;
    Fact.Phase = ELDCommitPhase::Session;
    Fact.Body = Track->Body;
    Fact.bInside = bInside;
    // Like a leave, at its actual receipt instant after the last closed boundary.
    const double WorldNow = GetWorld()->GetTimeSeconds();
    double AtSeconds = WorldNow - AuthorityOriginWorldSeconds;
    if (!FMath::IsFinite(AtSeconds) || AtSeconds < AuthorityNowSeconds) { AtSeconds = AuthorityNowSeconds; }
    FString Error;
    if (!FLDCaptureEventTime::FromSeconds(AtSeconds, Fact.Time, Error))
    {
        FaultAuthority(Error);
        return;
    }
    Fact.Time.BucketMs = FMath::Max(Fact.Time.BucketMs, CaptureReducer.GetClosedThroughMs() + 1);
    if (!EnqueueCaptureFact(Fact, nullptr, nullptr, Error))
    {
        FaultAuthority(TEXT("A disconnect could not reach the capture reducer: ") + Error);
        return;
    }
    UE_LOG(LogLDMatch, Display, TEXT("LD_CAPTURE_PRESENCE_SESSION contender=%s inside=%d"), *LDLog::Id(ContenderId), bInside ? 1 : 0);
}

#if WITH_DEV_AUTOMATION_TESTS
bool ALDGameMode::DevOpenCaptureNow(const FLDGameplayWritePermit& Permit, bool& bOutsideDevelopment, FString& Detail)
{
    bOutsideDevelopment = MatchPhase != ELDMatchPhase::Development || Timeline.GetStage() != ELDMatchStage::Field;
    if (bOutsideDevelopment)
    {
        Detail = TEXT("The capture circle opens early only during a timed field segment.");
        return false;
    }
    if (ValidateWritePermit(Permit, ELDCommitPhase::Transactions) != ELDCommitReject::None)
    {
        Detail = TEXT("An early capture opening needs the current Transactions permit.");
        return false;
    }
    bDevShowdownEntryPending = true;
    Detail = TEXT("Final rest return queued; all contenders enter the registered arena before the normal unlock delay.");
    return true;
}
#endif

bool ALDGameMode::PublishZoneHolds(int64 AtMs, FString& Error)
{
    if (!IsTurfRushActive() || !Combat) { return true; }
    // 画地: a zone of a brains top-tier holder over the turf freezes the spray of every other contender whose feet it covers.
    TArray<TPair<FGuid, FVector2D>> Feet;
    for (const FGuid& Id : RosterOrder)
    {
        const FLDCaptureTrack* Track = CaptureTracks.Find(Id);
        FLDCombatBodyRef Body;
        FVector Foot;
        if (Track && CaptureReducer.IsCommittedAliveBody(Track->Body) && ReadLivingBody(Id, Body, Foot)) { Feet.Emplace(Id, FVector2D(Foot)); }
    }
    TArray<FGuid> Held;
    Combat->ReadZoneHolds(CaptureCircle.CenterCm, CaptureCircle.RadiusCm, AtMs, Feet, Held);
    for (const TPair<FGuid, FVector2D>& Entry : Feet)
    {
        const FGuid& Id = Entry.Key;
        const bool bHeld = Held.Contains(Id);
        if (CaptureReducer.IsCommittedZoneHeld(Id) == bHeld) { continue; }
        FLDCaptureEvent Fact;
        Fact.Kind = ELDCaptureEventKind::ZoneHeld;
        Fact.Body = CaptureTracks.FindChecked(Id).Body;
        Fact.Phase = ELDCommitPhase::Capture;
        Fact.bInside = bHeld;
        if (!FLDCaptureEventTime::FromMs(AtMs, Fact.Time, Error) || !CaptureReducer.Enqueue(Fact, Error)) { return false; }
        UE_LOG(LogLDMatch, Log, TEXT("LD_MILESTONE_ZONE_HOLD contender=%s held=%d at_ms=%lld"), *LDLog::Id(Id), bHeld ? 1 : 0, AtMs);
    }
    return true;
}

uint8 ALDGameMode::ZoneContestMaskOf(const FGuid& Contender, int64 AtMs) const
{
    if (!Combat) { return 0; }
    uint8 Mask = 0;
    TArray<FGuid> Contesting;
    if (IsTurfRushActive())
    {
        Combat->ReadZoneContests(CaptureCircle.CenterCm, CaptureCircle.RadiusCm, AtMs, Contesting);
        if (Contesting.Contains(Contender)) { Mask |= 1u; }
    }
    for (const FLDObjectiveView& View : Objective.Views)
    {
        if (!View.IsOpenFlag()) { continue; }
        Combat->ReadZoneContests(FVector2D(View.CentreCm), View.RadiusCm, AtMs, Contesting);
        if (Contesting.Contains(Contender)) { Mask |= FLDOwnerPacingView::ZoneObjectiveBitOf(View.Slot); }
    }
    return Mask;
}

void ALDGameMode::RefreshZoneContestMasks(int64 AtMs)
{
    for (const FGuid& Id : RosterOrder)
    {
        const uint8 Mask = ZoneContestMaskOf(Id, AtMs);
        if (ZoneContestMasks.FindRef(Id) == Mask) { continue; }
        ZoneContestMasks.Add(Id, Mask);
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
}

uint32 ALDGameMode::TakeoversOf(const FGuid& Contender) const
{
    return ObjectiveTakeovers.FindRef(Contender) + CaptureReducer.GetTakeovers(Contender);
}

bool ALDGameMode::ExecuteCapturePhase(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Capture) != ELDCommitReject::None || !CaptureReducer.IsActive())
    {
        Error = TEXT("Capture requires the current Capture permit and an active match reducer.");
        return false;
    }
    // Provider fence: every committed living body published this step's native motion,
    // except a body whose life was committed during this step after Motion.
    const uint64 Step = Permit.GetBoundary().BatchSerial;
    for (const auto& Pair : CaptureTracks)
    {
        const FLDCaptureTrack& Track = Pair.Value;
        if (CaptureReducer.IsCommittedAliveBody(Track.Body) && Track.RegisteredStep != Step && Track.LastStep != Step)
        {
            Error = FString::Printf(TEXT("Capture motion evidence is missing for a living contender at step %llu."), Step);
            return false;
        }
    }
    const uint64 EpochBefore = CaptureReducer.GetEpoch();
    const bool WasOpen = CaptureReducer.IsOpen();
    const int64 AtMs = Permit.GetBoundary().AtMs;
    if (!PublishZoneHolds(AtMs, Error)) { return false; }
    TMap<FGuid, uint32> TakeoversBefore;
    for (const FGuid& Id : RosterOrder) { TakeoversBefore.Add(Id, TakeoversOf(Id)); }
    if (!CaptureReducer.CloseBoundary(AtMs, Error)) { return false; }
    bool bTurfChanged = false;
    // 接盘 and 画地 reach their contenders at once: a new takeover or a changed zone contest syncs the owner.
    for (const FGuid& Id : RosterOrder)
    {
        if (TakeoversOf(Id) == TakeoversBefore.FindRef(Id)) { continue; }
        if (ALDPlayerController* Controller = FindContenderController(Id)) { SyncOwner(Controller); }
    }
    RefreshZoneContestMasks(AtMs);
    // The turf mints; a delivered winning score proposes the result.
    TOptional<FLDTurfWin> Proposal;
    bool bRushChanged = false;
    if (!StepTurfRush(Permit, AtMs, Proposal, bRushChanged, Error)) { return false; }
    bTurfChanged |= bRushChanged;
#if WITH_DEV_AUTOMATION_TESTS
    if (DevDecidedWinner.IsSet())
    {
        // DEV DecideMatch: a win for the named champion, due at this boundary; a real win reached now keeps precedence.
        if (!Proposal) { Proposal = FLDTurfWin{DevDecidedWinner.GetValue(), AtMs}; }
        DevDecidedWinner.Reset();
    }
#endif
    if (CaptureReducer.IsOpen() && MatchPhase == ELDMatchPhase::Development)
    {
        MatchPhase = ELDMatchPhase::CaptureOpen;
        bLobbyDirty = true;
        UE_LOG(LogLDMatch, Display, TEXT("LD_CAPTURE_OPEN generation=%u at_ms=%lld"), MatchContext.Generation, Permit.GetBoundary().AtMs);
    }
    bPublicMatchDirty |= WasOpen != CaptureReducer.IsOpen() || EpochBefore != CaptureReducer.GetEpoch() || bTurfChanged;
    PendingCapture = Proposal;
    PendingCaptureAtMs = AtMs;
    if (Proposal)
    {
        UE_LOG(LogLDMatch, Display, TEXT("LD_CAPTURE_DECIDED generation=%u winner=%s at_ms=%lld"), MatchContext.Generation,
            *LDLog::Id(Proposal->Winner), Proposal->DueAtMs);
    }
    return true;
}

bool ALDGameMode::ExecuteClosePhase(const FLDGameplayWritePermit& Permit, FString& Error)
{
    if (ValidateWritePermit(Permit, ELDCommitPhase::Close) != ELDCommitReject::None)
    {
        Error = TEXT("Close requires the current Close permit.");
        return false;
    }
    if (bBrawlMatch) { return CloseBrawlIfDue(Permit, Error); }
    if (!PendingCapture) { return CloseShowdownIfDue(Permit, Error); }
    const FLDTurfWin Proposal = PendingCapture.GetValue();
    const int64 AtMs = Permit.GetBoundary().AtMs;
    if (PendingCaptureAtMs != AtMs || Proposal.DueAtMs != AtMs)
    {
        PendingCapture.Reset();
        Error = TEXT("The decided capture win no longer matches this boundary.");
        return false;
    }
    if (HasPendingRewardRetries())
    {
        if (bSettlementStep)
        {
            PendingCapture.Reset();
            Error = TEXT("The settlement boundary still owes a reward; the win cannot lock over it.");
            return false;
        }
        // The win is reached at this instant, but a reward of a death up to it is still owed. The proposal
        // waits for a settlement boundary at the same instant: its single retry first, then this Close.
        UE_LOG(LogLDMatch, Display, TEXT("LD_CAPTURE_CLOSE_AWAITS_REWARD generation=%u due_ms=%lld"),
            MatchContext.Generation, Proposal.DueAtMs);
        return true;
    }
    PendingCapture.Reset();
    const ELDMatchEndReason Reason = Proposal.Winner.IsValid() ? ELDMatchEndReason::ScoreReached : ELDMatchEndReason::NoChampion;
    UE_LOG(LogLDMatch, Display, TEXT("LD_TURF_END generation=%u reason=score winner=%s at_ms=%lld"), MatchContext.Generation,
        *LDLog::Id(Proposal.Winner), Proposal.DueAtMs);
    return TryCloseMatch(Reason, Proposal.Winner, Proposal.DueAtMs, Error);
}

bool ALDGameMode::HasPendingRewardRetries() const
{
    // Spray points of a full spray wait for the next Transactions boundary and a refused map reward stays owed; no result
    // locks over either.
    return (Combat && !Combat->RetryRewards.IsEmpty()) || !PendingMintRewards.IsEmpty() || !OwedFieldRewards.IsEmpty();
}

bool ALDGameMode::TryCloseMatch(ELDMatchEndReason Reason, const FGuid& Winner, int64 EndedAtMs, FString& Error)
{
    if (bResultLocked)
    {
        Error = TEXT("AlreadyTerminal: the match result is already locked.");
        return false;
    }
    if (HasPendingRewardRetries())
    {
        Error = TEXT("RewardPending: a locked death's reward awaits its retry; the result cannot lock before it settles.");
        return false;
    }
    if (!IsGameplayWriteOpen(MatchContext) || (ActiveWritePermit && ActiveWritePermit->GetPhase() != ELDCommitPhase::Close))
    {
        Error = TEXT("Only an active match can lock its result, outside other commit phases.");
        return false;
    }
    const FLDMatchProviderHooks* Progression = LDMatchProviders::Find(ELDMatchProvider::Progression);
    if (!Progression || !Progression->ReadFinalLevel)
    {
        Error = TEXT("The result cannot be frozen without committed final levels from Progression.");
        return false;
    }
    // Prepare the complete frozen result first; nothing below can fail after the gate closes.
    FLDResultView View;
    View.Generation = MatchContext.Generation;
    View.ResultId = FGuid::NewGuid();
    View.ResultSerial = 1;
    View.Reason = Reason;
    View.Winner = Winner;
    View.StartedAtMs = MatchStartedAtMs;
    View.EndedAtMs = EndedAtMs;
    View.DurationMs = EndedAtMs - MatchStartedAtMs;
    for (const FGuid& Id : RosterOrder)
    {
        const FLDContenderRecord* Record = FindContender(Id);
        if (!Record)
        {
            Error = TEXT("The locked roster lost a contender record before the result.");
            return false;
        }
        FLDResultRow& Row = View.Rows.AddDefaulted_GetRef();
        Row.ContenderId = Id;
        Row.Name = Record->Name;
        Row.Kind = Record->Kind;
        Row.bLeft = Record->bLeft;
        Row.Kills = Record->Kills;
        Row.Deaths = Record->Deaths;
        Row.Assists = Record->Assists;
        Row.CompletedSprays = CaptureReducer.GetCompletedSprays(Id);
        Row.TurfScore = TurfRush.GetScore(Id);
        if (const FLDTurfScore* Turf = TurfRush.GetScores().Find(Id); Turf && Turf->Score > 0) { Row.TurfReachedAtMs = Turf->ReachedAtMs; }
        if (!Progression->ReadFinalLevel(*this, Id, Row.FinalLevel, Error))
        {
            if (Error.IsEmpty()) { Error = TEXT("Progression refused a committed final level."); }
            return false;
        }
    }
    FillResultDecider(View);
    if (bBrawlMatch) { FillBrawlResult(View); }
    // P3-E: the final's wave story, recorded on the authority only and frozen here with the result. The story never blocks
    // the result: a summary the validator refuses is dropped, the result locks without it.
    TurfRush.FreezeWaves(EndedAtMs, RosterOrder, LDCapture::MaxResultWaves, View.Waves);
    if (!View.Waves.IsEmpty() && !LDCapture::ValidateResultView(View, Error, IsVFXTestMode()))
    {
        UE_LOG(LogLDMatch, Warning, TEXT("LD_RESULT_WAVES_DROPPED generation=%u waves=%d reason=%s"), MatchContext.Generation,
            View.Waves.Num(), *LDLog::Quote(Error));
        View.Waves.Reset();
    }
    if (!LDCapture::ValidateResultView(View, Error, IsVFXTestMode())) { return false; }
    if (GateRevision == MAX_uint64)
    {
        Error = TEXT("Write gate revision exhausted.");
        return false;
    }
    MatchPhase = ELDMatchPhase::Results;
    ++GateRevision;
    ResultView = MoveTemp(View);
    bResultLocked = true;
    bResultPublished = false;
    bPublicMatchDirty = true;
    UE_LOG(LogLDMatch, Display, TEXT("LD_MATCH_RESULT generation=%u reason=%u winner=%s ended_ms=%lld"),
        MatchContext.Generation, uint8(Reason), *Winner.ToString(EGuidFormats::Digits), EndedAtMs);
    TRACE_BOOKMARK(TEXT("LD match result"));
    LogPlaytestCasts();
    LogPlaytestSummary(ResultView);
    OpenRematch();
    Error.Reset();
    return true;
}

bool ALDGameMode::ExecuteCapturePublish(const FLDAuthorityBoundary& Boundary, FString& Error)
{
    if (!HasAuthority() || ActiveWritePermit || !(Boundary == AuthorityBoundary) || Boundary.Match != MatchContext)
    {
        Error = TEXT("Capture publication requires the boundary that was just closed, outside any permit.");
        return false;
    }
    PublishMatchOutcome();
    if (bResultLocked && bAuthorityStepOpen)
    {
        // The result closed the gate inside this step. The step ends here, at its completed
        // boundary; the driver stops instead of finishing a step of a closed match.
        AuthorityNowSeconds = AuthorityStep.EndServerSeconds;
        AuthorityNowMs = AuthorityBoundary.AtMs;
        bAuthorityStepOpen = false;
        if (!PublishAuthorityClock(Error)) { return false; }
    }
    Error.Reset();
    return true;
}

void ALDGameMode::PublishMatchOutcome()
{
    auto* Public = GetGameState<ALDGameState>();
    bool Published = false;
    if (bKillFeedDirty && Public)
    {
        bKillFeedDirty = false;
        FLDKillFeedView Feed;
        Feed.Generation = MatchContext.Generation;
        Feed.Notices = KillNotices;
        for (const FGuid& Id : RosterOrder)
        {
            if (const FLDContenderRecord* Record = FindContender(Id)) { Feed.Scores.Add({Id, Record->Kills, Record->Deaths, Record->Assists}); }
        }
        FString Error;
        if (!LDCapture::ValidateKillFeed(Feed, Error, IsVFXTestMode())) { UE_LOG(LogLDMatch, Error, TEXT("LD_KILL_FEED_INVALID %s"), *Error); }
        else
        {
            Public->KillFeed = MoveTemp(Feed);
            Public->OnRep_KillFeed();
            Published = true;
        }
    }
    if (bResultLocked && !bResultPublished)
    {
        bResultPublished = true;
        const FLDMatchProviderHooks* Progression = LDMatchProviders::Find(ELDMatchProvider::Progression);
        for (FLDResultRow& Row : ResultView.Rows)
        {
            if(Combat){Combat->ReadResultCombat(Row.ContenderId,Row.Combat);}
            if(Development){Development->ReadResultGrowth(Row.ContenderId,Row.Growth);}
            FLDResultBuild Build;
            FString BuildError;
            if (!Progression || !Progression->ReadResultBuild
                || !Progression->ReadResultBuild(*this, Row.ContenderId, Build, BuildError)
                || !Build.bAvailable || !LDCapture::ValidateResultBuild(Build, BuildError))
            {
                if (BuildError.IsEmpty()) { BuildError = TEXT("The result build projection is unavailable."); }
                UE_LOG(LogLDMatch, Warning, TEXT("LD_RESULT_BUILD_UNAVAILABLE contender=%s reason=%s"),
                    *LDLog::Id(Row.ContenderId), *LDLog::Quote(BuildError));
                continue;
            }
            Row.Build = MoveTemp(Build);
            // P3-E: the short style title beside the name (a completed recipe or a top-tier milestone, public now).
            if (DemoContent) { Row.StyleTitle = LDCapture::StyleTitle(Row.Build, DemoContent->Get()); }
        }
        // The gate is already closed: providers may only cancel and clean up.
        FLDMatchClosed Closed;
        Closed.Match = MatchContext;
        Closed.ResultId = ResultView.ResultId;
        Closed.Reason = ResultView.Reason;
        Closed.Winner = ResultView.Winner;
        Closed.EndedAtMs = ResultView.EndedAtMs;
        for (int32 Index = 0; Index < int32(ELDMatchProvider::Count); ++Index)
        {
            const FLDMatchProviderHooks* Hooks = LDMatchProviders::Find(ELDMatchProvider(Index));
            if (Hooks && Hooks->MatchClosed) { Hooks->MatchClosed(*this, Closed); }
        }
        for (const auto& Pair : Lives)
        {
            if (auto* Body = Pair.Value.Actor.Get()) { Body->GetCharacterMovement()->StopMovementImmediately(); }
        }
        if (Public)
        {
            Public->MatchResult = ResultView;
            Public->OnRep_MatchResult();
            Published = true;
        }
        bLobbyDirty = true;
        PublishBuildBlueprints();
        PublishDamageSummaries();
    }
    if (bPublicMatchDirty)
    {
        PublishPublicMatch();
        Published = true;
    }
    if (bLobbyDirty)
    {
        bLobbyDirty = false;
        PublishLobby();
    }
    if (Public && Published) { Public->ForceNetUpdate(); }
}

FLDPublicMatchView ALDGameMode::ReadPublicMatch() const
{
    FLDPublicMatchView View;
    View.Generation = MatchContext.Generation;
    View.PublicRevision = PublicMatchRevision;
    View.Phase = MatchPhase;
    const bool Active = MatchPhase == ELDMatchPhase::Rest || MatchPhase == ELDMatchPhase::Development
        || MatchPhase == ELDMatchPhase::CaptureOpen || MatchPhase == ELDMatchPhase::Results;
    if (!Active || !CaptureReducer.IsActive()) { return View; }
    View.ServerNowMs = bResultLocked ? ResultView.EndedAtMs : AuthorityNowMs;
    View.StartedAtMs = MatchStartedAtMs;
    View.Timeline = Timeline.MakeView(MatchContext.Generation, TimelineRevision);
    View.Timeline.ReadyContenders = RestReady.Array();
    View.Timeline.ReadyContenders.Sort();
    View.OpenAtMs = CaptureReducer.GetOpenAtMs();
    View.CircleState = CaptureReducer.GetState();
    View.CaptureEpoch = CaptureReducer.GetEpoch();
    // Public by the PO's decision (combat HUD review 2026-12-12): each downed contender's respawn instant for the seat plates.
    for (const FGuid& Id : RosterOrder)
    {
        const FLDLifeRecord* Life = Lives.Find(Id);
        if (Life && Life->Phase == ELDLifePhase::Dead && Life->RespawnAtMs > 0) { View.Respawns.Add({Id, Life->RespawnAtMs}); }
    }
    View.Showdown = Showdown;
    if (Showdown.bStarted && TurfRush.IsActive())
    {
        View.TurfCentreCm = FVector(CaptureCircle.CenterCm.X, CaptureCircle.CenterCm.Y, TurfFloorZ);
        View.TurfRadiusCm = float(CaptureCircle.RadiusCm);
        View.ReopenAtMs = CaptureReducer.GetReopenAtMs();
        TArray<FLDSprayProgress> Sprays;
        CaptureReducer.ReadSprays(Sprays);
        for (const FLDSprayProgress& Spray : Sprays)
        {
            FLDSprayView& Row = View.Sprays.AddDefaulted_GetRef();
            Row.Contender = Spray.Contender;
            // The sprayer's public identity slot: his start roster position, the same key his body tint uses.
            const int32 Seat = RosterOrder.IndexOfByKey(Spray.Contender);
            Row.Presentation = Seat >= 0 && Seat < MAX_uint8 ? uint8(Seat) : MAX_uint8;
            Row.bRunning = Spray.bRunning;
            Row.SinceMs = Spray.SinceMs;
            Row.KeptMs = Spray.KeptMs;
        }
        const TArray<FLDTurfGate>& Gates = TurfRush.GetGates();
        for (int32 Index = 0; Index < Gates.Num(); ++Index)
        {
            View.Gates.Add({FVector(Gates[Index].CentreCm.X, Gates[Index].CentreCm.Y, GateFloorZ[Index]), float(Gates[Index].RadiusCm)});
        }
        for (const FLDEmblem& Emblem : TurfRush.GetEmblems())
        {
            FLDEmblemView& Row = View.Emblems.AddDefaulted_GetRef();
            Row.Serial = Emblem.Serial;
            Row.Carrier = Emblem.Carrier;
            Row.ExpireAtMs = Emblem.ExpireAtMs;
            if (Emblem.IsCarried())
            {
                const FVector* Marker = TurfMarkerCm.Find(Emblem.Serial);
                Row.PositionCm = Marker ? *Marker : Emblem.PositionCm;
                if (const FLDTurfDelivery* Delivery = TurfRush.GetDeliveries().Find(Emblem.Carrier))
                {
                    Row.DeliverDueAtMs = Delivery->DueAtMs;
                    Row.DeliverKeptMs = Delivery->KeptMs;
                    Row.bDeliverHeld = Delivery->bHeld;
                    Row.Ping.bZoneHeld = Delivery->bHeld && Delivery->bZoneHeld;
                }
                if (const FLDCarrierPing* Ping = Chase.Pings.Find(Emblem.Serial); Ping && Ping->Carrier == Emblem.Carrier)
                {
                    Row.Ping.PulseAtMs = Ping->PulseAtMs;
                    Row.Ping.NextPulseAtMs = Ping->NextPulseAtMs;
                    Row.Ping.bLive = Ping->bLive;
                }
                Row.Ping.bOverheated = IsCarrierOverheated(Emblem.Carrier);
            }
            else { Row.PositionCm = Emblem.PositionCm; }
        }
        for (const FGuid& Id : RosterOrder) { View.Scores.Add({Id, TurfRush.GetScore(Id)}); }
    }
    if (bResultLocked) { View.ResultId = ResultView.ResultId; }
    if (bBrawlMatch)
    {
        // 淫人王: the board and the always-open arena; none of the classic world's events.
        const FLDBrawlRules& Rules = Brawl.GetRules();
        View.Brawl = Brawl.MakeView(Rules.LevelOf(FMath::Clamp(Brawl.GetRound(), 0, Rules.Rounds - 1)));
        View.Objectives.Add(BrawlArenaView);
    }
    else if (!Showdown.bStarted)
    {
        View.Airdrop = Airdrop.View();
        View.Leader = LeaderNotice.View();
        View.Leader.BountyPool = uint8(FMath::Clamp(BountyPoolOf(View.Leader.Leader), 0, 255));
        View.Leader.RunnerUpBountyPool = uint8(FMath::Clamp(BountyPoolOf(View.Leader.RunnerUp), 0, 255));
        View.Boss = Camps ? Camps->BossView() : FLDBossView();
        FieldMarkers.View(View.Markers);
        // Phase 2D: the running timed segment's camp plan, or in a rest the coming one's.
        const int32 PlanSegment = Timeline.GetStage() == ELDMatchStage::Field ? int32(Timeline.GetFieldSegment())
            : Timeline.GetStage() == ELDMatchStage::Rest ? int32(Timeline.GetRestIndex()) : INDEX_NONE;
        if (CampPlans.IsValidIndex(PlanSegment))
        {
            const FCampPlan& Plan = CampPlans[PlanSegment];
            FLDCampActivationView& Rotation = View.CampActivation;
            Rotation.bPlanned = true;
            Rotation.Segment = uint8(PlanSegment);
            Rotation.ActiveCamps = Plan.Active;
            Rotation.Hotspots = Plan.Hotspots;
            Rotation.HotRadiusCm = float(Plan.HotRadiusCm);
            const int64 Lead = DemoContent ? DemoContent->Get().Parameters.Economy.HotspotSmokeLeadMs : 0;
            Rotation.SmokeUntilT = Plan.HotspotOpensT;
            Rotation.SmokeFromT = FMath::Max<int64>(0, Plan.HotspotOpensT - Lead);
        }
        // P6 / Phase 2B: the current (or last) segment's mid-field objective rows and the delivery lockers out now.
        View.Objectives = Objective.Views;
        Lockers.View(GetFieldNowMs(), View.Lockers);
    }
    BuildDailyView(View.Daily);
    return View;
}

void ALDGameMode::PublishPublicMatch()
{
    bPublicMatchDirty = false;
    auto* Public = GetGameState<ALDGameState>();
    if (!Public || !MatchContext.IsValid()) { return; }
    if (PublicMatchRevision == MAX_uint64)
    {
        UE_LOG(LogLDMatch, Error, TEXT("LD_PUBLIC_MATCH_REVISION_EXHAUSTED"));
        return;
    }
    ++PublicMatchRevision;
    FLDPublicMatchView View = ReadPublicMatch();
    FString Error;
    if (!LDCapture::ValidatePublicMatchView(View, Error))
    {
        UE_LOG(LogLDMatch, Error, TEXT("LD_PUBLIC_MATCH_INVALID %s"), *Error);
        return;
    }
    Public->PublicMatch = MoveTemp(View);
    Public->OnRep_PublicMatch();
}

void ALDGameMode::NotifyLifeCommitted(const FLDLifeNotice& Notice)
{
    if (Notice.Match != MatchContext) { return; }
    for (int32 Index = 0; Index < int32(ELDMatchProvider::Count); ++Index)
    {
        const FLDMatchProviderHooks* Hooks = LDMatchProviders::Find(ELDMatchProvider(Index));
        if (Hooks && Hooks->LifeCommitted) { Hooks->LifeCommitted(*this, Notice); }
    }
}
